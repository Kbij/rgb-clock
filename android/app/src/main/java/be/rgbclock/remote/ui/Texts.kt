package be.rgbclock.remote.ui

import be.rgbclock.remote.net.Alarm
import be.rgbclock.remote.net.AlarmType
import be.rgbclock.remote.net.ClockTime
import be.rgbclock.remote.net.Day
import be.rgbclock.remote.net.Outcome
import be.rgbclock.remote.net.Problem
import java.time.Duration
import java.time.LocalDateTime
import java.time.LocalTime

fun describe(problem: Problem): String = when (problem) {
    Problem.WRONG_PASSWORD -> "Het wachtwoord klopt niet"
    Problem.NOT_THE_CLOCK -> "Dit is niet de echte klok: ze kent het wachtwoord niet"
    Problem.OTHER_VERSION -> "De app en de klok passen niet bij elkaar"
    Problem.UNKNOWN_HOST -> "Adres niet gevonden"
    Problem.UNREACHABLE -> "Klok niet bereikbaar"
    Problem.NO_ANSWER -> "De klok antwoordt niet"
    Problem.CLOSED -> "Verbinding verbroken"
    Problem.PROTOCOL -> "Onverwacht antwoord van de klok"
}

fun describe(outcome: Outcome): String = when (outcome) {
    is Outcome.Rejected -> when (outcome.code) {
        "busy" -> "De alarmen worden nu op een klok gewijzigd. Probeer het straks opnieuw."
        "not_found" -> "Dit alarm bestaat niet meer"
        "unit_not_connected" -> "Deze klok is niet aangesloten"
        "unknown_unit" -> "Deze klok bestaat niet"
        "no_light" -> "Deze klok heeft geen lamp"
        "alarm_active" -> "Dat kan niet tijdens een alarm of snooze"
        "save_failed" -> "De klok kon het niet opslaan. Er is niets gewijzigd."
        "too_many_alarms" -> "Er zijn al 50 alarmen, meer kan niet"
        else -> "Fout van de klok: ${outcome.message.ifEmpty { outcome.code }}"
    }
    Outcome.Lost -> "Mislukt: geen antwoord van de klok"
    is Outcome.Ok, Outcome.Replaced -> ""
}

fun timeText(hour: Int, minute: Int) = "%02d:%02d".format(hour, minute)

fun typeText(type: AlarmType) = when (type) {
    AlarmType.WEEKLY -> "Wekelijks"
    AlarmType.ONCE_SMOOTH -> "Eén keer, zacht"
    AlarmType.ONCE_LOUD -> "Eén keer, luid"
}

fun daysText(alarm: Alarm): String {
    val weekend = setOf(Day.SAT, Day.SUN)
    return when {
        alarm.type != AlarmType.WEEKLY -> typeText(alarm.type)
        alarm.days.isEmpty() -> "Geen dagen: gaat nooit af"
        alarm.days.size == 7 -> "Elke dag"
        alarm.days == weekend -> "Weekend"
        alarm.days == Day.entries.toSet() - weekend -> "Werkdagen"
        else -> Day.entries.filter { it in alarm.days }.joinToString(" ") { it.short }
    }
}

fun agoText(ms: Long): String {
    val seconds = ms.coerceAtLeast(0) / 1000
    return when {
        seconds < 60 -> "$seconds s"
        seconds < 3600 -> "${seconds / 60} min"
        else -> "${seconds / 3600} u ${seconds % 3600 / 60} min"
    }
}

/** How long until [alarm] (HH:MM), with the time of the clock and not that of the phone. */
fun untilText(alarm: String, clock: ClockTime?, nowMs: Long): String? {
    if (clock == null) return null
    return runCatching {
        val now = LocalDateTime.parse(clock.local).plusSeconds((nowMs - clock.atMs) / 1000)
        var next = now.toLocalDate().atTime(LocalTime.parse(alarm))
        if (!next.isAfter(now)) next = next.plusDays(1)
        val minutes = (Duration.between(now, next).seconds + 59) / 60
        if (minutes < 60) "over $minutes min" else "over ${minutes / 60} u ${minutes % 60} min"
    }.getOrNull()
}
