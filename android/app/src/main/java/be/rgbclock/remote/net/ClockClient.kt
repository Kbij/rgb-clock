package be.rgbclock.remote.net

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONObject
import java.io.IOException
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.Socket
import java.net.SocketTimeoutException
import java.net.UnknownHostException
import kotlin.random.Random

enum class Problem {
    WRONG_PASSWORD, NOT_THE_CLOCK, OTHER_VERSION, UNKNOWN_HOST, UNREACHABLE, NO_ANSWER, CLOSED, PROTOCOL
}

sealed interface Connection {
    data object Idle : Connection
    data object Connecting : Connection
    data object Connected : Connection

    /** Tries again at [retryAt]. */
    data class Waiting(val problem: Problem, val retryAt: Long) : Connection

    /** Does not try again until the user does something. */
    data class Refused(val problem: Problem) : Connection
}

sealed interface Outcome {
    data class Ok(val result: JSONObject) : Outcome
    data class Rejected(val code: String, val message: String) : Outcome

    /** Not known whether the clock executed the command. */
    data object Lost : Outcome

    /** A newer command took its place. */
    data object Replaced : Outcome
}

data class ClockConfig(val host: String, val port: Int, val password: String, val clientId: String)

/** Where sockets come from: on Android the wifi, also when it has no internet. */
interface Net {
    fun createSocket(): Socket = Socket()
    fun resolve(host: String): InetAddress = InetAddress.getByName(host)
}

data class Timing(
    val connect: Long = 5_000,
    val answer: Long = 10_000,
    val ping: Long = 10_000,
    /** Radio, light, snooze and stop are not repeated when they are older. */
    val fresh: Long = 10_000,
    val firstRetry: Long = 1_000,
    val maxRetry: Long = 30_000,
)

/** The time on the clock itself, [atMs] is in the time of [ClockClient]. */
data class ClockTime(val local: String, val atMs: Long)

/**
 * Owns the socket: connects, connects again, and sends commands again when the answer was lost.
 * All fields are only used on [dispatcher], which runs one thing at a time.
 */
class ClockClient(
    private val scope: CoroutineScope,
    private val net: Net,
    private val now: () -> Long,
    private val timing: Timing = Timing(),
    private val dispatcher: CoroutineDispatcher = Dispatchers.Default.limitedParallelism(1),
) {
    private class Command(val id: Int, val name: String, val args: JSONObject, val isAlarmEdit: Boolean, val key: String?, val createdAt: Long) {
        val outcome = CompletableDeferred<Outcome>()
        fun body() = JSONObject().put("id", id).put("cmd", name).put("args", args).toString()
    }

    private val _connection = MutableStateFlow<Connection>(Connection.Idle)
    private val _state = MutableStateFlow<ClockState?>(null)
    private val _lastContact = MutableStateFlow<Long?>(null)
    private val _clockTime = MutableStateFlow<ClockTime?>(null)

    val connection: StateFlow<Connection> = _connection.asStateFlow()
    val state: StateFlow<ClockState?> = _state.asStateFlow()

    /** When the clock was last heard. */
    val lastContact: StateFlow<Long?> = _lastContact.asStateFlow()
    val clockTime: StateFlow<ClockTime?> = _clockTime.asStateFlow()

    private var config: ClockConfig? = null
    private var refused: ClockConfig? = null
    private var job: Job? = null
    private var stopJob: Job? = null
    private var nextId = 1
    private val wake = Channel<Unit>(Channel.CONFLATED)

    /** Commands of the user without an answer, oldest first. */
    private val pending = LinkedHashMap<Int, Command>()
    private var send: ((Command) -> Unit)? = null

    /** Connects and stays connected until [stop]. After a refusal only [retry] or another config tries again. */
    fun start(newConfig: ClockConfig) {
        scope.launch(dispatcher) {
            stopJob?.cancel()
            val old = config
            config = newConfig
            if (old != null && (old.host != newConfig.host || old.port != newConfig.port)) forgetClock()
            when {
                newConfig == refused -> return@launch
                newConfig == old && job?.isActive == true -> wake.trySend(Unit)
                else -> restart(newConfig)
            }
        }
    }

    fun stop() {
        scope.launch(dispatcher) {
            stopJob?.cancel()
            stopJob = launch {
                // Do not cut off a change that was just made
                withTimeoutOrNull(timing.connect) {
                    while (pending.isNotEmpty() && _connection.value == Connection.Connected) delay(50)
                }
                job?.cancel()
                job = null
                if (_connection.value !is Connection.Refused) _connection.value = Connection.Idle
            }
        }
    }

    /** The user asks for it, or there is wifi again. */
    fun retry(byUser: Boolean) {
        scope.launch(dispatcher) {
            val current = config
            if (byUser && current != null && current == refused) restart(current) else wake.trySend(Unit)
        }
    }

    /**
     * Waits for the answer, also when the connection is lost in the meantime. Cancelling withdraws the command.
     * A command with the same [key] replaces an earlier one that has no answer yet.
     */
    suspend fun execute(name: String, args: JSONObject = JSONObject(), key: String? = null): Outcome = withContext(dispatcher) {
        val command = Command(nextId++, name, args, name in ALARM_EDITS, key, now())
        if (key != null) {
            pending.values.filter { it.key == key }.forEach { finish(it, Outcome.Replaced) }
        }
        pending[command.id] = command
        send?.invoke(command)
        try {
            if (command.isAlarmEdit) command.outcome.await()
            else withTimeoutOrNull(timing.fresh) { command.outcome.await() } ?: Outcome.Lost
        } finally {
            pending.remove(command.id)
        }
    }

    /** Tests settings on a connection of its own. Returns the version of the clock. */
    suspend fun probe(config: ClockConfig): Result<String> = coroutineScope {
        val socket = net.createSocket()
        val closer = closeOnCancel(socket)
        try {
            val version = withContext(Dispatchers.IO) {
                val wire = connect(socket, config)
                wire.write("""{"id":1,"cmd":"ping"}""")
                var message = wire.read()
                while (message.optString("type") != "response") message = wire.read()
                message.optJSONObject("result")?.optString("version").orEmpty()
            }
            Result.success(version)
        } catch (e: Exception) {
            currentCoroutineContext().ensureActive()
            Result.failure(RefusedException(problemOf(e)))
        } finally {
            closer.cancel()
        }
    }

    private fun restart(newConfig: ClockConfig) {
        refused = null
        job?.cancel()
        job = scope.launch(dispatcher) { run(newConfig) }
    }

    private fun forgetClock() {
        _state.value = null
        _lastContact.value = null
        _clockTime.value = null
        pending.values.toList().forEach { finish(it, Outcome.Lost) }
    }

    private fun finish(command: Command, outcome: Outcome) {
        pending.remove(command.id)
        command.outcome.complete(outcome)
    }

    private suspend fun run(config: ClockConfig) {
        var failures = 0
        while (true) {
            _connection.value = Connection.Connecting
            var loginAt: Long? = null
            val problem = try {
                session(config) { loginAt = now() }
            } catch (e: Exception) {
                currentCoroutineContext().ensureActive()
                problemOf(e)
            }
            if (problem in REFUSALS) {
                refused = config
                _connection.value = Connection.Refused(problem)
                return
            }
            // At once after a working connection, but not in a loop when the clock closes each new connection
            failures = when (val at = loginAt) {
                null -> failures + 1
                else -> if (now() - at >= timing.firstRetry) 0 else 1
            }
            val wait = retryDelay(failures)
            if (wait > 0) {
                _connection.value = Connection.Waiting(problem, now() + wait)
                withTimeoutOrNull(wait) { wake.receive() }
            }
        }
    }

    private fun retryDelay(failures: Int): Long {
        if (failures == 0) return 0
        val wait = (timing.firstRetry shl (failures - 1).coerceAtMost(10)).coerceAtMost(timing.maxRetry)
        return (wait * Random.nextDouble(0.8, 1.2)).toLong()
    }

    /** One connection. Only ends with an exception. */
    private suspend fun session(config: ClockConfig, onLogin: () -> Unit): Nothing = coroutineScope {
        val socket = net.createSocket()
        closeOnCancel(socket)
        val wire = withContext(Dispatchers.IO) { connect(socket, config).also { socket.soTimeout = 0 } }
        onLogin()

        val outbox = Channel<Command>(Channel.UNLIMITED)
        val waiting = HashMap<Int, Long>()
        var pingId = 0
        val sender = { command: Command ->
            waiting[command.id] = now()
            outbox.trySend(command)
            Unit
        }

        // One queue, so the numbers and the order on the line are always right
        launch {
            for (command in outbox) {
                val body = command.body()
                withContext(Dispatchers.IO) { wire.write(body) }
            }
        }
        launch {
            while (true) {
                val message = withContext(Dispatchers.IO) { wire.read() }
                _lastContact.value = now()
                when (message.optString("type")) {
                    "state" -> _state.value = parseState(message.getJSONObject("state"))
                    "response" -> {
                        val id = message.optInt("id", -1)
                        waiting.remove(id)
                        if (id == pingId) {
                            message.optJSONObject("result")?.optString("time")?.takeIf { it.isNotEmpty() }
                                ?.let { _clockTime.value = ClockTime(it, now()) }
                        }
                        pending[id]?.let { finish(it, outcomeOf(message)) }
                    }
                }
            }
        }
        launch {
            while (true) {
                pingId = nextId++
                sender(Command(pingId, "ping", JSONObject(), false, null, now()))
                delay(timing.ping)
            }
        }
        // TCP often does not notice that the wifi is gone
        launch {
            while (true) {
                delay(timing.answer / 20)
                if (waiting.values.any { now() - it > timing.answer }) throw SocketTimeoutException("no answer")
            }
        }

        try {
            _connection.value = Connection.Connected
            // The answer to these was lost. Every command may safely be executed twice
            pending.values.toList().forEach {
                if (it.isAlarmEdit || now() - it.createdAt < timing.fresh) sender(it) else finish(it, Outcome.Lost)
            }
            send = sender
            awaitCancellation()
        } finally {
            if (send === sender) send = null
        }
    }

    private fun connect(socket: Socket, config: ClockConfig): Wire {
        socket.connect(InetSocketAddress(net.resolve(config.host), config.port), timing.connect.toInt())
        return Wire.open(socket, config.password, config.clientId, timing.answer.toInt())
    }

    /** Closing is the only way to interrupt a blocking read or write. */
    private fun CoroutineScope.closeOnCancel(socket: Socket) = launch(start = CoroutineStart.UNDISPATCHED) {
        try {
            awaitCancellation()
        } finally {
            // Discard what was not delivered. Otherwise Android still sends it when the wifi is back,
            // and the radio goes on long after the user asked for it
            runCatching { socket.setSoLinger(true, 0) }
            socket.close()
        }
    }

    private fun outcomeOf(response: JSONObject): Outcome {
        if (response.optBoolean("ok")) return Outcome.Ok(response.optJSONObject("result") ?: JSONObject())
        val error = response.optJSONObject("error")
        return Outcome.Rejected(error?.optString("code").orEmpty(), error?.optString("message").orEmpty())
    }

    private fun problemOf(e: Exception): Problem = when (e) {
        is RefusedException -> e.problem
        is ProtocolException -> Problem.PROTOCOL
        is UnknownHostException -> Problem.UNKNOWN_HOST
        is SocketTimeoutException -> Problem.NO_ANSWER
        is java.net.ConnectException, is java.net.NoRouteToHostException -> Problem.UNREACHABLE
        is IOException -> Problem.CLOSED
        is CancellationException -> throw e
        else -> Problem.PROTOCOL
    }

    private companion object {
        val ALARM_EDITS = setOf("alarm.add", "alarm.update", "alarm.delete")
        val REFUSALS = setOf(Problem.WRONG_PASSWORD, Problem.NOT_THE_CLOCK, Problem.OTHER_VERSION)
    }
}
