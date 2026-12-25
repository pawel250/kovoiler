package pl.kovoiler.app.ui

import androidx.compose.foundation.background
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
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import pl.kovoiler.app.link.ConfigParam
import pl.kovoiler.app.link.LinkManager
import pl.kovoiler.app.link.LinkState
import pl.kovoiler.app.link.Protocol

/** Polskie opisy parametrów z config.c. Nieznane parametry pokazują się pod własną nazwą. */
private data class ParamText(val group: String, val label: String, val help: String)

private val paramTexts = mapOf(
    "oil_ml_1000km" to ParamText("Smarowanie", "Zużycie oleju na 1000 km", "Więcej = częstsze impulsy pompki. Wielkość jednej dawki jest stała."),
    "min_speed_kmh" to ParamText("Smarowanie", "Minimalna prędkość", "Poniżej tej prędkości dawka czeka (np. w korku)."),
    "pump_ml_1000p" to ParamText("Pompka", "Wydajność na 1000 impulsów", "Z opisu pompki albo z pomiaru: ml ze 100 impulsów × 10."),
    "pulse_ms" to ParamText("Pompka", "Czas impulsu", "Musi wystarczyć na pełny skok tłoczka, także przy zimnym, gęstym oleju. Nie zmienia dawki."),
    "pause_ms" to ParamText("Pompka", "Przerwa przed impulsem", "Czas na powrót tłoczka i zassanie oleju."),
    "speed_poll_ms" to ParamText("OBD", "Okres odczytu prędkości", "Jak często olejarka pyta motocykl o prędkość."),
    "obd_timeout_ms" to ParamText("OBD", "Czas oczekiwania na odpowiedź", "Po tym czasie zapytanie OBD uznaje się za bez odpowiedzi."),
    "temp_period_ms" to ParamText("Temperatura", "Okres pomiaru temperatury", "Jak często mierzona jest temperatura czujnika."),
    "temp_offset_c" to ParamText("Temperatura", "Korekta czujnika", "Dodawana do odczytu wewnętrznego czujnika STM32."),
    "log_level" to ParamText("Inne", "Poziom komunikatów konsoli", "0 błędy, 1 informacje, 2 debug (konsola UART4)."),
)

private val groupOrder = listOf("Smarowanie", "Pompka", "OBD", "Temperatura", "Inne")

@Composable
fun ConfigScreen(link: LinkManager) {
    val info by link.link.collectAsState()
    val params by link.params.collectAsState()
    val saved by link.paramsSaved.collectAsState()
    var editing by remember { mutableStateOf<ConfigParam?>(null) }
    var confirmDefaults by remember { mutableStateOf(false) }
    val connected = info.state == LinkState.Connected

    if (params.isEmpty()) {
        Column(Modifier.fillMaxSize().padding(24.dp), verticalArrangement = Arrangement.Center,
            horizontalAlignment = Alignment.CenterHorizontally) {
            Text(if (connected) "Wczytywanie parametrów…" else "Połącz się z olejarką, aby zobaczyć parametry.")
            if (connected) {
                Spacer(Modifier.height(12.dp))
                OutlinedButton(onClick = { link.send(Protocol.PARAMS) }) { Text("Odśwież") }
            }
        }
        return
    }

    val byName = params.associateBy { it.name }
    val grouped = params.groupBy { paramTexts[it.name]?.group ?: "Inne" }
        .toList().sortedBy { (g, _) -> groupOrder.indexOf(g).let { if (it < 0) 99 else it } }

    LazyColumn(
        Modifier.fillMaxSize(),
        contentPadding = androidx.compose.foundation.layout.PaddingValues(12.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        if (!saved) {
            item {
                Row(
                    Modifier.fillMaxWidth().clip(MaterialTheme.shapes.medium).background(Warn.copy(alpha = 0.18f))
                        .padding(12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text("Zmiany działają, ale nie są zapisane w pamięci olejarki (znikną po restarcie).",
                        modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                    Spacer(Modifier.width(8.dp))
                    Button(onClick = { link.send(Protocol.SAVE) }, enabled = connected) { Text("Zapisz") }
                }
            }
        }

        val pumpMl = byName["pump_ml_1000p"]?.value
        val oilMl = byName["oil_ml_1000km"]?.value
        if (pumpMl != null && oilMl != null && oilMl > 0) {
            item { DoseSummary(pumpMl, oilMl) }
        }

        grouped.forEach { (group, list) ->
            item {
                Text(group, style = MaterialTheme.typography.titleSmall, color = Amber,
                    modifier = Modifier.padding(top = 6.dp, start = 4.dp))
            }
            items(list, key = { it.name }) { p ->
                ParamRow(p, paramTexts[p.name], enabled = connected) { editing = p }
            }
        }

        item {
            Row(Modifier.fillMaxWidth().padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = { link.send(Protocol.SAVE) }, enabled = connected, modifier = Modifier.weight(1f)) {
                    Text("Zapisz w olejarce")
                }
                OutlinedButton(onClick = { confirmDefaults = true }, enabled = connected) { Text("Domyślne") }
                OutlinedButton(onClick = { link.send(Protocol.PARAMS) }, enabled = connected) { Text("Odśwież") }
            }
        }
    }

    editing?.let { p ->
        EditDialog(p, paramTexts[p.name], onDismiss = { editing = null }) { value ->
            link.send(Protocol.set(p.name, value))
            editing = null
        }
    }

    if (confirmDefaults) {
        AlertDialog(
            onDismissRequest = { confirmDefaults = false },
            title = { Text("Przywrócić wartości domyślne?") },
            text = { Text("Wszystkie parametry wrócą do wartości z firmware. Zapis w pamięci olejarki dopiero po „Zapisz”.") },
            confirmButton = {
                TextButton(onClick = { confirmDefaults = false; link.send(Protocol.DEFAULTS) }) { Text("Przywróć") }
            },
            dismissButton = { TextButton(onClick = { confirmDefaults = false }) { Text("Anuluj") } },
        )
    }
}

@Composable
private fun ParamRow(p: ConfigParam, text: ParamText?, enabled: Boolean, onClick: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().clip(MaterialTheme.shapes.medium).background(MaterialTheme.colorScheme.surface)
            .clickable(enabled = enabled, onClick = onClick).padding(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(text?.label ?: p.name, fontWeight = FontWeight.SemiBold)
            Text(
                "${p.name} · ${p.min}…${p.max} ${p.unit}".trim(),
                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        Text(
            "${p.value} ${p.unit}".trim(),
            style = MaterialTheme.typography.titleMedium,
            color = if (p.value != p.default) Amber else MaterialTheme.colorScheme.onSurface,
        )
    }
}

@Composable
private fun EditDialog(p: ConfigParam, text: ParamText?, onDismiss: () -> Unit, onSet: (Int) -> Unit) {
    var input by remember { mutableStateOf(p.value.toString()) }
    val value = input.trim().toIntOrNull()
    val valid = value != null && value in p.min..p.max
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(text?.label ?: p.name) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (text != null) Text(text.help, style = MaterialTheme.typography.bodyMedium)
                OutlinedTextField(
                    value = input,
                    onValueChange = { input = it.filter { c -> c.isDigit() || c == '-' }.take(7) },
                    label = { Text("Wartość (${p.unit.ifEmpty { "bez jednostki" }})") },
                    isError = !valid,
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    supportingText = { Text("Zakres ${p.min}…${p.max}, domyślnie ${p.default}") },
                )
                TextButton(onClick = { input = p.default.toString() }) { Text("Wstaw domyślną (${p.default})") }
            }
        },
        confirmButton = { TextButton(onClick = { value?.let(onSet) }, enabled = valid) { Text("Ustaw") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Anuluj") } },
    )
}

/** Co wynika z ustawień: jak często pompka robi jeden skok i ile to oleju. */
@Composable
private fun DoseSummary(pumpMl: Int, oilMl: Int) {
    val distance = doseDistanceM(pumpMl, oilMl)
    Column(
        Modifier.fillMaxWidth().clip(MaterialTheme.shapes.medium).background(MaterialTheme.colorScheme.surface)
            .padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        Text("Jeden impuls pompki co $distance m", fontWeight = FontWeight.SemiBold)
        Text(
            "Dawka ${fmt(pumpMl / 1000.0, 3)} ml, przy 90 km/h co ${fmt(distance / 25.0)} s. " +
                "100 ml oleju wystarczy na ok. ${fmt(100_000.0 / oilMl)} km.",
            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}
