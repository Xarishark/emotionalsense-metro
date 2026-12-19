package com.burnermanx.emotionalsense.metro

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.os.Build
import android.widget.Toast
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest

/**
 * The program's own update (the PC twin is launcher/metro_appupdate.py; same rules). At most once a day it looks for
 * a newer GitHub release and writes new_version.txt; the game offers it in a dialog on its title screen. The game's
 * "Check for updates" creates update_check.req and reads update_check.ans. The APK is downloaded only when the player
 * chooses "Update" there, checked against the release's SHA256SUMS and installed with a
 * PackageInstaller session (the system asks the player to confirm).
 */
object AppUpdate {
    private const val API = "https://api.github.com/repos/burnermanx/emotionalsense-metro/releases?per_page=30"
    private const val PRODUCT = "EmotionalSense-Metro"
    private const val NOTICE = "new_version.txt"
    private const val REQUEST = "update_check.req"
    private const val ANSWER = "update_check.ans"
    private const val DAY_MS = 24L * 3600 * 1000
    const val ACTION_RESULT = "com.burnermanx.emotionalsense.metro.ACTION_APP_UPDATE"
    private val VERSION = Regex("^v?(\\d+)\\.(\\d+)\\.(\\d+)(?:-rc(\\d+))?$")

    class Cancelled : Exception()
    class Info(val version: String, val url: String, val sha256: String)

    /** rc3 < rc4 < the final of the same number; null for anything else. */
    private fun parse(s: String): List<Int>? = VERSION.matchEntire(s.trim())?.groupValues?.drop(1)
        ?.map { if (it.isEmpty()) Int.MAX_VALUE else it.toIntOrNull() ?: return null }

    fun isNewer(candidate: String, current: String): Boolean {
        val a = parse(candidate) ?: return false
        val b = parse(current) ?: return false
        for (i in a.indices) if (a[i] != b[i]) return a[i] > b[i]
        return false
    }

    /** The newest release above `current`: a candidate is offered candidates and finals, a final only finals. */
    private fun newest(releases: JSONArray, current: String): JSONObject? {
        val candidate = "-rc" in current
        var best: JSONObject? = null
        for (i in 0 until releases.length()) {
            val r = releases.getJSONObject(i)
            val tag = r.optString("tag_name")
            if (r.optBoolean("draft") || (!candidate && (r.optBoolean("prerelease") || "-rc" in tag))) continue
            if (isNewer(tag, best?.optString("tag_name") ?: current)) best = r
        }
        return best
    }

    private fun open(url: String): HttpURLConnection = (URL(url).openConnection() as HttpURLConnection).apply {
        connectTimeout = 10000; readTimeout = 20000
        setRequestProperty("User-Agent", "EmotionalSense-Metro-launcher")
    }

    private fun get(url: String): String = open(url).inputStream.use { String(it.readBytes()) }

    private fun writeNotice(ctx: Context, version: String) {
        val f = File(ctx.filesDir, NOTICE)
        if (isNewer(version, BuildConfig.VERSION_NAME)) f.writeText("$version\n") else f.delete()
    }

    /** The newer version, "" for none; remembers it. Throws when GitHub cannot be asked. */
    private fun ask(ctx: Context): String {
        val version = newest(JSONArray(get(API)), BuildConfig.VERSION_NAME)?.optString("tag_name")?.trimStart('v') ?: ""
        ctx.getSharedPreferences("app_update", Context.MODE_PRIVATE).edit().putString("version", version).apply()
        return version
    }

    /** The game's "Check for updates", if it asked (GameActivity looks while the game runs). */
    fun answerRequest(context: Context) {
        val ctx = context.applicationContext
        if (!File(ctx.filesDir, REQUEST).delete()) return
        Thread {
            val answer = try {
                ask(ctx).ifEmpty { "none" }
            } catch (t: Throwable) {
                "error"
            }
            val tmp = File(ctx.filesDir, "$ANSWER.tmp")
            tmp.writeText("$answer\n")
            tmp.renameTo(File(ctx.filesDir, ANSWER))
        }.start()
    }

    /** In a thread, at most once a day, silent on errors. Off: the notice goes away. */
    fun refresh(context: Context, enabled: Boolean) {
        val ctx = context.applicationContext
        if (!enabled) { File(ctx.filesDir, NOTICE).delete(); return }
        val p = ctx.getSharedPreferences("app_update", Context.MODE_PRIVATE)
        writeNotice(ctx, p.getString("version", "") ?: "")
        if (System.currentTimeMillis() - p.getLong("last", 0) < DAY_MS) return
        p.edit().putLong("last", System.currentTimeMillis()).apply()
        Thread {
            try {
                writeNotice(ctx, ask(ctx))
            } catch (t: Throwable) {
                PrepareJob.log("app update check failed: $t")  // i18n-ok
            }
        }.start()
    }

    /** The APK of this app's ABI in the newest release, with the sha256 its SHA256SUMS lists. */
    fun find(ctx: Context): Info {
        val release = newest(JSONArray(get(API)), BuildConfig.VERSION_NAME) ?: error("there is no newer version")
        val version = release.getString("tag_name").trimStart('v')
        val assets = release.getJSONArray("assets")
        val urls = (0 until assets.length()).associate {
            assets.getJSONObject(it).getString("name") to assets.getJSONObject(it).getString("browser_download_url")
        }
        val abi = File(ctx.applicationInfo.nativeLibraryDir).name     // "arm64" or "x86_64": the installed APK's
        // a candidate's packages carry its "-rcN"
        val name = "$PRODUCT-$version-android-$abi.apk"
        val sum = urls["SHA256SUMS"]?.let { get(it) }?.lines()
            ?.mapNotNull { Regex("^([0-9a-fA-F]{64}) [ *](.+)$").matchEntire(it.trim()) }
            ?.firstOrNull { it.groupValues[2].trim() == name }?.groupValues?.get(1)?.lowercase()
        return Info(version, urls[name] ?: error("the release has no $name"), sum ?: error("SHA256SUMS does not list $name"))
    }

    /** Downloads into cacheDir and refuses a file whose sha256 differs. */
    fun download(ctx: Context, info: Info, progress: (Float) -> Unit, cancelled: () -> Boolean): File {
        val dir = File(ctx.cacheDir, "app-update").apply { deleteRecursively(); mkdirs() }
        val out = File(dir, "update.apk")
        val c = open(info.url)
        val md = MessageDigest.getInstance("SHA-256")
        val total = c.contentLengthLong
        var got = 0L
        c.inputStream.use { inp -> out.outputStream().use { o ->
            val buf = ByteArray(1 shl 16)
            while (true) {
                val n = inp.read(buf); if (n < 0) break
                if (cancelled()) { out.delete(); throw Cancelled() }
                o.write(buf, 0, n); md.update(buf, 0, n); got += n
                if (total > 0) progress(got.toFloat() / total)
            }
        } }
        val hex = md.digest().joinToString("") { "%02x".format(it) }
        if (hex != info.sha256) { out.delete(); error("the file does not match the release's sha256") }
        return out
    }

    /** A PackageInstaller session replacing this app; the system shows its own confirmation (AppUpdateReceiver). */
    fun install(ctx: Context, apk: File) {
        val installer = ctx.packageManager.packageInstaller
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL).apply {
            setAppPackageName(ctx.packageName); setSize(apk.length())
        }
        val id = installer.createSession(params)
        val session = installer.openSession(id)
        try {
            session.openWrite("update.apk", 0, apk.length()).use { o -> apk.inputStream().use { it.copyTo(o, 65536) }; session.fsync(o) }
            val intent = Intent(ACTION_RESULT).setPackage(ctx.packageName)
            val pending = PendingIntent.getBroadcast(ctx, id, intent, PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE)
            session.commit(pending.intentSender)
        } catch (t: Throwable) {
            session.abandon(); throw t
        }
    }
}

/** The session's answers: ask the player (the system dialog), or say why it failed. Nothing is uninstalled. */
class AppUpdateReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        when (val status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)) {
            PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                @Suppress("DEPRECATION")
                val confirm = if (Build.VERSION.SDK_INT >= 33) intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent::class.java)
                              else intent.getParcelableExtra(Intent.EXTRA_INTENT)
                confirm?.let { it.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK); context.startActivity(it) }
            }
            PackageInstaller.STATUS_SUCCESS -> {}
            else -> {
                val msg = if (status == PackageInstaller.STATUS_FAILURE_CONFLICT || status == PackageInstaller.STATUS_FAILURE_INCOMPATIBLE)
                    Txt.s("android.appupdate.signature")
                else Txt.s("appupdate.failed", "error" to (intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE) ?: status.toString()))
                Toast.makeText(context, msg, Toast.LENGTH_LONG).show()
            }
        }
    }
}
