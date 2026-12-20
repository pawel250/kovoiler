package pl.kovoiler.app

import android.content.Context
import android.content.SharedPreferences

/** Ustawienia aplikacji zapisywane w telefonie (nie w olejarce). */
class Prefs(context: Context) {
    private val sp: SharedPreferences = context.getSharedPreferences("kovoiler", Context.MODE_PRIVATE)

    var deviceAddress: String?
        get() = sp.getString("device", null)
        set(v) = sp.edit().putString("device", v).apply()

    var deviceName: String?
        get() = sp.getString("device_name", null)
        set(v) = sp.edit().putString("device_name", v).apply()

    var selectedPids: List<Int>
        get() = sp.getString("pids", null)?.split(',')?.mapNotNull { it.toIntOrNull(16) }
            ?: pl.kovoiler.app.obd.ObdPids.defaultSelection
        set(v) = sp.edit().putString("pids", v.joinToString(",") { "%02X".format(it) }).apply()

    var obdPeriodMs: Int
        get() = sp.getInt("obd_period", 1000)
        set(v) = sp.edit().putInt("obd_period", v).apply()

    var supportedPids: Set<Int>
        get() = sp.getString("supported", "")!!.split(',').mapNotNull { it.toIntOrNull(16) }.toSet()
        set(v) = sp.edit().putString("supported", v.sorted().joinToString(",") { "%02X".format(it) }).apply()

    var autoReconnect: Boolean
        get() = sp.getBoolean("auto_reconnect", true)
        set(v) = sp.edit().putBoolean("auto_reconnect", v).apply()

    var keepScreenOn: Boolean
        get() = sp.getBoolean("keep_screen_on", true)
        set(v) = sp.edit().putBoolean("keep_screen_on", v).apply()

    var csvLogging: Boolean
        get() = sp.getBoolean("csv", false)
        set(v) = sp.edit().putBoolean("csv", v).apply()
}
