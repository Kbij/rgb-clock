package be.rgbclock.remote

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import be.rgbclock.remote.net.Alarm
import be.rgbclock.remote.net.AlarmState
import be.rgbclock.remote.net.AlarmType
import be.rgbclock.remote.net.ClockConfig
import be.rgbclock.remote.net.ClockState
import be.rgbclock.remote.net.ClockUnit
import be.rgbclock.remote.net.Day
import be.rgbclock.remote.net.Outcome
import be.rgbclock.remote.net.RefusedException
import be.rgbclock.remote.net.discoverClocks
import be.rgbclock.remote.ui.describe
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONObject
import java.util.UUID

data class Editor(val original: Alarm?, val draft: Alarm, val saving: Boolean = false, val error: String? = null)

enum class AlarmAction { SNOOZE, STOP }

sealed interface TestResult {
    data object Busy : TestResult
    data class Success(val version: String) : TestResult
    data class Failure(val message: String) : TestResult
}

/** What the user asked for, shown instead of the state until the clock has done it. */
class Override(val value: Any)

class MainViewModel(application: Application) : AndroidViewModel(application) {
    private val app = application as RemoteApplication
    private val client = app.client
    private val settings = app.settings

    val connection = client.connection
    val state = client.state
    val lastContact = client.lastContact
    val clockTime = client.clockTime

    private val _overrides = MutableStateFlow<Map<String, Override>>(emptyMap())
    val overrides = _overrides.asStateFlow()

    private val _editor = MutableStateFlow<Editor?>(null)
    val editor = _editor.asStateFlow()
    private var saveJob: Job? = null

    private val _alarmAction = MutableStateFlow<AlarmAction?>(null)
    val alarmAction = _alarmAction.asStateFlow()

    private val _config = MutableStateFlow(settings.load())
    val config = _config.asStateFlow()
    val workingHost get() = settings.workingHost

    private val _testResult = MutableStateFlow<TestResult?>(null)
    val testResult = _testResult.asStateFlow()
    private var testJob: Job? = null

    private val messageChannel = Channel<String>(Channel.BUFFERED)
    val messages = messageChannel.receiveAsFlow()

    // Units

    fun setRadio(unit: String, on: Boolean) = control(radioOn(unit), on, "radio.set", JSONObject().put("unit", unit).put("on", on)) {
        it.unit(unit)?.radio?.on == on
    }

    fun setLight(unit: String, on: Boolean) = control(lightOn(unit), on, "light.set", JSONObject().put("unit", unit).put("on", on)) {
        it.unit(unit)?.light?.on == on
    }

    fun slideVolume(unit: String, volume: Int) = slide(radioVolume(unit), volume) {
        control(radioVolume(unit), volume, "radio.set", JSONObject().put("unit", unit).put("volume", volume)) {
            it.unit(unit)?.radio?.volume == volume
        }
    }

    fun slideBrightness(unit: String, brightness: Int) = slide(lightBrightness(unit), brightness) {
        control(lightBrightness(unit), brightness, "light.set", JSONObject().put("unit", unit).put("brightness", brightness)) {
            it.unit(unit)?.light?.brightness == brightness
        }
    }

    private fun control(key: String, value: Any, command: String, args: JSONObject, done: (ClockState) -> Boolean) {
        val override = Override(value)
        _overrides.update { it + (key to override) }
        viewModelScope.launch {
            when (val outcome = client.execute(command, args, key)) {
                // The state that shows the change comes a bit later than the answer
                is Outcome.Ok -> withTimeoutOrNull(SETTLE_MS) { client.state.first { it != null && done(it) } }
                Outcome.Replaced -> Unit
                else -> messageChannel.trySend(describe(outcome))
            }
            _overrides.update { if (it[key] === override) it - key else it }
        }
    }

    private val slideTargets = HashMap<String, () -> Unit>()
    private val slideJobs = HashMap<String, Job>()

    /** Sends at most 5 times per second, only the newest value, and always the last one. */
    private fun slide(key: String, value: Int, send: () -> Unit) {
        _overrides.update { it + (key to Override(value)) }
        slideTargets[key] = send
        if (slideJobs[key]?.isActive == true) return
        slideJobs[key] = viewModelScope.launch {
            while (true) {
                val next = slideTargets.remove(key) ?: break
                next()
                delay(SLIDE_MS)
            }
        }
    }

    // Ringing alarm

    fun snooze() = alarmAction(AlarmAction.SNOOZE, "alarm.snooze") { units -> units.none { it.alarmState == AlarmState.RINGING } }

    fun stopAlarm() = alarmAction(AlarmAction.STOP, "alarm.stop") { units -> units.all { it.alarmState == AlarmState.NORMAL } }

    private fun alarmAction(action: AlarmAction, command: String, done: (List<ClockUnit>) -> Boolean) {
        if (_alarmAction.value != null) return
        _alarmAction.value = action
        viewModelScope.launch {
            val outcome = client.execute(command)
            if (outcome is Outcome.Ok) {
                withTimeoutOrNull(ALARM_ACTION_MS) { client.state.first { it != null && done(it.units) } }
                    ?: messageChannel.trySend("De klok reageert nog niet. Probeer het opnieuw.")
            } else {
                messageChannel.trySend(describe(outcome))
            }
            _alarmAction.value = null
        }
    }

    // Alarms

    fun setAlarmEnabled(alarm: Alarm, enabled: Boolean) =
        control(alarmEnabled(alarm.id), enabled, "alarm.update", JSONObject().put("id", alarm.id).put("enabled", enabled)) { state ->
            state.alarms.find { it.id == alarm.id }?.enabled == enabled
        }

    fun newAlarm() {
        val weekdays = setOf(Day.MON, Day.TUE, Day.WED, Day.THU, Day.FRI)
        // The id is chosen once, so saving again never makes a second alarm
        val alarm = Alarm(UUID.randomUUID().toString(), true, "", 7, 0, AlarmType.WEEKLY, weekdays, 40)
        _editor.value = Editor(null, alarm)
    }

    fun editAlarm(alarm: Alarm) {
        _editor.value = Editor(alarm, alarm)
    }

    fun changeDraft(change: (Alarm) -> Alarm) = _editor.update { it?.copy(draft = change(it.draft), error = null) }

    /** Closes the editor. A change that is not saved yet is withdrawn. */
    fun closeEditor() {
        saveJob?.cancel()
        if (_editor.value?.saving == true) messageChannel.trySend("Niet bevestigd door de klok. Kijk in de lijst of het gelukt is.")
        _editor.value = null
    }

    fun saveAlarm() {
        val editor = _editor.value ?: return
        val args = if (editor.original == null) editor.draft.toJson() else editor.draft.changesFrom(editor.original)
        if (args.length() == 1) closeEditor() else sendEdit(if (editor.original == null) "alarm.add" else "alarm.update", args)
    }

    fun deleteAlarm() {
        val editor = _editor.value ?: return
        sendEdit("alarm.delete", JSONObject().put("id", editor.draft.id))
    }

    private fun sendEdit(command: String, args: JSONObject) {
        _editor.update { it?.copy(saving = true, error = null) }
        saveJob = viewModelScope.launch {
            val outcome = client.execute(command, args)
            _editor.update { if (outcome is Outcome.Ok) null else it?.copy(saving = false, error = describe(outcome)) }
        }
    }

    // Settings

    fun retry() = client.retry(byUser = true)

    fun discover() = discoverClocks(app)

    fun makeConfig(host: String, port: Int, password: String) = ClockConfig(host.trim(), port, password, settings.clientId)

    fun test(config: ClockConfig) {
        testJob?.cancel()
        _testResult.value = TestResult.Busy
        testJob = viewModelScope.launch {
            // Another id, otherwise the clock closes the normal connection
            val result = client.probe(config.copy(clientId = config.clientId + "-test"))
            _testResult.value = result.fold(
                onSuccess = { TestResult.Success(it) },
                onFailure = { TestResult.Failure(describe((it as RefusedException).problem)) },
            )
        }
    }

    fun clearTest() {
        testJob?.cancel()
        _testResult.value = null
    }

    fun save(config: ClockConfig) {
        settings.save(config)
        _config.value = config
        client.start(config)
    }

    companion object {
        private const val SETTLE_MS = 3_000L
        private const val SLIDE_MS = 200L
        private const val ALARM_ACTION_MS = 20_000L

        fun radioOn(unit: String) = "radio.on:$unit"
        fun radioVolume(unit: String) = "radio.volume:$unit"
        fun lightOn(unit: String) = "light.on:$unit"
        fun lightBrightness(unit: String) = "light.brightness:$unit"
        fun alarmEnabled(id: String) = "alarm.enabled:$id"
    }
}

private fun ClockState.unit(name: String) = units.find { it.name == name }
