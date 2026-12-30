package be.rgbclock.remote.net

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.json.JSONArray
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.Closeable
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.util.concurrent.CopyOnWriteArrayList
import kotlin.concurrent.thread

private const val PASSWORD = "simulator-password"

/** The clock: signs its messages, and can lose answers or stop responding. */
private class FakeClock : Closeable {
    private val server = ServerSocket(0, 10, InetAddress.getLoopbackAddress())
    val port = server.localPort
    val commands = CopyOnWriteArrayList<JSONObject>()
    val alarms = LinkedHashMap<String, JSONObject>()

    @Volatile var logins = 0
    @Volatile var attempts = 0

    /** Close the connection after executing this command, without an answer. */
    @Volatile var loseAnswerOf: String? = null

    /** The wifi is gone: TCP reports nothing, and what is sent does not arrive. */
    @Volatile var frozen = false
    @Volatile var wrongMac = false
    @Volatile var fakeIdentity = false

    init {
        thread(isDaemon = true) {
            runCatching {
                while (true) {
                    val socket = server.accept()
                    attempts++
                    thread(isDaemon = true) { runCatching { socket.use(::serve) } }
                }
            }
        }
    }

    private fun serve(socket: Socket) {
        fun lost(): Boolean = frozen.also { while (frozen) Thread.sleep(10) }
        if (lost()) return
        val input = socket.getInputStream().bufferedReader()
        val output = socket.getOutputStream()
        fun line(text: String) = output.write((text + "\n").toByteArray())

        val nonce = "000102030405060708090a0b0c0d0e0f"
        line("""{"type":"hello","protocol":1,"nonce":"$nonce"}""")
        val login = JSONObject(input.readLine())
        val handshake = Handshake(PASSWORD, nonce, login.getString("nonce"), login.getString("clientId"))
        if (!fakeIdentity && login.getString("mac") != handshake.loginMac) return line("""{"type":"error","code":"wrong_password"}""")
        line(JSONObject().put("type", "welcome").put("mac", if (fakeIdentity) "0".repeat(64) else handshake.welcomeMac).toString())
        logins++

        var sent = 0L
        var received = 0L
        fun message(json: JSONObject) {
            val body = json.toString()
            val number = if (wrongMac) 99 else sent
            line(messageMac(handshake.session, 'S', number, body.toByteArray()) + " " + body)
            sent++
        }
        fun state() = message(JSONObject().put("type", "state").put("state", JSONObject().put("alarms", JSONArray(alarms.values)).put("units", JSONArray())))
        state()
        while (true) {
            val text = input.readLine() ?: return
            if (lost()) return
            val body = text.substring(65)
            check(text.take(64) == messageMac(handshake.session, 'C', received++, body.toByteArray()))
            val request = JSONObject(body)
            val command = request.getString("cmd")
            if (command != "ping") commands += request
            if (command == "alarm.add") request.getJSONObject("args").let { alarms[it.getString("id")] = it }
            if (command == loseAnswerOf) {
                loseAnswerOf = null
                return
            }
            message(JSONObject().put("type", "response").put("id", request.getInt("id")).put("ok", true).put("result", JSONObject().put("version", "7")))
            if (command == "alarm.add") state()
        }
    }

    override fun close() = server.close()
}

class ClockClientTest {
    private val clock = FakeClock()
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private val timing = Timing(connect = 1000, answer = 400, ping = 100, fresh = 600, firstRetry = 50, maxRetry = 200)
    private val client = ClockClient(scope, object : Net {}, { System.nanoTime() / 1_000_000 }, timing)

    private fun config(password: String = PASSWORD) = ClockConfig("127.0.0.1", clock.port, password, "phone-1")
    private val alarm = Alarm("alarm-1", true, "", 7, 0, AlarmType.WEEKLY, setOf(Day.MON), 40)

    @After
    fun close() {
        scope.cancel()
        clock.close()
    }

    private fun test(block: suspend CoroutineScope.() -> Unit) = runBlocking { withTimeout(10_000, block) }

    private suspend fun connected() = client.connection.first { it == Connection.Connected }

    @Test
    fun connectsAndExecutes() = test {
        client.start(config())
        assertTrue(client.execute("alarm.add", alarm.toJson()) is Outcome.Ok)
        assertEquals(listOf(alarm), client.state.first { it?.alarms?.isNotEmpty() == true }?.alarms)
        assertEquals("7", client.probe(config().copy(clientId = "test")).getOrThrow())
    }

    @Test
    fun wrongPasswordIsNotTriedAgain() = test {
        client.start(config("wrong"))
        assertEquals(Connection.Refused(Problem.WRONG_PASSWORD), client.connection.first { it is Connection.Refused })
        client.retry(byUser = false)
        client.stop()
        client.start(config("wrong"))
        delay(500)
        assertEquals(1, clock.attempts)

        client.start(config())
        connected()
    }

    @Test
    fun refusesAClockThatDoesNotKnowThePassword() = test {
        clock.fakeIdentity = true
        client.start(config())
        assertEquals(Connection.Refused(Problem.NOT_THE_CLOCK), client.connection.first { it is Connection.Refused })
        assertEquals(null, client.state.value)
    }

    @Test
    fun lostAnswerOfAddGivesOneAlarm() = test {
        clock.loseAnswerOf = "alarm.add"
        client.start(config())
        connected()
        assertTrue(client.execute("alarm.add", alarm.toJson()) is Outcome.Ok)
        assertEquals(2, clock.commands.count { it.getString("cmd") == "alarm.add" })
        assertEquals(1, clock.alarms.size)
        assertEquals(2, clock.logins)
    }

    /** The wifi disappears without a message of TCP. */
    @Test
    fun frozenClockIsNoticed() = test {
        client.start(config())
        connected()
        clock.frozen = true
        client.connection.first { it != Connection.Connected }
        val radio = async { client.execute("radio.set", JSONObject().put("on", true)) }
        assertEquals(Outcome.Lost, radio.await())
        clock.frozen = false
        connected()
        delay(300)
        assertEquals("a late command may not switch the radio on", 0, clock.commands.count { it.getString("cmd") == "radio.set" })
    }

    @Test
    fun invalidMacIsNotProcessed() = test {
        clock.wrongMac = true
        client.start(config())
        client.connection.first { it is Connection.Waiting && it.problem == Problem.PROTOCOL }
        assertEquals(null, client.state.value)
        clock.wrongMac = false
        client.state.first { it != null }
    }

    @Test
    fun stopClosesAndStartConnectsAgain() = test {
        client.start(config())
        connected()
        client.stop()
        client.connection.first { it == Connection.Idle }
        client.start(config())
        connected()
        assertEquals(2, clock.logins)
    }
}
