package com.burnermanx.emotionalsense.metro

import android.app.Application
import android.content.Context
import android.content.res.Configuration
import org.json.JSONObject
import java.util.Locale

/** The app context for text used away from an Activity (jobs, notifications). */
class App : Application() {
    override fun onCreate() {
        super.onCreate()
        Txt.app = this
    }
}

/**
 * The launcher's texts. They are the PC launcher's own `launcher/locales` JSON files (staged into the APK by
 * Gradle) plus the Android-only keys in `assets/android-locales/`. Both use `{name}` placeholders like the PC files.
 */
object Txt {
    lateinit var app: Context

    @Volatile var language: String = "en"

    private val cache = java.util.concurrent.ConcurrentHashMap<String, Map<String, String>>()
    private val LANGS = listOf("en", "pt-BR", "es", "ja", "ko")

    fun systemLanguage(): String = normalizeLanguage(Locale.getDefault().toLanguageTag()) ?: "en"

    fun normalizeLanguage(tag: String?): String? {
        if (tag.isNullOrBlank()) return null
        val t = tag.split(".")[0].split("@")[0].replace("_", "-").trim()
        if (t.isEmpty() || t == "C" || t == "POSIX") return null
        val lang = t.split("-")[0].lowercase(Locale.ROOT)
        return when (lang) {
            "pt" -> "pt-BR"
            "es", "ja", "ko", "en" -> lang
            else -> null
        }
    }

    /** The language the launcher uses for a launcher.json `language` value ("auto" follows Android). */
    fun resolveLanguage(choice: String?): String =
        if (choice == null || choice == "auto") systemLanguage() else (normalizeLanguage(choice) ?: "en")

    fun useLanguage(choice: String?) {
        language = resolveLanguage(choice)
    }

    fun languageNames(): Map<String, String> = mapOf(
        "en" to "English", "pt-BR" to "Português (Brasil)", "es" to "Español",
        "ja" to "日本語", "ko" to "한국어"
    )

    fun languages(): List<String> = LANGS

    private fun readAsset(path: String): JSONObject? = try {
        app.assets.open(path).use { JSONObject(it.readBytes().toString(Charsets.UTF_8)) }
    } catch (_: Exception) {
        null
    }

    private fun load(lang: String): Map<String, String> {
        cache[lang]?.let { return it }
        val out = LinkedHashMap<String, String>()
        for (lg in listOf(lang, "en")) {
            readAsset("locales/$lg.json")?.let { j ->
                for (k in j.keys()) if (k != "_note" && !j.isNull(k)) out[k] = j.optString(k)
            }
            if (out.isNotEmpty()) break
        }
        for (lg in listOf(lang, "en")) {
            val j = readAsset("android-locales/$lg.json") ?: continue
            for (k in j.keys()) if (!j.isNull(k)) out[k] = j.optString(k)
            break
        }
        cache[lang] = out
        return out
    }

    private fun currentMap(): Map<String, String> = load(language)

    /** A text with `{name}` placeholders: `Txt.s("welcome.ok", "title" to t, "id" to id)`. */
    fun s(key: String, vararg args: Pair<String, Any?>): String {
        var text = currentMap()[key] ?: key
        for ((k, v) in args) text = text.replace("{$k}", v?.toString() ?: "")
        return text
    }

    fun has(key: String): Boolean = currentMap().containsKey(key)

    fun wrapKey(key: String, vararg args: Pair<String, Any?>): String = s(key, *args)
}
