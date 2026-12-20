package pl.kovoiler.app.ui

import java.util.Locale

private val pl = Locale.forLanguageTag("pl-PL")

fun fmt(value: Double?, decimals: Int = 0): String =
    if (value == null) "—" else String.format(pl, "%.${decimals}f", value)

fun fmt(value: Number?): String = value?.toString() ?: "—"

/** Ten sam wzór co oiler_pulse_ms() w firmware: krzywa wykładnicza między dwoma punktami. */
fun pulseMs(
    celsius: Double,
    tempCold: Int, pulseCold: Int, tempHot: Int, pulseHot: Int, pulseMax: Int,
): Double {
    val p = when {
        celsius <= tempCold -> pulseCold.toDouble()
        celsius >= tempHot -> pulseHot.toDouble()
        else -> {
            val fraction = (celsius - tempCold) / (tempHot - tempCold)
            pulseCold * Math.pow(pulseHot.toDouble() / pulseCold, fraction)
        }
    }
    return p.coerceIn(1.0, pulseMax.toDouble())
}

fun formatDuration(ms: Long?): String {
    if (ms == null) return "—"
    val s = ms / 1000
    val h = s / 3600
    val m = (s % 3600) / 60
    return if (h > 0) "${h} h ${m} min" else "${m} min ${s % 60} s"
}
