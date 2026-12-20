package pl.kovoiler.app.link

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothSocket
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.util.UUID

/** Klasyczny Bluetooth SPP (RFCOMM) do modułu BM77. */
@SuppressLint("MissingPermission")
class BtTransport(private val socket: BluetoothSocket) {
    private val input: InputStream = socket.inputStream
    private val output: OutputStream = socket.outputStream
    private val pending = StringBuilder()

    /** Blokuje do nadejścia danych; zwraca pełne linie (bez CR/LF). Rzuca IOException po rozłączeniu. */
    fun readLines(): List<String> {
        val buffer = ByteArray(512)
        val n = input.read(buffer)
        if (n < 0) throw IOException("Połączenie zamknięte")
        val lines = mutableListOf<String>()
        for (i in 0 until n) {
            when (val c = (buffer[i].toInt() and 0xFF).toChar()) {
                '\n', '\r' -> if (pending.isNotEmpty()) {
                    lines += pending.toString()
                    pending.setLength(0)
                }
                else -> if (pending.length < 1024) pending.append(c)
            }
        }
        return lines
    }

    @Synchronized
    fun writeLine(line: String) {
        output.write((line + "\n").toByteArray(Charsets.US_ASCII))
        output.flush()
    }

    fun close() {
        try { socket.close() } catch (_: IOException) { }
    }

    companion object {
        val SPP_UUID: UUID = UUID.fromString("00001101-0000-1000-8000-00805F9B34FB")

        /**
         * Kilka sposobów otwarcia gniazda: standardowy, "insecure" i kanał 1 przez refleksję
         * (część modułów SPP nie ogłasza poprawnie usługi w SDP).
         */
        fun connect(device: BluetoothDevice): BtTransport {
            var lastError: IOException? = null
            val attempts: List<() -> BluetoothSocket> = listOf(
                { device.createRfcommSocketToServiceRecord(SPP_UUID) },
                { device.createInsecureRfcommSocketToServiceRecord(SPP_UUID) },
                {
                    val m = device.javaClass.getMethod("createRfcommSocket", Int::class.javaPrimitiveType)
                    m.invoke(device, 1) as BluetoothSocket
                },
            )
            for (create in attempts) {
                val socket = try { create() } catch (e: Exception) { continue }
                try {
                    socket.connect()
                    return BtTransport(socket)
                } catch (e: IOException) {
                    lastError = e
                    try { socket.close() } catch (_: IOException) { }
                }
            }
            throw lastError ?: IOException("Nie udało się otworzyć gniazda SPP")
        }
    }
}
