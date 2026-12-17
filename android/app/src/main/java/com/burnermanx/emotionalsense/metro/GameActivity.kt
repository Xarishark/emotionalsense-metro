package com.burnermanx.emotionalsense.metro

import android.content.Context
import android.content.Intent
import android.hardware.input.InputManager
import android.os.Bundle
import android.view.InputDevice
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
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

        @JvmStatic
        external fun nativeSetTouchState(buttons: Int, lx: Int, ly: Int, triggers: Int)

        fun safeSetTouchState(buttons: Int, lx: Int, ly: Int, triggers: Int) {
            try {
                nativeSetTouchState(buttons, lx, ly, triggers)
            } catch (_: UnsatisfiedLinkError) {
            }
        }
    }

    private val edition: String get() =
        intent?.getStringExtra(EXTRA_EDITION)?.takeIf { Edition.get(it) != null } ?: Edition.DEFAULT

    private var overlay: TouchOverlay? = null
    private var touchMode: String = "auto"
    private var inputManager: InputManager? = null
    private var layoutBuilt: Boolean = false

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
        if (cfg["son_of_sun_full"] == "on") setEnv("EMOTIONALSENSE_METRO_SON_OF_SUN_FULL", "1")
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
        applyLaunchEnvironment()
        touchMode = intent?.getStringExtra(EXTRA_TOUCH_MODE) ?: "auto"
        val touchWanted = intent?.getBooleanExtra("touch", true) ?: true
        if (touchWanted && mLayout != null) {
            val ov = TouchOverlay(this)
            overlay = ov
            mLayout.addView(ov, RelativeLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            layoutBuilt = true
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
        }
        return false
    }

    private fun updateTouchVisibility() {
        val ov = overlay ?: return
        val visible = when (touchMode) {
            "on" -> true
            "off" -> false
            else -> !hasPhysicalGamepad()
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
    override fun onInputDeviceRemoved(deviceId: Int) = updateTouchVisibility()
    override fun onInputDeviceChanged(deviceId: Int) = updateTouchVisibility()

    override fun onResume() {
        super.onResume()
        updateTouchVisibility()
    }

    override fun onPause() {
        overlay?.resetState()
        safeSetTouchState(0, 128, 128, 0)
        super.onPause()
    }

    override fun onDestroy() {
        inputManager?.unregisterInputDeviceListener(this)
        inputManager = null
        super.onDestroy()
    }

    /** Called from the game (JNI): the in-game options dialog's "Open the launcher". */
    @Suppress("unused")
    fun openLauncherFromGame() {
        runOnUiThread {
            openLauncherSettings()
        }
    }

    /** Called from the game (JNI): the options dialog's "Restart the game". */
    @Suppress("unused")
    fun restartFromGame() {
        runOnUiThread {
            overlay?.resetState()
            safeSetTouchState(0, 128, 128, 0)
            // Relay through LauncherActivity (main process) so this :game process exits cleanly before a fresh one starts.
            val i = Intent(this, LauncherActivity::class.java).apply {
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
                putExtra(LauncherActivity.EXTRA_RELAUNCH_EDITION, edition)
                putExtra(EXTRA_TOUCH_MODE, touchMode)
            }
            startActivity(i)
            finish()
        }
    }

    private fun openLauncherSettings() {
        overlay?.resetState()
        safeSetTouchState(0, 128, 128, 0)
        val i = Intent(this, LauncherActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
        }
        startActivity(i)
        finish()
    }
}
