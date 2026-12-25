package pl.kovoiler.app.link

import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.Intent
import androidx.core.content.ContextCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.currentCoroutineContext
import pl.kovoiler.app.Prefs
import pl.kovoiler.app.obd.ObdPids
import java.io.IOException

enum class LinkState { Disconnected, Connecting, Connected, Reconnecting }

data class LinkInfo(
    val state: LinkState = LinkState.Disconnected,
    val deviceName: String? = null,
    val error: String? = null,
    val firmware: String? = null,
    val protocolMismatch: Boolean = false,
)

data class PidValue(val result: PidResult, val timeMs: Long)

data class TerminalLine(val outgoing: Boolean, val text: String, val timeMs: Long)

/**
 * Jedno połączenie z olejarką na całą aplikację: łączenie, ponowne łączenie,
 * odczyt linii protokołu i stan widoczny dla ekranów.
 */
@SuppressLint("MissingPermission")
class LinkManager(private val context: Context, val prefs: Prefs) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    private val _link = MutableStateFlow(LinkInfo(deviceName = prefs.deviceName))
    val link: StateFlow<LinkInfo> = _link.asStateFlow()

    private val _params = MutableStateFlow<List<ConfigParam>>(emptyList())
    val params: StateFlow<List<ConfigParam>> = _params.asStateFlow()

    private val _paramsSaved = MutableStateFlow(true)
    val paramsSaved: StateFlow<Boolean> = _paramsSaved.asStateFlow()

    private val _status = MutableStateFlow<OilerStatus?>(null)
    val status: StateFlow<OilerStatus?> = _status.asStateFlow()

    private val _pidValues = MutableStateFlow<Map<Int, PidValue>>(emptyMap())
    val pidValues: StateFlow<Map<Int, PidValue>> = _pidValues.asStateFlow()

    private val _selectedPids = MutableStateFlow(prefs.selectedPids)
    val selectedPids: StateFlow<List<Int>> = _selectedPids.asStateFlow()

    private val _obdPeriodMs = MutableStateFlow(prefs.obdPeriodMs)
    val obdPeriodMs: StateFlow<Int> = _obdPeriodMs.asStateFlow()

    private val _supported = MutableStateFlow(prefs.supportedPids)
    val supported: StateFlow<Set<Int>> = _supported.asStateFlow()

    private val _discovering = MutableStateFlow(false)
    val discovering: StateFlow<Boolean> = _discovering.asStateFlow()

    private val _terminal = MutableStateFlow<List<TerminalLine>>(emptyList())
    val terminal: StateFlow<List<TerminalLine>> = _terminal.asStateFlow()

    private val _events = MutableSharedFlow<String>(extraBufferCapacity = 16)
    val events: SharedFlow<String> = _events

    private val _csvFile = MutableStateFlow<String?>(null)
    val csvFile: StateFlow<String?> = _csvFile.asStateFlow()

    private var transport: BtTransport? = null
    private var connectionJob: Job? = null
    private var pollJob: Job? = null
    private var discoveryJob: Job? = null
    private val incomingParams = mutableListOf<ConfigParam>()
    private val discoveryAnswers = mutableMapOf<Int, PidResult>()
    private val csv = CsvLogger(context)

    val isConnected: Boolean get() = _link.value.state == LinkState.Connected

    fun pairedDevices(): List<Pair<String, String>> {
        val adapter = context.getSystemService(BluetoothManager::class.java)?.adapter ?: return emptyList()
        return try {
            adapter.bondedDevices.map { (it.name ?: it.address) to it.address }.sortedBy { it.first }
        } catch (e: SecurityException) {
            emptyList()
        }
    }

    fun bluetoothEnabled(): Boolean =
        context.getSystemService(BluetoothManager::class.java)?.adapter?.isEnabled == true

    fun connect(address: String, name: String) {
        prefs.deviceAddress = address
        prefs.deviceName = name
        disconnectInternal()
        _link.value = LinkInfo(LinkState.Connecting, name)
        ContextCompat.startForegroundService(context, Intent(context, LinkService::class.java))
        connectionJob = scope.launch { connectionLoop(address, name) }
    }

    fun disconnect() {
        disconnectInternal()
        _link.update { it.copy(state = LinkState.Disconnected, error = null) }
        context.stopService(Intent(context, LinkService::class.java))
    }

    private fun disconnectInternal() {
        connectionJob?.cancel()
        connectionJob = null
        pollJob?.cancel()
        transport?.let { t -> scope.launch { try { t.writeLine(Protocol.OBD_STOP) } catch (_: Exception) { }; t.close() } }
        transport = null
        csv.close()
        _csvFile.value = null
    }

    private suspend fun connectionLoop(address: String, name: String) {
        val adapter = context.getSystemService(BluetoothManager::class.java)?.adapter
        var attempt = 0
        while (currentCoroutineContext().isActive) {
            attempt++
            var t: BtTransport? = null
            try {
                if (adapter == null || !adapter.isEnabled) throw IOException("Bluetooth jest wyłączony")
                val device = adapter.getRemoteDevice(address)
                // cancelDiscovery() wymaga BLUETOOTH_SCAN na Androidzie 12+; aplikacja nie skanuje,
                // więc wołamy je tylko na starszych wersjach (tam wystarcza BLUETOOTH_ADMIN).
                if (android.os.Build.VERSION.SDK_INT < android.os.Build.VERSION_CODES.S) {
                    try { adapter.cancelDiscovery() } catch (_: SecurityException) { }
                }
                t = BtTransport.connect(device)
                if (!currentCoroutineContext().isActive) {
                    t.close()
                    return
                }
                transport = t
                attempt = 0
                _link.value = LinkInfo(LinkState.Connected, name)
                onConnected()
                while (true) {
                    for (line in t.readLines()) handleLine(line)
                }
            } catch (e: Exception) {
                t?.close()
                if (!currentCoroutineContext().isActive) return   // rozłączono celowo
                if (transport === t) transport = null
                pollJob?.cancel()
                csv.close()
                _csvFile.value = null
                val message = e.message ?: e.javaClass.simpleName
                if (!prefs.autoReconnect) {
                    _link.value = LinkInfo(LinkState.Disconnected, name, error = message)
                    context.stopService(Intent(context, LinkService::class.java))
                    return
                }
                _link.value = LinkInfo(LinkState.Reconnecting, name, error = message)
                delay(if (attempt < 5) 3000L else 10000L)
            }
        }
    }

    private fun onConnected() {
        send(Protocol.HELLO)
        send(Protocol.PARAMS)
        startObdStream()
        pollJob?.cancel()
        // STATUS co sekundę: odczyt stanu i zarazem sygnał "aplikacja żyje" dla firmware
        pollJob = scope.launch {
            while (isActive) {
                send(Protocol.STATUS, log = false)
                delay(1000)
            }
        }
    }

    fun send(line: String, log: Boolean = true) {
        val t = transport ?: run {
            if (log) _events.tryEmit("Brak połączenia z olejarką")
            return
        }
        if (log) addTerminal(TerminalLine(true, line, System.currentTimeMillis()))
        scope.launch {
            try {
                t.writeLine(line)
            } catch (e: IOException) {
                t.close()   // pętla odczytu zauważy zerwanie i połączy ponownie
            }
        }
    }

    private fun addTerminal(line: TerminalLine) {
        _terminal.update { (it + line).takeLast(300) }
    }

    private fun handleLine(line: String) {
        val msg = Protocol.parse(line) ?: return
        if (msg !is Message.Status && !(msg is Message.Pid && !_discovering.value)) {
            addTerminal(TerminalLine(false, line, System.currentTimeMillis()))
        }
        when (msg) {
            is Message.Hello -> _link.update {
                it.copy(firmware = msg.build, protocolMismatch = msg.protocol != Protocol.VERSION)
            }
            is Message.Param -> incomingParams += msg.param
            is Message.ParamsEnd -> {
                _params.value = incomingParams.toList()
                incomingParams.clear()
                _paramsSaved.value = msg.saved
            }
            is Message.Status -> {
                val s = OilerStatus.from(msg.fields)
                _status.value = s
                _paramsSaved.value = s.configSaved
                logCsv(s)
            }
            is Message.Pid -> {
                if (_discovering.value && msg.pid in ObdPids.supportMaps) {
                    discoveryAnswers[msg.pid] = msg.result
                    if (discoveryAnswers.keys.containsAll(ObdPids.supportMaps)) finishDiscovery()
                } else {
                    _pidValues.update { it + (msg.pid to PidValue(msg.result, System.currentTimeMillis())) }
                }
            }
            is Message.Ok -> when (msg.command) {
                "SET" -> {
                    val name = msg.args.getOrNull(0)
                    val value = msg.args.getOrNull(1)?.toIntOrNull()
                    if (name != null && value != null) {
                        _params.update { list -> list.map { if (it.name == name) it.copy(value = value) else it } }
                        _paramsSaved.value = false
                    }
                }
                "SAVE" -> {
                    _paramsSaved.value = true
                    _events.tryEmit("Zapisano w pamięci olejarki")
                }
                "DEFAULTS" -> {
                    send(Protocol.PARAMS, log = false)
                    _events.tryEmit("Przywrócono wartości domyślne (niezapisane)")
                }
                "PUMP" -> _events.tryEmit(
                    if (msg.args.firstOrNull() == "STOP") "Pompka zatrzymana"
                    else "Pompka: impulsy ${msg.args.firstOrNull()}"
                )
                else -> {}
            }
            is Message.Err -> _events.tryEmit("Błąd ${msg.command}: ${msg.text}")
            is Message.Other -> {}
        }
    }

    // ---- OBD ----

    fun setSelectedPids(pids: List<Int>) {
        _selectedPids.value = pids
        prefs.selectedPids = pids
        csv.close()
        _csvFile.value = null
        _pidValues.update { m -> m.filterKeys { it in pids } }
        if (isConnected) startObdStream()
    }

    fun setObdPeriod(ms: Int) {
        _obdPeriodMs.value = ms
        prefs.obdPeriodMs = ms
        if (isConnected) startObdStream()
    }

    private fun startObdStream() {
        val pids = _selectedPids.value.take(16)
        if (pids.isEmpty()) send(Protocol.OBD_STOP, log = false)
        else send(Protocol.obd(pids, _obdPeriodMs.value), log = false)
    }

    /** Pyta o PIDy 00/20/40 (mapy obsługiwanych PID-ów), potem wznawia odczyt cykliczny. */
    fun discoverSupported() {
        if (!isConnected) {
            _events.tryEmit("Brak połączenia z olejarką")
            return
        }
        discoveryAnswers.clear()
        _discovering.value = true
        send(Protocol.obd(ObdPids.supportMaps, 0))
        discoveryJob?.cancel()
        discoveryJob = scope.launch {
            delay(8000)
            if (_discovering.value) finishDiscovery()
        }
    }

    private fun finishDiscovery() {
        _discovering.value = false
        discoveryJob?.cancel()
        val found = discoveryAnswers.flatMap { (pid, r) ->
            if (r is PidResult.Data) ObdPids.decodeSupport(pid, r.bytes) else emptySet()
        }.filter { it % 0x20 != 0 }.toSet()
        if (found.isEmpty()) {
            _events.tryEmit("Motocykl nie podał listy obsługiwanych PID-ów")
        } else {
            _supported.value = found
            prefs.supportedPids = found
            _events.tryEmit("Motocykl obsługuje ${found.size} PID-ów")
        }
        startObdStream()
    }

    // ---- CSV ----

    fun setCsvLogging(on: Boolean) {
        prefs.csvLogging = on
        if (!on) {
            csv.close()
            _csvFile.value = null
        }
    }

    private fun logCsv(s: OilerStatus) {
        if (!prefs.csvLogging) return
        val pids = _selectedPids.value
        if (!csv.isOpen) {
            _csvFile.value = csv.open(pids)?.name
        }
        csv.write(s, pids, _pidValues.value)
    }

    fun lastCsvFiles() = csv.files()
}
