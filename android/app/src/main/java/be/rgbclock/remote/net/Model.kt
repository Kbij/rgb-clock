package be.rgbclock.remote.net

import org.json.JSONArray
import org.json.JSONObject

enum class AlarmType(val wire: String) {
    WEEKLY("weekly"), ONCE_SMOOTH("once_smooth"), ONCE_LOUD("once_loud")
}

/** In the order of the week as shown in the app. */
enum class Day(val wire: String, val short: String, val full: String) {
    MON("mon", "ma", "maandag"),
    TUE("tue", "di", "dinsdag"),
    WED("wed", "wo", "woensdag"),
    THU("thu", "do", "donderdag"),
    FRI("fri", "vr", "vrijdag"),
    SAT("sat", "za", "zaterdag"),
    SUN("sun", "zo", "zondag"),
}

enum class AlarmState { NORMAL, RINGING, SNOOZE }

data class Alarm(
    val id: String,
    val enabled: Boolean,
    /** Empty: all units. */
    val unit: String,
    val hour: Int,
    val minute: Int,
    val type: AlarmType,
    val days: Set<Day>,
    /** 0: the last volume of the radio. Only for alarms made on the clock. */
    val volume: Int,
) {
    fun toJson(): JSONObject = JSONObject()
        .put("id", id)
        .put("enabled", enabled)
        .put("unit", unit)
        .put("hour", hour)
        .put("minute", minute)
        .put("type", type.wire)
        .put("days", daysToJson())
        .apply { if (volume > 0) put("volume", volume) }

    /** The id and only what differs from [old]: other fields may have been changed on a clock. */
    fun changesFrom(old: Alarm): JSONObject {
        val json = JSONObject().put("id", id)
        if (enabled != old.enabled) json.put("enabled", enabled)
        if (unit != old.unit) json.put("unit", unit)
        if (hour != old.hour) json.put("hour", hour)
        if (minute != old.minute) json.put("minute", minute)
        if (type != old.type) json.put("type", type.wire)
        if (days != old.days) json.put("days", daysToJson())
        if (volume != old.volume && volume > 0) json.put("volume", volume)
        return json
    }

    private fun daysToJson() = JSONArray(Day.entries.filter { it in days }.map { it.wire })
}

data class Radio(val on: Boolean, val volume: Int, val station: String, val text: String, val signal: Int)

data class Light(val on: Boolean, val brightness: Int)

data class ClockUnit(
    val name: String,
    val connected: Boolean,
    val alarmState: AlarmState,
    /** HH:MM, less than a day ahead. */
    val nextAlarm: String?,
    val radio: Radio?,
    val light: Light?,
)

data class ClockState(val alarmsLocked: Boolean, val alarms: List<Alarm>, val units: List<ClockUnit>)

/** Unknown fields are ignored, so the app keeps working with a newer clock. */
fun parseState(json: JSONObject) = ClockState(
    alarmsLocked = json.optBoolean("alarmsLocked"),
    alarms = json.optJSONArray("alarms").objects().mapNotNull(::parseAlarm),
    units = json.optJSONArray("units").objects().map(::parseUnit),
)

private fun parseAlarm(json: JSONObject): Alarm? {
    val type = AlarmType.entries.find { it.wire == json.optString("type") } ?: return null
    val days = json.optJSONArray("days")
    val names = (0 until (days?.length() ?: 0)).map { days!!.optString(it) }
    return Alarm(
        id = json.getString("id"),
        enabled = json.optBoolean("enabled"),
        unit = json.optString("unit"),
        hour = json.getInt("hour"),
        minute = json.getInt("minute"),
        type = type,
        days = Day.entries.filter { it.wire in names }.toSet(),
        volume = json.optInt("volume"),
    )
}

private fun parseUnit(json: JSONObject) = ClockUnit(
    name = json.getString("name"),
    connected = json.optBoolean("connected"),
    alarmState = when (json.optString("alarmState")) {
        "ringing" -> AlarmState.RINGING
        "snooze" -> AlarmState.SNOOZE
        else -> AlarmState.NORMAL
    },
    nextAlarm = if (json.isNull("nextAlarm")) null else json.getString("nextAlarm"),
    radio = json.optJSONObject("radio")?.let {
        Radio(it.optBoolean("on"), it.optInt("volume"), it.optString("station"), it.optString("text"), it.optInt("signal"))
    },
    light = json.optJSONObject("light")?.let { Light(it.optBoolean("on"), it.optInt("brightness")) },
)

private fun JSONArray?.objects(): List<JSONObject> =
    if (this == null) emptyList() else (0 until length()).mapNotNull { optJSONObject(it) }
