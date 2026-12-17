package com.burnermanx.emotionalsense.metro

import android.Manifest
import android.app.Activity
import android.content.ClipData
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.OpenableColumns
import android.provider.Settings
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import java.io.File
import kotlin.math.max
import kotlin.math.min

/**
 * The Android launcher. Its look is the PC launcher's own (launcher/metro_gui.py + metro_theme.py): the two themes,
 * the background/header/selection-band PNGs, Lato/Noto CJK type, panels and screens SETUP / LOADING / PLAY / OPTIONS.
 * SAF picks the disc; the preparation runs on the device in a foreground service; the module is installed as a
 * signed mini-APK. Theme follows Android by default and launcher.json's `theme`; tapping Theme (or Y / Tab) swaps it.
 */
class LauncherActivity : Activity(), PrepareJob.Listener {

    companion object {
        private const val REQ_PICK_ISO = 1001
        private const val REQ_INSTALL_PERM = 1002
        private const val REQ_NOTIF_PERM = 1003
        private const val STATE_ISO_URI = "iso_uri"
        private const val STATE_ISO_NAME = "iso_name"
        private const val PREFS = "metro_prefs"
        const val EXTRA_RELAUNCH_EDITION = "relaunch_edition"
    }

    enum class Screen { SETUP, LOADING, PLAY, OPTIONS }

    private lateinit var canvasView: MetroCanvasView
    private lateinit var assets: MetroAssets
    private var cfg: MutableMap<String, Any> = HashMap()
    private var theme: MetroTheme = MetroThemes.LIGHT
    private var screen: Screen = Screen.SETUP
    private var setupBack = false
    private var setupSel = 0
    private var playSel = 0
    private var optionsTab = 0
    private var optionsSel = 0
    private var edition: String = Edition.DEFAULT
    private var snapshot: ModuleState.StatusSnapshot? = null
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

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        hideSystemUi()
        assets = MetroAssets(this)
        cfg = MetroConfig.load(filesDir)
        if (!File(filesDir, "launcher.json").isFile) MetroConfig.save(filesDir, cfg)
        edition = cfg["edition"] as? String ?: Edition.DEFAULT
        touchMode = getSharedPreferences(PREFS, MODE_PRIVATE).getString("touch_mode", "auto") ?: "auto"
        Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
        theme = MetroThemes.resolve(cfg["theme"] as? String ?: "system", this)

        canvasView = MetroCanvasView(this)
        setContentView(canvasView)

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
        if (!PrepareJob.busy) screen = if (snapshot?.preparedSoExists == true) Screen.PLAY else Screen.SETUP

        // Extract the kit early when possible, so the status shows it and the first Prepare is quicker.
        if (!PrepareJob.busy && !File(filesDir, "kit/kit_manifest.json").isFile) {
            Thread {
                try {
                    RecompPipeline.ensureKitExtracted(this, log = { line -> runOnUiThread { appendLog(line) } })
                    runOnUiThread { refreshStatus(settle = false); canvasView.invalidate() }
                } catch (t: Throwable) {
                    runOnUiThread { appendLog(Txt.s("android.log.kit_error", "error" to (t.message ?: "?"))); canvasView.invalidate() }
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

    private fun handleRelaunchIntent(inIntent: Intent?) {
        val targetEd = inIntent?.getStringExtra(EXTRA_RELAUNCH_EDITION)?.takeIf { Edition.get(it) != null } ?: return
        inIntent.removeExtra(EXTRA_RELAUNCH_EDITION)
        cfg = MetroConfig.load(filesDir)
        cfg["edition"] = targetEd
        edition = targetEd
        touchMode = inIntent.getStringExtra(GameActivity.EXTRA_TOUCH_MODE)
            ?: getSharedPreferences(PREFS, MODE_PRIVATE).getString("touch_mode", "auto") ?: "auto"
        Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
        theme = MetroThemes.resolve(cfg["theme"] as? String ?: "system", this)
        refreshStatus(settle = false)
        // Wait for the old :game process to finish exiting before spawning the new GameActivity.
        canvasView.postDelayed({ launchGame() }, 350L)
    }

    private fun hideSystemUi() {
        window.setFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN, WindowManager.LayoutParams.FLAG_FULLSCREEN)
        val flags = View.SYSTEM_UI_FLAG_LAYOUT_STABLE or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION or
            View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
            View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
        @Suppress("DEPRECATION")
        window.decorView.systemUiVisibility = flags
    }

    // -- state -----------------------------------------------------------------------------------------------

    private fun saveConfig() {
        MetroConfig.save(filesDir, cfg)
    }

    private fun refreshStatus(settle: Boolean) {
        readyEditions = ModuleState.preparedEditions(this)
        if (settle && readyEditions.isNotEmpty() && cfg["edition"] !in readyEditions) {
            cfg["edition"] = readyEditions[0]
            saveConfig()
        }
        edition = cfg["edition"] as? String ?: Edition.DEFAULT
        snapshot = ModuleState.evaluate(this, edition)
        if (PrepareJob.busy) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        clampSelection()
        if (::canvasView.isInitialized) canvasView.invalidate()
    }

    private fun clampSelection() {
        setupSel = setupSel.coerceIn(0, 1)
        val rows = playRows().size
        playSel = if (rows > 0) playSel.coerceIn(0, rows - 1) else 0
        val opts = visibleOptions().size
        optionsSel = if (opts > 0) optionsSel.coerceIn(0, opts - 1) else 0
    }

    private fun appendLog(line: String) {
        lastLog = line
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

    override fun onResume() {
        super.onResume()
        if (pendingInstallAfterPerm && Build.VERSION.SDK_INT >= 26 && packageManager.canRequestPackageInstalls()) {
            pendingInstallAfterPerm = false
            startInstallModule()
        } else {
            // The in-game options dialog writes launcher.json; take what it changed.
            val disk = MetroConfig.load(filesDir)
            cfg = disk
            edition = cfg["edition"] as? String ?: Edition.DEFAULT
            Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
            theme = MetroThemes.resolve(cfg["theme"] as? String ?: "system", this)
            refreshStatus(settle = true)
            if (screen == Screen.LOADING && !PrepareJob.busy && runningKind == null) {
                screen = if (snapshot?.preparedSoExists == true) Screen.PLAY else Screen.SETUP
            }
            canvasView.invalidate()
        }
    }

    override fun onConfigurationChanged(newConfig: android.content.res.Configuration) {
        super.onConfigurationChanged(newConfig)
        Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
        theme = MetroThemes.resolve(cfg["theme"] as? String ?: "system", this)
        canvasView.invalidate()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) hideSystemUi()
    }

    override fun onDestroy() {
        PrepareJob.detach(this)
        super.onDestroy()
    }

    // -- PrepareJob.Listener ---------------------------------------------------------------------------------

    override fun onLog(line: String) {
        lastLog = line
        if (screen == Screen.LOADING) canvasView.invalidate()
    }

    override fun onProgress(frac: Float, label: String) {
        progressFrac = frac
        progressLabel = label
        if (screen == Screen.LOADING) canvasView.invalidate()
    }

    override fun onFinished() {
        val kind = runningKind
        runningKind = null
        val fail = PrepareJob.failure
        refreshStatus(settle = true)
        if (kind == PrepareJob.Kind.INSTALL) {
            screen = Screen.PLAY
            playSel = 0
            message = when {
                fail == null -> Txt.s("android.log.module_installed")
                fail.contains("cancel", ignoreCase = true) -> Txt.s("prepare.cancelled")
                else -> Txt.s("android.log.install_failed", "error" to fail)
            }
        } else if (kind == PrepareJob.Kind.PREPARE) {
            if (snapshot?.preparedSoExists == true) {
                screen = Screen.PLAY
                playSel = 0
            } else {
                screen = Screen.SETUP
                setupSel = 0
            }
            message = when {
                fail == null -> ""
                fail.contains("cancel", ignoreCase = true) -> Txt.s("prepare.cancelled")
                else -> Txt.s("prepare.failed", "error" to fail)
            }
        }
        canvasView.invalidate()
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
            canvasView.invalidate()
        } else if (requestCode == REQ_INSTALL_PERM) {
            pendingInstallAfterPerm = false
            if (Build.VERSION.SDK_INT >= 26 && packageManager.canRequestPackageInstalls()) {
                startInstallModule()
            } else {
                message = Txt.s("android.log.install_grant")
                canvasView.invalidate()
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
                canvasView.invalidate()
            }
        }.start()
    }

    private fun canPrepare(): Boolean =
        if (selectedIso != null) !isoReading && selectedEdition != null
        else snapshot?.discReady == true

    private fun startPrepare() {
        if (PrepareJob.busy) return
        if (selectedIso != null) {
            if (isoReading) return
            if (selectedEdition == null) {
                message = if (selectedTitle != null) Txt.s("welcome.unsupported", "title" to (selectedTitle ?: "?"), "id" to (selectedDiscId ?: "?"))
                else Txt.s("android.pick_disc_first")
                canvasView.invalidate()
                return
            }
        } else if (snapshot?.discReady != true) {
            message = Txt.s("android.pick_disc_first")
            canvasView.invalidate()
            return
        }
        val target = if (selectedIso != null) selectedEdition ?: edition else edition
        if (cfg["edition"] != target) {
            cfg["edition"] = target
            saveConfig()
            edition = target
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
            canvasView.invalidate()
        }
    }

    private fun startInstallModule() {
        if (PrepareJob.busy) return
        val soFile = RecompPipeline.getBuiltGameSo(this, edition)
        if (!soFile.isFile) {
            message = Txt.s("android.install.need_prepare")
            canvasView.invalidate()
            return
        }
        if (Build.VERSION.SDK_INT >= 26 && !packageManager.canRequestPackageInstalls()) {
            pendingInstallAfterPerm = true
            message = Txt.s("android.log.install_grant")
            canvasView.invalidate()
            @Suppress("DEPRECATION")
            startActivityForResult(
                Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:$packageName")),
                REQ_INSTALL_PERM
            )
            return
        }
        requestNotificationPermission()
        message = ""
        val started = PrepareJob.start(this, PrepareJob.Kind.INSTALL) { ctx ->
            PrepareJob.progress(ctx, 0.1f, Txt.s("prepare.step.install"))
            PrepareJob.log(Txt.s("android.log.install_started"))
            val apk = GameModulePackager.buildAndSignModuleApk(ctx) { PrepareJob.log(it) }
            PrepareJob.progress(ctx, 0.8f, Txt.s("prepare.step.install"))
            GameModulePackager.installModuleApk(ctx, apk) { PrepareJob.log(it) }
        }
        if (started) {
            runningKind = PrepareJob.Kind.INSTALL
            screen = Screen.LOADING
            progressFrac = 0f
            progressLabel = Txt.s("prepare.step.install")
            canvasView.invalidate()
        }
    }

    private fun requestNotificationPermission() {
        if (Build.VERSION.SDK_INT >= 33 &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), REQ_NOTIF_PERM)
        }
    }

    private fun launchGame() {
        val snap = snapshot ?: ModuleState.evaluate(this, edition)
        if (snap.readiness != ReadinessState.READY) {
            message = when (snap.readiness) {
                ReadinessState.NEEDS_INSTALL -> Txt.s("android.install")
                ReadinessState.NEEDS_ISO, ReadinessState.NEEDS_PREPARE_FIRST, ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED ->
                    Txt.s("android.install.need_prepare")
                else -> Txt.s("main.game_missing")
            }
            canvasView.invalidate()
            return
        }
        saveConfig()
        startActivity(
            Intent(this, GameActivity::class.java)
                .putExtra(GameActivity.EXTRA_EDITION, edition)
                .putExtra(GameActivity.EXTRA_TOUCH_MODE, touchMode)
        )
    }

    // -- options / theme -------------------------------------------------------------------------------------

    fun visibleOptions(): List<String> {
        val keys = MetroConfig.UI_TABS.getOrElse(optionsTab) { MetroConfig.UI_TABS[0] }.second
        return keys.filter { k ->
            when (k) {
                "edition" -> readyEditions.size >= 2
                "export_logs" -> true
                else -> MetroConfig.EDITION_ONLY[k]?.let { it == edition } ?: true
            }
        }
    }

    private fun toggleTheme() {
        cfg["theme"] = MetroThemes.next(theme)
        saveConfig()
        theme = MetroThemes.resolve(cfg["theme"] as String, this)
        canvasView.invalidate()
    }

    private fun switchTab(dir: Int) {
        if (screen != Screen.OPTIONS) return
        optionsTab = (optionsTab + dir + MetroConfig.UI_TABS.size) % MetroConfig.UI_TABS.size
        optionsSel = 0
        canvasView.invalidate()
    }

    private fun onOptionChanged(key: String, dir: Int) {
        if (key == "touch_mode") {
            val i = MetroConfig.TOUCH_MODE_VALUES.indexOf(touchMode).let { if (it < 0) 0 else it }
            touchMode = MetroConfig.TOUCH_MODE_VALUES[(i + dir + MetroConfig.TOUCH_MODE_VALUES.size) % MetroConfig.TOUCH_MODE_VALUES.size]
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString("touch_mode", touchMode).apply()
            canvasView.invalidate()
            return
        }
        if (key == "export_logs") {
            if (dir != 0) exportLogs()
            return
        }
        if (key == "edition") {
            if (readyEditions.size >= 2) {
                val i = readyEditions.indexOf(edition).let { if (it < 0) 0 else it }
                val next = readyEditions[(i + dir + readyEditions.size) % readyEditions.size]
                cfg["edition"] = next
                saveConfig()
                edition = next
                refreshStatus(settle = false)
            }
            return
        }
        val cur = cfg[key] ?: return
        cfg[key] = MetroConfig.cycle(key, cur, dir)
        saveConfig()
        if (key == "language") Txt.useLanguage(MetroConfig.effectiveLanguage(cfg))
        if (key == "theme") theme = MetroThemes.resolve(cfg["theme"] as String, this)
        canvasView.invalidate()
    }

    private fun exportLogs() {
        val names = LogShareProvider.SHARED_NAMES.filter { LogShareProvider.fileFor(this, it)?.isFile == true }
        if (names.isEmpty()) {
            message = Txt.s("android.log.nothing_export")
            canvasView.invalidate()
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
        canvasView.invalidate()
    }

    // -- selection and actions -------------------------------------------------------------------------------

    fun playRows(): List<Pair<String, String>> {
        val rows = ArrayList<Pair<String, String>>()
        if (readyEditions.size >= 2) {
            rows.add("edition" to Txt.s("main.game", "name" to Edition.shortName(edition)))
        }
        when (snapshot?.readiness ?: ReadinessState.NEEDS_ISO) {
            ReadinessState.READY -> rows.add("play" to Txt.s("main.play"))
            ReadinessState.NEEDS_INSTALL -> rows.add("install" to Txt.s("android.install"))
            else -> rows.add("prepare" to Txt.s("welcome.continue"))
        }
        rows.add("options" to Txt.s("main.options"))
        rows.add("other_disc" to Txt.s("main.other_disc"))
        rows.add("quit" to Txt.s("main.quit"))
        return rows
    }

    private fun activatePlayRow(index: Int) {
        val row = playRows().getOrNull(index) ?: return
        when (row.first) {
            "edition" -> onOptionChanged("edition", 1)
            "play" -> launchGame()
            "install" -> startInstallModule()
            "prepare" -> startPrepare()
            "options" -> { screen = Screen.OPTIONS; optionsTab = 0; optionsSel = 0; message = ""; canvasView.invalidate() }
            "other_disc" -> { screen = Screen.SETUP; setupBack = true; setupSel = 0; message = ""; canvasView.invalidate() }
            "quit" -> finish()
        }
    }

    private fun activateSetupRow(index: Int) {
        if (index == 0) {
            message = ""
            pickIso()
        } else {
            if (!canPrepare()) {
                if (selectedIso != null && !isoReading && selectedEdition == null && selectedTitle != null) {
                    message = Txt.s("welcome.unsupported", "title" to (selectedTitle ?: "?"), "id" to (selectedDiscId ?: "?"))
                } else {
                    message = Txt.s("android.pick_disc_first")
                }
                canvasView.invalidate()
            } else {
                startPrepare()
            }
        }
    }

    private fun activateOptionRow(index: Int) {
        val keys = visibleOptions()
        val key = keys.getOrNull(index) ?: return
        onOptionChanged(key, 1)
    }

    private fun moveSelection(dir: Int) {
        when (screen) {
            Screen.SETUP -> setupSel = (setupSel + dir + 2) % 2
            Screen.PLAY -> {
                val n = playRows().size
                if (n > 0) playSel = (playSel + dir + n) % n
            }
            Screen.OPTIONS -> {
                val n = visibleOptions().size
                if (n > 0) optionsSel = (optionsSel + dir + n) % n
            }
            Screen.LOADING -> {}
        }
        canvasView.invalidate()
    }

    private fun changeSelection(dir: Int) {
        when (screen) {
            Screen.OPTIONS -> visibleOptions().getOrNull(optionsSel)?.let { onOptionChanged(it, dir) }
            Screen.PLAY -> if (playSel == 0 && readyEditions.size >= 2) onOptionChanged("edition", dir)
            Screen.SETUP -> {}
            Screen.LOADING -> {}
        }
    }

    private fun activateSelection() {
        when (screen) {
            Screen.SETUP -> activateSetupRow(setupSel)
            Screen.PLAY -> activatePlayRow(playSel)
            Screen.OPTIONS -> activateOptionRow(optionsSel)
            Screen.LOADING -> {}
        }
    }

    private fun handleBack() {
        if (PrepareJob.busy) {
            PrepareJob.cancelRequested.set(true)
            return
        }
        when (screen) {
            Screen.OPTIONS -> { screen = Screen.PLAY; optionsSel = 0; canvasView.invalidate() }
            Screen.SETUP -> {
                if (setupBack) {
                    setupBack = false
                    screen = Screen.PLAY
                    canvasView.invalidate()
                } else {
                    finish()
                }
            }
            Screen.PLAY -> finish()
            Screen.LOADING -> {
                screen = if (snapshot?.preparedSoExists == true) Screen.PLAY else Screen.SETUP
                canvasView.invalidate()
            }
        }
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        handleBack()
    }

    // -- keys and gamepad ------------------------------------------------------------------------------------

    override fun dispatchKeyEvent(ev: KeyEvent): Boolean {
        if (ev.action == KeyEvent.ACTION_DOWN && ev.repeatCount == 0 && handleKey(ev)) return true
        return super.dispatchKeyEvent(ev)
    }

    private fun handleKey(ev: KeyEvent): Boolean {
        if (PrepareJob.busy && screen == Screen.LOADING) {
            if (ev.keyCode == KeyEvent.KEYCODE_BACK || ev.keyCode == KeyEvent.KEYCODE_ESCAPE) {
                PrepareJob.cancelRequested.set(true)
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
            KeyEvent.KEYCODE_Q -> { switchTab(-1); return true }
            KeyEvent.KEYCODE_E -> { switchTab(1); return true }
            KeyEvent.KEYCODE_BUTTON_L1 -> { switchTab(-1); return true }
            KeyEvent.KEYCODE_BUTTON_R1 -> { switchTab(1); return true }
            KeyEvent.KEYCODE_DPAD_UP -> { moveSelection(-1); return true }
            KeyEvent.KEYCODE_DPAD_DOWN -> { moveSelection(1); return true }
            KeyEvent.KEYCODE_DPAD_LEFT -> { changeSelection(-1); return true }
            KeyEvent.KEYCODE_DPAD_RIGHT -> { changeSelection(1); return true }
            KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER,
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_SPACE -> { activateSelection(); return true }
        }
        return false
    }

    // -- status text -----------------------------------------------------------------------------------------

    fun isoStatus(): Pair<String, String> {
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

    fun currentSnapshot(): ModuleState.StatusSnapshot? = snapshot

    // -- the view --------------------------------------------------------------------------------------------

    private class Hit(val l: Float, val t: Float, val r: Float, val b: Float, val action: () -> Unit)

    inner class MetroCanvasView(context: Context) : View(context) {
        private val hitList = ArrayList<Hit>()
        private var logicalW = 960f
        private val logicalH = 540f

        init {
            setWillNotDraw(false)
            isFocusable = true
            isFocusableInTouchMode = true
        }

        private fun scale(): Float = if (height > 0) height / logicalH else 1f

        override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
            super.onSizeChanged(w, h, oldw, oldh)
            if (h > 0) logicalW = logicalH * w / h
        }

        override fun onDraw(canvas: Canvas) {
            hitList.clear()
            val s = scale()
            logicalW = logicalH * width / max(1, height)
            canvas.save()
            canvas.scale(s, s)
            val bg = assets.bitmap(theme.name, "bg")
            val dst = RectF(0f, 0f, logicalW, logicalH)
            val bmpPaint = Paint(Paint.FILTER_BITMAP_FLAG)
            canvas.drawBitmap(bg, null, dst, bmpPaint)

            when (screen) {
                Screen.SETUP -> drawSetup(canvas)
                Screen.LOADING -> drawLoading(canvas)
                Screen.PLAY -> drawPlay(canvas)
                Screen.OPTIONS -> drawOptions(canvas)
            }

            val ver = Txt.s("main.version", "version" to BuildConfig.VERSION_NAME)
            val vw = textImageWidth(ver, 14f, "ui")
            drawText(canvas, ver, logicalW - 24f - vw, logicalH - 34f, 14f, theme.dim)
            canvas.restore()
        }

        // -- text --

        private val latin: Typeface get() = assets.latin ?: Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)

        private fun cjkFor(kind: String): Typeface? =
            if (kind == "ui") assets.cjk(Txt.language) else null

        private fun useCjk(ch: Char): Boolean = ch.code >= 0x2000

        private fun runs(text: String, cjk: Typeface?): List<Pair<String, Typeface>> {
            if (cjk == null) return listOf(text to latin)
            val out = ArrayList<Pair<String, Typeface>>()
            val sb = StringBuilder()
            var curCjk = false
            var has = false
            for (ch in text) {
                val c = useCjk(ch)
                if (has && c != curCjk) {
                    out.add(sb.toString() to if (curCjk) cjk else latin)
                    sb.setLength(0)
                }
                curCjk = c
                has = true
                sb.append(ch)
            }
            if (sb.isNotEmpty()) out.add(sb.toString() to if (curCjk) cjk else latin)
            return out
        }

        private fun runPaint(size: Float, color: Int, tf: Typeface): Paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textSize = size
            this.color = color
            typeface = tf
        }

        private fun metric(size: Float, tf: Typeface): Paint.FontMetrics = runPaint(size, Color.BLACK, tf).fontMetrics

        private fun glyphWidth(text: String, size: Float, kind: String): Float {
            val cjk = cjkFor(kind)
            var w = 0f
            for ((run, tf) in runs(text, cjk)) w += runPaint(size, Color.BLACK, tf).measureText(run)
            return w
        }

        private fun textImageWidth(text: String, size: Float, kind: String): Float = glyphWidth(text, size, kind) + 14f

        private fun ascent(size: Float, kind: String): Float {
            val a1 = -metric(size, latin).ascent
            val cjk = cjkFor(kind)
            val a2 = cjk?.let { -metric(size, it).ascent } ?: 0f
            return max(a1, a2)
        }

        /** Draws like metro_theme.text_image: composite top-left (left, top), 6 px padding, 14 px extra width. */
        private fun drawText(
            canvas: Canvas, text: String, left: Float, top: Float, size: Float, color: Int,
            kind: String = "ui", shadow: Boolean? = null, slant: Float? = null, stroke: Int? = null
        ): Float {
            if (text.isEmpty()) return 14f
            val cjk = cjkFor(kind)
            val sh = shadow ?: theme.shadow
            val sl = slant ?: when {
                kind == "title" -> theme.slant
                Txt.language == "ja" || Txt.language == "ko" -> if (theme.slant > 0f) 0.16f else 0f
                else -> 0f
            }
            val base = 6f + ascent(size, kind)
            canvas.save()
            canvas.translate(left, top)
            if (sl != 0f) canvas.skew(sl, 0f)
            if (sh) {
                for ((run, tf) in runs(text, cjk)) {
                    val p = runPaint(size, Color.argb(120, 0, 0, 0), tf)
                    canvas.drawText(run, 8f, base + 3f, p)
                }
            }
            if (stroke != null) {
                for ((run, tf) in runs(text, cjk)) {
                    val p = runPaint(size, stroke, tf).apply {
                        style = Paint.Style.STROKE
                        strokeWidth = 2.5f
                    }
                    canvas.drawText(run, 6f, base, p)
                }
            }
            var x = 6f
            for ((run, tf) in runs(text, cjk)) {
                val p = runPaint(size, color, tf)
                canvas.drawText(run, x, base, p)
                x += p.measureText(run)
            }
            canvas.restore()
            return glyphWidth(text, size, kind) + 14f
        }

        private fun wrapText(text: String, size: Float, width: Float, kind: String = "ui"): List<String> {
            val lines = ArrayList<String>()
            val cjk = Txt.language == "ja" || Txt.language == "ko"
            val tokens = if (cjk) Regex("[A-Za-z0-9_.,:;%/+\\-()\\[\\]]+|.").findAll(text).map { it.value }.toList()
            else text.split(" ")
            var cur = ""
            for (tok in tokens) {
                val trial = if (cjk) cur + tok else if (cur.isEmpty()) tok else "$cur $tok"
                if (glyphWidth(trial, size, kind) <= width || cur.isEmpty() || (cjk && tok in "）)、。，．：；！？」』")) {
                    cur = trial
                } else {
                    lines.add(cur)
                    cur = tok
                }
            }
            if (cur.isNotEmpty()) lines.add(cur)
            if (lines.isEmpty()) lines.add("")
            return lines
        }

        // -- shapes --

        private fun drawTriangle(canvas: Canvas, cx: Float, cy: Float, dir: Int, color: Int) {
            val p = Path()
            if (dir < 0) {
                p.moveTo(cx - 6f, cy); p.lineTo(cx + 6f, cy - 8f); p.lineTo(cx + 6f, cy + 8f)
            } else {
                p.moveTo(cx + 6f, cy); p.lineTo(cx - 6f, cy - 8f); p.lineTo(cx - 6f, cy + 8f)
            }
            p.close()
            canvas.drawPath(p, Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color; style = Paint.Style.FILL })
        }

        private fun drawUpDown(canvas: Canvas, x: Float, y: Float, color: Int) {
            val p = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color; style = Paint.Style.FILL }
            val up = Path().apply { moveTo(x + 10f, y); lineTo(x + 1f, y + 9f); lineTo(x + 19f, y + 9f); close() }
            val down = Path().apply { moveTo(x + 10f, y + 20f); lineTo(x + 1f, y + 11f); lineTo(x + 19f, y + 11f); close() }
            canvas.drawPath(up, p)
            canvas.drawPath(down, p)
        }

        private fun drawFooterGlyph(canvas: Canvas, x: Float, y: Float, ok: Boolean, color: Int) {
            val cross = (cfg["confirm"] == "cross")
            val circle = (ok != cross)
            val p = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                this.color = color
                style = Paint.Style.STROKE
                strokeWidth = 3f
            }
            if (circle) {
                canvas.drawCircle(x + 10f, y + 10f, 10f, p)
            } else {
                canvas.drawLine(x + 2f, y + 2f, x + 18f, y + 18f, p)
                canvas.drawLine(x + 18f, y + 2f, x + 2f, y + 18f, p)
            }
        }

        private fun drawPanel(canvas: Canvas, x: Float, y: Float, w: Float, h: Float) {
            val fill = Paint(Paint.ANTI_ALIAS_FLAG)
            if (theme.name == "light") {
                fill.shader = LinearGradient(0f, y, 0f, y + h,
                    Color.argb(236, 255, 255, 255), Color.argb(226, 255, 251, 240), Shader.TileMode.CLAMP)
                canvas.drawRoundRect(x, y, x + w, y + h, 20f, 20f, fill)
                val border = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                    color = Color.argb(255, 222, 198, 140)
                    style = Paint.Style.STROKE
                    strokeWidth = 2f
                }
                canvas.drawRoundRect(x, y, x + w, y + h, 20f, 20f, border)
                canvas.drawRoundRect(x + 5f, y + 5f, x + 69f, y + 9f, 2f, 2f,
                    Paint(Paint.ANTI_ALIAS_FLAG).apply { color = theme.accent2 })
            } else {
                fill.shader = LinearGradient(0f, y, 0f, y + h,
                    Color.argb(238, 24, 24, 30), Color.argb(240, 8, 8, 10), Shader.TileMode.CLAMP)
                canvas.drawRect(x, y, x + w, y + h, fill)
                val border = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                    color = Color.rgb(70, 70, 80)
                    style = Paint.Style.STROKE
                    strokeWidth = 1f
                }
                canvas.drawRect(x, y, x + w, y + h, border)
                val br = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                    color = theme.accent
                    style = Paint.Style.STROKE
                    strokeWidth = 4f
                }
                canvas.drawLine(x, y + 22f, x, y, br)
                canvas.drawLine(x, y, x + 22f, y, br)
                canvas.drawLine(x + w, y + h - 22f, x + w, y + h, br)
                canvas.drawLine(x + w, y + h, x + w - 22f, y + h, br)
            }
        }

        private fun drawPanelLines(canvas: Canvas, x: Float, y: Float, w: Float, h: Float, lines: List<Pair<String, Int>>, size: Float = 19f) {
            drawPanel(canvas, x, y, w, h)
            var yy = y + 12f
            for ((ln, col) in lines) {
                drawText(canvas, ln, x + 20f, yy, size, col)
                yy += size + 9f
            }
        }

        private fun drawProgressBar(canvas: Canvas, x0: Float, x1: Float, y: Float, frac: Float) {
            canvas.drawRect(x0, y, x1, y + 8f, Paint(Paint.ANTI_ALIAS_FLAG).apply { color = theme.barBg })
            val fx = x0 + (x1 - x0) * frac.coerceIn(0f, 1f)
            if (fx > x0) {
                val p = Paint(Paint.ANTI_ALIAS_FLAG)
                p.shader = LinearGradient(x0, y, fx, y, theme.barA, theme.barB, Shader.TileMode.CLAMP)
                canvas.drawRect(x0, y, fx, y + 8f, p)
            }
        }

        private fun drawBand(canvas: Canvas, x: Float, y: Float, w: Float, h: Float) {
            val bmp = assets.bitmap(theme.name, "band")
            canvas.drawBitmap(bmp, null, RectF(x, y, x + w, y + h), Paint(Paint.FILTER_BITMAP_FLAG))
        }

        // -- title / tab bar / footer --

        private fun drawTitle(canvas: Canvas, header: String, chrome: String, accent: String) {
            val hb = assets.bitmap(theme.name, "header")
            canvas.drawBitmap(hb, null, RectF(0f, 26f, 420f, 72f), Paint(Paint.FILTER_BITMAP_FLAG))
            drawText(canvas, header, 22f, 30f, 24f, theme.onBand, "title", shadow = false, slant = 0f)
            val w = drawText(canvas, chrome, 50f, 80f, 58f, theme.titleA, "title")
            drawText(canvas, accent, 50f + w - 14f, 80f, 58f, theme.titleB, "title",
                stroke = if (theme.name == "dark") Color.BLACK else null)
        }

        private fun drawChip(canvas: Canvas, x: Float, y: Float, w: Float, h: Float, dir: Int, action: () -> Unit) {
            val r = RectF(x, y, x + w, y + h)
            canvas.drawRoundRect(r, 6f, 6f, Paint(Paint.ANTI_ALIAS_FLAG).apply { color = theme.chip })
            canvas.drawRoundRect(r, 6f, 6f, Paint(Paint.ANTI_ALIAS_FLAG).apply {
                color = theme.chipEdge; style = Paint.Style.STROKE; strokeWidth = 1.5f
            })
            drawTriangle(canvas, x + w / 2f, y + h / 2f, dir, theme.text)
            hitList.add(Hit(x, y, x + w, y + h, action))
        }

        private fun drawTabBar(canvas: Canvas) {
            val y = 148f
            var x = 32f
            drawChip(canvas, x, y + 2f, 30f, 24f, -1) { switchTab(-1) }
            x += 30f + 18f
            for ((i, tab) in MetroConfig.UI_TABS.withIndex()) {
                val name = Txt.s("options.tab.${tab.first}")
                val cur = i == optionsTab
                val w = drawText(canvas, name, x, y + 2f, 20f, if (cur) theme.text else theme.dim)
                if (cur) {
                    canvas.drawRect(x, y + 34f, x + w - 14f, y + 36f,
                        Paint(Paint.ANTI_ALIAS_FLAG).apply { color = theme.accent })
                }
                val ix = x
                hitList.add(Hit(ix, y, ix + w, y + 34f) { optionsTab = i; optionsSel = 0; canvasView.invalidate() })
                x += w + 26f
            }
            drawChip(canvas, x - 8f, y + 2f, 30f, 24f, 1) { switchTab(1) }
            val keys = "Q / E   Ctrl+Tab"
            val kw = textImageWidth(keys, 14f, "ui")
            drawText(canvas, keys, logicalW - 24f - kw, y + 8f, 14f, theme.dim)
        }

        private fun drawFooter(canvas: Canvas, back: Boolean, ok: Boolean, move: Boolean) {
            val y = logicalH - 40f
            val col = theme.text
            var x = 56f
            if (ok) {
                drawFooterGlyph(canvas, x, y, true, col)
                val im = drawText(canvas, Txt.s("nav.ok") + "  Enter", x + 28f, y - 3f, 17f, col)
                hitList.add(Hit(x, y - 6f, x + 28f + im, y + 24f) { activateSelection() })
                x += 28f + im + 26f
            }
            if (back) {
                drawFooterGlyph(canvas, x, y, false, col)
                val im = drawText(canvas, Txt.s("nav.back") + "  Esc", x + 28f, y - 3f, 17f, col)
                hitList.add(Hit(x, y - 6f, x + 28f + im, y + 24f) { handleBack() })
                x += 28f + im + 26f
            }
            if (move) {
                drawUpDown(canvas, x, y, col)
                val im = drawText(canvas, Txt.s("nav.move"), x + 28f, y - 3f, 17f, col)
                x += 28f + im + 26f
            }
            val label = Txt.s("nav.theme") + "  Y  Tab"
            val im = drawText(canvas, label, x, y - 3f, 17f, col)
            hitList.add(Hit(x - 4f, y - 6f, x + im + 4f, y + 24f) { toggleTheme() })
        }

        // -- screens --

        private fun drawSetup(canvas: Canvas) {
            drawTitle(canvas, "SETUP", "GAME ", "DISC")
            val panelX = 56f
            val panelW = logicalW - 112f
            val contentW = logicalW - 160f
            val lines = ArrayList<Pair<String, Int>>()
            for (ln in wrapText(Txt.s("welcome.body"), 19f, contentW)) lines.add(ln to theme.text)
            lines.add(Txt.s("welcome.data", "path" to filesDir.absolutePath) to theme.dim)
            if (readyEditions.isNotEmpty()) {
                lines.add(Txt.s("welcome.have_game", "names" to readyEditions.joinToString(", ") { Edition.shortName(it) }) to theme.ok)
            }
            val st = isoStatus()
            for (ln in wrapText(st.second, 19f, contentW).take(2)) {
                lines.add(ln to (if (st.first == "ok") theme.ok else if (st.first == "err") theme.err else theme.dim))
            }
            val panelY = 168f
            val panelH = 24f + lines.size * 28f
            drawPanelLines(canvas, panelX, panelY, panelW, panelH, lines)

            val itemsY = panelY + panelH + 36f
            val step = 50f
            val labels = listOf(Txt.s("welcome.browse"), Txt.s("welcome.continue"))
            val enabled = listOf(true, canPrepare())
            for (i in labels.indices) {
                val yy = itemsY + i * step
                val sel = i == setupSel
                if (sel) drawBand(canvas, 32f, yy - 16f, logicalW * 0.625f, 70f)
                val col = if (sel) (if (enabled[i]) theme.onBand else Color.rgb(200, 210, 220))
                else (if (enabled[i]) theme.text else theme.dim)
                drawText(canvas, labels[i], 64f, yy - 2f, 30f, col)
                val idx = i
                hitList.add(Hit(24f, yy - 14f, min(logicalW - 24f, logicalW * 0.625f + 8f), yy + step - 10f) {
                    if (setupSel != idx) { setupSel = idx; canvasView.invalidate() } else activateSetupRow(idx)
                })
            }
            if (message.isNotEmpty()) {
                val msg = wrapText(message, 17f, contentW).firstOrNull() ?: message
                drawText(canvas, msg, 56f, logicalH - 78f, 17f, theme.err)
            }
            drawFooter(canvas, back = setupBack, ok = true, move = true)
        }

        private fun drawLoading(canvas: Canvas) {
            drawTitle(canvas, "LOADING", "BUILD ", "${(progressFrac * 100).toInt()}%")
            val x0 = 56f
            val x1 = logicalW - 56f
            drawProgressBar(canvas, x0, x1, 330f, progressFrac)
            drawText(canvas, progressLabel, 56f, 270f, 32f, theme.text)
            val lines = ArrayList<Pair<String, Int>>()
            for (ln in wrapText(Txt.s("prepare.first_run"), 19f, logicalW - 160f)) lines.add(ln to theme.text)
            if (lastLog.isNotEmpty()) {
                val ll = if (lastLog.length > 110) lastLog.take(110) else lastLog
                lines.add(ll to theme.dim)
            }
            if (message.isNotEmpty()) {
                for (ln in wrapText(message, 19f, logicalW - 160f).take(2)) lines.add(ln to theme.err)
            }
            drawPanelLines(canvas, 56f, 372f, logicalW - 112f, 24f + lines.size * 28f, lines)
            drawFooter(canvas, back = true, ok = false, move = false)
        }

        private fun moduleStatusValue(s: ModuleState.StatusSnapshot): Pair<String, Int> = when (s.readiness) {
            ReadinessState.READY -> Txt.s("android.status.module_ready", "version" to s.installedVersionCode) to theme.ok
            ReadinessState.NEEDS_INSTALL -> Txt.s("android.status.not_installed") to theme.dim
            ReadinessState.NEEDS_ISO, ReadinessState.NEEDS_PREPARE_FIRST -> Txt.s("android.status.needs_prepare") to theme.dim
            ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED -> Txt.s("android.status.needs_reprepare") to theme.dim
        }

        private fun drawPlay(canvas: Canvas) {
            drawTitle(canvas, "PLAY", "EMOTIONALSENSE-", "METRO")
            val s = snapshot ?: ModuleState.evaluate(this@LauncherActivity, edition)
            val panelX = 56f
            val panelW = logicalW - 112f
            val lines = ArrayList<Pair<String, Int>>()
            lines.add(Txt.s("main.game", "name" to Edition.shortName(edition)) to theme.accent)
            val (modText, _) = moduleStatusValue(s)
            val status = listOf(
                Txt.s("android.status.module", "value" to modText),
                Txt.s("android.status.disc", "value" to (if (s.discReady) Txt.s("android.status.ok") else Txt.s("android.status.absent"))),
                Txt.s("android.status.kit", "value" to (if (File(filesDir, "kit/kit_manifest.json").isFile) s.shortStamp else Txt.s("android.status.extracting")))
            ).joinToString("   ")
            lines.add(status to theme.text)
            if (message.isNotEmpty()) {
                val msg = wrapText(message, 19f, logicalW - 160f).firstOrNull() ?: message
                lines.add(msg to theme.accent)
            } else {
                lines.add(Txt.s("main.data_path", "path" to filesDir.absolutePath) to theme.dim)
            }
            val panelY = 156f
            val panelH = 24f + lines.size * 28f
            drawPanelLines(canvas, panelX, panelY, panelW, panelH, lines)

            val rows = playRows()
            val y0 = panelY + panelH + 28f
            val step = if (rows.size >= 5) 32f else 40f
            for (i in rows.indices) {
                val yy = y0 + i * step
                val sel = i == playSel
                if (sel) drawBand(canvas, 32f, yy - 16f, min(logicalW * 0.625f, logicalW - 48f), 70f)
                drawText(canvas, rows[i].second, 64f, yy - 2f, 30f, if (sel) theme.onBand else theme.text)
                val idx = i
                hitList.add(Hit(24f, yy - 14f, min(logicalW - 24f, logicalW * 0.625f + 8f), yy + step - 10f) {
                    if (playSel != idx) { playSel = idx; canvasView.invalidate() } else activatePlayRow(idx)
                })
            }
            drawFooter(canvas, back = false, ok = true, move = true)
        }

        private fun optionLabel(key: String): String = when (key) {
            "touch_mode" -> Txt.s("android.opt.touch_mode")
            "export_logs" -> Txt.s("android.export.logs")
            else -> Txt.s("opt.$key")
        }

        private fun optionValue(key: String): String {
            if (key == "export_logs") return ""
            if (key == "touch_mode") return Txt.s("val.$touchMode")
            val v = cfg[key] ?: return ""
            if (key == "edition") return Edition.shortName(v as String)
            if (v is Boolean) return Txt.s(if (v) "val.on" else "val.off")
            val s = v.toString()
            return when {
                key == "scale" || key == "internal_scale" -> if (s == "0") Txt.s("val.auto") else "${s}x"
                key == "audio_offset" -> {
                    val n = s.toIntOrNull() ?: 0
                    if (n == 0) "0 ms" else (if (n > 0) "+$n" else "$n") + " ms"
                }
                key == "high_fps" && s.all { it.isDigit() } -> "$s Hz"
                key == "audio_buf" && s.all { it.isDigit() } -> "$s ms"
                key == "tex_pack" && s !in MetroConfig.TEX_PACK_VALUES -> Txt.s("val.tex_pack.custom", "name" to File(s).name)
                key == "language" -> if (s == "auto") Txt.s("val.auto") else Txt.languageNames()[s] ?: s
                key == "theme" -> if (s == "system") Txt.s("val.system") + " (" + Txt.s("val.${theme.name}") + ")" else Txt.s("val.$s")
                else -> {
                    val k1 = "val.$key.$s"
                    when {
                        Txt.has(k1) -> Txt.s(k1)
                        Txt.has("val.$s") -> Txt.s("val.$s")
                        else -> s
                    }
                }
            }
        }

        private fun optionHint(key: String): String = when (key) {
            "touch_mode" -> Txt.s("android.hint.touch_mode")
            "export_logs" -> Txt.s("android.hint.export_logs")
            else -> Txt.s("hint.$key")
        }

        private fun drawOptions(canvas: Canvas) {
            drawTitle(canvas, "OPTIONS", "GAME ", "OPTIONS")
            drawTabBar(canvas)
            val keys = visibleOptions()
            val n = keys.size
            val y0 = 200f
            val step = if (n > 0) min(34f, 240f / n) else 34f
            val fs = if (step >= 30f) 24f else max(13f, step - 4f)
            val sel = if (n > 0) optionsSel.coerceIn(0, n - 1) else 0
            for (i in 0 until n) {
                val key = keys[i]
                val label = optionLabel(key)
                val value = optionValue(key)
                val y = y0 + i * step
                val isSel = i == sel
                if (isSel) drawBand(canvas, 32f, y - 14f, logicalW - 112f, 64f)
                drawText(canvas, label, 56f, y - 2f, fs, if (isSel) theme.onBand else theme.text)
                var vw = 0f
                if (value.isNotEmpty()) {
                    vw = textImageWidth(value, fs, "ui")
                    val base = logicalW - 100f
                    val vx = base - vw - 28f
                    drawText(canvas, value, vx, y - 2f, fs, if (isSel) theme.onBand else theme.dim)
                    if (isSel && key != "export_logs") {
                        drawTriangle(canvas, base - vw - 46f, y + 12f, -1, theme.onBand)
                        drawTriangle(canvas, base + 16f, y + 12f, 1, theme.onBand)
                    }
                }
                val rowX0 = 32f
                val rowX1 = logicalW - 32f
                val rowY0 = y - 8f
                val rowY1 = y + step - 8f
                val idx = i
                hitList.add(Hit(rowX0, rowY0, rowX1, rowY1) {
                    if (optionsSel != idx) {
                        optionsSel = idx
                        canvasView.invalidate()
                    } else {
                        onOptionChanged(key, 1)
                    }
                })
                if (isSel && value.isNotEmpty() && key != "export_logs") {
                    val base = logicalW - 100f
                    val leftC = base - vw - 46f
                    val rightC = base + 16f
                    hitList.add(Hit(leftC - 14f, y - 2f, leftC + 14f, y + 26f) { onOptionChanged(key, -1) })
                    hitList.add(Hit(rightC - 14f, y - 2f, rightC + 14f, y + 26f) { onOptionChanged(key, 1) })
                }
            }
            if (n > 0) {
                val hint = wrapText(optionHint(keys[sel]), 15f, logicalW - 100f).take(3)
                for ((j, ln) in hint.withIndex()) drawText(canvas, ln, 56f, 447f + j * 18f, 15f, theme.dim)
            }
            drawFooter(canvas, back = true, ok = true, move = true)
        }

        override fun onTouchEvent(event: MotionEvent): Boolean {
            if (event.actionMasked == MotionEvent.ACTION_DOWN) {
                val s = scale()
                val x = event.x / s
                val y = event.y / s
                for (i in hitList.indices.reversed()) {
                    val h = hitList[i]
                    if (x >= h.l && x <= h.r && y >= h.t && y <= h.b) {
                        h.action()
                        return true
                    }
                }
            }
            return true
        }
    }
}
