package com.burnermanx.emotionalsense.metro

import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.hardware.input.InputManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.RelativeLayout
import org.libsdl.app.SDLActivity
import java.io.File

/**
 * Runs the game module installed on the device (the mini-APK's library, loaded with System.load in SDLActivity's
 * loadLibraries) with the options of `launcher.json`. The edition chooses which library; the launcher passes the
 * data folder, the shared Memory Stick and the launcher.json folder to the host.
 */
class GameActivity : SDLActivity(), InputManager.InputDeviceListener {

    companion object {
        const val EXTRA_EDITION = "edition"
        const val EXTRA_TOUCH_MODE = "touch_mode"
        const val EXTRA_TOUCH_LAYOUT = "touch_layout"
        const val EXTRA_TOUCH_HAPTICS = "touch_haptics"
        const val EXTRA_SKIP_OPENING = "skip_opening"
        const val EXTRA_CALIBRATE = "calibrate"

        @JvmStatic
        external fun nativeSetTouchState(buttons: Int, lx: Int, ly: Int, triggers: Int)

        @JvmStatic
        external fun nativeOnTitle(): Boolean

        @JvmStatic
        external fun nativeOpenOptions()

        @JvmStatic
        external fun nativeGetTouchContext(): Int

        fun safeSetTouchState(buttons: Int, lx: Int, ly: Int, triggers: Int) {
            try {
                nativeSetTouchState(buttons, lx, ly, triggers)
            } catch (_: UnsatisfiedLinkError) {
            }
        }

        fun safeOnTitle(): Boolean = try {
            nativeOnTitle()
        } catch (_: UnsatisfiedLinkError) {
            false
        }

        fun safeOpenOptions() {
            try {
                nativeOpenOptions()
            } catch (_: UnsatisfiedLinkError) {
            }
        }

        fun safeGetTouchContext(): Int = try {
            nativeGetTouchContext()
        } catch (_: UnsatisfiedLinkError) {
            0
        }
    }

    private val edition: String get() =
        intent?.getStringExtra(EXTRA_EDITION)?.takeIf { Edition.get(it) != null } ?: Edition.DEFAULT

    private var overlay: TouchControlsOverlay? = null
    private var titleBar: LinearLayout? = null
    private val contextHandler = Handler(Looper.getMainLooper())
    private val contextPoll = object : Runnable {
        override fun run() {
            AppUpdate.answerRequest(this@GameActivity)   // the game's "Check for updates"
            val ctx = safeGetTouchContext()
            val ov = overlay
            if (ov != null && ov.visibility == View.VISIBLE) {
                ov.updateContext(ctx)
            }
            val bar = titleBar
            if (bar != null) {
                val show = if ((ctx and (1 shl 12)) != 0) {
                    (ctx and 0xF) == TouchControlsOverlay.SCENE_BOOT_OR_TITLE && safeOnTitle()
                } else {
                    safeOnTitle()
                }
                val want = if (show) View.VISIBLE else View.GONE
                if (bar.visibility != want) bar.visibility = want
            }
            contextHandler.postDelayed(this, 80L)
        }
    }
    private var touchMode: String = "auto"
    private var touchLayout: String = "adaptive"
    private var touchHaptics: String = "medium"
    private var inputManager: InputManager? = null
    private var gamepadInputSeen: Boolean = false
    private var layoutBuilt: Boolean = false
    private var switching: Boolean = false

    override fun getLibraries(): Array<String> = arrayOf("SDL2", "avutil", "avcodec")

    override fun loadLibraries() {
        super.loadLibraries()
        val soFile = GameModulePackager.getInstalledModuleSo(this, edition)
        if (soFile != null) System.load(soFile.absolutePath)
    }

    override fun getMainSharedObject(): String {
        val soFile = GameModulePackager.getInstalledModuleSo(this, edition)
            ?: throw IllegalStateException("Game module ${GameModulePackager.MODULE_PACKAGE} is not installed")
        return soFile.absolutePath
    }

    private fun setEnv(k: String, v: String) = nativeSetenv(k, v)

    private fun applyLaunchEnvironment() {
        val cfg = MetroConfig.load(filesDir)
        if (cfg["verbose"] == true) setEnv("EMOTIONALSENSE_METRO_LOG", "1")
        if (cfg["perf"] == true) setEnv("EMOTIONALSENSE_METRO_PERF", "1")
        if (cfg["trace_audio"] == true) setEnv("EMOTIONALSENSE_METRO_TRACE_AUDIO", "1")
        if (cfg["link_charts"] == "off") setEnv("EMOTIONALSENSE_METRO_LINK_CHARTS", "0")
        if (intent?.getBooleanExtra(EXTRA_SKIP_OPENING, false) == true) {
            setEnv("EMOTIONALSENSE_METRO_SKIP_OPENING", "1")
            setEnv("EMOTIONALSENSE_UPDATE_SHOWN", "1")   // a switch or restart, not a new opening of the game
        }
        if (intent?.getBooleanExtra(EXTRA_CALIBRATE, false) == true) {
            setEnv("EMOTIONALSENSE_METRO_CALIBRATE", "1")
        }
        setEnv("EMOTIONALSENSE_METRO_TOUCH_HAPTICS", touchHaptics)
        setEnv("EMOTIONALSENSE_LAUNCHER_BACK", "1")
        // Experiments through adb: extra KEY=VALUE pairs in <files>/metro_env.txt (app-private, debug only).
        val envFile = File(filesDir, "metro_env.txt")
        if (envFile.isFile) {
            envFile.readLines().forEach { line ->
                val t = line.trim()
                val eq = t.indexOf('=')
                if (t.isNotEmpty() && !t.startsWith("#") && eq > 0) {
                    setEnv(t.substring(0, eq).trim(), t.substring(eq + 1).trim())
                }
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (intent?.getBooleanExtra(EXTRA_SKIP_OPENING, false) == true) {
            disableTransition(open = true)
        }
        touchMode = intent?.getStringExtra(EXTRA_TOUCH_MODE) ?: "auto"
        touchLayout = intent?.getStringExtra(EXTRA_TOUCH_LAYOUT) ?: "adaptive"
        touchHaptics = MetroConfig.normalizeTouchHaptics(
            intent?.getStringExtra(EXTRA_TOUCH_HAPTICS) ?: MetroConfig.loadTouchHaptics(filesDir),
        )
        applyLaunchEnvironment()
        val touchWanted = intent?.getBooleanExtra("touch", true) ?: true
        if (mLayout != null) {
            if (touchWanted) {
                val cfg = MetroConfig.load(filesDir)
                val initialStyle = when (cfg["buttons"] as? String) {
                    "xbox" -> TouchControlsOverlay.BTN_XBOX
                    "nintendo" -> TouchControlsOverlay.BTN_NINTENDO
                    "keyboard" -> TouchControlsOverlay.BTN_KEYBOARD
                    "steamdeck" -> TouchControlsOverlay.BTN_STEAMDECK
                    else -> TouchControlsOverlay.BTN_PLAYSTATION
                }
                val initialSwap = when (cfg["confirm"] as? String) {
                    "circle" -> false
                    "cross" -> true
                    else -> cfg["buttons"] != "nintendo"    // auto
                }
                val initialHapticsLevel = when (touchHaptics) {
                    "off" -> 0
                    "low" -> 1
                    "high" -> 3
                    else -> 2
                }
                val ov = TouchControlsOverlay(
                    context = this,
                    edition = edition,
                    touchLayout = touchLayout,
                    initialHapticsLevel = initialHapticsLevel,
                    initialStyle = initialStyle,
                    initialConfirmSwap = initialSwap,
                )
                overlay = ov
                mLayout.addView(ov, RelativeLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
                layoutBuilt = true
            }
            val bar = buildTitleOverlayBar()
            titleBar = bar
            val lp = RelativeLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT,
            ).apply {
                addRule(RelativeLayout.ALIGN_PARENT_TOP)
                addRule(RelativeLayout.CENTER_HORIZONTAL)
                topMargin = dp(8)
            }
            mLayout.addView(bar, lp)
        }
        inputManager = (getSystemService(Context.INPUT_SERVICE) as? InputManager)?.also {
            it.registerInputDeviceListener(this, null)
        }
        updateTouchVisibility()
        if (intent?.getBooleanExtra("keep_screen", true) != false) {
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
    }

    override fun getArguments(): Array<String> {
        val cfg = MetroConfig.load(filesDir)
        val root = filesDir
        val edata = Edition.dir(root, edition)
        val args = ArrayList<String>()
        args.add("--data"); args.add(edata.absolutePath)
        args.add("--config"); args.add(root.absolutePath)
        args.add("--edition"); args.add(edition)
        args.add("--ms"); args.add(File(root, "ms").absolutePath)
        val renderer = cfg["renderer"] as? String ?: "auto"
        if (renderer != "auto") { args.add("--renderer"); args.add(renderer) }
        val internal = (cfg["internal_scale"] as? Number)?.toInt() ?: 1
        if (internal > 1) { args.add("--internal-scale"); args.add(internal.toString()) }
        val fps = (cfg["fps"] as? Number)?.toInt() ?: 0
        if (fps > 0) { args.add("--fps"); args.add(fps.toString()) }
        if (cfg["verbose"] == true) args.add("--verbose")
        return args.toTypedArray()
    }

    private fun hasPhysicalGamepad(): Boolean {
        for (id in InputDevice.getDeviceIds()) {
            val dev = InputDevice.getDevice(id) ?: continue
            if (dev.isVirtual) continue
            val src = dev.sources
            if ((src and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
                (src and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
            ) return true
            if (dev.hasKeys(
                    KeyEvent.KEYCODE_BUTTON_A,
                    KeyEvent.KEYCODE_BUTTON_B,
                    KeyEvent.KEYCODE_BUTTON_X,
                    KeyEvent.KEYCODE_BUTTON_Y,
                ).all { it }
            ) return true
        }
        return false
    }

    private fun isGamepadSource(source: Int): Boolean =
        (source and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
            (source and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK

    private fun noteGamepadEvent(device: InputDevice?, source: Int, keyCode: Int = KeyEvent.KEYCODE_UNKNOWN) {
        if (touchMode != "auto" || gamepadInputSeen) return
        if (device != null && device.isVirtual) return
        if (isGamepadSource(source) || (keyCode != KeyEvent.KEYCODE_UNKNOWN && KeyEvent.isGamepadButton(keyCode))) {
            gamepadInputSeen = true
            updateTouchVisibility()
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        noteGamepadEvent(event.device, event.source, event.keyCode)
        return super.dispatchKeyEvent(event)
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        noteGamepadEvent(event.device, event.source)
        return super.dispatchGenericMotionEvent(event)
    }

    private fun updateTouchVisibility() {
        val ov = overlay ?: return
        val visible = when (touchMode) {
            "on" -> true
            "off" -> false
            else -> !hasPhysicalGamepad() && !gamepadInputSeen
        }
        runOnUiThread {
            if (!visible) {
                safeSetTouchState(0, 128, 128, 0)
                ov.resetState()
            }
            ov.visibility = if (visible) View.VISIBLE else View.GONE
        }
    }

    override fun onInputDeviceAdded(deviceId: Int) = updateTouchVisibility()
    override fun onInputDeviceRemoved(deviceId: Int) {
        gamepadInputSeen = false
        updateTouchVisibility()
    }
    override fun onInputDeviceChanged(deviceId: Int) = updateTouchVisibility()

    override fun onResume() {
        super.onResume()
        updateTouchVisibility()
        contextHandler.removeCallbacks(contextPoll)
        contextHandler.post(contextPoll)
    }

    override fun onPause() {
        contextHandler.removeCallbacks(contextPoll)
        overlay?.resetState()
        safeSetTouchState(0, 128, 128, 0)
        super.onPause()
    }

    override fun onDestroy() {
        contextHandler.removeCallbacks(contextPoll)
        inputManager?.unregisterInputDeviceListener(this)
        inputManager = null
        super.onDestroy()
    }

    private fun dp(v: Int): Int = (v * resources.displayMetrics.density + 0.5f).toInt()

    private fun findOtherInstalledEdition(): String? =
        Edition.ALL.firstOrNull {
            it.key != edition &&
                ModuleState.sourceReady(this, it.key) &&
                GameModulePackager.getInstalledModuleSo(this, it.key) != null
        }?.key

    private fun buildTitleOverlayBar(): LinearLayout {
        val bar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            visibility = View.GONE
            setPadding(dp(6), dp(4), dp(6), dp(4))
            background = GradientDrawable().apply {
                shape = GradientDrawable.RECTANGLE
                cornerRadius = dp(22).toFloat()
                setColor(Color.parseColor("#A812141A"))
                setStroke(dp(1), Color.parseColor("#66FFFFFF"))
            }
        }
        val optBtn = makeTitleIconButton(R.drawable.ic_ingame_options, Txt.s("main.options")) {
            safeOpenOptions()
        }
        bar.addView(optBtn)

        val otherEd = findOtherInstalledEdition()
        if (otherEd != null) {
            val swapBtn = makeTitleIconButton(R.drawable.ic_swap_disc, Edition.shortName(otherEd)) {
                switchEditionFromGame(otherEd)
            }.apply {
                (layoutParams as LinearLayout.LayoutParams).leftMargin = dp(4)
            }
            bar.addView(swapBtn)
        }
        return bar
    }

    private fun makeTitleIconButton(resId: Int, desc: String, onClick: () -> Unit): ImageButton =
        ImageButton(this).apply {
            layoutParams = LinearLayout.LayoutParams(dp(40), dp(40))
            setImageResource(resId)
            scaleType = ImageView.ScaleType.CENTER_INSIDE
            val pad = dp(8)
            setPadding(pad, pad, pad, pad)
            setBackgroundColor(Color.TRANSPARENT)
            contentDescription = desc
            setOnClickListener { onClick() }
        }

    private fun disableTransition(open: Boolean) {
        if (Build.VERSION.SDK_INT >= 34) {
            overrideActivityTransition(
                if (open) OVERRIDE_TRANSITION_OPEN else OVERRIDE_TRANSITION_CLOSE,
                0,
                0,
                Color.BLACK,
            )
        } else {
            @Suppress("DEPRECATION")
            overridePendingTransition(0, 0)
        }
    }

    private fun switchEditionFromGame(targetEd: String) {
        if (switching) return
        switching = true
        contextHandler.removeCallbacks(contextPoll)
        titleBar?.visibility = View.GONE
        overlay?.resetState()
        safeSetTouchState(0, 128, 128, 0)
        val launch: () -> Unit = {
            val i = Intent().setClassName(this, LauncherActivity.RELAUNCH_ALIAS).apply {
                addFlags(
                    Intent.FLAG_ACTIVITY_NEW_TASK or
                        Intent.FLAG_ACTIVITY_CLEAR_TOP or
                        Intent.FLAG_ACTIVITY_SINGLE_TOP or
                        Intent.FLAG_ACTIVITY_NO_ANIMATION,
                )
                putExtra(LauncherActivity.EXTRA_RELAUNCH_EDITION, targetEd)
                putExtra(LauncherActivity.EXTRA_SKIP_OPENING, true)
                putExtra(EXTRA_TOUCH_MODE, touchMode)
                putExtra(EXTRA_TOUCH_LAYOUT, touchLayout)
                putExtra(EXTRA_TOUCH_HAPTICS, touchHaptics)
            }
            startActivity(i)
            finishAndRemoveTask()
            disableTransition(open = false)
            contextHandler.postDelayed({ android.os.Process.killProcess(android.os.Process.myPid()) }, 80L)
        }
        val parent = mLayout
        if (parent != null) {
            val curtain = View(this).apply {
                setBackgroundColor(Color.BLACK)
                alpha = 0f
            }
            parent.addView(
                curtain,
                RelativeLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT),
            )
            curtain.animate().alpha(1f).setDuration(140L).withEndAction(launch).start()
        } else {
            launch()
        }
    }

    /** Called from the game (JNI): the in-game options dialog's "Open the launcher". */
    @Suppress("unused")
    fun openLauncherFromGame() {
        runOnUiThread {
            openLauncherSettings()
        }
    }

    /** Called from the game (JNI): the update dialog's "Update". The launcher downloads and installs it. */
    @Suppress("unused")
    fun updateFromGame() {
        runOnUiThread {
            overlay?.resetState()
            safeSetTouchState(0, 128, 128, 0)
            startActivity(Intent().setClassName(this, LauncherActivity.RELAUNCH_ALIAS).apply {
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
                putExtra(LauncherActivity.EXTRA_APP_UPDATE, true)
            })
        }
    }

    /** Called from the game (JNI): the options dialog's "Restart the game". */
    @Suppress("unused")
    fun restartFromGame() {
        runOnUiThread {
            overlay?.resetState()
            safeSetTouchState(0, 128, 128, 0)
            // Relay through LauncherActivity (main process) so this :game process exits cleanly before a fresh one starts.
            val i = Intent().setClassName(this, LauncherActivity.RELAUNCH_ALIAS).apply {
                addFlags(
                    Intent.FLAG_ACTIVITY_NEW_TASK or
                        Intent.FLAG_ACTIVITY_CLEAR_TOP or
                        Intent.FLAG_ACTIVITY_SINGLE_TOP or
                        Intent.FLAG_ACTIVITY_NO_ANIMATION,
                )
                putExtra(LauncherActivity.EXTRA_RELAUNCH_EDITION, edition)
                putExtra(EXTRA_TOUCH_MODE, touchMode)
                putExtra(EXTRA_TOUCH_LAYOUT, touchLayout)
                putExtra(EXTRA_TOUCH_HAPTICS, touchHaptics)
            }
            startActivity(i)
            finishAndRemoveTask()
            disableTransition(open = false)
            contextHandler.postDelayed({ android.os.Process.killProcess(android.os.Process.myPid()) }, 80L)
        }
    }

    private fun openLauncherSettings() {
        overlay?.resetState()
        safeSetTouchState(0, 128, 128, 0)
        val i = Intent(this, LauncherActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
        }
        startActivity(i)
        finishAndRemoveTask()
        contextHandler.postDelayed({ android.os.Process.killProcess(android.os.Process.myPid()) }, 150L)
    }
}
