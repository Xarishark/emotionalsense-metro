package com.burnermanx.emotionalsense.metro

import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.io.IOException

/**
 * `launcher.json` and the option tables, a port of launcher/metro_config.py and the parts of launcher/metro_gui.py
 * the Android launcher exposes. The same file the game's own options dialog writes. tests:
 * launcher/tests/test_android_config.py compares DEFAULTS and CHOICES with the Python tables.
 */
object MetroConfig {
    const val AUDIO_OFFSET_MIN = -200
    const val AUDIO_OFFSET_MAX = 300
    const val VIDEO_OFFSET_MIN = -200
    const val VIDEO_OFFSET_MAX = 200
    const val AUDIO_OFFSET_STEP = 5

    val CONFIG_DEFAULTS: Map<String, Any> = linkedMapOf(
        "edition" to "ce_kr",
        "renderer" to "auto",
        "scale" to 0,
        "internal_scale" to 0,        // 0 = by the screen's resolution (at most 2x here)
        "fullscreen" to "auto",
        "fps" to 0,
        "verbose" to false,
        "perf" to false,
        "trace_audio" to false,
        "speed" to "original",
        "fever" to "respect",
        "score" to "respect",
        "judgment" to "respect",
        "unlock_all" to "on",
        "key_match" to "strict",
        "green_notes" to "normal",
        "link_charts" to "on",
        "buttons" to "auto",
        "keymap" to "",
        "confirm" to "auto",
        "high_fps" to "auto",
        "vrr" to "auto",
        "tex_pack" to "auto",
        "internal_scale_migrated" to true,
        "tex_pack_migrated" to true,
        "tex_filter" to "off",
        "tex_model" to "avideo4",
        "texpack_auto" to "on",
        "audio_offset" to 0,
        "video_offset" to 0,
        "audio_buf" to "auto",
        "theme" to "system",
        "language" to "auto",
        "app_update_check" to "on",
        "calib_prompted" to false,
    )

    val RENDERER_VALUES = listOf("auto", "vulkan", "software", "null")
    val FULLSCREEN_VALUES = listOf("auto", "1", "0")
    val RESPECT_VALUES = listOf("original", "respect")
    val RESPECT_KEYS = listOf("speed", "fever", "score")
    val JUDGMENT_VALUES = listOf("original", "portable3", "respect")
    val UNLOCK_VALUES = listOf("on", "off")
    val BS_PLAY: Map<String, List<String>> = linkedMapOf(
        "key_match" to listOf("original", "strict"),
        "green_notes" to listOf("original", "normal"),
    )
    val BUTTONS_VALUES = listOf("auto", "playstation", "xbox", "steamdeck", "nintendo", "keyboard")
    val CONFIRM_VALUES = listOf("auto", "cross", "circle")
    val HIGH_FPS_VALUES = listOf("auto", "off", "on", "75", "90", "120", "144", "240")
    val TEX_PACK_VALUES = listOf("auto", "on", "off")
    val TEX_FILTER_VALUES = listOf("off", "lanczos")
    val TEX_MODEL_VALUES = listOf("avideo4", "dat2")
    val THEME_VALUES = listOf("system", "light", "dark")
    val LANGUAGE_VALUES = listOf("auto", "en", "pt-BR", "es", "ja", "ko")
    val AUDIO_BUF_VALUES = listOf("auto", "low", "normal", "high", "16", "24", "32", "40", "60")
    val FPS_CHOICES = listOf("0", "30", "60", "75", "90", "120", "144", "165", "240")
    val BOOLEAN_KEYS = setOf("verbose", "perf", "trace_audio", "calib_prompted", "tex_pack_migrated", "internal_scale_migrated")
    // Options that only one edition has (metro_edition.EDITION_ONLY).
    val EDITION_ONLY: Map<String, String> = mapOf("key_match" to "bs_kr", "green_notes" to "bs_kr")

    val CHOICES: Map<String, List<String>> = linkedMapOf(
        "edition" to Edition.ALL.map { it.key },
        "renderer" to RENDERER_VALUES,
        "scale" to (0..8).map { it.toString() },
        "internal_scale" to (0..8).map { it.toString() },
        "fullscreen" to FULLSCREEN_VALUES,
        "fps" to FPS_CHOICES,
        "high_fps" to HIGH_FPS_VALUES,
        "tex_pack" to TEX_PACK_VALUES,
        "tex_filter" to TEX_FILTER_VALUES,
        "tex_model" to TEX_MODEL_VALUES,
        "texpack_auto" to UNLOCK_VALUES,
        "buttons" to BUTTONS_VALUES,
        "confirm" to CONFIRM_VALUES,
        "speed" to RESPECT_VALUES,
        "fever" to RESPECT_VALUES,
        "score" to RESPECT_VALUES,
        "judgment" to JUDGMENT_VALUES,
        "unlock_all" to UNLOCK_VALUES,
        "key_match" to BS_PLAY.getValue("key_match"),
        "green_notes" to BS_PLAY.getValue("green_notes"),
        "link_charts" to UNLOCK_VALUES,
        "app_update_check" to UNLOCK_VALUES,
        "audio_buf" to AUDIO_BUF_VALUES,
        "language" to LANGUAGE_VALUES,
        "theme" to THEME_VALUES,
        "verbose" to listOf("false", "true"),
        "perf" to listOf("false", "true"),
        "trace_audio" to listOf("false", "true"),
    )

    // What the Android launcher shows: the PC tabs and keys minus the ones that make no sense on a phone
    // (scale/fullscreen), the AI texture pack (not built on Android yet) and the open-data action.
    val UI_TABS: List<Pair<String, List<String>>> = listOf(
        "video" to listOf("renderer", "internal_scale", "high_fps"),
        "textures" to listOf("tex_filter"),
        "controls" to listOf("buttons", "confirm", "touch_mode", "touch_layout", "touch_haptics"),
        "rules" to listOf("speed", "fever", "score", "judgment", "unlock_all", "key_match", "green_notes", "link_charts"),
        "audio" to listOf("audio_buf", "audio_offset", "video_offset", "calibrate_av"),
        "general" to listOf("edition", "language", "theme", "app_update_check", "verbose", "perf", "trace_audio", "export_logs"),
    )
    val TOUCH_MODE_VALUES = listOf("auto", "on", "off")
    val TOUCH_LAYOUT_VALUES = listOf("adaptive", "classic")
    val TOUCH_HAPTICS_VALUES = listOf("off", "low", "medium", "high")

    fun normalizeTouchHaptics(v: String?): String = when (v?.trim()?.lowercase()) {
        "off", "0", "false" -> "off"
        "low" -> "low"
        "high" -> "high"
        else -> "medium"
    }

    fun loadTouchHaptics(root: File): String? {
        val f = File(root, "launcher.json")
        return try {
            val raw = JSONObject(f.readText(Charsets.UTF_8))
            textOf(raw.opt("touch_haptics"))?.let { normalizeTouchHaptics(it) }
        } catch (_: Exception) {
            null
        }
    }

    private fun intOf(v: Any?): Int? = when (v) {
        is Number -> v.toInt()
        is String -> v.trim().toIntOrNull()
        else -> null
    }

    private fun textOf(v: Any?): String? = if (v == null || v == JSONObject.NULL) null else v.toString()

    private fun boolOf(v: Any?): Boolean? = when (v) {
        is Boolean -> v
        is String -> when (v.trim().lowercase()) {
            "true", "1", "on", "yes" -> true
            "false", "0", "off", "no" -> false
            else -> null
        }
        is Number -> v.toInt() != 0
        else -> null
    }

    fun validAudioOffset(v: Any?): Int? {
        if (v is Boolean) return null
        val n = intOf(v) ?: return null
        return if (n in AUDIO_OFFSET_MIN..AUDIO_OFFSET_MAX) n else null
    }

    fun validVideoOffset(v: Any?): Int? {
        if (v is Boolean) return null
        val n = intOf(v) ?: return null
        return if (n in VIDEO_OFFSET_MIN..VIDEO_OFFSET_MAX) n else null
    }

    fun isValidAudioBuf(v: Any?): Boolean {
        val s = textOf(v)?.trim()?.lowercase() ?: return false
        if (s in listOf("auto", "low", "normal", "high")) return true
        val ms = s.toIntOrNull() ?: return false
        return ms in 5..100
    }

    fun isValidHighFps(v: Any?): Boolean {
        val s = textOf(v)?.trim()?.lowercase() ?: return false
        if (s in listOf("auto", "off", "on")) return true
        val hz = s.toIntOrNull() ?: return false
        return hz in 61..1000
    }

    private fun onOff(v: Any?): String? = when (textOf(v)?.trim()?.lowercase()) {
        "on", "1", "true" -> "on"
        "off", "0", "false" -> "off"
        else -> null
    }

    fun validate(raw: JSONObject): MutableMap<String, Any> {
        val cfg = CONFIG_DEFAULTS.toMutableMap()
        textOf(raw.opt("edition"))?.let { if (Edition.get(it) != null) cfg["edition"] = it }
        textOf(raw.opt("renderer"))?.let { if (it in RENDERER_VALUES) cfg["renderer"] = it }
        intOf(raw.opt("scale"))?.let { if (it in 0..8) cfg["scale"] = it }
        intOf(raw.opt("internal_scale"))?.let { if (it in 0..8) cfg["internal_scale"] = it }
        textOf(raw.opt("fullscreen"))?.let {
            var v = it.trim().lowercase()
            if (v == "window" || v == "false") v = "0"
            if (v == "fullscreen" || v == "true") v = "1"
            if (v in FULLSCREEN_VALUES) cfg["fullscreen"] = v
        }
        intOf(raw.opt("fps"))?.let { if (it >= 0) cfg["fps"] = it }
        for (k in RESPECT_KEYS) textOf(raw.opt(k))?.let { if (it in RESPECT_VALUES) cfg[k] = it }
        textOf(raw.opt("judgment"))?.let { if (it in JUDGMENT_VALUES) cfg["judgment"] = it }
        textOf(raw.opt("unlock_all"))?.let { v -> onOff(v)?.let { cfg["unlock_all"] = it } }
        for ((k, vals) in BS_PLAY) textOf(raw.opt(k))?.let { if (it in vals) cfg[k] = it }
        for (k in listOf("link_charts", "app_update_check")) {
            textOf(raw.opt(k))?.let { v -> onOff(v)?.let { cfg[k] = it } }
        }
        textOf(raw.opt("buttons"))?.let { if (it in BUTTONS_VALUES) cfg["buttons"] = it }
        textOf(raw.opt("keymap"))?.let { cfg["keymap"] = it }   // no keyboard screen here: kept as written
        textOf(raw.opt("confirm"))?.let { if (it in CONFIRM_VALUES) cfg["confirm"] = it }
        if (raw.has("high_fps") && isValidHighFps(raw.opt("high_fps"))) {
            cfg["high_fps"] = raw.opt("high_fps").toString().trim().lowercase()
        }
        textOf(raw.opt("tex_pack"))?.let {
            val v = it.trim()
            if (v.isNotEmpty()) cfg["tex_pack"] = v
        }
        textOf(raw.opt("tex_filter"))?.let { if (it in TEX_FILTER_VALUES) cfg["tex_filter"] = it }
        textOf(raw.opt("tex_model"))?.let { if (it in TEX_MODEL_VALUES) cfg["tex_model"] = it }
        textOf(raw.opt("texpack_auto"))?.let { v -> onOff(v)?.let { cfg["texpack_auto"] = it } }
        if (raw.has("audio_buf") && isValidAudioBuf(raw.opt("audio_buf"))) {
            cfg["audio_buf"] = raw.opt("audio_buf").toString().trim().lowercase()
        }
        if (raw.has("audio_offset")) validAudioOffset(raw.opt("audio_offset"))?.let { cfg["audio_offset"] = it }
        if (raw.has("video_offset")) validVideoOffset(raw.opt("video_offset"))?.let { cfg["video_offset"] = it }
        textOf(raw.opt("theme"))?.let { if (it in THEME_VALUES) cfg["theme"] = it }
        textOf(raw.opt("language"))?.let { if (it in LANGUAGE_VALUES) cfg["language"] = it }
        for (k in BOOLEAN_KEYS) if (raw.has(k)) boolOf(raw.opt(k))?.let { cfg[k] = it }
        return cfg
    }

    fun load(root: File): MutableMap<String, Any> {
        val f = File(root, "launcher.json")
        try {
            val text = f.readText(Charsets.UTF_8)
            val raw = JSONObject(text)
            // before `auto`, "off" was only the default (metro_config.load_config)
            if (raw.optString("tex_pack") == "off" && !raw.has("tex_pack_migrated") && !File(root, "texpack/.metro-complete").exists()) {
                raw.put("tex_pack", "auto")
            }
            if (raw.opt("internal_scale") == 1 && !raw.has("internal_scale_migrated")) {
                raw.put("internal_scale", 0)
            }
            return validate(raw)
        } catch (_: Exception) {
            return CONFIG_DEFAULTS.toMutableMap()
        }
    }

    fun save(root: File, cfg: Map<String, Any>, touchHaptics: String? = null) {
        val raw = JSONObject()
        for ((k, v) in cfg) raw.put(k, v)
        val norm = validate(raw)
        val haptics = touchHaptics?.let { normalizeTouchHaptics(it) } ?: loadTouchHaptics(root)
        val file = File(root, "launcher.json")
        // keys this version does not know are kept
        val old = try { JSONObject(file.readText(Charsets.UTF_8)) } catch (_: Exception) { JSONObject() }
        val all = sortedMapOf<String, Any>()
        for (k in old.keys()) all[k] = old.get(k)
        all.putAll(norm)
        if (haptics != null) all["touch_haptics"] = haptics
        val out = JSONObject()
        for ((k, v) in all) out.put(k, v)
        root.mkdirs()
        writeAtomic(file, (out.toString(2) + "\n").toByteArray(Charsets.UTF_8))
    }

    /** One step through the option's values (left/right on the PC launcher). */
    fun cycle(key: String, current: Any, dir: Int): Any {
        if (key in BOOLEAN_KEYS) return !(current as Boolean)
        if (key == "audio_offset" || key == "video_offset") {
            val lo = if (key == "audio_offset") AUDIO_OFFSET_MIN else VIDEO_OFFSET_MIN
            val hi = if (key == "audio_offset") AUDIO_OFFSET_MAX else VIDEO_OFFSET_MAX
            var v = (current as Number).toInt() + dir * AUDIO_OFFSET_STEP
            if (v > hi) v = lo
            if (v < lo) v = hi
            return v
        }
        val vals = CHOICES[key] ?: return current
        val cur = current.toString()
        val i = vals.indexOf(cur).let { if (it < 0) 0 else it }
        val s = vals[(i + dir + vals.size) % vals.size]
        return when (key) {
            "scale", "internal_scale", "fps" -> s.toInt()
            else -> s
        }
    }

    fun effectiveLanguage(cfg: Map<String, Any>): String =
        Txt.resolveLanguage(cfg["language"] as? String)
}

/** A temporary file in the same folder, then a rename: a killed process leaves the old file whole. */
internal fun writeAtomic(target: File, bytes: ByteArray) {
    val tmp = File.createTempFile(target.name, ".tmp", target.absoluteFile.parentFile)
    try {
        FileOutputStream(tmp).use { it.write(bytes); it.fd.sync() }
        if (!tmp.renameTo(target)) throw IOException("cannot replace ${target.name}")
    } finally {
        tmp.delete()
    }
}
