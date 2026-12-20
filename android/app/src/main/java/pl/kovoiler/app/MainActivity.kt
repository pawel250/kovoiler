package pl.kovoiler.app

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.foundation.background
import androidx.core.content.ContextCompat
import pl.kovoiler.app.link.LinkManager
import pl.kovoiler.app.link.LinkState
import pl.kovoiler.app.ui.Amber
import pl.kovoiler.app.ui.Bad
import pl.kovoiler.app.ui.ConfigScreen
import pl.kovoiler.app.ui.DriveScreen
import pl.kovoiler.app.ui.Good
import pl.kovoiler.app.ui.KovoilerTheme
import pl.kovoiler.app.ui.ServiceScreen
import pl.kovoiler.app.ui.Warn

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val link = (application as KovoilerApp).link
        setContent {
            KovoilerTheme {
                Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
                    App(link, onKeepScreenOn = ::setKeepScreenOn)
                }
            }
        }
    }

    private fun setKeepScreenOn(on: Boolean) {
        if (on) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }
}

private fun requiredPermissions(): Array<String> = buildList {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) add(Manifest.permission.BLUETOOTH_CONNECT)
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) add(Manifest.permission.POST_NOTIFICATIONS)
}.toTypedArray()

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun App(link: LinkManager, onKeepScreenOn: (Boolean) -> Unit) {
    val context = androidx.compose.ui.platform.LocalContext.current
    val info by link.link.collectAsState()
    var tab by rememberSaveable { mutableIntStateOf(0) }
    var showPicker by remember { mutableStateOf(false) }
    var keepScreenOn by remember { mutableStateOf(link.prefs.keepScreenOn) }
    val snackbar = remember { SnackbarHostState() }

    LaunchedEffect(Unit) { link.events.collect { snackbar.showSnackbar(it) } }
    LaunchedEffect(keepScreenOn, info.state) {
        onKeepScreenOn(keepScreenOn && info.state != LinkState.Disconnected)
    }

    val permissionLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { result ->
        val btOk = Build.VERSION.SDK_INT < Build.VERSION_CODES.S ||
            result[Manifest.permission.BLUETOOTH_CONNECT] == true
        if (btOk) showPicker = true
    }

    fun startConnect() {
        val missing = requiredPermissions().filter {
            ContextCompat.checkSelfPermission(context, it) != PackageManager.PERMISSION_GRANTED
        }
        if (missing.isNotEmpty()) permissionLauncher.launch(missing.toTypedArray())
        else showPicker = true
    }

    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text("Kovoiler", fontWeight = FontWeight.Bold) },
                colors = TopAppBarDefaults.topAppBarColors(containerColor = MaterialTheme.colorScheme.background),
                actions = { ConnectionChip(info.state, info.deviceName) {
                    if (info.state == LinkState.Disconnected) startConnect() else link.disconnect()
                } },
            )
        },
        bottomBar = {
            NavigationBar {
                NavigationBarItem(tab == 0, { tab = 0 }, { Icon(Icons.Filled.Home, null) }, label = { Text("Jazda") })
                NavigationBarItem(tab == 1, { tab = 1 }, { Icon(Icons.Filled.Settings, null) }, label = { Text("Konfiguracja") })
                NavigationBarItem(tab == 2, { tab = 2 }, { Icon(Icons.Filled.Build, null) }, label = { Text("Serwis") })
            }
        },
        snackbarHost = { SnackbarHost(snackbar) },
    ) { padding ->
        Column(Modifier.padding(padding).fillMaxSize()) {
            if (info.protocolMismatch) {
                Text(
                    "Wersja protokołu w olejarce nie pasuje do aplikacji – zaktualizuj firmware lub aplikację.",
                    color = Bad, modifier = Modifier.padding(12.dp),
                )
            }
            if (info.state == LinkState.Reconnecting && info.error != null) {
                Text(
                    "Ponowne łączenie: ${info.error}",
                    color = Warn, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
                )
            }
            if (info.state == LinkState.Disconnected && info.error != null) {
                Text(
                    "Rozłączono: ${info.error}",
                    color = Bad, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
                )
            }
            Box(Modifier.weight(1f)) {
                when (tab) {
                    0 -> DriveScreen(link, onConnect = ::startConnect)
                    1 -> ConfigScreen(link)
                    else -> ServiceScreen(link, keepScreenOn) {
                        keepScreenOn = it
                        link.prefs.keepScreenOn = it
                    }
                }
            }
        }
    }

    if (showPicker) {
        DevicePicker(
            link = link,
            onPick = { name, address ->
                showPicker = false
                link.connect(address, name)
            },
            onOpenSettings = {
                showPicker = false
                context.startActivity(Intent(Settings.ACTION_BLUETOOTH_SETTINGS))
            },
            onDismiss = { showPicker = false },
        )
    }
}

@Composable
private fun ConnectionChip(state: LinkState, name: String?, onClick: () -> Unit) {
    val (color, text) = when (state) {
        LinkState.Connected -> Good to (name ?: "Połączono")
        LinkState.Connecting -> Amber to "Łączenie…"
        LinkState.Reconnecting -> Warn to "Ponawiam…"
        LinkState.Disconnected -> Color.Gray to "Połącz"
    }
    Row(
        Modifier
            .padding(end = 8.dp)
            .clip(MaterialTheme.shapes.large)
            .background(MaterialTheme.colorScheme.surfaceVariant)
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(10.dp).clip(CircleShape).background(color))
        Spacer(Modifier.width(8.dp))
        Text(text, style = MaterialTheme.typography.labelLarge)
        if (state != LinkState.Disconnected) {
            Spacer(Modifier.width(8.dp))
            Text("✕", color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

@Composable
private fun DevicePicker(
    link: LinkManager,
    onPick: (String, String) -> Unit,
    onOpenSettings: () -> Unit,
    onDismiss: () -> Unit,
) {
    val devices = remember { link.pairedDevices() }
    val last = link.prefs.deviceAddress
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Wybierz moduł BM77") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                if (!link.bluetoothEnabled()) {
                    Text("Bluetooth jest wyłączony.", color = Bad)
                }
                if (devices.isEmpty()) {
                    Text("Brak sparowanych urządzeń. Sparuj moduł olejarki w ustawieniach Bluetooth telefonu.")
                }
                LazyColumn {
                    items(devices) { (name, address) ->
                        Column(
                            Modifier
                                .fillMaxWidth()
                                .clip(MaterialTheme.shapes.small)
                                .clickable { onPick(name, address) }
                                .padding(vertical = 10.dp, horizontal = 8.dp)
                        ) {
                            Text(
                                name + if (address == last) "  (ostatnio używany)" else "",
                                fontWeight = if (address == last) FontWeight.Bold else FontWeight.Normal,
                            )
                            Text(address, style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant)
                        }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onOpenSettings) { Text("Ustawienia Bluetooth") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Anuluj") } },
    )
}
