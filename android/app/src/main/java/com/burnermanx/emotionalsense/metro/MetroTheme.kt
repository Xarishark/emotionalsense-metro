package com.burnermanx.emotionalsense.metro

import android.content.Context
import android.content.res.Configuration

/**
 * The PC launcher's two looks (launcher/metro_theme.py): light is the Clazziquai pastel/gold stage, dark is the
 * Black Square black/ruby stage. Colours are the very same numbers as the Python tables; the background, header and
 * selection band are the PNGs rendered by launcher/assets/build_assets.py and copied into assets/theme/.
 */
data class MetroTheme(
    val name: String,
    val text: Int,
    val dim: Int,
    val onBand: Int,
    val accent: Int,
    val accent2: Int,
    val ok: Int,
    val err: Int,
    val barBg: Int,
    val barA: Int,
    val barB: Int,
    val chip: Int,
    val chipEdge: Int,
    val shadow: Boolean,
    val slant: Float,
    val titleA: Int,
    val titleB: Int,
)

private fun rgb(r: Int, g: Int, b: Int): Int = (0xFF shl 24) or (r shl 16) or (g shl 8) or b

object MetroThemes {
    val LIGHT = MetroTheme(
        name = "light",
        text = rgb(22, 20, 16), dim = rgb(118, 112, 100), onBand = rgb(20, 16, 6),
        accent = rgb(190, 144, 12), accent2 = rgb(150, 110, 8), ok = rgb(16, 150, 110), err = rgb(214, 52, 80),
        barBg = rgb(222, 220, 214), barA = rgb(250, 214, 80), barB = rgb(176, 128, 10),
        chip = rgb(255, 255, 255), chipEdge = rgb(206, 188, 128),
        shadow = false, slant = 0f, titleA = rgb(22, 20, 16), titleB = rgb(196, 148, 10),
    )
    val DARK = MetroTheme(
        name = "dark",
        text = rgb(226, 228, 234), dim = rgb(124, 126, 134), onBand = rgb(255, 255, 255),
        accent = rgb(236, 24, 92), accent2 = rgb(255, 112, 156), ok = rgb(120, 230, 130), err = rgb(255, 96, 96),
        barBg = rgb(28, 22, 24), barA = rgb(226, 20, 86), barB = rgb(255, 92, 146),
        chip = rgb(18, 18, 22), chipEdge = rgb(96, 96, 106),
        shadow = true, slant = 0.12f, titleA = rgb(214, 216, 224), titleB = rgb(236, 24, 92),
    )
    val THEMES = mapOf("light" to LIGHT, "dark" to DARK)

    fun named(name: String): MetroTheme = THEMES[name] ?: LIGHT

    fun systemTheme(context: Context): MetroTheme {
        val night = (context.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK) ==
            Configuration.UI_MODE_NIGHT_YES
        return if (night) DARK else LIGHT
    }

    /** `choice` is "system", "light" or "dark" (launcher.json `theme`). */
    fun resolve(choice: String, context: Context): MetroTheme = when (choice) {
        "light" -> LIGHT
        "dark" -> DARK
        else -> systemTheme(context)
    }

    /** Cycle the 3-state theme choice: system (Auto) -> light -> dark -> system. */
    fun next(choice: String): String = when (choice) {
        "system" -> "light"
        "light" -> "dark"
        else -> "system"
    }
}
