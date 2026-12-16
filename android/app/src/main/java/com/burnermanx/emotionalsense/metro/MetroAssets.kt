package com.burnermanx.emotionalsense.metro

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Typeface

/** The Metro theme's PNGs, the open fonts it uses and the strings, all read from the APK's assets. */
class MetroAssets(private val context: Context) {
    private val bitmaps = HashMap<String, Bitmap>()
    private val typefaces = HashMap<String, Typeface?>()

    fun bitmap(theme: String, key: String): Bitmap {
        val name = "$theme-$key"
        return bitmaps.getOrPut(name) {
            context.assets.open("theme/$name.png").use { BitmapFactory.decodeStream(it) }
        }
    }

    fun typeface(file: String): Typeface? = typefaces.getOrPut(file) {
        try {
            Typeface.createFromAsset(context.assets, "fonts/$file")
        } catch (_: Exception) {
            null
        }
    }

    val latin: Typeface? get() = typeface("Lato-Bold.ttf")
    val latinLight: Typeface? get() = typeface("Lato-Light.ttf")

    /** The CJK subset for the language (ja/ko) or null for the Latin languages. */
    fun cjk(language: String): Typeface? = when (language) {
        "ja" -> typeface("NotoSansCJKjp-Regular-sub.otf")
        "ko" -> typeface("NotoSansCJKkr-Regular-sub.otf")
        else -> null
    }
}
