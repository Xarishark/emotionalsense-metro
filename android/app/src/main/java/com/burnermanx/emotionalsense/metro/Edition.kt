package com.burnermanx.emotionalsense.metro

import java.io.File

/**
 * Which edition a disc is and where its data lives. A port of launcher/metro_edition.py: the same keys, SFO
 * triples, titles and sha256 of the decrypted EBOOT (the hashes only identify a build, they are not game content).
 * tests: launcher/tests/test_android_edition.py compares this table with the Python one.
 */
object Edition {
    const val DEFAULT = "ce_kr"

    data class Ed(
        val key: String,
        val discId: String,
        val discVersion: String,
        val appVer: String,
        val sha256: String,
        val title: String,
        val isoSize: Long = 0L,      // retail disc image (2048-byte sectors); empty = no reference, nothing refused
        val isoSha256: String = ""
    )

    // Disc image references: Redump (ULKS-46189 v1.13) and PPSSPP's assets/redump.csv (ID 14054, ULKS-46190 v1.04).
    val ALL = listOf(
        Ed("ce_kr", "ULKS46190", "1.04", "", "383d2dee703271e3815fcdbee003a850f2722919b81cf71b35414c93b3a31c9e",
            "DJMAX Portable Clazziquai Edition (Korea)",
            1729855488L, "dc20993958d12b8ac9f6c518e7b5c4cfa6aecb81859f950918ec9c0db530ffd2"),
        Ed("bs_kr", "ULKS46189", "1.13", "", "718df390bb93b4a240c8a74634bfcd6e670207103d80b25df65d0fb4f00ef130",
            "DJMAX Portable Black Square (Korea)",
            1710424064L, "f478106f4f9d1600ff4b28b1725fa7a0c4e320b9f1ef54ff31a2789fe65d7456")
    )
    val DISC_IDS: Set<String> = ALL.map { it.discId }.toSet()

    fun get(key: String): Ed? = ALL.firstOrNull { it.key == key }

    fun identify(sfo: Map<String, String>): Ed? =
        ALL.firstOrNull {
            sfo["DISC_ID"] == it.discId && sfo["DISC_VERSION"] == it.discVersion &&
                (it.appVer.isEmpty() || sfo["APP_VER"] == it.appVer)
        }

    fun describe(sfo: Map<String, String>): String =
        "${sfo["DISC_ID"] ?: "?"} ${sfo["DISC_VERSION"] ?: "?"}" +
            (sfo["APP_VER"]?.takeIf { it.isNotEmpty() }?.let { " / $it" } ?: "")

    /** ce_kr is the data folder itself (the files stay where they are); the others are <root>/editions/<key>. */
    fun dir(root: File, key: String): File = if (key == DEFAULT) root else File(File(root, "editions"), key)

    /** The game's short name for the window: the title without the disc's region. Never translated. */
    fun shortName(key: String): String = (get(key)?.title ?: key).substringBefore(" (")

    /** The game module's library for an edition in the installed module package. */
    fun soName(key: String): String =
        if (key == DEFAULT) "libemotionalsense_metro_game.so" else "libemotionalsense_metro_game_$key.so"
}
