package be.rgbclock.remote.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.Alarm
import androidx.compose.material.icons.rounded.BrightnessMedium
import androidx.compose.material.icons.rounded.Lightbulb
import androidx.compose.material.icons.rounded.LinkOff
import androidx.compose.material.icons.rounded.Radio
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import be.rgbclock.remote.MainViewModel
import be.rgbclock.remote.Override
import be.rgbclock.remote.net.AlarmState
import be.rgbclock.remote.net.ClockState
import be.rgbclock.remote.net.ClockUnit
import be.rgbclock.remote.net.Light
import be.rgbclock.remote.net.Radio

@Composable
fun UnitsScreen(viewModel: MainViewModel, state: ClockState, connected: Boolean) {
    val overrides by viewModel.overrides.collectAsStateWithLifecycle()
    LazyColumn(
        Modifier.fillMaxSize().alpha(if (connected) 1f else 0.5f),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        item(key = "next") { NextAlarm(viewModel, state) }
        items(state.units, key = { "unit:" + it.name }) { UnitCard(viewModel, it, overrides, connected) }
    }
}

@Composable
private fun NextAlarm(viewModel: MainViewModel, state: ClockState) {
    val clock by viewModel.clockTime.collectAsStateWithLifecycle()
    val now = rememberNow()
    // The times are less than a day ahead, so which one is first depends on the time now
    val nowText = clock?.local?.substringAfter('T')?.take(5).orEmpty()
    val next = state.units.mapNotNull { it.nextAlarm }.minWithOrNull(compareBy({ it < nowText }, { it }))
    Column(
        Modifier.fillMaxWidth().clip(MaterialTheme.shapes.large).background(Palette.hero).padding(22.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Icon(Icons.Rounded.Alarm, null, Modifier.size(18.dp), tint = Palette.violet)
            Text("Volgend alarm", color = Palette.text.copy(alpha = 0.8f), style = MaterialTheme.typography.labelLarge)
        }
        if (next == null) {
            Text("Geen", style = MaterialTheme.typography.displaySmall, modifier = Modifier.padding(vertical = 8.dp))
            Text("Niets gepland in de komende 24 uur", color = Palette.text.copy(alpha = 0.8f))
        } else {
            Text(next, style = MaterialTheme.typography.displayLarge)
            val units = state.units.filter { it.nextAlarm == next }.joinToString { it.name }
            Text(listOfNotNull(untilText(next, clock, now), units).joinToString(" · "), color = Palette.text.copy(alpha = 0.8f))
        }
    }
}

@Composable
private fun UnitCard(viewModel: MainViewModel, unit: ClockUnit, overrides: Map<String, Override>, connected: Boolean) = Card {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(unit.name, Modifier.weight(1f), style = MaterialTheme.typography.titleLarge)
        val status = when {
            !unit.connected -> "Niet aangesloten"
            unit.alarmState == AlarmState.RINGING -> "Alarm gaat af"
            unit.alarmState == AlarmState.SNOOZE -> "Snooze"
            else -> unit.nextAlarm
        }
        if (status != null) {
            Icon(
                if (unit.connected) Icons.Rounded.Alarm else Icons.Rounded.LinkOff, null,
                Modifier.size(16.dp), tint = Palette.muted,
            )
            Text("  $status", color = Palette.muted, style = MaterialTheme.typography.labelLarge)
        }
    }
    unit.radio?.let { RadioControls(viewModel, unit, it, overrides, connected) }
    unit.light?.let { LightControls(viewModel, unit, it, overrides, connected) }
}

@Composable
private fun RadioControls(viewModel: MainViewModel, unit: ClockUnit, radio: Radio, overrides: Map<String, Override>, connected: Boolean) {
    val on = overrides[MainViewModel.radioOn(unit.name)]?.value as Boolean? ?: radio.on
    val volume = overrides[MainViewModel.radioVolume(unit.name)]?.value as Int? ?: radio.volume
    // During an alarm the radio is the alarm
    val canSwitch = connected && unit.alarmState == AlarmState.NORMAL
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        PowerButton(Icons.Rounded.Radio, "Radio ${unit.name}", on, Palette.radio, canSwitch) { viewModel.setRadio(unit.name, it) }
        Column(Modifier.weight(1f)) {
            Text(
                if (on) radioTitle(radio) else "Radio", maxLines = 1, overflow = TextOverflow.Ellipsis,
                style = MaterialTheme.typography.titleMedium,
            )
            Text(
                if (on) radioText(radio) else "Uit", maxLines = 2, overflow = TextOverflow.Ellipsis,
                color = Palette.muted, style = MaterialTheme.typography.bodyMedium,
            )
        }
        if (on && radio.on) SignalBars(radio.signal)
    }
    FillSlider(
        volume, 1..99, Icons.AutoMirrored.Rounded.VolumeUp, "Volume ${unit.name}", Palette.radio, on, connected,
    ) { viewModel.slideVolume(unit.name, it) }
}

/** The clock itself only has these texts in English. */
private fun radioTitle(radio: Radio) = when {
    radio.station == "Tune..." -> "Zoeken…"
    radio.station.isNotBlank() -> radio.station
    else -> "Radio"
}

private fun radioText(radio: Radio) = when (radio.text) {
    "Search Station" -> "Zender zoeken"
    "No reception, retrying" -> "Geen ontvangst, probeert opnieuw"
    "" -> "Aan"
    else -> radio.text
}

@Composable
private fun LightControls(viewModel: MainViewModel, unit: ClockUnit, light: Light, overrides: Map<String, Override>, connected: Boolean) {
    val on = overrides[MainViewModel.lightOn(unit.name)]?.value as Boolean? ?: light.on
    val brightness = overrides[MainViewModel.lightBrightness(unit.name)]?.value as Int? ?: light.brightness
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        PowerButton(Icons.Rounded.Lightbulb, "Lamp ${unit.name}", on, Palette.light, connected) { viewModel.setLight(unit.name, it) }
        Column {
            Text("Lamp", style = MaterialTheme.typography.titleMedium)
            Text(if (on) "Aan" else "Uit", color = Palette.muted, style = MaterialTheme.typography.bodyMedium)
        }
    }
    FillSlider(
        brightness, 1..100, Icons.Rounded.BrightnessMedium, "Helderheid ${unit.name}", Palette.light, on, connected,
    ) { viewModel.slideBrightness(unit.name, it) }
}
