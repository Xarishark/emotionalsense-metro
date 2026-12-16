package com.burnermanx.emotionalsense.metro

import android.content.ContentProvider
import android.content.ContentValues
import android.database.Cursor
import android.database.MatrixCursor
import android.net.Uri
import android.os.ParcelFileDescriptor
import android.provider.OpenableColumns
import java.io.File
import java.io.FileNotFoundException

/**
 * Hands the game's diagnostic logs (perf.log and renderer.log of each edition) to the system share sheet,
 * read-only, one file at a time and only by name: nothing else under the app's files can be reached through it.
 * It stands in for androidx FileProvider (which this project does not otherwise depend on) and needs no permission:
 * the share Intent carries a temporary read grant for the chosen URIs.
 */
class LogShareProvider : ContentProvider() {
    companion object {
        const val AUTHORITY = "com.burnermanx.emotionalsense.metro.logs"
        val SHARED_NAMES = listOf("perf.log", "renderer.log", "bs_kr/perf.log", "bs_kr/renderer.log")  // i18n-ok

        fun uriFor(name: String): Uri = Uri.parse("content://$AUTHORITY/$name")

        fun fileFor(ctx: android.content.Context, name: String): File? = when (name) {
            "perf.log", "renderer.log" -> File(File(ctx.filesDir, "logs"), name)
            "bs_kr/perf.log", "bs_kr/renderer.log" ->
                File(File(File(File(ctx.filesDir, "editions"), "bs_kr"), "logs"), name.substringAfter('/'))
            else -> null
        }
    }

    private fun resolve(uri: Uri): File? {
        val name = uri.path?.trimStart('/') ?: return null
        if (name !in SHARED_NAMES) return null
        val f = fileFor(context ?: return null, name) ?: return null
        return if (f.isFile) f else null
    }

    override fun onCreate(): Boolean = true

    override fun getType(uri: Uri): String = "text/plain"

    override fun openFile(uri: Uri, mode: String): ParcelFileDescriptor {
        if (mode != "r") throw FileNotFoundException("read-only")
        val f = resolve(uri) ?: throw FileNotFoundException(uri.toString())
        return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY)
    }

    override fun query(
        uri: Uri, projection: Array<out String>?, selection: String?,
        selectionArgs: Array<out String>?, sortOrder: String?
    ): Cursor? {
        val f = resolve(uri) ?: return null
        val cols = projection ?: arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE)
        val cur = MatrixCursor(cols)
        cur.addRow(cols.map { c ->
            when (c) {
                OpenableColumns.DISPLAY_NAME -> f.name
                OpenableColumns.SIZE -> f.length()
                else -> null
            }
        })
        return cur
    }

    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun update(uri: Uri, values: ContentValues?, selection: String?, selectionArgs: Array<out String>?): Int = 0
    override fun delete(uri: Uri, selection: String?, selectionArgs: Array<out String>?): Int = 0
}
