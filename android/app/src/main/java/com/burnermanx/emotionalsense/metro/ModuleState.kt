package com.burnermanx.emotionalsense.metro

import android.content.Context
import android.content.pm.PackageInfo
import android.content.pm.PackageManager
import android.os.Build
import org.json.JSONObject
import java.io.File
import java.io.FileInputStream
import java.security.MessageDigest

enum class ReadinessState {
    NEEDS_ISO,
    NEEDS_PREPARE_FIRST,
    NEEDS_REPREPARE_LAUNCHER_UPDATED,
    NEEDS_INSTALL,
    READY
}

/**
 * The state of the game module built on the device and of the mini-APK installed with it (see GameModulePackager):
 * one state file per edition next to its data. Same schema and decisions as the P3 launcher's ModuleState.
 */
object ModuleState {
    const val MODULE_SCHEMA_VERSION = 1
    private const val STATE_FILE = "module_state.json"

    data class PersistedState(
        val schemaVersion: Int = MODULE_SCHEMA_VERSION,
        val preparedKitStamp: String = "",
        val preparedSoSha256: String = "",
        val preparedVersionCode: Long = 0L,
        val installedKitStamp: String = "",
        val installedSoSha256: String = "",
        val installedVersionCode: Long = 0L
    )

    data class SystemModuleInfo(val versionCode: Long, val soFile: File, val soSha256: String)

    data class StatusSnapshot(
        val readiness: ReadinessState,
        val currentKitStamp: String,
        val shortStamp: String,
        val discReady: Boolean,
        val preparedSoExists: Boolean,
        val preparedKitStamp: String,
        val preparedSoSha256: String,
        val targetVersionCode: Long,
        val installedPackagePresent: Boolean,
        val installedSoExists: Boolean,
        val installedVersionCode: Long,
        val installedSoSha256: String
    )

    private data class CachedSoHash(val path: String, val length: Long, val lastModified: Long, val sha256: String)
    private val hashCache = java.util.concurrent.ConcurrentHashMap<String, CachedSoHash>()

    val currentKitStamp: String get() = BuildConfig.KIT_VERSION_STAMP

    fun shortStamp(stamp: String = currentKitStamp): String {
        val tail = stamp.substringAfterLast('-', stamp)
        return if (tail.length > 8) tail.take(8) else tail
    }

    fun stateFile(context: Context, edition: String = Edition.DEFAULT): File =
        File(Edition.dir(context.filesDir, edition), STATE_FILE)

    fun load(context: Context, edition: String = Edition.DEFAULT): PersistedState {
        val f = stateFile(context, edition)
        if (!f.isFile) return PersistedState()
        return try {
            val j = JSONObject(f.readText())
            PersistedState(
                schemaVersion = j.optInt("schemaVersion", MODULE_SCHEMA_VERSION),
                preparedKitStamp = j.optString("preparedKitStamp", ""),
                preparedSoSha256 = j.optString("preparedSoSha256", ""),
                preparedVersionCode = j.optLong("preparedVersionCode", 0L),
                installedKitStamp = j.optString("installedKitStamp", ""),
                installedSoSha256 = j.optString("installedSoSha256", ""),
                installedVersionCode = j.optLong("installedVersionCode", 0L)
            )
        } catch (_: Throwable) {
            PersistedState()
        }
    }

    fun save(context: Context, state: PersistedState, edition: String = Edition.DEFAULT) {
        val j = JSONObject()
            .put("schemaVersion", state.schemaVersion)
            .put("preparedKitStamp", state.preparedKitStamp)
            .put("preparedSoSha256", state.preparedSoSha256)
            .put("preparedVersionCode", state.preparedVersionCode)
            .put("installedKitStamp", state.installedKitStamp)
            .put("installedSoSha256", state.installedSoSha256)
            .put("installedVersionCode", state.installedVersionCode)
        stateFile(context, edition).apply { parentFile?.mkdirs() }.writeText(j.toString(2))
    }

    fun sha256File(file: File): String {
        val md = MessageDigest.getInstance("SHA-256")
        val buf = ByteArray(65536)
        FileInputStream(file).use { fis ->
            while (true) {
                val n = fis.read(buf)
                if (n <= 0) break
                md.update(buf, 0, n)
            }
        }
        return md.digest().joinToString("") { "%02x".format(it) }
    }

    private fun sha256FileCached(file: File): String {
        val len = file.length()
        val mtime = file.lastModified()
        val path = file.absolutePath
        val cached = hashCache[path]
        if (cached != null && cached.length == len && cached.lastModified == mtime) return cached.sha256
        val hash = sha256File(file)
        hashCache[path] = CachedSoHash(path, len, mtime, hash)
        return hash
    }

    private fun getPackageInfo(context: Context): PackageInfo? = try {
        if (Build.VERSION.SDK_INT >= 33) {
            context.packageManager.getPackageInfo(
                GameModulePackager.MODULE_PACKAGE,
                PackageManager.PackageInfoFlags.of(0)
            )
        } else {
            @Suppress("DEPRECATION")
            context.packageManager.getPackageInfo(GameModulePackager.MODULE_PACKAGE, 0)
        }
    } catch (_: PackageManager.NameNotFoundException) {
        null
    }

    private fun packageVersionCode(pkg: PackageInfo): Long =
        if (Build.VERSION.SDK_INT >= 28) pkg.longVersionCode else {
            @Suppress("DEPRECATION")
            pkg.versionCode.toLong()
        }

    /** (package installed, the edition's library in it). One package carries the library of every prepared edition. */
    fun getSystemModuleInfo(context: Context, edition: String = Edition.DEFAULT): Pair<Boolean, SystemModuleInfo?> {
        val pkg = getPackageInfo(context) ?: return false to null
        val appInfo = pkg.applicationInfo ?: return true to null
        val soFile = File(appInfo.nativeLibraryDir, Edition.soName(edition))
        if (!soFile.isFile) return true to null
        val sha = try { sha256FileCached(soFile) } catch (_: Throwable) { "" }
        return true to SystemModuleInfo(versionCode = packageVersionCode(pkg), soFile = soFile, soSha256 = sha)
    }

    fun recordPrepared(context: Context, soFile: File, soSha256: String, edition: String = Edition.DEFAULT): PersistedState {
        val prev = load(context, edition)
        val sysVc = packageVersionCodeOrZero(context)
        val nextVc = maxOf(prev.preparedVersionCode + 1L, prev.installedVersionCode + 1L, sysVc + 1L, 1L)
        hashCache[soFile.absolutePath] = CachedSoHash(soFile.absolutePath, soFile.length(), soFile.lastModified(), soSha256)
        val updated = prev.copy(
            schemaVersion = MODULE_SCHEMA_VERSION,
            preparedKitStamp = currentKitStamp,
            preparedSoSha256 = soSha256,
            preparedVersionCode = nextVc
        )
        save(context, updated, edition)
        return updated
    }

    /** The editions whose library is built; they all go into the one module package. */
    fun builtEditions(context: Context): List<String> =
        Edition.ALL.map { it.key }.filter { RecompPipeline.getBuiltGameSo(context, it).isFile }

    fun preparedEditions(context: Context): List<String> = builtEditions(context)

    private fun packageVersionCodeOrZero(context: Context): Long =
        getPackageInfo(context)?.let { packageVersionCode(it) } ?: 0L

    /** The version code of the package to install now: above the installed one when any library in it changes. */
    fun nextInstallVersionCode(context: Context): Long {
        val sysVc = packageVersionCodeOrZero(context)
        var changes = false
        var want = 1L
        for (key in builtEditions(context)) {
            val state = load(context, key)
            val sysMod = getSystemModuleInfo(context, key).second
            val preparedSha = state.preparedSoSha256.ifEmpty { sha256FileCached(RecompPipeline.getBuiltGameSo(context, key)) }
            if (sysMod == null || sysMod.soSha256 != preparedSha) changes = true
            want = maxOf(want, state.preparedVersionCode)
        }
        return maxOf(want, if (changes) sysVc + 1L else sysVc, 1L)
    }

    /** After an install: every built edition now has its library in the package. */
    fun recordInstalled(context: Context, fallbackVersionCode: Long = 0L) {
        for (key in builtEditions(context)) {
            val prev = load(context, key)
            val sysMod = getSystemModuleInfo(context, key).second
            val builtSha = sha256FileCached(RecompPipeline.getBuiltGameSo(context, key))
            val installedSha = sysMod?.soSha256?.ifEmpty { builtSha } ?: builtSha
            val installedVc = sysMod?.versionCode ?: maxOf(fallbackVersionCode, prev.preparedVersionCode, 1L)
            val kitStamp = if (prev.preparedKitStamp.isNotEmpty()) prev.preparedKitStamp else currentKitStamp
            save(context, prev.copy(
                schemaVersion = MODULE_SCHEMA_VERSION,
                installedKitStamp = kitStamp,
                installedSoSha256 = installedSha,
                installedVersionCode = installedVc
            ), key)
        }
    }

    fun sourceReady(context: Context, edition: String): Boolean =
        Edition.get(edition) != null && IsoExtractor.isDiscReady(context.filesDir, edition)

    fun evaluate(context: Context, edition: String = Edition.DEFAULT): StatusSnapshot {
        val state = load(context, edition)
        val stamp = currentKitStamp
        val discReady = sourceReady(context, edition)
        val builtSo = RecompPipeline.getBuiltGameSo(context, edition)
        val builtExists = builtSo.isFile
        val (pkgPresent, sysMod) = getSystemModuleInfo(context, edition)

        val preparedSha = when {
            !builtExists -> ""
            state.preparedSoSha256.isNotEmpty() -> state.preparedSoSha256
            else -> sha256FileCached(builtSo)
        }

        val targetVc = maxOf(
            state.preparedVersionCode,
            if (sysMod != null && builtExists && sysMod.soSha256 != preparedSha) sysMod.versionCode + 1L else (sysMod?.versionCode ?: 0L),
            1L
        )

        val readiness = when {
            !discReady -> ReadinessState.NEEDS_ISO
            !builtExists && sysMod == null -> ReadinessState.NEEDS_PREPARE_FIRST
            !builtExists -> ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED
            state.preparedKitStamp != stamp -> ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED
            sysMod == null || sysMod.soSha256.isEmpty() || sysMod.soSha256 != preparedSha -> ReadinessState.NEEDS_INSTALL
            else -> ReadinessState.READY
        }

        return StatusSnapshot(
            readiness = readiness,
            currentKitStamp = stamp,
            shortStamp = shortStamp(stamp),
            discReady = discReady,
            preparedSoExists = builtExists,
            preparedKitStamp = state.preparedKitStamp,
            preparedSoSha256 = preparedSha,
            targetVersionCode = targetVc,
            installedPackagePresent = pkgPresent,
            installedSoExists = sysMod != null,
            installedVersionCode = sysMod?.versionCode ?: state.installedVersionCode,
            installedSoSha256 = sysMod?.soSha256 ?: state.installedSoSha256
        )
    }
}
