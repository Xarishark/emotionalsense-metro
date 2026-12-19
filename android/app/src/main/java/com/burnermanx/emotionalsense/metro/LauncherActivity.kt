package com.burnermanx.emotionalsense.metro

import android.widget.Toast
import android.app.AlertDialog
import android.Manifest
import android.app.ActivityManager
import android.content.ClipData
import android.content.Intent
import android.content.pm.ActivityInfo
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.provider.OpenableColumns
import android.provider.Settings
import android.view.KeyEvent
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.OnBackPressedCallback
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.io.File

/**
 * The Android launcher, rendered natively with Jetpack Compose while preserving the PC launcher's two looks
 * (MetroTheme.kt: light Clazziquai, dark Black Square) and adding a 1-tap CE <-> BS switcher.
 */
class LauncherActivity : ComponentActivity(), PrepareJob.Listener {

    companion object {
        private const val REQ_PICK_ISO = 1001
        private const val REQ_INSTALL_PERM = 1002
        private const val REQ_NOTIF_PERM = 1003
        private const val STATE_ISO_URI = "iso_uri"
        private const val STATE_ISO_NAME = "iso_name"
        private const val PREFS = "metro_prefs"
        const val EXTRA_RELAUNCH_EDITION = "relaunch_edition"
        const val EXTRA_SKIP_OPENING = "skip_opening"
        const val EXTRA_APP_UPDATE = "app_update"
        /** Not exported alias of this activity (manifest): only the app itself may ask for a relaunch. */
        const val RELAUNCH_ALIAS = "com.burnermanx.emotionalsense.metro.Relaunch"
    }

    enum class Screen { SETUP, LOADING, PLAY, OPTIONS }

    private lateinit var assets: MetroAssets
    private val mainHandler = Handler(Looper.getMainLooper())
    private var cfg: MutableMap<String, Any> = HashMap()
    private var theme: MetroTheme = MetroThemes.LIGHT
    private var screen: Screen = Screen.SETUP
    private var setupBack = false
    private var optionsTab = 0
    private var edition: String = Edition.DEFAULT
    private var manualEditionSelected = false
    private var snapshot: ModuleState.StatusSnapshot? = null
    private var snapshots: Map<String, ModuleState.StatusSnapshot> = emptyMap()
    private var readyEditions: List<String> = emptyList()
    private var selectedIso: IsoExtractor.IsoSourceSpec? = null
    private var selectedEdition: String? = null
    private var selectedTitle: String? = null
    private var selectedDiscId: String? = null
    private var isoReading = false
    private var isoError: String? = null
    private var message = ""
    private var lastLog = ""
    private var progressFrac = 0f
    private var progressLabel = ""
    private var runningKind: PrepareJob.Kind? = null
    private var pendingInstallAfterPerm = false
    private var touchMode = "auto"
    private var touchLayout = "adaptive"
    private var touchHaptics = "medium"
    private var languageTick = 0
    private var lastBarDark: Boolean? = null
    private var switchingGame = false
    private var installWarningMissingEdition: String? = null
    private var autoInstallAfterPrepare = false
    private var showCalibPrompt = false
    private var pendingCalibPromptAfterInstall = false
    private val backCallback = object : OnBackPressedCallback(false) {
        override fun handleOnBackPressed() {
            handleBack()
        }
    }

    private var uiState by mutableStateOf(
        LauncherUiState(
            screen = Screen.SETUP,
            theme = MetroThemes.LIGHT,
            edition = Edition.DEFAULT,
            snapshots = emptyMap(),
            readyEditions = emptyList(),
            kitPresent = false,
            setupBack = false,
            selectedIsoName = null,
            isoStatusKind = "",
            isoStatusText = "",
            canPrepare = false,
            progressFrac = 0f,
            progressLabel = "",
            lastLog = "",
            busy = false,
            message = "",
            optionsTab = 0,
            cfg = emptyMap(),
            touchMode = "auto",
            languageTick = 0,
        )
    )

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        assets = MetroAssets(this)
        cfg = MetroConfig.load(filesDir)
        // the game reads this file, not the launcher's defaults: a config written before "judgment" existed is completed here
        val saved = runCatching { File(filesDir, "launcher.json").readText() }.getOrDefault("")
        if ("\"judgment\"" !in saved) MetroConfig.save(filesDir, cfg)
        edition = cfg["edition"] as? String ?: Edition.DEFAULT
        val prefs = getSharedPreferences(PREFS, MODE_PRIVATE)
        touchMode = prefs.getString("touch_mode", "auto") ?: "auto"
        touchLayout = prefs.getString("touch_layout", "adaptive") ?: "adaptive"
        touchHaptics = MetroConfig.loadTouchHaptics(filesDir)
            ?: MetroConfig.normalizeTouchHaptics(prefs.getString("touch_haptics", "medium"))
        prefs.edit().putString("touch_haptics", touchHaptics).apply()
        Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
        theme = MetroThemes.resolve(cfg["theme"] as? String ?: "system", this)
        onBackPressedDispatcher.addCallback(this, backCallback)
        applySystemBars(theme)

        val history = PrepareJob.attach(this)
        if (history.isNotEmpty()) lastLog = history.last()
        if (PrepareJob.busy) {
            runningKind = PrepareJob.kind
            screen = Screen.LOADING
            progressFrac = PrepareJob.progressFrac
            progressLabel = PrepareJob.progressLabel
        }

        restoreSelectedIso(savedInstanceState)
        refreshStatus(settle = true)
        if (!PrepareJob.busy) screen = if (readyEditions.isNotEmpty() || snapshot?.preparedSoExists == true) Screen.PLAY else Screen.SETUP
        syncUiState()

        setContent {
            MetroLauncherScreen(
                state = uiState,
                assets = assets,
                onToggleTheme = { toggleTheme() },
                onSelectEdition = { selectEdition(it) },
                onPlay = { launchGame() },
                onInstall = { startInstallModule() },
                onPrepareCurrent = { startPrepare() },
                onPickIso = { message = ""; pickIso(); syncUiState() },
                onPrepareFromSetup = { activatePrepareFromSetup() },
                onOpenOptions = { screen = Screen.OPTIONS; optionsTab = 0; message = ""; syncUiState() },
                onOpenSetup = { screen = Screen.SETUP; setupBack = true; message = ""; syncUiState() },
                onCancelJob = { PrepareJob.cancel(this) },
                onBack = { handleBack() },
                onSelectTab = { idx -> optionsTab = idx.coerceIn(0, MetroConfig.UI_TABS.lastIndex); syncUiState() },
                onOptionStep = { key, dir -> onOptionChanged(key, dir) },
                onOptionSet = { key, value -> setOptionValue(key, value) },
                onExportLogs = { exportLogs() },
                onCalibrateAv = { launchGame(calibrate = true) },
                onDismissInstallWarning = { installWarningMissingEdition = null; syncUiState() },
                onPrepareMissingAndInstall = { prepareMissingEditionAndInstall() },
                onInstallAnyway = { confirmInstallAnyway() },
                onCalibratePromptNow = {
                    cfg["calib_prompted"] = true
                    saveConfig()
                    showCalibPrompt = false
                    syncUiState()
                    launchGame(calibrate = true)
                },
                onCalibratePromptLater = {
                    cfg["calib_prompted"] = true
                    saveConfig()
                    showCalibPrompt = false
                    syncUiState()
                },
            )
        }

        // Extract the kit early when possible, so the status shows it and the first Prepare is quicker.
        if (!PrepareJob.busy && !File(filesDir, "kit/kit_manifest.json").isFile) {
            Thread {
                try {
                    RecompPipeline.ensureKitExtracted(this, log = { line -> runOnUiThread { appendLog(line) } })
                    runOnUiThread { refreshStatus(settle = false) }
                } catch (t: Throwable) {
                    runOnUiThread {
                        appendLog(Txt.s("android.log.kit_error", "error" to (t.message ?: "?")))
                        syncUiState()
                    }
                }
            }.start()
        }
        handleRelaunchIntent(intent)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        handleRelaunchIntent(intent)
    }

    private fun disableTransition(open: Boolean) {
        if (Build.VERSION.SDK_INT >= 34) {
            overrideActivityTransition(
                if (open) OVERRIDE_TRANSITION_OPEN else OVERRIDE_TRANSITION_CLOSE,
                0,
                0,
                android.graphics.Color.BLACK,
            )
        } else {
            @Suppress("DEPRECATION")
            overridePendingTransition(0, 0)
        }
    }

    private fun clearSwitchingState() {
        if (!switchingGame) return
        switchingGame = false
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        syncUiState()
    }

    private fun handleRelaunchIntent(inIntent: Intent?) {
        if (inIntent?.component?.className != RELAUNCH_ALIAS) return
        if (inIntent.getBooleanExtra(EXTRA_APP_UPDATE, false)) {
            inIntent.removeExtra(EXTRA_APP_UPDATE)
            startAppUpdate()
            return
        }
        val targetEd = inIntent.getStringExtra(EXTRA_RELAUNCH_EDITION)?.takeIf { Edition.get(it) != null } ?: return
        val skipOpening = inIntent.getBooleanExtra(EXTRA_SKIP_OPENING, false)
        inIntent.removeExtra(EXTRA_RELAUNCH_EDITION)
        inIntent.removeExtra(EXTRA_SKIP_OPENING)
        switchingGame = true
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        disableTransition(open = true)
        cfg = MetroConfig.load(filesDir)
        cfg["edition"] = targetEd
        saveConfig()
        edition = targetEd
        manualEditionSelected = true
        screen = Screen.PLAY
        val prefs = getSharedPreferences(PREFS, MODE_PRIVATE)
        touchMode = inIntent.getStringExtra(GameActivity.EXTRA_TOUCH_MODE)
            ?: prefs.getString("touch_mode", "auto") ?: "auto"
        touchLayout = inIntent.getStringExtra(GameActivity.EXTRA_TOUCH_LAYOUT)
            ?: prefs.getString("touch_layout", "adaptive") ?: "adaptive"
        touchHaptics = inIntent.getStringExtra(GameActivity.EXTRA_TOUCH_HAPTICS)
            ?.let { MetroConfig.normalizeTouchHaptics(it) }
            ?: MetroConfig.loadTouchHaptics(filesDir)
            ?: MetroConfig.normalizeTouchHaptics(prefs.getString("touch_haptics", "medium"))
        prefs.edit().putString("touch_haptics", touchHaptics).apply()
        Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
        theme = MetroThemes.resolve(cfg["theme"] as? String ?: "system", this)
        applySystemBars(theme)
        refreshStatus(settle = false)
        mainHandler.postDelayed({ clearSwitchingState() }, 3500L)
        // Wait for the old :game process to finish exiting before spawning the new GameActivity.
        mainHandler.postDelayed({ launchWhenGameExited(skipOpening, triesLeft = 25) }, 120L)
    }

    private fun gamePid(): Int? {
        val am = getSystemService(ACTIVITY_SERVICE) as? ActivityManager ?: return null
        val target = "$packageName:game"
        @Suppress("DEPRECATION")
        return am.runningAppProcesses?.firstOrNull { it.processName == target }?.pid
    }

    private fun isGameProcessRunning(): Boolean = gamePid() != null

    private fun killGame(): Boolean {
        val pid = gamePid() ?: return false
        android.os.Process.killProcess(pid)
        return true
    }

    private fun launchWhenGameExited(skipOpening: Boolean, triesLeft: Int, calibrate: Boolean = false) {
        if (isFinishing || isDestroyed) return
        if (triesLeft > 0 && isGameProcessRunning()) {
            mainHandler.postDelayed({ launchWhenGameExited(skipOpening, triesLeft - 1, calibrate) }, 60L)
            return
        }
        launchGame(skipOpening = skipOpening, noAnim = true, calibrate = calibrate)
    }

    // -- state -----------------------------------------------------------------------------------------------

    private var pendingAppUpdate = false
    @Volatile private var appUpdateCancel = false

    /** The player chose "Update" in the game: download, check, hand to the system installer. */
    private fun startAppUpdate() {
        if (Build.VERSION.SDK_INT >= 26 && !packageManager.canRequestPackageInstalls()) {
            pendingAppUpdate = true
            startActivity(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:$packageName")))
            return
        }
        appUpdateCancel = false
        val dlg = AlertDialog.Builder(this).setMessage(Txt.s("appupdate.running")).setCancelable(false)
            .setNegativeButton(android.R.string.cancel) { _, _ -> appUpdateCancel = true }.show()
        val app = applicationContext
        Thread {
            var error: String? = null
            try {
                val info = AppUpdate.find(app)
                var shown = -1
                val apk = AppUpdate.download(app, info, { f ->
                    val pct = (f * 100).toInt()
                    if (pct != shown) {
                        shown = pct
                        mainHandler.post { dlg.setMessage(Txt.s("appupdate.running") + "\n\n$pct%") }
                    }
                }, { appUpdateCancel })
                AppUpdate.install(app, apk)
            } catch (_: AppUpdate.Cancelled) {
                error = Txt.s("appupdate.cancelled")
            } catch (t: Throwable) {
                error = Txt.s("appupdate.failed", "error" to (t.message ?: t.toString()))
            }
            mainHandler.post {
                if (!isFinishing && !isDestroyed) dlg.dismiss()
                error?.let { Toast.makeText(app, it, Toast.LENGTH_LONG).show() }
            }
        }.start()
    }

    private fun saveConfig() {
        MetroConfig.save(filesDir, cfg, touchHaptics)
    }

    private fun refreshStatus(settle: Boolean) {
        readyEditions = ModuleState.preparedEditions(this)
        if (settle && !manualEditionSelected && readyEditions.isNotEmpty() && cfg["edition"] !in readyEditions) {
            cfg["edition"] = readyEditions[0]
            saveConfig()
        }
        edition = cfg["edition"] as? String ?: Edition.DEFAULT
        val map = LinkedHashMap<String, ModuleState.StatusSnapshot>()
        for (ed in Edition.ALL) {
            map[ed.key] = ModuleState.evaluate(this, ed.key)
        }
        snapshots = map
        snapshot = map[edition]
        if (PrepareJob.busy) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        syncUiState()
    }

    private fun applySystemBars(t: MetroTheme) {
        val dark = t.name == "dark" || switchingGame
        if (lastBarDark == dark) return
        lastBarDark = dark
        val barStyle = if (dark) {
            SystemBarStyle.dark(android.graphics.Color.TRANSPARENT)
        } else {
            SystemBarStyle.light(android.graphics.Color.TRANSPARENT, android.graphics.Color.TRANSPARENT)
        }
        enableEdgeToEdge(statusBarStyle = barStyle, navigationBarStyle = barStyle)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            window.isNavigationBarContrastEnforced = false
        }
    }

    private fun syncUiState() {
        applySystemBars(theme)
        backCallback.isEnabled = PrepareJob.busy ||
            showCalibPrompt ||
            installWarningMissingEdition != null ||
            screen == Screen.OPTIONS ||
            screen == Screen.LOADING ||
            (screen == Screen.SETUP && setupBack)
        val (kind, text) = isoStatus()
        val isoName = selectedIso?.let {
            when (it) {
                is IsoExtractor.IsoSourceSpec.LocalFile -> it.file.name
                is IsoExtractor.IsoSourceSpec.ContentUri -> it.displayName
            }
        }
        uiState = LauncherUiState(
            screen = screen,
            theme = theme,
            edition = edition,
            snapshots = snapshots,
            readyEditions = readyEditions,
            kitPresent = File(filesDir, "kit/kit_manifest.json").isFile,
            setupBack = setupBack,
            selectedIsoName = isoName,
            isoStatusKind = kind,
            isoStatusText = text,
            canPrepare = canPrepare(),
            progressFrac = progressFrac,
            progressLabel = progressLabel,
            lastLog = lastLog,
            busy = PrepareJob.busy,
            message = message,
            optionsTab = optionsTab,
            cfg = HashMap(cfg),
            touchMode = touchMode,
            touchLayout = touchLayout,
            touchHaptics = touchHaptics,
            languageTick = languageTick,
            switchingGame = switchingGame,
            installWarningMissingEdition = installWarningMissingEdition,
            showCalibPrompt = showCalibPrompt,
        )
    }

    private fun appendLog(line: String) {
        lastLog = line
        if (screen == Screen.LOADING) syncUiState()
    }

    private fun restoreSelectedIso(state: Bundle?) {
        @Suppress("DEPRECATION")
        val uri = state?.getParcelable<Uri>(STATE_ISO_URI) ?: return
        val name = state.getString(STATE_ISO_NAME) ?: "disc.iso"
        selectedIso = IsoExtractor.IsoSourceSpec.ContentUri(uri, name)
        identifyIso()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        (selectedIso as? IsoExtractor.IsoSourceSpec.ContentUri)?.let {
            outState.putParcelable(STATE_ISO_URI, it.uri)
            outState.putString(STATE_ISO_NAME, it.displayName)
        }
    }

    override fun onPause() {
        PrepareJob.paused(this)
        super.onPause()
    }

    override fun onResume() {
        super.onResume()
        PrepareJob.resumed(this)
        AppUpdate.refresh(this, MetroConfig.load(filesDir)["app_update_check"] != "off")
        if (pendingAppUpdate && Build.VERSION.SDK_INT >= 26 && packageManager.canRequestPackageInstalls()) {
            pendingAppUpdate = false
            startAppUpdate()
        }
        if (pendingInstallAfterPerm && Build.VERSION.SDK_INT >= 26 && packageManager.canRequestPackageInstalls()) {
            pendingInstallAfterPerm = false
            startInstallModule(skipOtherCheck = true)
        } else {
            // The in-game options dialog writes launcher.json; take what it changed.
            val disk = MetroConfig.load(filesDir)
            cfg = disk
            MetroConfig.loadTouchHaptics(filesDir)?.let {
                touchHaptics = it
                getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("touch_haptics", it).apply()
            }
            edition = cfg["edition"] as? String ?: Edition.DEFAULT
            Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
            theme = MetroThemes.resolve(cfg["theme"] as? String ?: "system", this)
            refreshStatus(settle = true)
            if (pendingCalibPromptAfterInstall && cfg["calib_prompted"] != true && snapshot?.readiness == ReadinessState.READY) {
                pendingCalibPromptAfterInstall = false
                showCalibPrompt = true
                syncUiState()
            }
            if (screen == Screen.LOADING && !PrepareJob.busy && runningKind == null) {
                screen = if (readyEditions.isNotEmpty() || snapshot?.preparedSoExists == true) Screen.PLAY else Screen.SETUP
                syncUiState()
            }
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
        theme = MetroThemes.resolve(cfg["theme"] as? String ?: "system", this)
        onBackPressedDispatcher.addCallback(this, backCallback)
        applySystemBars(theme)
        languageTick++
        syncUiState()
    }

    override fun onStop() {
        super.onStop()
        if (switchingGame) {
            switchingGame = false
            requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
            syncUiState()
        }
    }

    override fun onDestroy() {
        PrepareJob.detach(this)
        super.onDestroy()
    }

    // -- PrepareJob.Listener ---------------------------------------------------------------------------------

    override fun onLog(line: String) {
        lastLog = line
        if (screen == Screen.LOADING) syncUiState()
    }

    override fun onProgress(frac: Float, label: String) {
        progressFrac = frac
        progressLabel = label
        if (screen == Screen.LOADING) syncUiState()
    }

    override fun onFinished() {
        val kind = runningKind
        runningKind = null
        val fail = PrepareJob.failure
        refreshStatus(settle = true)
        if (kind == PrepareJob.Kind.INSTALL) {
            screen = Screen.PLAY
            if (fail != null) {
                pendingCalibPromptAfterInstall = false
            } else if (pendingCalibPromptAfterInstall && cfg["calib_prompted"] != true && snapshot?.readiness == ReadinessState.READY) {
                pendingCalibPromptAfterInstall = false
                showCalibPrompt = true
            }
            message = when {
                fail == null -> Txt.s("android.log.module_installed")
                fail.contains("cancel", ignoreCase = true) -> Txt.s("prepare.cancelled")
                else -> Txt.s("android.log.install_failed", "error" to fail)
            }
        } else if (kind == PrepareJob.Kind.PREPARE) {
            val shouldAutoInstall = autoInstallAfterPrepare
            autoInstallAfterPrepare = false
            if (fail == null) {       // the next "Prepare" is about the edition on screen, not the last image picked
                selectedIso = null
                selectedEdition = null
                selectedTitle = null
                selectedDiscId = null
                isoError = null
            }
            if (fail == null && shouldAutoInstall) {
                syncUiState()
                startInstallModule(skipOtherCheck = true)
                return
            }
            screen = if (readyEditions.isNotEmpty() || snapshot?.preparedSoExists == true) Screen.PLAY else Screen.SETUP
            message = when {
                fail == null -> ""
                fail.contains("cancel", ignoreCase = true) -> Txt.s("prepare.cancelled")
                else -> Txt.s("prepare.failed", "error" to fail)
            }
        }
        syncUiState()
    }

    // -- disc / preparation ----------------------------------------------------------------------------------

    private fun pickIso() {
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
        }
        @Suppress("DEPRECATION")
        startActivityForResult(intent, REQ_PICK_ISO)
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == REQ_PICK_ISO && resultCode == RESULT_OK) {
            val uri = data?.data ?: return
            try {
                contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
            } catch (_: SecurityException) {
            }
            val name = queryDisplayName(uri) ?: uri.lastPathSegment ?: "disc.iso"
            selectedIso = IsoExtractor.IsoSourceSpec.ContentUri(uri, name)
            selectedEdition = null
            selectedTitle = null
            selectedDiscId = null
            isoError = null
            isoReading = true
            message = ""
            identifyIso()
            syncUiState()
        } else if (requestCode == REQ_INSTALL_PERM) {
            pendingInstallAfterPerm = false
            if (Build.VERSION.SDK_INT >= 26 && packageManager.canRequestPackageInstalls()) {
                startInstallModule(skipOtherCheck = true)
            } else {
                message = Txt.s("android.log.install_grant")
                syncUiState()
            }
        }
    }

    private fun queryDisplayName(uri: Uri): String? {
        contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                val idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (idx >= 0) return c.getString(idx)
            }
        }
        return null
    }

    private fun identifyIso() {
        val spec = selectedIso ?: return
        isoReading = true
        Thread {
            var info: IsoExtractor.PeekInfo? = null
            var error: String? = null
            try {
                info = IsoExtractor.peek(this, spec)
            } catch (t: Throwable) {
                error = t.message ?: "?"
            }
            runOnUiThread {
                if (selectedIso !== spec) return@runOnUiThread
                isoReading = false
                isoError = error
                selectedEdition = info?.edition
                selectedTitle = info?.title
                selectedDiscId = info?.discId
                syncUiState()
            }
        }.start()
    }

    private fun canPrepare(): Boolean =
        if (selectedIso != null) !isoReading && selectedEdition != null
        else snapshot?.discReady == true

    private fun activatePrepareFromSetup() {
        if (!canPrepare()) {
            message = if (selectedIso != null && !isoReading && selectedEdition == null && selectedTitle != null) {
                Txt.s("welcome.unsupported", "title" to (selectedTitle ?: "?"), "id" to (selectedDiscId ?: "?"))
            } else {
                Txt.s("android.pick_disc_first")
            }
            syncUiState()
            return
        }
        startPrepare()
    }

    private fun startPrepare(targetOverride: String? = null) {
        if (PrepareJob.busy) return
        if (targetOverride != null) {
            selectedIso = null
            val targetSnap = snapshots[targetOverride] ?: ModuleState.evaluate(this, targetOverride)
            if (!targetSnap.discReady) {
                autoInstallAfterPrepare = false
                message = Txt.s("android.pick_disc_first")
                syncUiState()
                return
            }
        } else if (selectedIso != null) {
            if (isoReading) return
            if (selectedEdition == null) {
                message = if (selectedTitle != null) Txt.s("welcome.unsupported", "title" to (selectedTitle ?: "?"), "id" to (selectedDiscId ?: "?"))
                else Txt.s("android.pick_disc_first")
                syncUiState()
                return
            }
        } else if (snapshot?.discReady != true) {
            message = Txt.s("android.pick_disc_first")
            syncUiState()
            return
        }
        val target = targetOverride ?: if (selectedIso != null) selectedEdition ?: edition else edition
        if (cfg["edition"] != target) {
            cfg["edition"] = target
            saveConfig()
            edition = target
            manualEditionSelected = true
        }
        requestNotificationPermission()
        val iso = selectedIso
        message = ""
        lastLog = ""
        val started = PrepareJob.start(this, PrepareJob.Kind.PREPARE) { ctx ->
            RecompPipeline.runFullPipeline(
                context = ctx,
                isoSpec = iso,
                edition = target,
                force = false,
                log = { PrepareJob.log(it) },
                progress = { f, key -> PrepareJob.progress(ctx, f, Txt.s(key)) },
                cancelled = { PrepareJob.cancelRequested.get() }
            )
        }
        if (started) {
            runningKind = PrepareJob.Kind.PREPARE
            screen = Screen.LOADING
            setupBack = false
            progressFrac = 0f
            progressLabel = ""
            syncUiState()
        }
    }

    private fun startInstallModule(skipOtherCheck: Boolean = false) {
        if (PrepareJob.busy) return
        val soFile = RecompPipeline.getBuiltGameSo(this, edition)
        if (!soFile.isFile) {
            message = Txt.s("android.install.need_prepare")
            syncUiState()
            return
        }
        if (!skipOtherCheck) {
            val missingOther = Edition.ALL.firstOrNull { ed ->
                if (ed.key == edition) return@firstOrNull false
                val s = ModuleState.evaluate(this, ed.key)
                s.discReady && (
                    s.readiness == ReadinessState.NEEDS_PREPARE_FIRST ||
                        s.readiness == ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED
                    )
            }
            if (missingOther != null) {
                installWarningMissingEdition = missingOther.key
                syncUiState()
                return
            }
        }
        if (Build.VERSION.SDK_INT >= 26 && !packageManager.canRequestPackageInstalls()) {
            pendingInstallAfterPerm = true
            message = Txt.s("android.log.install_grant")
            syncUiState()
            @Suppress("DEPRECATION")
            startActivityForResult(
                Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:$packageName")),
                REQ_INSTALL_PERM
            )
            return
        }
        requestNotificationPermission()
        if (cfg["calib_prompted"] != true) pendingCalibPromptAfterInstall = true
        message = ""
        val started = PrepareJob.start(this, PrepareJob.Kind.INSTALL) { ctx ->
            PrepareJob.progress(ctx, 0.1f, Txt.s("prepare.step.install"))
            PrepareJob.log(Txt.s("android.log.install_started"))
            val apk = GameModulePackager.buildAndSignModuleApk(ctx) { PrepareJob.log(it) }
            PrepareJob.progress(ctx, 0.8f, Txt.s("prepare.step.install"))
            GameModulePackager.installModuleApk(
                ctx, apk, onSession = { PrepareJob.session(it) }, cancelled = { PrepareJob.cancelRequested.get() }
            ) { PrepareJob.log(it) }
        }
        if (started) {
            runningKind = PrepareJob.Kind.INSTALL
            screen = Screen.LOADING
            progressFrac = 0.25f
            progressLabel = Txt.s("prepare.step.install")
            syncUiState()
        }
    }

    private fun prepareMissingEditionAndInstall() {
        val missing = installWarningMissingEdition ?: return
        installWarningMissingEdition = null
        autoInstallAfterPrepare = true
        startPrepare(targetOverride = missing)
    }

    private fun confirmInstallAnyway() {
        installWarningMissingEdition = null
        autoInstallAfterPrepare = false
        syncUiState()
        startInstallModule(skipOtherCheck = true)
    }

    private fun requestNotificationPermission() {
        if (Build.VERSION.SDK_INT >= 33 &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), REQ_NOTIF_PERM)
        }
    }

    private fun launchGame(skipOpening: Boolean = false, noAnim: Boolean = false, calibrate: Boolean = false) {
        val snap = snapshot ?: ModuleState.evaluate(this, edition)
        if (snap.readiness != ReadinessState.READY) {
            clearSwitchingState()
            message = when (snap.readiness) {
                ReadinessState.NEEDS_INSTALL -> Txt.s("android.install")
                ReadinessState.NEEDS_ISO, ReadinessState.NEEDS_PREPARE_FIRST, ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED ->
                    Txt.s("android.install.need_prepare")
                else -> Txt.s("main.game_missing")
            }
            syncUiState()
            return
        }
        saveConfig()
        if (calibrate && killGame()) {     // a live game would be brought back without reading the calibrate extra
            launchWhenGameExited(skipOpening, triesLeft = 25, calibrate = true)
            return
        }
        val intent = Intent(this, GameActivity::class.java)
            .putExtra(GameActivity.EXTRA_EDITION, edition)
            .putExtra(GameActivity.EXTRA_TOUCH_MODE, touchMode)
            .putExtra(GameActivity.EXTRA_TOUCH_LAYOUT, touchLayout)
            .putExtra(GameActivity.EXTRA_TOUCH_HAPTICS, touchHaptics)
            .putExtra(GameActivity.EXTRA_SKIP_OPENING, skipOpening || calibrate)
            .putExtra(GameActivity.EXTRA_CALIBRATE, calibrate)
        if (calibrate) intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TASK)
        if (noAnim) intent.addFlags(Intent.FLAG_ACTIVITY_NO_ANIMATION)
        startActivity(intent)
        if (noAnim) disableTransition(open = false)
    }

    // -- options / theme / edition switcher ------------------------------------------------------------------

    private fun selectEdition(target: String) {
        if (Edition.get(target) == null) return
        manualEditionSelected = true
        if (edition == target && cfg["edition"] == target) return
        cfg["edition"] = target
        saveConfig()
        edition = target
        message = ""
        refreshStatus(settle = false)
    }

    private fun toggleTheme() {
        val current = cfg["theme"] as? String ?: "system"
        cfg["theme"] = MetroThemes.next(current)
        saveConfig()
        theme = MetroThemes.resolve(cfg["theme"] as String, this)
        syncUiState()
    }

    private fun switchTab(dir: Int) {
        if (screen != Screen.OPTIONS) return
        optionsTab = (optionsTab + dir + MetroConfig.UI_TABS.size) % MetroConfig.UI_TABS.size
        syncUiState()
    }

    private fun setOptionValue(key: String, value: Any) {
        if (key == "touch_mode") {
            val v = value.toString()
            if (v in MetroConfig.TOUCH_MODE_VALUES) {
                touchMode = v
                getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("touch_mode", touchMode).apply()
                syncUiState()
            }
            return
        }
        if (key == "touch_layout") {
            val v = value.toString()
            if (v in MetroConfig.TOUCH_LAYOUT_VALUES) {
                touchLayout = v
                getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("touch_layout", touchLayout).apply()
                syncUiState()
            }
            return
        }
        if (key == "touch_haptics") {
            val v = MetroConfig.normalizeTouchHaptics(value.toString())
            touchHaptics = v
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("touch_haptics", touchHaptics).apply()
            saveConfig()
            syncUiState()
            return
        }
        if (key == "edition") {
            selectEdition(value.toString())
            return
        }
        cfg[key] = value
        saveConfig()
        if (key == "language") {
            Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
            languageTick++
        }
        if (key == "theme") theme = MetroThemes.resolve(cfg["theme"] as String, this)
        syncUiState()
    }

    private fun onOptionChanged(key: String, dir: Int) {
        if (key == "touch_mode") {
            val i = MetroConfig.TOUCH_MODE_VALUES.indexOf(touchMode).let { if (it < 0) 0 else it }
            touchMode = MetroConfig.TOUCH_MODE_VALUES[(i + dir + MetroConfig.TOUCH_MODE_VALUES.size) % MetroConfig.TOUCH_MODE_VALUES.size]
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("touch_mode", touchMode).apply()
            syncUiState()
            return
        }
        if (key == "touch_layout") {
            val i = MetroConfig.TOUCH_LAYOUT_VALUES.indexOf(touchLayout).let { if (it < 0) 0 else it }
            touchLayout = MetroConfig.TOUCH_LAYOUT_VALUES[(i + dir + MetroConfig.TOUCH_LAYOUT_VALUES.size) % MetroConfig.TOUCH_LAYOUT_VALUES.size]
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("touch_layout", touchLayout).apply()
            syncUiState()
            return
        }
        if (key == "touch_haptics") {
            val i = MetroConfig.TOUCH_HAPTICS_VALUES.indexOf(touchHaptics).let { if (it < 0) 2 else it }
            touchHaptics = MetroConfig.TOUCH_HAPTICS_VALUES[(i + dir + MetroConfig.TOUCH_HAPTICS_VALUES.size) % MetroConfig.TOUCH_HAPTICS_VALUES.size]
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("touch_haptics", touchHaptics).apply()
            saveConfig()
            syncUiState()
            return
        }
        if (key == "export_logs") {
            if (dir != 0) exportLogs()
            return
        }
        if (key == "calibrate_av") {
            if (dir != 0) launchGame(calibrate = true)
            return
        }
        if (key == "edition") {
            if (readyEditions.size >= 2) {
                val i = readyEditions.indexOf(edition).let { if (it < 0) 0 else it }
                val next = readyEditions[(i + dir + readyEditions.size) % readyEditions.size]
                selectEdition(next)
            }
            return
        }
        val cur = cfg[key] ?: return
        cfg[key] = MetroConfig.cycle(key, cur, dir)
        saveConfig()
        if (key == "language") {
            Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
            languageTick++
        }
        if (key == "theme") theme = MetroThemes.resolve(cfg["theme"] as String, this)
        syncUiState()
    }

    private fun exportLogs() {
        val names = LogShareProvider.SHARED_NAMES.filter { LogShareProvider.fileFor(this, it)?.isFile == true }
        if (names.isEmpty()) {
            message = Txt.s("android.log.nothing_export")
            syncUiState()
            return
        }
        val uris = ArrayList<Uri>(names.map { LogShareProvider.uriFor(it) })
        val send = Intent(Intent.ACTION_SEND_MULTIPLE).apply {
            type = "text/plain"
            putParcelableArrayListExtra(Intent.EXTRA_STREAM, uris)
            putExtra(Intent.EXTRA_SUBJECT, Txt.s("android.export.subject"))
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            clipData = ClipData.newRawUri("", uris[0]).also { cd ->
                uris.drop(1).forEach { cd.addItem(ClipData.Item(it)) }
            }
        }
        startActivity(Intent.createChooser(send, Txt.s("android.export.logs")))
        message = Txt.s("android.log.exporting", "names" to names.joinToString(", "))
        syncUiState()
    }

    // -- navigation & keys -----------------------------------------------------------------------------------

    private fun handleBack() {
        if (PrepareJob.busy) {
            PrepareJob.cancel(this)
            return
        }
        if (showCalibPrompt) {
            cfg["calib_prompted"] = true
            saveConfig()
            showCalibPrompt = false
            syncUiState()
            return
        }
        if (installWarningMissingEdition != null) {
            installWarningMissingEdition = null
            syncUiState()
            return
        }
        when (screen) {
            Screen.OPTIONS -> { screen = Screen.PLAY; syncUiState() }
            Screen.SETUP -> {
                if (setupBack) {
                    setupBack = false
                    screen = Screen.PLAY
                    syncUiState()
                } else {
                    finish()
                }
            }
            Screen.PLAY -> finish()
            Screen.LOADING -> {
                screen = if (readyEditions.isNotEmpty() || snapshot?.preparedSoExists == true) Screen.PLAY else Screen.SETUP
                syncUiState()
            }
        }
    }

    override fun dispatchKeyEvent(ev: KeyEvent): Boolean {
        if (ev.action == KeyEvent.ACTION_DOWN && ev.repeatCount == 0 && handleKey(ev)) return true
        return super.dispatchKeyEvent(ev)
    }

    private fun handleKey(ev: KeyEvent): Boolean {
        if (PrepareJob.busy && screen == Screen.LOADING) {
            if (ev.keyCode == KeyEvent.KEYCODE_BACK || ev.keyCode == KeyEvent.KEYCODE_ESCAPE) {
                PrepareJob.cancel(this)
                return true
            }
            return false
        }
        when (ev.keyCode) {
            KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BUTTON_B -> { handleBack(); return true }
            KeyEvent.KEYCODE_TAB -> {
                if (ev.isCtrlPressed) switchTab(if (ev.isShiftPressed) -1 else 1) else toggleTheme()
                return true
            }
            KeyEvent.KEYCODE_Y -> { toggleTheme(); return true }
            KeyEvent.KEYCODE_Q, KeyEvent.KEYCODE_BUTTON_L1 -> { switchTab(-1); return true }
            KeyEvent.KEYCODE_E, KeyEvent.KEYCODE_BUTTON_R1 -> { switchTab(1); return true }
        }
        return false
    }

    // -- status text -----------------------------------------------------------------------------------------

    private fun isoStatus(): Pair<String, String> {
        if (selectedIso == null) {
            return if (snapshot?.discReady == true)
                "ok" to Txt.s("android.status.disc", "value" to Txt.s("android.status.ok"))
            else "" to Txt.s("welcome.no_iso")
        }
        if (isoReading) return "" to (selectedIso!!.let { if (it is IsoExtractor.IsoSourceSpec.ContentUri) it.displayName else it.name() })
        val ed = selectedEdition
        if (ed != null) {
            val e = Edition.get(ed)
            if (e != null) return "ok" to Txt.s("welcome.ok", "title" to e.title, "id" to e.discId)
        }
        if (isoError != null) return "err" to Txt.s("welcome.unreadable", "error" to (isoError ?: "?"))
        if (selectedTitle != null) {
            return "err" to Txt.s("welcome.unsupported", "title" to (selectedTitle ?: "?"), "id" to (selectedDiscId ?: "?"))
        }
        return "err" to Txt.s("welcome.unreadable", "error" to "?")
    }

    private fun IsoExtractor.IsoSourceSpec.name(): String = when (this) {
        is IsoExtractor.IsoSourceSpec.LocalFile -> file.name
        is IsoExtractor.IsoSourceSpec.ContentUri -> displayName
    }
}
