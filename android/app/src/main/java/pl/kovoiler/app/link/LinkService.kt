package pl.kovoiler.app.link

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch
import pl.kovoiler.app.KovoilerApp
import pl.kovoiler.app.MainActivity
import pl.kovoiler.app.R

/**
 * Usługa pierwszoplanowa: trzyma połączenie z olejarką, gdy ekran jest wygaszony
 * lub aplikacja w tle. Sama nic nie robi poza powiadomieniem.
 */
class LinkService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(
            NotificationChannel(CHANNEL, "Połączenie z olejarką", NotificationManager.IMPORTANCE_LOW)
        )
        val type = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q)
            ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE else 0
        ServiceCompat.startForeground(this, ID, build("Łączenie…"), type)

        val link = (application as KovoilerApp).link
        scope.launch {
            combine(link.link, link.status) { info, status ->
                when (info.state) {
                    LinkState.Connected -> buildString {
                        append("Połączono")
                        status?.speedKmh?.let { append(" · $it km/h") }
                        status?.metersToDose?.let { append(" · do dawki $it m") }
                    }
                    LinkState.Connecting -> "Łączenie…"
                    LinkState.Reconnecting -> "Ponowne łączenie… (${info.error ?: ""})"
                    LinkState.Disconnected -> "Rozłączono"
                }
            }.collect { text -> nm.notify(ID, build(text)) }
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int = START_NOT_STICKY

    override fun onDestroy() {
        scope.cancel()
        super.onDestroy()
    }

    private fun build(text: String): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
        return NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_stat_link)
            .setContentTitle("Kovoiler")
            .setContentText(text)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setContentIntent(open)
            .build()
    }

    companion object {
        private const val CHANNEL = "link"
        private const val ID = 1
    }
}
