package org.a7ciiresearch.btmic.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import org.a7ciiresearch.btmic.audio.BtMicStreamer
import org.a7ciiresearch.btmic.audio.StreamTelemetry
import org.a7ciiresearch.btmic.protocol.AudioCodecMode
import org.a7ciiresearch.btmic.ui.MainActivity

/**
 * Foreground microphone service keeping 48 kHz Bluetooth Classic RFCOMM streaming alive
 * reliably when the phone screen is locked or placed in a pocket.
 */
class BtMicForegroundService : Service() {

    private var wakeLock: PowerManager.WakeLock? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val action = intent?.action ?: ACTION_START
        when (action) {
            ACTION_START -> {
                val address = intent?.getStringExtra(EXTRA_ADDRESS).orEmpty()
                val name = intent?.getStringExtra(EXTRA_NAME).orEmpty().ifBlank { "ILCE-7CM2" }
                if (address.isBlank()) {
                    stopSelf()
                    return START_NOT_STICKY
                }
                ensureNotificationChannel()
                val notif = buildNotification("Streaming 48 kHz mic to $name")
                val fgType = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE
                } else {
                    0
                }
                ServiceCompat.startForeground(this, NOTIFICATION_ID, notif, fgType)
                acquireWakeLock()
                ensureStreamer(this).start(address, name)
            }

            ACTION_STOP -> {
                streamerInstance?.stop()
                releaseWakeLock()
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf()
            }
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        streamerInstance?.stop()
        releaseWakeLock()
        super.onDestroy()
    }

    private fun acquireWakeLock() {
        if (wakeLock?.isHeld == true) return
        val pm = getSystemService(Context.POWER_SERVICE) as? PowerManager ?: return
        wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "a7cii:BtMicStreamLock").apply {
            setReferenceCounted(false)
            acquire(6L * 60L * 60L * 1000L) // 6h safety ceiling
        }
    }

    private fun releaseWakeLock() {
        runCatching {
            if (wakeLock?.isHeld == true) wakeLock?.release()
        }
        wakeLock = null
    }

    private fun ensureNotificationChannel() {
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        val ch = NotificationChannel(
            CHANNEL_ID,
            "a7C II Wireless Mic",
            NotificationManager.IMPORTANCE_LOW,
        ).apply {
            description = "Active Bluetooth Classic wireless microphone stream to Sony a7C II"
            setShowBadge(false)
        }
        nm.createNotificationChannel(ch)
    }

    private fun buildNotification(text: String): Notification {
        val openIntent = PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
        val stopIntent = PendingIntent.getService(
            this,
            1,
            Intent(this, BtMicForegroundService::class.java).apply { action = ACTION_STOP },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )

        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setContentTitle("a7C II Wireless Mic Active")
            .setContentText(text)
            .setSmallIcon(android.R.drawable.ic_btn_speak_now)
            .setOngoing(true)
            .setContentIntent(openIntent)
            .addAction(android.R.drawable.ic_media_pause, "Stop", stopIntent)
            .build()
    }

    companion object {
        private const val CHANNEL_ID = "a7cii_bt_mic_stream"
        private const val NOTIFICATION_ID = 2601
        private const val ACTION_START = "org.a7ciiresearch.btmic.action.START"
        private const val ACTION_STOP = "org.a7ciiresearch.btmic.action.STOP"
        private const val EXTRA_ADDRESS = "extra_address"
        private const val EXTRA_NAME = "extra_name"

        @Volatile
        private var streamerInstance: BtMicStreamer? = null
        private val fallbackTelemetry = MutableStateFlow(StreamTelemetry())

        fun ensureStreamer(context: Context): BtMicStreamer {
            return streamerInstance ?: synchronized(this) {
                streamerInstance ?: BtMicStreamer {
                    val mgr = context.applicationContext.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
                    mgr?.adapter
                }.also { streamerInstance = it }
            }
        }

        fun telemetryFlow(context: Context): StateFlow<StreamTelemetry> =
            ensureStreamer(context).telemetry

        fun startStreaming(context: Context, address: String, name: String) {
            ensureStreamer(context)
            val intent = Intent(context, BtMicForegroundService::class.java).apply {
                action = ACTION_START
                putExtra(EXTRA_ADDRESS, address)
                putExtra(EXTRA_NAME, name)
            }
            ContextCompat.startForegroundService(context, intent)
        }

        fun stopStreaming(context: Context) {
            streamerInstance?.stop()
            val intent = Intent(context, BtMicForegroundService::class.java).apply {
                action = ACTION_STOP
            }
            runCatching { context.startService(intent) }
        }

        fun setGainDb(context: Context, gainDb: Float) {
            ensureStreamer(context).setGainDb(gainDb)
        }

        fun setMuted(context: Context, muted: Boolean) {
            ensureStreamer(context).setMuted(muted)
        }

        fun setCodecMode(context: Context, mode: AudioCodecMode) {
            ensureStreamer(context).setCodecMode(mode)
        }

        fun requestRebind(context: Context) {
            ensureStreamer(context).requestCameraRebind()
        }

        fun emptyTelemetry(): StateFlow<StreamTelemetry> = fallbackTelemetry.asStateFlow()
    }
}
