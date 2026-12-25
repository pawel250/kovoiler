package pl.kovoiler.app.ui

import java.util.Locale

private val pl = Locale.forLanguageTag("pl-PL")

fun fmt(value: Double?, decimals: Int = 0): String =
    if (value == null) "—" else String.format(pl, "%.${decimals}f", value)

fun fmt(value: Number?): String = value?.toString() ?: "—"

/** Ten sam wzór co oiler_dose_distance_m() w firmware: jeden impuls pompki co tyle metrów. */
fun doseDistanceM(pumpMlPer1000Pulses: Int, oilMlPer1000Km: Int): Int =
    (pumpMlPer1000Pulses * 1000 + oilMlPer1000Km / 2) / oilMlPer1000Km

fun formatDuration(ms: Long?): String {
    if (ms == null) return "—"
    val s = ms / 1000
    val h = s / 3600
    val m = (s % 3600) / 60
    return if (h > 0) "${h} h ${m} min" else "${m} min ${s % 60} s"
}
