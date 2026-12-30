package be.rgbclock.remote.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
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
import androidx.compose.material.icons.rounded.AlarmAdd
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import be.rgbclock.remote.MainViewModel
import be.rgbclock.remote.net.Alarm
import be.rgbclock.remote.net.AlarmType
import be.rgbclock.remote.net.ClockState

@Composable
fun AlarmsScreen(viewModel: MainViewModel, state: ClockState, connected: Boolean) {
    val overrides by viewModel.overrides.collectAsStateWithLifecycle()
    val editable = connected && !state.alarmsLocked
    LazyColumn(
        Modifier.fillMaxSize().alpha(if (connected) 1f else 0.5f),
        // Room for the button below the last alarm
        contentPadding = PaddingValues(16.dp, 16.dp, 16.dp, 96.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        if (state.alarmsLocked) {
            item(key = "locked") {
                Notice(Icons.Rounded.Lock, "Iemand wijzigt de alarmen op een klok. Even wachten…", Palette.amber)
            }
        }
        if (state.alarms.isEmpty()) {
            item(key = "empty") {
                Column(
                    Modifier.fillMaxWidth().padding(top = 96.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    Icon(Icons.Rounded.AlarmAdd, null, Modifier.size(56.dp), tint = Palette.muted)
                    Text("Nog geen alarmen", style = MaterialTheme.typography.titleMedium)
                }
            }
        }
        items(state.alarms.sortedWith(compareBy({ it.hour }, { it.minute }, { it.id })), key = { it.id }) { alarm ->
            val override = overrides[MainViewModel.alarmEnabled(alarm.id)]
            AlarmCard(
                alarm = alarm,
                enabled = override?.value as Boolean? ?: alarm.enabled,
                saving = override != null,
                editable = editable,
                onToggle = { viewModel.setAlarmEnabled(alarm, it) },
                onClick = { viewModel.editAlarm(alarm) },
            )
        }
    }
}

@Composable
private fun AlarmCard(alarm: Alarm, enabled: Boolean, saving: Boolean, editable: Boolean, onToggle: (Boolean) -> Unit, onClick: () -> Unit) = Row(
    Modifier
        .fillMaxWidth()
        .clip(MaterialTheme.shapes.large)
        .background(Palette.card)
        .clickable(enabled = editable, onClickLabel = "Wijzigen", onClick = onClick)
        .padding(horizontal = 20.dp, vertical = 14.dp),
    verticalAlignment = Alignment.CenterVertically,
) {
    Column(Modifier.weight(1f)) {
        Text(
            timeText(alarm.hour, alarm.minute), style = MaterialTheme.typography.displaySmall,
            color = if (enabled) Palette.text else Palette.muted.copy(alpha = 0.6f),
        )
        val never = alarm.type == AlarmType.WEEKLY && alarm.days.isEmpty()
        Text(
            daysText(alarm), style = MaterialTheme.typography.titleMedium,
            color = if (never) Palette.coral else if (enabled) Palette.violet else Palette.muted,
        )
        val volume = if (alarm.volume == 0) "volume van de radio" else "volume ${alarm.volume}"
        Text(
            if (saving) "Opslaan…" else "${alarm.unit.ifEmpty { "Alle klokken" }} · $volume",
            color = Palette.muted, style = MaterialTheme.typography.bodyMedium,
        )
    }
    Switch(
        enabled, onToggle,
        Modifier.semantics { contentDescription = "Alarm ${timeText(alarm.hour, alarm.minute)}" },
        enabled = editable,
        colors = SwitchDefaults.colors(checkedTrackColor = Palette.violet, checkedThumbColor = Palette.onAccent),
    )
}
