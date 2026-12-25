package pl.kovoiler.app.link

/**
 * Protokół tekstowy olejarki (firmware: Core/Src/app_link.c).
 * Jedna linia = jedna wiadomość. Telefon wysyła polecenia zakończone "\n",
 * olejarka odpowiada liniami zakończonymi "\r\n".
 */
object Protocol {
    const val VERSION = 2

    // Polecenia wysyłane do olejarki
    const val HELLO = "HELLO"
    const val PARAMS = "PARAMS"
    const val STATUS = "STATUS"
    const val SAVE = "SAVE"
    const val DEFAULTS = "DEFAULTS"
    const val OBD_STOP = "OBD STOP"

    fun set(name: String, value: Int) = "SET $name $value"
    fun pump(strokes: Int) = "PUMP $strokes"
    const val PUMP_STOP = "PUMP STOP"
    const val PUMP_MAX_STROKES = 250   // VALVE_MAX_SERIES w firmware
    fun simSpeed(kmh: Int?) = "SIM SPEED ${kmh ?: "OFF"}"
    fun simTemp(celsius: Int?) = "SIM TEMP ${celsius ?: "OFF"}"
    const val SIM_OFF = "SIM OFF"

    /** PIDy szesnastkowo po przecinku; periodMs 0 = jednorazowo. */
    fun obd(pids: Collection<Int>, periodMs: Int): String =
        "OBD ${pids.joinToString(",") { "%02X".format(it) }} $periodMs"

    fun parse(rawLine: String): Message? {
        val line = rawLine.trim()
        if (line.isEmpty()) return null
        val parts = line.split(' ', '\t').filter { it.isNotEmpty() }
        return when (parts[0]) {
            "HELLO" -> Message.Hello(
                protocol = parts.getOrNull(2)?.toIntOrNull() ?: 0,
                build = parts.drop(3).joinToString(" "),
            )
            "PRM" -> parseParam(parts)
            "END" -> if (parts.getOrNull(1) == "PARAMS") Message.ParamsEnd(parts.getOrNull(2) == "1") else Message.Other(line)
            "STA" -> Message.Status(parseStatus(parts.drop(1)))
            "PID" -> parsePid(parts) ?: Message.Other(line)
            "OK" -> Message.Ok(parts.getOrNull(1) ?: "", parts.drop(2))
            "ERR" -> Message.Err(parts.getOrNull(1) ?: "", parts.drop(2).joinToString(" "))
            else -> Message.Other(line)
        }
    }

    private fun parseParam(parts: List<String>): Message? {
        if (parts.size < 7) return Message.Other(parts.joinToString(" "))
        val value = parts[2].toIntOrNull() ?: return null
        val min = parts[3].toIntOrNull() ?: return null
        val max = parts[4].toIntOrNull() ?: return null
        val def = parts[5].toIntOrNull() ?: return null
        val unit = parts[6].let { if (it == "-") "" else it }
        return Message.Param(ConfigParam(parts[1], value, min, max, def, unit))
    }

    /** "klucz=wartość" -> mapa tekstów; "-" oznacza brak odczytu. */
    fun parseStatus(fields: List<String>): Map<String, String> =
        fields.mapNotNull { field ->
            val eq = field.indexOf('=')
            if (eq <= 0) null else field.substring(0, eq) to field.substring(eq + 1)
        }.toMap()

    private fun parsePid(parts: List<String>): Message.Pid? {
        val pid = parts.getOrNull(1)?.toIntOrNull(16) ?: return null
        return when (parts.getOrNull(2)) {
            null -> null
            "NR" -> Message.Pid(pid, PidResult.NoResponse)
            "NEG" -> Message.Pid(pid, PidResult.Refused(parts.getOrNull(3)?.toIntOrNull(16) ?: 0))
            else -> {
                val bytes = parts.drop(2).map { it.toIntOrNull(16) ?: return null }
                Message.Pid(pid, PidResult.Data(bytes))
            }
        }
    }
}

data class ConfigParam(
    val name: String,
    val value: Int,
    val min: Int,
    val max: Int,
    val default: Int,
    val unit: String,
)

sealed interface PidResult {
    data class Data(val bytes: List<Int>) : PidResult
    data object NoResponse : PidResult
    data class Refused(val reason: Int) : PidResult
}

sealed interface Message {
    data class Hello(val protocol: Int, val build: String) : Message
    data class Param(val param: ConfigParam) : Message
    data class ParamsEnd(val saved: Boolean) : Message
    data class Status(val fields: Map<String, String>) : Message
    data class Pid(val pid: Int, val result: PidResult) : Message
    data class Ok(val command: String, val args: List<String>) : Message
    data class Err(val command: String, val text: String) : Message
    data class Other(val line: String) : Message
}

/** Odczyt linii STATUS w wygodnej postaci. Null = brak odczytu. */
data class OilerStatus(
    val uptimeMs: Long? = null,
    val speedKmh: Int? = null,
    val speedAgeMs: Long? = null,
    val speedSimulated: Boolean = false,
    val temperatureC: Double? = null,
    val temperatureSimulated: Boolean = false,
    val batteryV: Double? = null,
    val odometerKm: Long? = null,
    val distanceM: Int? = null,
    val doseDistanceM: Int? = null,
    val counting: Boolean = false,
    val doses: Int? = null,
    val pulseMs: Int? = null,
    val pumpOn: Boolean = false,
    val pumpStrokes: Int? = null,
    val seriesLeft: Int? = null,
    val oilUsedMl: Double? = null,
    val obdRequests: Long? = null,
    val obdResponses: Long? = null,
    val obdTimeouts: Long? = null,
    val can: String = "",
    val configSaved: Boolean = true,
) {
    val metersToDose: Int? get() = if (distanceM != null && doseDistanceM != null) (doseDistanceM - distanceM).coerceAtLeast(0) else null

    companion object {
        fun from(fields: Map<String, String>): OilerStatus {
            val f = fields.mapValues { it.value.toLongOrNull() }
            return OilerStatus(
                uptimeMs = f["t"],
                speedKmh = f["spd"]?.toInt(),
                speedAgeMs = f["spd_age"],
                speedSimulated = f["spd_sim"] == 1L,
                temperatureC = f["tmp"]?.let { it / 10.0 },
                temperatureSimulated = f["tmp_sim"] == 1L,
                batteryV = f["bat"]?.let { it / 10.0 },
                odometerKm = f["odo"],
                distanceM = f["dist"]?.toInt(),
                doseDistanceM = f["dose"]?.toInt(),
                counting = f["run"] == 1L,
                doses = f["doses"]?.toInt(),
                pulseMs = f["pulse"]?.toInt(),
                pumpOn = f["valve"] == 1L,
                pumpStrokes = f["pulses"]?.toInt(),
                seriesLeft = f["left"]?.toInt(),
                oilUsedMl = f["oil"]?.let { it / 1000.0 },
                obdRequests = f["obd_req"],
                obdResponses = f["obd_resp"],
                obdTimeouts = f["obd_to"],
                can = fields["can"] ?: "",
                configSaved = f["saved"] != 0L,
            )
        }
    }
}
