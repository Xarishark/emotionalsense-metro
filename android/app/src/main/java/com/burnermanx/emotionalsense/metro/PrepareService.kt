package com.burnermanx.emotionalsense.metro

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.PowerManager

/**
 * Foreground service with a progress notification while a PrepareJob runs: the process (and the compiler
 * processes it started) is not killed when the launcher goes to the background or is swiped away, and a
 * partial wake lock keeps the CPU working with the screen off. The work itself lives in PrepareJob.
 */
class PrepareService : Service() {
    companion object {
        private const val CHANNEL = "prepare"
        private const val NOTIF_ID = 1
        private const val WAKE_MAX_MS = 2L * 60 * 60 * 1000

        @Volatile private var lastPct = -1

        fun start(context: Context) {
            lastPct = -1
            context.startForegroundService(Intent(context, PrepareService::class.java))
        }

        fun stop(context: Context) {
            context.stopService(Intent(context, PrepareService::class.java))
        }

        /** Refreshes the notification when the whole percentage changes. */
        fun update(context: Context, frac: Float, label: String) {
            val pct = (frac * 100).toInt()
            if (pct == lastPct || !PrepareJob.busy) return
            lastPct = pct
            context.getSystemService(NotificationManager::class.java)
                .notify(NOTIF_ID, build(context, pct, label))
        }

        private fun build(context: Context, pct: Int, label: String): Notification {
            val nm = context.getSystemService(NotificationManager::class.java)
            if (nm.getNotificationChannel(CHANNEL) == null) {
                nm.createNotificationChannel(
                    NotificationChannel(CHANNEL, Txt.s("android.notif.channel"), NotificationManager.IMPORTANCE_LOW)
                )
            }
            // like the launcher icon: brings the task back as it is (CLEAR_TOP would close the installer's confirmation)
            val open = context.packageManager.getLaunchIntentForPackage(context.packageName)!!
            val pi = PendingIntent.getActivity(context, 0, open, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
            val title = when (PrepareJob.kind) {
                PrepareJob.Kind.INSTALL -> Txt.s("android.notif.install")
                else -> Txt.s("android.notif.prepare")
            }
            return Notification.Builder(context, CHANNEL).setSmallIcon(android.R.drawable.stat_sys_download)
                .setContentTitle(title)
                .setContentText(label)
                .setProgress(100, pct.coerceIn(0, 100), pct < 0)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setContentIntent(pi)
                .build()
        }
    }

    private var wake: PowerManager.WakeLock? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val n = build(this, -1, PrepareJob.progressLabel)
        if (Build.VERSION.SDK_INT >= 29) startForeground(NOTIF_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
        else startForeground(NOTIF_ID, n)
        if (!PrepareJob.busy) {          // the job ended before the service came up
            stopSelf()
            return START_NOT_STICKY
        }
        if (wake == null) {
            wake = getSystemService(PowerManager::class.java)
                .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "emotionalsense:prepare")
                .apply { acquire(WAKE_MAX_MS) }
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        wake?.let { if (it.isHeld) it.release() }
        wake = null
        stopForeground(STOP_FOREGROUND_REMOVE)
        super.onDestroy()
    }
}
