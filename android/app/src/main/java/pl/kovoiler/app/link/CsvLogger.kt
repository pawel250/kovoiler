package pl.kovoiler.app.link

import android.content.Context
import pl.kovoiler.app.obd.ObdPids
import java.io.File
import java.io.FileWriter
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Zapis przejazdu do CSV: jeden wiersz na każdą linię STATUS (co sekundę). */
class CsvLogger(private val context: Context) {
    private var writer: FileWriter? = null
    private var rows = 0

    val isOpen: Boolean get() = writer != null

    private fun dir(): File? = context.getExternalFilesDir(null)?.let { File(it, "logs") }?.apply { mkdirs() }

    fun open(pids: List<Int>): File? {
        close()
        val d = dir() ?: return null
        val stamp = SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date())
        val file = File(d, "kovoiler_$stamp.csv")
        return try {
            writer = FileWriter(file).also { w ->
                val header = listOf(
                    "czas", "uptime_ms", "predkosc_kmh", "temp_olejarki_C", "akumulator_V", "przebieg_km",
                    "m_od_dawki", "dawki", "ostatni_impuls_ms", "impuls_teraz_ms", "zawor",
                ) + pids.map { "PID%02X_%s".format(it, ObdPids.info(it).unit.replace("/", "_")) }
                w.write(header.joinToString(";") + "\n")
            }
            rows = 0
            file
        } catch (e: Exception) {
            writer = null
            null
        }
    }

    fun write(s: OilerStatus, pids: List<Int>, values: Map<Int, PidValue>) {
        val w = writer ?: return
        val time = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date())
        val now = System.currentTimeMillis()
        val cells = listOf(
            time, s.uptimeMs, s.speedKmh, s.temperatureC, s.batteryV, s.odometerKm,
            s.distanceM, s.doses, s.lastPulseMs, s.pulseNowMs, if (s.valveOpen) 1 else 0,
        ).map { it?.toString() ?: "" } + pids.map { pid ->
            val v = values[pid]
            val r = v?.result
            if (v == null || now - v.timeMs > 5000 || r !is PidResult.Data) "" else {
                val info = ObdPids.info(pid)
                info.decode(r.bytes)?.let { info.format(it) } ?: ""
            }
        }
        try {
            w.write(cells.joinToString(";") + "\n")
            if (++rows % 10 == 0) w.flush()
        } catch (_: Exception) {
            close()
        }
    }

    fun close() {
        try { writer?.close() } catch (_: Exception) { }
        writer = null
    }

    fun files(): List<File> = dir()?.listFiles { f -> f.name.endsWith(".csv") }
        ?.sortedByDescending { it.lastModified() } ?: emptyList()
}
