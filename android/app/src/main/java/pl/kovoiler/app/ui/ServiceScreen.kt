package pl.kovoiler.app.ui

import android.content.Intent
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.FileProvider
import pl.kovoiler.app.link.LinkManager
import pl.kovoiler.app.link.LinkState
import pl.kovoiler.app.link.Protocol
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

@Composable
fun ServiceScreen(link: LinkManager, keepScreenOn: Boolean, onKeepScreenOn: (Boolean) -> Unit) {
    val info by link.link.collectAsState()
    val status by link.status.collectAsState()
    val params by link.params.collectAsState()
    val connected = info.state == LinkState.Connected
    val pulseMax = params.firstOrNull { it.name == "pulse_max_ms" }?.value ?: 3000
    var autoReconnect by remember { mutableStateOf(link.prefs.autoReconnect) }

    LazyColumn(
        Modifier.fillMaxSize(),
        contentPadding = androidx.compose.foundation.layout.PaddingValues(12.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        item { PrimeCard(connected, pulseMax, status?.valveOpen == true) { link.send(Protocol.prime(it)) } }
        item {
            SimCard(connected, status?.speedSimulated == true, status?.temperatureSimulated == true,
                onSpeed = { link.send(Protocol.simSpeed(it)) },
                onTemp = { link.send(Protocol.simTemp(it)) },
                onOff = { link.send(Protocol.SIM_OFF) })
        }
        item {
            Card("Diagnostyka") {
                val s = status
                InfoRow("Firmware", info.firmware ?: "—")
                InfoRow("Czas pracy olejarki", formatDuration(s?.uptimeMs))
                InfoRow("CAN", when (s?.can) {
                    "ok" -> "OK"; "passive" -> "błędy (error passive)"; "off" -> "BUS-OFF"
                    "listen" -> "monitor CAN (tylko nasłuch)"; else -> "—"
                })
                InfoRow("Zapytania o prędkość", "${fmt(s?.obdRequests)} / odp. ${fmt(s?.obdResponses)} / brak ${fmt(s?.obdTimeouts)}")
                InfoRow("Wiek odczytu prędkości", s?.speedAgeMs?.let { "$it ms" } ?: "—")
                InfoRow("Zawór", "${fmt(s?.valvePulses)} otwarć, razem ${fmt(s?.valveOpenTotalMs)} ms")
            }
        }
        item {
            Card("Aplikacja") {
                SwitchRow("Łącz ponownie po zerwaniu", autoReconnect) { autoReconnect = it; link.prefs.autoReconnect = it }
                SwitchRow("Nie wygaszaj ekranu przy połączeniu", keepScreenOn, onKeepScreenOn)
            }
        }
        item { LogsCard(link) }
        item { TerminalCard(link, connected) }
    }
}

@Composable
private fun Card(title: String, content: @Composable ColumnScope.() -> Unit) {
    Column(
        Modifier.fillMaxWidth().clip(MaterialTheme.shapes.medium).background(MaterialTheme.colorScheme.surface)
            .padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Text(title, fontWeight = FontWeight.SemiBold, color = Amber)
        content()
    }
}

@Composable
private fun InfoRow(label: String, value: String) {
    Row {
        Text(label, Modifier.weight(1f), color = MaterialTheme.colorScheme.onSurfaceVariant)
        Text(value)
    }
}

@Composable
private fun SwitchRow(label: String, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.weight(1f))
        Switch(checked = checked, onCheckedChange = onChange)
    }
}

@Composable
private fun NumberField(value: String, onChange: (String) -> Unit, label: String, modifier: Modifier = Modifier) {
    OutlinedTextField(
        value = value,
        onValueChange = { onChange(it.filter { c -> c.isDigit() || c == '-' }.take(6)) },
        label = { Text(label) },
        singleLine = true,
        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
        modifier = modifier,
    )
}

@Composable
private fun PrimeCard(connected: Boolean, pulseMax: Int, valveOpen: Boolean, onPrime: (Int) -> Unit) {
    var ms by remember { mutableStateOf("500") }
    var confirm by remember { mutableStateOf(false) }
    val value = ms.toIntOrNull()
    val valid = value != null && value in 1..pulseMax
    Card("Napełnianie przewodu / test zaworu") {
        Text("Otwiera zawór na podany czas (maks. pulse_max_ms = $pulseMax ms).",
            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Row(verticalAlignment = Alignment.CenterVertically) {
            NumberField(ms, { ms = it }, "Czas [ms]", Modifier.weight(1f))
            Spacer(Modifier.width(8.dp))
            Button(onClick = { confirm = true }, enabled = connected && valid && !valveOpen) {
                Text(if (valveOpen) "Otwarty…" else "Otwórz zawór")
            }
        }
    }
    if (confirm && value != null) {
        AlertDialog(
            onDismissRequest = { confirm = false },
            title = { Text("Otworzyć zawór na $value ms?") },
            text = { Text("Olej popłynie na łańcuch.") },
            confirmButton = { TextButton(onClick = { confirm = false; onPrime(value) }) { Text("Otwórz") } },
            dismissButton = { TextButton(onClick = { confirm = false }) { Text("Anuluj") } },
        )
    }
}

@Composable
private fun SimCard(
    connected: Boolean, speedSim: Boolean, tempSim: Boolean,
    onSpeed: (Int?) -> Unit, onTemp: (Int?) -> Unit, onOff: () -> Unit,
) {
    var speed by remember { mutableStateOf("60") }
    var temp by remember { mutableStateOf("20") }
    Card("Symulacja (test na stole)") {
        Text("Wymusza prędkość lub temperaturę widzianą przez olejarkę. Nie jest zapisywana; reset ją kasuje.",
            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Row(verticalAlignment = Alignment.CenterVertically) {
            NumberField(speed, { speed = it }, "Prędkość [km/h]", Modifier.weight(1f))
            Spacer(Modifier.width(8.dp))
            OutlinedButton(onClick = { speed.toIntOrNull()?.let { onSpeed(it) } }, enabled = connected) { Text("Ustaw") }
            if (speedSim) TextButton(onClick = { onSpeed(null) }) { Text("Wyłącz") }
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            NumberField(temp, { temp = it }, "Temperatura [°C]", Modifier.weight(1f))
            Spacer(Modifier.width(8.dp))
            OutlinedButton(onClick = { temp.toIntOrNull()?.let { onTemp(it) } }, enabled = connected) { Text("Ustaw") }
            if (tempSim) TextButton(onClick = { onTemp(null) }) { Text("Wyłącz") }
        }
        if (speedSim || tempSim) {
            Text("Symulacja aktywna: " + listOfNotNull(if (speedSim) "prędkość" else null, if (tempSim) "temperatura" else null)
                .joinToString(", "), color = Warn)
            Button(onClick = onOff, enabled = connected) { Text("Wyłącz symulację") }
        }
    }
}

@Composable
private fun LogsCard(link: LinkManager) {
    val context = LocalContext.current
    val current by link.csvFile.collectAsState()
    var files by remember { mutableStateOf(link.lastCsvFiles().take(5)) }
    LaunchedEffect(current) { files = link.lastCsvFiles().take(5) }
    fun share(f: File) {
        val uri = FileProvider.getUriForFile(context, context.packageName + ".files", f)
        val send = Intent(Intent.ACTION_SEND).apply {
            type = "text/csv"
            putExtra(Intent.EXTRA_STREAM, uri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        context.startActivity(Intent.createChooser(send, f.name))
    }
    Card("Zapisy przejazdów (CSV)") {
        if (files.isEmpty()) {
            Text("Brak plików. Włącz zapis na ekranie Jazda.", style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        val df = SimpleDateFormat("dd.MM HH:mm", Locale.forLanguageTag("pl-PL"))
        files.forEach { f ->
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(f.name, style = MaterialTheme.typography.bodyMedium)
                    Text("${df.format(Date(f.lastModified()))} · ${f.length() / 1024} KB" +
                        if (f.name == current) " · zapisywany" else "",
                        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                TextButton(onClick = { share(f) }) { Text("Udostępnij") }
            }
        }
    }
}

@Composable
private fun TerminalCard(link: LinkManager, connected: Boolean) {
    val lines by link.terminal.collectAsState()
    var input by remember { mutableStateOf("") }
    val listState = rememberLazyListState()
    LaunchedEffect(lines.size) { if (lines.isNotEmpty()) listState.scrollToItem(lines.size - 1) }
    val tf = remember { SimpleDateFormat("HH:mm:ss", Locale.US) }
    fun sendInput() {
        if (input.isNotBlank()) {
            link.send(input.trim())
            input = ""
        }
    }
    Card("Terminal protokołu") {
        Text("Linie wymieniane z olejarką (bez cyklicznego STATUS). Polecenia: HELLO, PARAMS, STATUS, " +
            "SET, SAVE, DEFAULTS, OBD, PRIME, SIM.",
            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        LazyColumn(
            Modifier.fillMaxWidth().height(220.dp).clip(MaterialTheme.shapes.small)
                .background(MaterialTheme.colorScheme.background).padding(6.dp),
            state = listState,
        ) {
            items(lines) { l ->
                Text(
                    "${tf.format(Date(l.timeMs))} ${if (l.outgoing) ">" else "<"} ${l.text}",
                    fontFamily = FontFamily.Monospace, fontSize = 12.sp,
                    color = if (l.outgoing) Amber else MaterialTheme.colorScheme.onSurface,
                )
            }
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(
                value = input, onValueChange = { input = it.take(90) },
                singleLine = true, modifier = Modifier.weight(1f),
                placeholder = { Text("np. STATUS") },
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                keyboardActions = KeyboardActions(onSend = { sendInput() }),
            )
            Spacer(Modifier.width(8.dp))
            Button(onClick = { sendInput() }, enabled = connected) { Text("Wyślij") }
        }
    }
}
