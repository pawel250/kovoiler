package pl.kovoiler.app.ui

import androidx.compose.foundation.Canvas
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
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.nativeCanvas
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
    "dose_distance_m" to ParamText("Smarowanie", "Dystans między dawkami", "Co tyle metrów jazdy otwiera się zawór."),
    "min_speed_kmh" to ParamText("Smarowanie", "Minimalna prędkość", "Poniżej tej prędkości dawka czeka (np. w korku)."),
    "temp_cold_c" to ParamText("Czas impulsu od temperatury", "Temperatura „zimno”", "Poniżej niej impuls = impuls przy zimnie."),
    "pulse_cold_ms" to ParamText("Czas impulsu od temperatury", "Impuls przy zimnie", "Czas otwarcia zaworu w niskiej temperaturze."),
    "temp_hot_c" to ParamText("Czas impulsu od temperatury", "Temperatura „ciepło”", "Powyżej niej impuls = impuls przy cieple."),
    "pulse_hot_ms" to ParamText("Czas impulsu od temperatury", "Impuls przy cieple", "Czas otwarcia zaworu w wysokiej temperaturze."),
    "pulse_max_ms" to ParamText("Czas impulsu od temperatury", "Impuls maksymalny", "Limit bezpieczeństwa dla każdego otwarcia, także testowego."),
    "speed_poll_ms" to ParamText("OBD", "Okres odczytu prędkości", "Jak często olejarka pyta motocykl o prędkość."),
    "obd_timeout_ms" to ParamText("OBD", "Czas oczekiwania na odpowiedź", "Po tym czasie zapytanie OBD uznaje się za bez odpowiedzi."),
    "temp_period_ms" to ParamText("Temperatura", "Okres pomiaru temperatury", "Jak często mierzona jest temperatura czujnika."),
    "temp_offset_c" to ParamText("Temperatura", "Korekta czujnika", "Dodawana do odczytu wewnętrznego czujnika STM32."),
    "log_level" to ParamText("Inne", "Poziom komunikatów konsoli", "0 błędy, 1 informacje, 2 debug (konsola UART4)."),
)

private val groupOrder = listOf("Smarowanie", "Czas impulsu od temperatury", "OBD", "Temperatura", "Inne")

@Composable
fun ConfigScreen(link: LinkManager) {
    val info by link.link.collectAsState()
    val params by link.params.collectAsState()
    val saved by link.paramsSaved.collectAsState()
    val status by link.status.collectAsState()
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

        val curveParams = listOf("temp_cold_c", "pulse_cold_ms", "temp_hot_c", "pulse_hot_ms", "pulse_max_ms")
            .mapNotNull { byName[it]?.value }
        if (curveParams.size == 5) {
            item {
                PulseCurve(curveParams[0], curveParams[1], curveParams[2], curveParams[3], curveParams[4],
                    currentTemp = status?.temperatureC)
            }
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

/** Wykres czasu impulsu od temperatury, ten sam wzór co w firmware. */
@Composable
private fun PulseCurve(
    tempCold: Int, pulseCold: Int, tempHot: Int, pulseHot: Int, pulseMax: Int, currentTemp: Double?,
) {
    val tMin = minOf(-10, tempCold - 5)
    val tMax = maxOf(50, tempHot + 10)
    val points = (tMin..tMax).map { t -> t to pulseMs(t.toDouble(), tempCold, pulseCold, tempHot, pulseHot, pulseMax) }
    val pMax = (points.maxOf { it.second } * 1.1).coerceAtLeast(100.0)
    val line = MaterialTheme.colorScheme.primary
    val grid = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.25f)
    val labelColor = MaterialTheme.colorScheme.onSurfaceVariant
    val nowPulse = currentTemp?.let { pulseMs(it, tempCold, pulseCold, tempHot, pulseHot, pulseMax) }

    Column(
        Modifier.fillMaxWidth().clip(MaterialTheme.shapes.medium).background(MaterialTheme.colorScheme.surface)
            .padding(12.dp),
    ) {
        Text("Czas impulsu od temperatury", fontWeight = FontWeight.SemiBold)
        Text(
            if (nowPulse != null) "Teraz ${fmt(currentTemp, 1)} °C → ${fmt(nowPulse)} ms"
            else "Bez odczytu temperatury olejarka używa impulsu „zimno”",
            style = MaterialTheme.typography.bodySmall, color = labelColor,
        )
        Spacer(Modifier.height(8.dp))
        Canvas(Modifier.fillMaxWidth().height(160.dp)) {
            val left = 44f
            val bottom = size.height - 22f
            val w = size.width - left - 8f
            val h = bottom - 6f
            fun x(t: Double) = left + ((t - tMin) / (tMax - tMin)).toFloat() * w
            fun y(p: Double) = bottom - (p / pMax).toFloat() * h
            val paint = android.graphics.Paint().apply {
                color = android.graphics.Color.argb(200, 169, 177, 187)
                textSize = 26f
                isAntiAlias = true
            }
            // osie i podpisy
            for (t in (tMin / 10 * 10)..tMax step 10) {
                if (t < tMin) continue
                drawLine(grid, Offset(x(t.toDouble()), 6f), Offset(x(t.toDouble()), bottom))
                drawContext.canvas.nativeCanvas.drawText("$t°", x(t.toDouble()) - 14f, size.height - 2f, paint)
            }
            val step = when { pMax > 4000 -> 1000; pMax > 1500 -> 500; pMax > 600 -> 200; else -> 100 }
            for (p in 0..pMax.toInt() step step) {
                drawLine(grid, Offset(left, y(p.toDouble())), Offset(left + w, y(p.toDouble())))
                drawContext.canvas.nativeCanvas.drawText("$p", 0f, y(p.toDouble()) + 8f, paint)
            }
            val path = Path()
            points.forEachIndexed { i, (t, p) ->
                if (i == 0) path.moveTo(x(t.toDouble()), y(p)) else path.lineTo(x(t.toDouble()), y(p))
            }
            drawPath(path, line, style = Stroke(width = 5f))
            // punkty zimno / ciepło
            drawCircle(Color.White, 7f, Offset(x(tempCold.toDouble()), y(pulseMs(tempCold.toDouble(), tempCold, pulseCold, tempHot, pulseHot, pulseMax))))
            drawCircle(Color.White, 7f, Offset(x(tempHot.toDouble()), y(pulseMs(tempHot.toDouble(), tempCold, pulseCold, tempHot, pulseHot, pulseMax))))
            if (currentTemp != null && nowPulse != null) {
                val cx = x(currentTemp.coerceIn(tMin.toDouble(), tMax.toDouble()))
                drawLine(Good, Offset(cx, 6f), Offset(cx, bottom), strokeWidth = 3f)
                drawCircle(Good, 10f, Offset(cx, y(nowPulse)))
            }
        }
    }
}
