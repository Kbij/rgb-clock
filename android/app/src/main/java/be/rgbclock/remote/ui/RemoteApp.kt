package be.rgbclock.remote.ui

import android.os.SystemClock
import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Alarm
import androidx.compose.material.icons.rounded.AlarmOff
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Snooze
import androidx.compose.material.icons.rounded.Speaker
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import be.rgbclock.remote.AlarmAction
import be.rgbclock.remote.MainViewModel
import be.rgbclock.remote.R
import be.rgbclock.remote.net.AlarmState
import be.rgbclock.remote.net.ClockUnit
import be.rgbclock.remote.net.Connection
import kotlinx.coroutines.delay

private enum class Tab(val title: String, val icon: ImageVector) {
    UNITS("Klokken", Icons.Rounded.Speaker), ALARMS("Alarmen", Icons.Rounded.Alarm)
}

@Composable
fun RemoteApp(viewModel: MainViewModel) {
    val config by viewModel.config.collectAsStateWithLifecycle()
    val connection by viewModel.connection.collectAsStateWithLifecycle()
    val state by viewModel.state.collectAsStateWithLifecycle()
    val editor by viewModel.editor.collectAsStateWithLifecycle()
    var tab by rememberSaveable { mutableStateOf(Tab.UNITS) }
    var showSettings by rememberSaveable { mutableStateOf(false) }
    val snackbar = remember { SnackbarHostState() }
    LaunchedEffect(Unit) { viewModel.messages.collect { snackbar.showSnackbar(it) } }

    val connected = connection == Connection.Connected
    val ringing = state?.units.orEmpty().filter { it.alarmState != AlarmState.NORMAL }

    Scaffold(
        snackbarHost = { SnackbarHost(snackbar) },
        topBar = {
            Column(Modifier.statusBarsPadding()) {
                TopBar(viewModel, connection) { showSettings = true }
                AnimatedVisibility(ringing.isNotEmpty()) { RingingPanel(viewModel, ringing, connected) }
            }
        },
        bottomBar = {
            NavigationBar(containerColor = Palette.card) {
                Tab.entries.forEach {
                    NavigationBarItem(tab == it, { tab = it }, icon = { Icon(it.icon, null) }, label = { Text(it.title) })
                }
            }
        },
        floatingActionButton = {
            val current = state
            if (tab == Tab.ALARMS && connected && current != null && !current.alarmsLocked) {
                ExtendedFloatingActionButton(
                    text = { Text("Nieuw alarm") },
                    icon = { Icon(Icons.Rounded.Add, "Nieuw alarm") },
                    onClick = viewModel::newAlarm,
                    containerColor = Palette.violet,
                    contentColor = Palette.onAccent,
                )
            }
        },
    ) { padding ->
        Box(Modifier.fillMaxSize().padding(padding)) {
            val current = state
            when {
                current == null -> Welcome(connection, onRetry = viewModel::retry) { showSettings = true }
                tab == Tab.UNITS -> UnitsScreen(viewModel, current, connected)
                else -> AlarmsScreen(viewModel, current, connected)
            }
        }
    }

    editor?.let {
        BackHandler { viewModel.closeEditor() }
        EditorScreen(viewModel, it, state, connected)
    }
    if (showSettings || config == null) {
        BackHandler(enabled = config != null) { showSettings = false }
        SettingsScreen(viewModel, config) { showSettings = false }
    }
}

/** Now in the time of the client, once per second. */
@Composable
fun rememberNow(): Long = produceState(SystemClock.elapsedRealtime()) {
    while (true) {
        value = SystemClock.elapsedRealtime()
        delay(1_000)
    }
}.value

@Composable
private fun TopBar(viewModel: MainViewModel, connection: Connection, onSettings: () -> Unit) {
    val lastContact by viewModel.lastContact.collectAsStateWithLifecycle()
    val now = rememberNow()
    val (color, title) = when (connection) {
        Connection.Connected -> Palette.teal to "Verbonden"
        Connection.Connecting -> Palette.amber to "Verbinden…"
        Connection.Idle -> Palette.muted to "Niet verbonden"
        is Connection.Waiting -> Palette.coral to describe(connection.problem)
        is Connection.Refused -> Palette.coral to describe(connection.problem)
    }
    val details = listOfNotNull(
        lastContact?.takeIf { connection != Connection.Connected }?.let { "Gegevens van ${agoText(now - it)} geleden" },
        (connection as? Connection.Waiting)?.let { "opnieuw over ${agoText(it.retryAt - now + 999)}" },
    ).joinToString(" · ")

    Row(
        Modifier.fillMaxWidth().padding(start = 20.dp, end = 8.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(stringResource(R.string.app_name), style = MaterialTheme.typography.titleLarge)
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Box(Modifier.size(8.dp).clip(CircleShape).background(color))
                Text(title, color = color, style = MaterialTheme.typography.labelLarge)
            }
            if (details.isNotEmpty()) Text(details, color = Palette.muted, style = MaterialTheme.typography.bodySmall)
        }
        if (connection is Connection.Waiting || connection is Connection.Refused) {
            TextButton(viewModel::retry) { Text("Opnieuw") }
        }
        IconButton(onSettings) { Icon(Icons.Rounded.Settings, "Instellingen", tint = Palette.muted) }
    }
}

@Composable
private fun RingingPanel(viewModel: MainViewModel, units: List<ClockUnit>, connected: Boolean) {
    val action by viewModel.alarmAction.collectAsStateWithLifecycle()
    val ringing = units.any { it.alarmState == AlarmState.RINGING }
    val swing by rememberInfiniteTransition(label = "ring").animateFloat(
        -14f, 14f, infiniteRepeatable(tween(220), RepeatMode.Reverse), label = "swing",
    )
    Column(
        Modifier
            .padding(horizontal = 16.dp, vertical = 8.dp)
            .fillMaxWidth()
            .clip(MaterialTheme.shapes.large)
            .background(Palette.alarm)
            .padding(18.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            Icon(
                if (ringing) Icons.Rounded.Alarm else Icons.Rounded.Snooze, null,
                Modifier.size(36.dp).graphicsLayer { rotationZ = if (ringing) swing else 0f },
                tint = Palette.onAccent,
            )
            Column {
                Text(if (ringing) "Alarm!" else "Snooze", color = Palette.onAccent, style = MaterialTheme.typography.titleLarge)
                Text(units.joinToString { it.name }, color = Palette.onAccent, style = MaterialTheme.typography.bodyMedium)
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            val enabled = connected && action == null
            if (ringing) {
                AlarmButton("Snooze", Icons.Rounded.Snooze, action == AlarmAction.SNOOZE, enabled, Modifier.weight(1f), viewModel::snooze)
            }
            AlarmButton("Uit", Icons.Rounded.AlarmOff, action == AlarmAction.STOP, enabled, Modifier.weight(1f), viewModel::stopAlarm)
        }
    }
}

@Composable
private fun AlarmButton(text: String, icon: ImageVector, busy: Boolean, enabled: Boolean, modifier: Modifier, onClick: () -> Unit) = Button(
    onClick, modifier.height(60.dp), enabled,
    shape = MaterialTheme.shapes.medium,
    colors = ButtonDefaults.buttonColors(
        containerColor = Palette.onAccent,
        contentColor = Color.White,
        disabledContainerColor = Palette.onAccent.copy(alpha = 0.55f),
        disabledContentColor = Color.White.copy(alpha = 0.8f),
    ),
) {
    if (busy) {
        CircularProgressIndicator(Modifier.size(20.dp), color = Color.White, strokeWidth = 2.dp)
        Text("  Bezig…")
    } else {
        Icon(icon, null)
        Text("  $text", style = MaterialTheme.typography.titleMedium)
    }
}

/** Nothing received from the clock yet. */
@Composable
private fun Welcome(connection: Connection, onRetry: () -> Unit, onSettings: () -> Unit) = Column(
    Modifier.fillMaxSize().padding(32.dp),
    verticalArrangement = Arrangement.spacedBy(16.dp, Alignment.CenterVertically),
    horizontalAlignment = Alignment.CenterHorizontally,
) {
    val problem = when (connection) {
        is Connection.Waiting -> connection.problem
        is Connection.Refused -> connection.problem
        else -> null
    }
    if (problem == null) {
        CircularProgressIndicator(color = Palette.violet)
        Text("Verbinden met de klok…", color = Palette.muted)
    } else {
        Icon(Icons.Rounded.AlarmOff, null, Modifier.size(56.dp), tint = Palette.muted)
        Text(describe(problem), style = MaterialTheme.typography.titleMedium, textAlign = TextAlign.Center)
        Text("De alarmen blijven gewoon afgaan op de klok zelf.", color = Palette.muted, textAlign = TextAlign.Center)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            TextButton(onSettings) { Text("Instellingen") }
            Button(onRetry) { Text("Opnieuw proberen") }
        }
    }
}
