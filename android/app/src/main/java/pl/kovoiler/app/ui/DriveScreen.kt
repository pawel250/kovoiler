package pl.kovoiler.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Checkbox
import androidx.compose.material3.FilterChip
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import pl.kovoiler.app.link.LinkManager
import pl.kovoiler.app.link.LinkState
import pl.kovoiler.app.link.PidResult
import pl.kovoiler.app.obd.ObdPids

@Composable
fun DriveScreen(link: LinkManager, onConnect: () -> Unit) {
    val info by link.link.collectAsState()
    val status by link.status.collectAsState()
    val pidValues by link.pidValues.collectAsState()
    val selected by link.selectedPids.collectAsState()
    val period by link.obdPeriodMs.collectAsState()
    val csvFile by link.csvFile.collectAsState()
    var csvOn by remember { mutableStateOf(link.prefs.csvLogging) }
    var showPids by remember { mutableStateOf(false) }

    if (info.state == LinkState.Disconnected) {
        Column(
            Modifier.fillMaxSize().padding(24.dp),
            verticalArrangement = Arrangement.Center,
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Text("Brak połączenia z olejarką", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(8.dp))
            Text(
                "Moduł BM77 musi być sparowany z telefonem w ustawieniach Bluetooth.",
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Spacer(Modifier.height(16.dp))
            Button(onClick = onConnect) { Text("Połącz") }
        }
        return
    }

    val s = status
    val stale = s == null || info.state != LinkState.Connected
    val now = System.currentTimeMillis()

    LazyVerticalGrid(
        columns = GridCells.Adaptive(160.dp),
        modifier = Modifier.fillMaxSize(),
        contentPadding = androidx.compose.foundation.layout.PaddingValues(12.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        item(span = { GridItemSpan(maxLineSpan) }) {
            DoseCard(
                metersToDose = s?.metersToDose,
                distance = s?.distanceM,
                dose = s?.doseDistanceM,
                counting = s?.counting == true,
                valveOpen = s?.valveOpen == true,
                stale = stale,
            )
        }
        item {
            Tile("Prędkość", fmt(s?.speedKmh), "km/h", stale = stale,
                badge = if (s?.speedSimulated == true) "SYM" else null, big = true)
        }
        item {
            val v = s?.batteryV
            Tile("Akumulator", fmt(v, 1), "V", stale = stale,
                color = when { v == null -> null; v < 12.0 || v > 14.9 -> Bad; v < 12.5 -> Warn; else -> null },
                big = true)
        }
        item {
            Tile("Temp. olejarki", fmt(s?.temperatureC, 1), "°C", stale = stale,
                badge = if (s?.temperatureSimulated == true) "SYM" else null)
        }
        item { Tile("Impuls teraz", fmt(s?.pulseNowMs), "ms", stale = stale) }
        item {
            Tile("Dawki", fmt(s?.doses), "", stale = stale,
                sub = s?.lastPulseMs?.takeIf { it > 0 }?.let { "ostatnia $it ms" })
        }
        item { Tile("Przebieg", fmt(s?.odometerKm), "km", stale = stale) }

        items(selected) { pid ->
            val pidInfo = ObdPids.info(pid)
            val v = pidValues[pid]
            val old = v == null || now - v.timeMs > 3L * period + 2000
            val (text, sub) = when (val r = v?.result) {
                null -> "—" to null
                is PidResult.Data -> (pidInfo.decode(r.bytes)?.let { pidInfo.format(it).replace('.', ',') } ?: "?") to null
                PidResult.NoResponse -> "—" to "brak odpowiedzi"
                is PidResult.Refused -> "—" to "nieobsługiwany"
            }
            Tile(pidInfo.shortName, text, pidInfo.unit, stale = stale || old, sub = sub)
        }

        item(span = { GridItemSpan(maxLineSpan) }) {
            Column(
                Modifier.fillMaxWidth().clip(MaterialTheme.shapes.medium)
                    .background(MaterialTheme.colorScheme.surface).padding(12.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("Parametry OBD", fontWeight = FontWeight.SemiBold)
                        Text("${selected.size} PID · co ${fmt(period / 1000.0, if (period % 1000 == 0) 0 else 1)} s",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                    OutlinedButton(onClick = { showPids = true }) { Text("Wybierz") }
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("Zapis przejazdu do CSV", fontWeight = FontWeight.SemiBold)
                        Text(csvFile ?: if (csvOn) "czeka na dane…" else "wyłączony",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    Switch(checked = csvOn, onCheckedChange = { csvOn = it; link.setCsvLogging(it) })
                }
            }
        }
    }

    if (showPids) PidPicker(link) { showPids = false }
}

@Composable
private fun DoseCard(
    metersToDose: Int?, distance: Int?, dose: Int?, counting: Boolean, valveOpen: Boolean, stale: Boolean,
) {
    val border = if (valveOpen) Amber else Color.Transparent
    Column(
        Modifier.fillMaxWidth().clip(MaterialTheme.shapes.medium)
            .background(MaterialTheme.colorScheme.surface)
            .border(2.dp, border, MaterialTheme.shapes.medium)
            .padding(14.dp),
    ) {
        Row(verticalAlignment = Alignment.Bottom) {
            Column(Modifier.weight(1f)) {
                Text("Do następnej dawki", color = MaterialTheme.colorScheme.onSurfaceVariant,
                    style = MaterialTheme.typography.labelLarge)
                Row(verticalAlignment = Alignment.Bottom) {
                    Text(fmt(metersToDose), fontSize = 40.sp, fontWeight = FontWeight.Bold,
                        color = if (stale) MaterialTheme.colorScheme.onSurfaceVariant else MaterialTheme.colorScheme.onSurface)
                    Spacer(Modifier.width(6.dp))
                    Text("m", modifier = Modifier.padding(bottom = 8.dp))
                }
            }
            Text(
                when {
                    valveOpen -> "ZAWÓR OTWARTY"
                    counting -> "liczy dystans"
                    else -> "pauza (brak prędkości)"
                },
                color = when { valveOpen -> Amber; counting -> Good; else -> Warn },
                style = MaterialTheme.typography.labelLarge,
            )
        }
        if (distance != null && dose != null && dose > 0) {
            LinearProgressIndicator(
                progress = { (distance.toFloat() / dose).coerceIn(0f, 1f) },
                modifier = Modifier.fillMaxWidth().padding(top = 6.dp),
            )
        }
    }
}

@Composable
private fun Tile(
    label: String, value: String, unit: String,
    stale: Boolean = false, color: Color? = null, badge: String? = null, sub: String? = null, big: Boolean = false,
) {
    Column(
        Modifier.fillMaxWidth().height(if (big) 112.dp else 96.dp).clip(MaterialTheme.shapes.medium)
            .background(MaterialTheme.colorScheme.surface).padding(12.dp),
        verticalArrangement = Arrangement.SpaceBetween,
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(label, color = MaterialTheme.colorScheme.onSurfaceVariant, style = MaterialTheme.typography.labelLarge,
                maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
            if (badge != null) {
                Text(badge, color = Color.Black, fontSize = 11.sp, fontWeight = FontWeight.Bold,
                    modifier = Modifier.clip(MaterialTheme.shapes.small).background(Warn).padding(horizontal = 6.dp))
            }
        }
        Row(verticalAlignment = Alignment.Bottom) {
            Text(
                value,
                fontSize = if (big) 38.sp else 30.sp,
                fontWeight = FontWeight.Bold,
                color = when {
                    stale -> MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.6f)
                    color != null -> color
                    else -> MaterialTheme.colorScheme.onSurface
                },
                maxLines = 1,
            )
            if (unit.isNotEmpty()) {
                Spacer(Modifier.width(4.dp))
                Text(unit, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(bottom = 5.dp))
            }
        }
        if (sub != null) {
            Text(sub, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
    }
}

@Composable
private fun PidPicker(link: LinkManager, onDismiss: () -> Unit) {
    val supported by link.supported.collectAsState()
    val discovering by link.discovering.collectAsState()
    val currentPeriod by link.obdPeriodMs.collectAsState()
    val chosen = remember { mutableStateListOf<Int>().apply { addAll(link.selectedPids.value) } }
    var period by remember { mutableStateOf(currentPeriod) }
    var onlySupported by remember { mutableStateOf(supported.isNotEmpty()) }

    val catalog = (ObdPids.all.map { it.pid } + supported).distinct()
        .filter { it != 0x0D }   // prędkość i tak jest w statusie olejarki
        .filter { !onlySupported || supported.isEmpty() || it in supported || it in chosen }
        .sorted()

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Parametry OBD") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text("Odczyt co:", style = MaterialTheme.typography.labelLarge)
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    listOf(500, 1000, 2000, 5000).forEach { ms ->
                        FilterChip(selected = period == ms, onClick = { period = ms },
                            label = { Text(if (ms < 1000) "0,5 s" else "${ms / 1000} s") })
                    }
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    OutlinedButton(onClick = { link.discoverSupported() }, enabled = !discovering) {
                        Text(if (discovering) "Sprawdzam…" else "Sprawdź obsługiwane")
                    }
                    if (supported.isNotEmpty()) {
                        Spacer(Modifier.width(8.dp))
                        Checkbox(checked = onlySupported, onCheckedChange = { onlySupported = it })
                        Text("tylko obsługiwane", style = MaterialTheme.typography.bodySmall)
                    }
                }
                Text("Wybrano ${chosen.size} z maks. 16. Każdy PID to osobne zapytanie; nieobsługiwany PID " +
                    "bez odpowiedzi opóźnia kolejne o czas obd_timeout_ms.",
                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                LazyColumn(Modifier.height(320.dp)) {
                    items(catalog) { pid ->
                        val pidInfo = ObdPids.info(pid)
                        val checked = pid in chosen
                        Row(
                            Modifier.fillMaxWidth().clickable {
                                if (checked) chosen.remove(pid) else if (chosen.size < 16) chosen.add(pid)
                            }.padding(vertical = 2.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Checkbox(checked = checked, onCheckedChange = null)
                            Column(Modifier.weight(1f)) {
                                Text(pidInfo.name, style = MaterialTheme.typography.bodyMedium)
                                Text(
                                    "PID %02X".format(pid) + (if (pidInfo.unit.isNotEmpty()) " · ${pidInfo.unit}" else "") +
                                        (if (supported.isNotEmpty() && pid !in supported) " · nieobsługiwany" else ""),
                                    style = MaterialTheme.typography.bodySmall,
                                    color = if (supported.isNotEmpty() && pid !in supported) Warn
                                    else MaterialTheme.colorScheme.onSurfaceVariant,
                                )
                            }
                        }
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = {
                link.setSelectedPids(chosen.toList())
                if (period != currentPeriod) link.setObdPeriod(period)
                onDismiss()
            }) { Text("Zastosuj") }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Anuluj") } },
    )
}

