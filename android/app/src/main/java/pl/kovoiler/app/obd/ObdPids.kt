package pl.kovoiler.app.obd

import java.util.Locale

/** Opis jednego PID-u usługi 01 (bieżące dane) i jego dekoder. */
data class PidInfo(
    val pid: Int,
    val name: String,
    val shortName: String,
    val unit: String,
    val decimals: Int,
    val decode: (List<Int>) -> Double?,
) {
    fun format(value: Double): String = String.format(Locale.US, "%.${decimals}f", value)
}

object ObdPids {
    private fun a(b: List<Int>) = b.getOrNull(0)
    private fun ab(b: List<Int>) = if (b.size >= 2) b[0] * 256 + b[1] else null

    private fun temp(b: List<Int>) = a(b)?.let { it - 40.0 }
    private fun percent(b: List<Int>) = a(b)?.let { it * 100.0 / 255.0 }
    private fun trim(b: List<Int>) = a(b)?.let { (it - 128) * 100.0 / 128.0 }
    private fun o2Voltage(b: List<Int>) = a(b)?.let { it / 200.0 }
    private fun wideLambda(b: List<Int>) = ab(b)?.let { it * 2.0 / 65536.0 }

    val all: List<PidInfo> = listOf(
        PidInfo(0x04, "Obciążenie silnika (obliczone)", "Obciążenie", "%", 0, ::percent),
        PidInfo(0x05, "Temperatura cieczy chłodzącej", "Temp. cieczy", "°C", 0, ::temp),
        PidInfo(0x06, "Krótkoterminowa korekta paliwa, bank 1", "STFT", "%", 1, ::trim),
        PidInfo(0x07, "Długoterminowa korekta paliwa, bank 1", "LTFT", "%", 1, ::trim),
        PidInfo(0x0A, "Ciśnienie paliwa", "Ciśn. paliwa", "kPa", 0) { b -> a(b)?.let { it * 3.0 } },
        PidInfo(0x0B, "Ciśnienie w kolektorze ssącym (MAP)", "MAP", "kPa", 0) { b -> a(b)?.toDouble() },
        PidInfo(0x0C, "Obroty silnika", "Obroty", "rpm", 0) { b -> ab(b)?.let { it / 4.0 } },
        PidInfo(0x0D, "Prędkość pojazdu", "Prędkość OBD", "km/h", 0) { b -> a(b)?.toDouble() },
        PidInfo(0x0E, "Kąt wyprzedzenia zapłonu", "Zapłon", "°", 1) { b -> a(b)?.let { it / 2.0 - 64.0 } },
        PidInfo(0x0F, "Temperatura powietrza dolotowego", "Temp. dolotu", "°C", 0, ::temp),
        PidInfo(0x10, "Przepływ powietrza (MAF)", "MAF", "g/s", 2) { b -> ab(b)?.let { it / 100.0 } },
        PidInfo(0x11, "Położenie przepustnicy", "Przepustnica", "%", 0, ::percent),
        PidInfo(0x14, "Sonda lambda 1 (napięcie)", "Sonda 1", "V", 3, ::o2Voltage),
        PidInfo(0x15, "Sonda lambda 2 (napięcie)", "Sonda 2", "V", 3, ::o2Voltage),
        PidInfo(0x1F, "Czas od uruchomienia silnika", "Czas pracy", "s", 0) { b -> ab(b)?.toDouble() },
        PidInfo(0x21, "Dystans z zapaloną kontrolką MIL", "Dystans MIL", "km", 0) { b -> ab(b)?.toDouble() },
        PidInfo(0x23, "Ciśnienie na listwie paliwowej", "Ciśn. listwy", "kPa", 0) { b -> ab(b)?.let { it * 10.0 } },
        PidInfo(0x24, "Sonda szerokopasmowa 1 (lambda)", "Lambda 1", "λ", 3, ::wideLambda),
        PidInfo(0x2F, "Poziom paliwa", "Paliwo", "%", 0, ::percent),
        PidInfo(0x31, "Dystans od skasowania błędów", "Dystans od kas.", "km", 0) { b -> ab(b)?.toDouble() },
        PidInfo(0x33, "Ciśnienie atmosferyczne", "Ciśn. atm.", "kPa", 0) { b -> a(b)?.toDouble() },
        PidInfo(0x42, "Napięcie modułu sterującego", "Napięcie ECU", "V", 2) { b -> ab(b)?.let { it / 1000.0 } },
        PidInfo(0x43, "Obciążenie bezwzględne", "Obc. bezwzgl.", "%", 0) { b -> ab(b)?.let { it * 100.0 / 255.0 } },
        PidInfo(0x44, "Zadana lambda", "Lambda zad.", "λ", 3, ::wideLambda),
        PidInfo(0x45, "Względne położenie przepustnicy", "Przep. wzgl.", "%", 0, ::percent),
        PidInfo(0x46, "Temperatura otoczenia", "Temp. otocz.", "°C", 0, ::temp),
        PidInfo(0x47, "Bezwzględne położenie przepustnicy B", "Przep. B", "%", 0, ::percent),
        PidInfo(0x49, "Położenie pedału/manetki D", "Manetka", "%", 0, ::percent),
        PidInfo(0x4C, "Zadane położenie przepustnicy", "Przep. zad.", "%", 0, ::percent),
        PidInfo(0x5C, "Temperatura oleju silnikowego", "Temp. oleju", "°C", 0, ::temp),
        PidInfo(0x5E, "Zużycie paliwa", "Spalanie", "l/h", 1) { b -> ab(b)?.let { it / 20.0 } },
    )

    private val byPid = all.associateBy { it.pid }

    fun info(pid: Int): PidInfo = byPid[pid] ?: PidInfo(
        pid, "PID %02X".format(pid), "PID %02X".format(pid), "", 0,
    ) { b -> b.firstOrNull()?.toDouble() }

    /** PIDy pytane, żeby poznać listę obsługiwanych (mapy bitowe 01-20, 21-40, 41-60). */
    val supportMaps = listOf(0x00, 0x20, 0x40)

    /** Mapa bitowa z odpowiedzi na PID 00/20/40: bit 7 bajtu A = PID+1 ... bit 0 bajtu D = PID+32. */
    fun decodeSupport(mapPid: Int, bytes: List<Int>): Set<Int> {
        if (bytes.size < 4) return emptySet()
        val result = mutableSetOf<Int>()
        for (bit in 0 until 32) {
            if (bytes[bit / 8] and (0x80 shr (bit % 8)) != 0) {
                result += mapPid + bit + 1
            }
        }
        return result
    }

    /** Domyślny zestaw na start, zanim użytkownik coś wybierze. */
    val defaultSelection = listOf(0x0C, 0x05, 0x11, 0x04)
}
