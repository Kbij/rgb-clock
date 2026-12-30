package be.rgbclock.remote.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.CloudOff
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Warning
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TimePicker
import androidx.compose.material3.TimePickerDefaults
import androidx.compose.material3.TimePickerLayoutType
import androidx.compose.material3.rememberTimePickerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.unit.dp
import be.rgbclock.remote.Editor
import be.rgbclock.remote.MainViewModel
import be.rgbclock.remote.net.Alarm
import be.rgbclock.remote.net.AlarmType
import be.rgbclock.remote.net.ClockState
import be.rgbclock.remote.net.Day

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun EditorScreen(viewModel: MainViewModel, editor: Editor, state: ClockState?, connected: Boolean) {
    val alarm = editor.draft
    val editable = !editor.saving
    var confirmDelete by remember { mutableStateOf(false) }
    val time = rememberTimePickerState(alarm.hour, alarm.minute, is24Hour = true)
    LaunchedEffect(time.hour, time.minute) {
        if (time.hour != alarm.hour || time.minute != alarm.minute) {
            viewModel.changeDraft { it.copy(hour = time.hour, minute = time.minute) }
        }
    }

    Surface(Modifier.fillMaxSize(), color = Palette.background) {
        Column(Modifier.windowInsetsPadding(WindowInsets.statusBars).windowInsetsPadding(WindowInsets.navigationBars)) {
            Row(Modifier.fillMaxWidth().padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
                IconButton(viewModel::closeEditor) { Icon(Icons.Rounded.Close, "Sluiten") }
                Text(
                    if (editor.original == null) "Nieuw alarm" else "Alarm wijzigen",
                    Modifier.weight(1f).padding(start = 8.dp), style = MaterialTheme.typography.titleLarge,
                )
                if (editor.original != null) {
                    IconButton({ confirmDelete = true }, enabled = editable && connected) {
                        Icon(Icons.Rounded.Delete, "Verwijderen", tint = Palette.coral)
                    }
                }
            }

            Column(
                Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 16.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                Card {
                    TimePicker(
                        time, Modifier.align(Alignment.CenterHorizontally),
                        colors = TimePickerDefaults.colors(
                            clockDialColor = Palette.cardHigh,
                            selectorColor = Palette.violet,
                            clockDialSelectedContentColor = Palette.onAccent,
                            timeSelectorUnselectedContainerColor = Palette.cardHigh,
                        ),
                        layoutType = TimePickerLayoutType.Vertical,
                    )
                }
                Card {
                    Text("Herhalen", style = MaterialTheme.typography.titleMedium)
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        AlarmType.entries.forEach { type ->
                            Choice(typeText(type), alarm.type == type, editable) { viewModel.changeDraft { it.copy(type = type) } }
                        }
                    }
                    Text(typeHelp(alarm.type), color = Palette.muted, style = MaterialTheme.typography.bodyMedium)
                    if (alarm.type == AlarmType.WEEKLY) {
                        Days(alarm, editable) { days -> viewModel.changeDraft { it.copy(days = days) } }
                        if (alarm.days.isEmpty()) Notice(Icons.Rounded.Warning, "Zonder dagen gaat dit alarm nooit af", Palette.amber)
                    }
                }
                Card {
                    Text("Klok", style = MaterialTheme.typography.titleMedium)
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Choice("Alle klokken", alarm.unit.isEmpty(), editable) { viewModel.changeDraft { it.copy(unit = "") } }
                        state?.units.orEmpty().forEach { unit ->
                            Choice(unit.name, alarm.unit == unit.name, editable) { viewModel.changeDraft { it.copy(unit = unit.name) } }
                        }
                    }
                }
                Card {
                    Text("Volume", style = MaterialTheme.typography.titleMedium)
                    FillSlider(
                        alarm.volume, 1..99, Icons.AutoMirrored.Rounded.VolumeUp, "Volume van het alarm", Palette.alarm, alarm.volume > 0, editable,
                    ) { volume -> viewModel.changeDraft { it.copy(volume = volume) } }
                    if (alarm.volume == 0) {
                        Text("Nu: het laatste volume van de radio", color = Palette.muted, style = MaterialTheme.typography.bodyMedium)
                    }
                }
            }

            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                when {
                    editor.error != null -> Notice(Icons.Rounded.Warning, editor.error, Palette.coral)
                    !connected && editor.saving ->
                        Notice(Icons.Rounded.CloudOff, "Nog niet opgeslagen. Gaat verder zodra er weer verbinding is.", Palette.amber)
                    !connected -> Notice(Icons.Rounded.CloudOff, "Geen verbinding. Opslaan kan straks weer.", Palette.amber)
                }
                Button(
                    viewModel::saveAlarm, Modifier.fillMaxWidth().height(56.dp),
                    enabled = editable && connected, shape = MaterialTheme.shapes.medium,
                ) {
                    if (editor.saving) {
                        CircularProgressIndicator(Modifier.size(20.dp), strokeWidth = 2.dp)
                        Text("  Opslaan…")
                    } else {
                        Text("Opslaan", style = MaterialTheme.typography.titleMedium)
                    }
                }
            }
        }
    }

    if (confirmDelete) {
        AlertDialog(
            onDismissRequest = { confirmDelete = false },
            title = { Text("Alarm van ${timeText(alarm.hour, alarm.minute)} verwijderen?") },
            confirmButton = {
                TextButton({ confirmDelete = false; viewModel.deleteAlarm() }) { Text("Verwijderen", color = Palette.coral) }
            },
            dismissButton = { TextButton({ confirmDelete = false }) { Text("Annuleren") } },
        )
    }
}

private fun typeHelp(type: AlarmType) = when (type) {
    AlarmType.WEEKLY -> "Elke week op de gekozen dagen. Het volume stijgt langzaam in 5 minuten."
    AlarmType.ONCE_SMOOTH -> "De eerstvolgende keer dat het zo laat is. Het volume stijgt langzaam."
    AlarmType.ONCE_LOUD -> "De eerstvolgende keer dat het zo laat is, meteen op volume."
}

@Composable
private fun Choice(text: String, selected: Boolean, enabled: Boolean, onClick: () -> Unit) = FilterChip(
    selected, onClick, label = { Text(text) }, enabled = enabled,
    colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Palette.violet, selectedLabelColor = Palette.onAccent),
)

@Composable
private fun Days(alarm: Alarm, enabled: Boolean, onChange: (Set<Day>) -> Unit) =
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
        Day.entries.forEach { day ->
            val on = day in alarm.days
            Box(
                Modifier
                    .size(42.dp)
                    .clip(CircleShape)
                    .background(if (on) Palette.violet else Palette.cardHigh)
                    .toggleable(on, enabled = enabled, role = Role.Checkbox) { onChange(if (on) alarm.days - day else alarm.days + day) },
                contentAlignment = Alignment.Center,
            ) {
                Text(
                    day.short, Modifier.clearAndSetSemantics { contentDescription = day.full },
                    color = if (on) Palette.onAccent else Palette.muted, style = MaterialTheme.typography.titleSmall,
                )
            }
        }
    }
