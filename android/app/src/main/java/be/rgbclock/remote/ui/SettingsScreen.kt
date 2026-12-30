package be.rgbclock.remote.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Router
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material.icons.rounded.Warning
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import be.rgbclock.remote.DEFAULT_PORT
import be.rgbclock.remote.MainViewModel
import be.rgbclock.remote.TestResult
import be.rgbclock.remote.net.ClockConfig
import be.rgbclock.remote.net.FoundClock

/** [config] is null at the first start: the user then can not go back. */
@Composable
fun SettingsScreen(viewModel: MainViewModel, config: ClockConfig?, onClose: () -> Unit) {
    var host by rememberSaveable { mutableStateOf(config?.host.orEmpty()) }
    var port by rememberSaveable { mutableStateOf((config?.port ?: DEFAULT_PORT).toString()) }
    // Not saveable: that would write the password to disk without encryption
    var password by remember { mutableStateOf(config?.password.orEmpty()) }
    var showPassword by remember { mutableStateOf(false) }
    val result by viewModel.testResult.collectAsStateWithLifecycle()
    val found = remember { mutableStateListOf<FoundClock>() }
    LaunchedEffect(Unit) { viewModel.discover().collect { if (it !in found) found += it } }
    LaunchedEffect(host, port, password) { viewModel.clearTest() }
    DisposableEffect(Unit) { onDispose { viewModel.clearTest() } }

    val focus = LocalFocusManager.current
    val portNumber = port.toIntOrNull()?.takeIf { it in 1..65535 }
    val valid = host.isNotBlank() && portNumber != null && password.isNotEmpty()

    Surface(Modifier.fillMaxSize(), color = Palette.background) {
        Column(Modifier.safeDrawingPadding().verticalScroll(rememberScrollState())) {
            Row(Modifier.fillMaxWidth().padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
                if (config != null) IconButton(onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Terug") }
                Text(
                    if (config == null) "Welkom" else "Instellingen",
                    Modifier.padding(start = 12.dp), style = MaterialTheme.typography.titleLarge,
                )
            }
            Column(Modifier.padding(horizontal = 16.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                Card {
                    Text("Gevonden op dit netwerk", style = MaterialTheme.typography.titleMedium)
                    if (found.isEmpty()) {
                        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                            CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                            Text("Zoeken… Je kan het adres ook zelf intikken.", color = Palette.muted, style = MaterialTheme.typography.bodyMedium)
                        }
                    }
                    found.forEach { clock ->
                        Row(
                            Modifier.fillMaxWidth().clickable { host = clock.host; port = clock.port.toString() }.padding(vertical = 6.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(14.dp),
                        ) {
                            Icon(Icons.Rounded.Router, null, tint = Palette.teal)
                            Column {
                                Text(clock.name)
                                Text("${clock.host}:${clock.port}", color = Palette.muted, style = MaterialTheme.typography.bodySmall)
                            }
                        }
                    }
                }
                Card {
                    Text("Verbinding met de klok", style = MaterialTheme.typography.titleMedium)
                    OutlinedTextField(
                        host, { host = it }, Modifier.fillMaxWidth(), label = { Text("Adres") },
                        placeholder = { Text("192.168.1.20") }, singleLine = true,
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri),
                    )
                    val working = viewModel.workingHost
                    if (working != null && working != host) {
                        TextButton({ host = working }) { Text("Laatst werkend adres: $working") }
                    }
                    OutlinedTextField(
                        port, { port = it.trim() }, Modifier.fillMaxWidth(), label = { Text("Poort") },
                        singleLine = true, isError = portNumber == null,
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    )
                    OutlinedTextField(
                        password, { password = it }, Modifier.fillMaxWidth(), label = { Text("Wachtwoord") },
                        supportingText = { Text("remote_password in settings.json op de klok") },
                        singleLine = true,
                        visualTransformation = if (showPassword) VisualTransformation.None else PasswordVisualTransformation(),
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                        trailingIcon = {
                            IconButton({ showPassword = !showPassword }) {
                                Icon(
                                    if (showPassword) Icons.Rounded.VisibilityOff else Icons.Rounded.Visibility,
                                    if (showPassword) "Wachtwoord verbergen" else "Wachtwoord tonen",
                                )
                            }
                        },
                    )
                    when (val current = result) {
                        TestResult.Busy -> Notice(Icons.Rounded.Router, "Verbinding testen…", Palette.muted)
                        is TestResult.Success -> Notice(
                            Icons.Rounded.CheckCircle,
                            "Verbinding werkt" + if (current.version.isEmpty()) "" else " (klok versie ${current.version})",
                            Palette.teal,
                        )
                        is TestResult.Failure -> Notice(Icons.Rounded.Warning, current.message, Palette.coral)
                        null -> Unit
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        OutlinedButton(
                            { focus.clearFocus(); viewModel.test(viewModel.makeConfig(host, portNumber!!, password)) },
                            Modifier.weight(1f).height(52.dp), enabled = valid && result != TestResult.Busy, shape = MaterialTheme.shapes.medium,
                        ) { Text("Testen") }
                        Button(
                            { viewModel.save(viewModel.makeConfig(host, portNumber!!, password)); onClose() },
                            Modifier.weight(1f).height(52.dp), enabled = valid, shape = MaterialTheme.shapes.medium,
                        ) { Text("Opslaan") }
                    }
                }
                Text(
                    "Gebruik de app thuis op je wifi, of buitenshuis via een VPN. De gegevens gaan ondertekend maar niet versleuteld over het netwerk.",
                    Modifier.padding(horizontal = 6.dp).padding(bottom = 24.dp),
                    color = Palette.muted, style = MaterialTheme.typography.bodySmall,
                )
            }
        }
    }
}
