package com.burnermanx.emotionalsense.metro

import android.content.Context
import android.net.Uri
import android.os.ParcelFileDescriptor
import org.json.JSONObject
import java.io.Closeable
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.IOException
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.channels.FileChannel
import java.nio.file.Files
import java.security.MessageDigest
import java.util.zip.Inflater

/**
 * ISO9660 + CSO/ZSO reader and disc extraction on the device, ported from the P3 launcher. The PC launcher's
 * CHD reader (libchdr) is not in the Android kit, so Android accepts ISO, CSO and ZSO (see android/README.md).
 * The disc is the player's own and stays inside the app's files folder.
 */
object IsoExtractor {
    private const val SECTOR = 2048
    private val DISC_REQUIRED = listOf("PSP_GAME/PARAM.SFO", "PSP_GAME/SYSDIR/EBOOT.BIN")

    data class IsoEntry(val path: String, val lba: Long, val size: Long, val isDir: Boolean)

    data class ExtractResult(
        val edition: String, val discId: String, val title: String, val imageSize: Long, val sha256: String
    )

    data class PeekInfo(val edition: String?, val discId: String, val title: String)

    sealed class IsoSourceSpec {
        data class LocalFile(val file: File) : IsoSourceSpec()
        data class ContentUri(val uri: Uri, val displayName: String) : IsoSourceSpec()
    }

    interface RandomAccessSource : Closeable {
        val size: Long
        fun readAt(offset: Long, dst: ByteArray, dstOff: Int, len: Int): Int
    }

    private class ChannelSource(private val channel: FileChannel, private val closer: Closeable) : RandomAccessSource {
        override val size: Long = channel.size()
        override fun readAt(offset: Long, dst: ByteArray, dstOff: Int, len: Int): Int {
            if (len <= 0) return 0
            var total = 0
            val buf = ByteBuffer.wrap(dst, dstOff, len)
            var pos = offset
            while (buf.hasRemaining()) {
                val n = channel.read(buf, pos)
                if (n <= 0) break
                pos += n
                total += n
            }
            return total
        }
        override fun close() {
            try { channel.close() } finally { closer.close() }
        }
    }

    private class CsoSource(private val raw: RandomAccessSource) : RandomAccessSource {
        override val size: Long
        private val blockSize: Int
        private val shift: Int
        private val isZso: Boolean
        private val index: LongArray
        private var cachedBlock = -1
        private var cachedData = ByteArray(0)

        init {
            val hdr = ByteArray(24)
            if (raw.readAt(0, hdr, 0, 24) < 24) throw IOException("Truncated CSO/ZSO header")
            val magic = String(hdr, 0, 4, Charsets.US_ASCII)
            if (magic != "CISO" && magic != "ZISO") throw IOException("Invalid CSO/ZSO magic: $magic")
            isZso = (magic == "ZISO")
            val bb = ByteBuffer.wrap(hdr).order(ByteOrder.LITTLE_ENDIAN)
            val hsize = bb.getInt(4).toLong() and 0xFFFFFFFFL
            val total = bb.getLong(8)
            val bsize = bb.getInt(16)
            val ver = hdr[20].toInt() and 0xFF
            val sh = hdr[21].toInt() and 0xFF
            if ((hsize != 0L && hsize != 24L) || ver > 2 || bsize < 512 || (bsize and (bsize - 1)) != 0 || sh > 8 || total <= 0L) {
                throw IOException("Invalid CSO/ZSO parameters: ver=$ver bsize=$bsize shift=$sh")
            }
            size = total
            blockSize = bsize
            shift = sh
            val nblocks = ((total + bsize - 1L) / bsize).toInt()
            val idxBytes = ByteArray(4 * (nblocks + 1))
            if (raw.readAt(24, idxBytes, 0, idxBytes.size) < idxBytes.size) throw IOException("Truncated CSO/ZSO index")
            val ibb = ByteBuffer.wrap(idxBytes).order(ByteOrder.LITTLE_ENDIAN)
            index = LongArray(nblocks + 1) { ibb.getInt(it * 4).toLong() and 0xFFFFFFFFL }
        }

        private fun loadBlock(bn: Int): ByteArray {
            if (bn == cachedBlock) return cachedData
            val a = index[bn]
            val b = index[bn + 1]
            val start = (a and 0x7FFFFFFFL) shl shift
            val end = (b and 0x7FFFFFFFL) shl shift
            if (end < start || end > raw.size) throw IOException("Corrupt CSO/ZSO block $bn ($start..$end)")
            val compLen = (end - start).toInt()
            val comp = ByteArray(compLen)
            if (raw.readAt(start, comp, 0, compLen) < compLen) throw IOException("Short read on CSO/ZSO block $bn")
            val want = minOf(blockSize.toLong(), size - bn.toLong() * blockSize).toInt()
            val blk = if ((a and 0x80000000L) != 0L) {
                comp.copyOf(want)
            } else if (isZso) {
                lz4Block(comp, want)
            } else {
                inflateRaw(comp, want)
            }
            if (blk.size < want) throw IOException("Short decompressed CSO/ZSO block $bn")
            cachedBlock = bn
            cachedData = blk
            return blk
        }

        override fun readAt(offset: Long, dst: ByteArray, dstOff: Int, len: Int): Int {
            if (offset >= size || len <= 0) return 0
            val maxRead = minOf(len.toLong(), size - offset).toInt()
            var pos = offset
            var outPos = dstOff
            var remaining = maxRead
            while (remaining > 0) {
                val bn = (pos / blockSize).toInt()
                val offInBlk = (pos % blockSize).toInt()
                val blk = loadBlock(bn)
                val take = minOf(blockSize - offInBlk, remaining)
                System.arraycopy(blk, offInBlk, dst, outPos, take)
                pos += take
                outPos += take
                remaining -= take
            }
            return maxRead
        }

        override fun close() { raw.close() }
    }

    private fun inflateRaw(src: ByteArray, size: Int): ByteArray {
        val inf = Inflater(true)
        try {
            inf.setInput(src)
            val out = ByteArray(size)
            var off = 0
            while (!inf.finished() && off < size) {
                val n = inf.inflate(out, off, size - off)
                if (n == 0 && (inf.needsInput() || inf.needsDictionary())) break
                off += n
            }
            if (off < size) throw IOException("Truncated deflate block ($off < $size)")
            return out
        } finally {
            inf.end()
        }
    }

    private fun lz4Block(src: ByteArray, size: Int): ByteArray {
        val out = ByteArray(size)
        var op = 0
        var ip = 0
        val n = src.size
        while (ip < n && op < size) {
            val token = src[ip++].toInt() and 0xFF
            var lit = token ushr 4
            if (lit == 15) {
                while (true) {
                    if (ip >= n) throw IOException("LZ4 truncated literal length")
                    val b = src[ip++].toInt() and 0xFF
                    lit += b
                    if (b != 255) break
                }
            }
            if (ip + lit > n) throw IOException("LZ4 truncated literals")
            val litCopy = minOf(lit, size - op)
            System.arraycopy(src, ip, out, op, litCopy)
            ip += lit
            op += litCopy
            if (op >= size || ip >= n) break
            if (ip + 2 > n) throw IOException("LZ4 truncated offset")
            val off = (src[ip].toInt() and 0xFF) or ((src[ip + 1].toInt() and 0xFF) shl 8)
            ip += 2
            if (off == 0 || off > op) throw IOException("LZ4 bad match offset $off")
            var mlen = token and 0x0F
            if (mlen == 15) {
                while (true) {
                    if (ip >= n) throw IOException("LZ4 truncated match length")
                    val b = src[ip++].toInt() and 0xFF
                    mlen += b
                    if (b != 255) break
                }
            }
            mlen += 4
            val matchEnd = minOf(op + mlen, size)
            while (op < matchEnd) {
                out[op] = out[op - off]
                op++
            }
        }
        if (op < size) throw IOException("LZ4 short block ($op < $size)")
        return out
    }

    private fun openRawSource(context: Context, spec: IsoSourceSpec): RandomAccessSource {
        val raw: RandomAccessSource = when (spec) {
            is IsoSourceSpec.LocalFile -> {
                val raf = RandomAccessFile(spec.file, "r")
                ChannelSource(raf.channel, raf)
            }
            is IsoSourceSpec.ContentUri -> {
                val pfd: ParcelFileDescriptor = context.contentResolver.openFileDescriptor(spec.uri, "r")
                    ?: throw IOException("Cannot open URI: ${spec.uri}")
                val fis = FileInputStream(pfd.fileDescriptor)
                ChannelSource(fis.channel, Closeable {
                    try { fis.close() } finally { pfd.close() }
                })
            }
        }
        val magic = ByteArray(4)
        val n = raw.readAt(0, magic, 0, 4)
        if (n == 4) {
            val tag = String(magic, Charsets.US_ASCII)
            if (tag == "CISO" || tag == "ZISO") return CsoSource(raw)
            if (tag == "MCom") throw IOException("CHD images are not supported on Android yet; use ISO, CSO or ZSO.")
        }
        return raw
    }

    private fun readFully(src: RandomAccessSource, offset: Long, len: Int): ByteArray {
        val out = ByteArray(len)
        val got = src.readAt(offset, out, 0, len)
        if (got < len) throw IOException("Short read at offset $offset ($got < $len)")
        return out
    }

    private fun u32le(buf: ByteArray, off: Int): Long =
        (buf[off].toLong() and 0xFFL) or
            ((buf[off + 1].toLong() and 0xFFL) shl 8) or
            ((buf[off + 2].toLong() and 0xFFL) shl 16) or
            ((buf[off + 3].toLong() and 0xFFL) shl 24)

    private fun u16le(buf: ByteArray, off: Int): Int =
        (buf[off].toInt() and 0xFF) or ((buf[off + 1].toInt() and 0xFF) shl 8)

    fun parseSfo(data: ByteArray): Map<String, String> {
        if (data.size < 20 || data[0] != 0.toByte() || data[1] != 'P'.code.toByte() ||
            data[2] != 'S'.code.toByte() || data[3] != 'F'.code.toByte()
        ) return emptyMap()
        val keyTab = u32le(data, 8).toInt()
        val dataTab = u32le(data, 12).toInt()
        val count = u32le(data, 16).toInt()
        val out = LinkedHashMap<String, String>()
        for (i in 0 until count) {
            val off = 20 + i * 16
            if (off + 16 > data.size) break
            val ko = u16le(data, off)
            val fmt = u16le(data, off + 2)
            val ln = u32le(data, off + 4).toInt()
            val doff = u32le(data, off + 12).toInt()
            val kStart = keyTab + ko
            var kEnd = kStart
            while (kEnd < data.size && data[kEnd] != 0.toByte()) kEnd++
            val key = String(data, kStart, kEnd - kStart, Charsets.UTF_8)
            val vStart = dataTab + doff
            val vEnd = minOf(vStart + ln, data.size)
            if (fmt == 0x0404 && vStart + 4 <= data.size) {
                out[key] = u32le(data, vStart).toString()
            } else if (vStart <= vEnd) {
                var trimmedEnd = vEnd
                while (trimmedEnd > vStart && data[trimmedEnd - 1] == 0.toByte()) trimmedEnd--
                out[key] = String(data, vStart, trimmedEnd - vStart, Charsets.UTF_8)
            }
        }
        return out
    }

    private fun walkIso(src: RandomAccessSource): List<IsoEntry> {
        val pvd = readFully(src, 16L * SECTOR, SECTOR)
        if (pvd[0].toInt() != 1 || String(pvd, 1, 5, Charsets.US_ASCII) != "CD001") {
            throw IOException("Not an ISO9660 disc image")
        }
        val rootLba = u32le(pvd, 156 + 2)
        val rootSize = u32le(pvd, 156 + 10)
        val out = ArrayList<IsoEntry>()
        val seen = HashSet<Long>()

        fun rec(lba: Long, size: Long, prefix: String) {
            if (!seen.add(lba)) return
            val data = readFully(src, lba * SECTOR, size.toInt())
            var pos = 0
            while (pos < data.size) {
                val ln = data[pos].toInt() and 0xFF
                if (ln == 0) {
                    pos = ((pos / SECTOR) + 1) * SECTOR
                    continue
                }
                if (pos + ln > data.size) break
                val eLba = u32le(data, pos + 2)
                val eSize = u32le(data, pos + 10)
                val flags = data[pos + 25].toInt() and 0xFF
                val nlen = data[pos + 32].toInt() and 0xFF
                if (pos + 33 + nlen <= data.size) {
                    val isSpecial = nlen == 1 && (data[pos + 33] == 0.toByte() || data[pos + 33] == 1.toByte())
                    if (!isSpecial) {
                        val rawName = String(data, pos + 33, nlen, Charsets.US_ASCII)
                        val cleanName = rawName.substringBefore(';')
                        // a name that would leave disc/ (or break disc_lba.txt): the whole image is refused
                        if (cleanName.trimEnd('.', ' ').isEmpty() || cleanName.any { it < ' ' || it in "/\\:" }) {
                            throw IOException("unsafe file name in the disc image: $cleanName")
                        }
                        val fullPath = "$prefix$cleanName"
                        val isDir = (flags and 2) != 0
                        out.add(IsoEntry(fullPath, eLba, eSize, isDir))
                        if (isDir) rec(eLba, eSize, "$fullPath/")
                    }
                }
                pos += ln
            }
        }

        rec(rootLba, rootSize, "")
        return out
    }

    /**
     * SHA-256 of the image's 2048-byte sector stream (ISO and CSO/ZSO alike). Writes nothing; refuses an image that
     * differs from the edition's retail reference, when it has one.
     */
    private fun hashImage(src: RandomAccessSource, ed: Edition.Ed, progress: (Float) -> Unit, cancelled: () -> Boolean): String {
        fun refused() = IOException(Txt.s("disc.mismatch"))
        if (ed.isoSize > 0 && src.size != ed.isoSize) throw refused()
        val md = MessageDigest.getInstance("SHA-256")
        val buf = ByteArray(1 shl 20)
        var off = 0L
        while (off < src.size) {
            if (cancelled()) throw IOException("Cancelled")
            val got = src.readAt(off, buf, 0, minOf(buf.size.toLong(), src.size - off).toInt())
            if (got <= 0) throw refused()
            md.update(buf, 0, got)
            off += got
            progress(off.toFloat() / src.size)
        }
        val digest = md.digest().joinToString("") { "%02x".format(it) }
        if (ed.isoSha256.isNotEmpty() && digest != ed.isoSha256) throw refused()
        return digest
    }

    /** Deletes `f` without ever following a link out of it (File.deleteRecursively follows linked folders). */
    private fun removeTree(f: File) {
        if (!Files.isSymbolicLink(f.toPath()) && f.isDirectory) f.listFiles()?.forEach { removeTree(it) }
        Files.deleteIfExists(f.toPath())
    }

    /** null when discDir (the folder that holds PSP_GAME) is an extracted disc of a supported edition (`key`, if given). */
    fun checkDiscTree(discDir: File, key: String? = null): String? {
        for (rel in DISC_REQUIRED) {
            val f = File(discDir, rel)
            if (!f.isFile || f.length() == 0L) return "missing or empty: $rel"
        }
        val sfo = parseSfo(File(discDir, "PSP_GAME/PARAM.SFO").readBytes())
        if (sfo["DISC_ID"] !in Edition.DISC_IDS) return "another game: ${sfo["DISC_ID"] ?: "?"}"
        val e = Edition.identify(sfo) ?: return "edition not supported: ${Edition.describe(sfo)}"
        if (key != null && e.key != key) return "this disc is ${e.key}, not $key"
        return null
    }

    /** The disc of edition `key` is extracted under <root>/<edition folder>/disc with its disc_lba.txt. */
    fun isDiscReady(root: File, key: String = Edition.DEFAULT): Boolean {
        val d = Edition.dir(root, key)
        if (!File(d, ".extracted.json").isFile) return false
        if (!File(d, "disc_lba.txt").isFile) return false
        return checkDiscTree(File(d, "disc"), key) == null
    }

    /** The editions whose disc is extracted. */
    fun extractedEditions(root: File): List<String> =
        Edition.ALL.filter { isDiscReady(root, it.key) }.map { it.key }

    private fun writeDiscLba(dataDir: File, entries: List<IsoEntry>) {
        val files = entries.filter { !it.isDir }.sortedBy { it.lba }
        val text = buildString {
            append("# Generated by EmotionalSense-Metro launcher from the player's own disc image.\n")
            append("# Format: <guest_path> <start_lba>\n")
            for (e in files) append("disc0:/${e.path} ${e.lba}\n")
        }
        val out = File(dataDir, "disc_lba.txt")
        out.parentFile?.mkdirs()
        if (!out.isFile || out.readText(Charsets.UTF_8) != text) out.writeText(text, Charsets.UTF_8)
    }

    /** The edition and SFO fields of a disc image, or null when it cannot be read. */
    fun peek(context: Context, spec: IsoSourceSpec): PeekInfo? = try {
        openRawSource(context, spec).use { src ->
            val entries = walkIso(src)
            val e = entries.firstOrNull { it.path == "PSP_GAME/PARAM.SFO" }
            if (e == null) null else {
                val sfo = parseSfo(readFully(src, e.lba * SECTOR, e.size.toInt()))
                PeekInfo(Edition.identify(sfo)?.key, sfo["DISC_ID"] ?: "?", sfo["TITLE"] ?: "?")
            }
        }
    } catch (_: Exception) {
        null
    }

    fun extract(
        context: Context,
        spec: IsoSourceSpec,
        root: File,
        force: Boolean = false,
        want: String? = null,
        log: (String) -> Unit,
        progress: (Float, String) -> Unit,
        cancelled: () -> Boolean
    ): ExtractResult {
        openRawSource(context, spec).use { src ->
            val entries = walkIso(src)
            val byPath = entries.associateBy { it.path }
            val sfoEntry = byPath["PSP_GAME/PARAM.SFO"] ?: throw IOException("Missing PSP_GAME/PARAM.SFO in disc image")
            val ebootEntry = byPath["PSP_GAME/SYSDIR/EBOOT.BIN"]
                ?: throw IOException("Missing PSP_GAME/SYSDIR/EBOOT.BIN in disc image")
            val sfoBytes = readFully(src, sfoEntry.lba * SECTOR, sfoEntry.size.toInt())
            val sfo = parseSfo(sfoBytes)
            val discId = sfo["DISC_ID"] ?: "?"
            val title = sfo["TITLE"] ?: "?"
            log("ISO: $title [$discId] (${src.size / (1024 * 1024)} MiB)")
            if (discId !in Edition.DISC_IDS && !force) {
                throw IOException("Expected DJMAX Portable Clazziquai Edition or Black Square, found $title [$discId]")
            }
            // The edition comes from the SFO, never skipped by `force`: the host is built per edition.
            val edition = Edition.identify(sfo) ?: throw IOException("Edition not supported: ${Edition.describe(sfo)}")
            if (want != null && edition.key != want) throw IOException("This disc is the edition ${edition.key}, not $want.")
            // Read from end to end and checked before anything is written; `force` does not skip it.
            val digest = hashImage(src, edition, { progress(0.4f * it, "prepare.step.verify") }, cancelled)
            val dataDir = Edition.dir(root, edition.key)
            val discDir = File(dataDir, "disc")
            val marker = File(dataDir, ".extracted.json")
            File(root, "ms").mkdirs()

            if (!force && marker.isFile && checkDiscTree(discDir, edition.key) == null) {
                val prev = try { JSONObject(marker.readText()).optString("iso_sha256") } catch (_: Exception) { "" }
                if (prev == digest) {
                    log("Disc already extracted in ${discDir.absolutePath}")
                    writeDiscLba(dataDir, entries)
                    progress(1f, "prepare.step.extract")
                    return ExtractResult(edition.key, discId, title, src.size, digest)
                }
            }
            // no marker while the tree is incomplete, and nothing from another image stays in it
            Files.deleteIfExists(marker.toPath())
            removeTree(discDir)
            val discRoot = discDir.apply { mkdirs() }.canonicalPath + File.separator

            val filesToExtract = entries.filter { !it.isDir }
            val totalBytes = filesToExtract.sumOf { it.size }.coerceAtLeast(1L)
            var doneBytes = 0L
            val copyBuf = ByteArray(4 * 1024 * 1024)

            for (entry in filesToExtract) {
                if (cancelled()) throw IOException("Cancelled")
                val dest = File(discDir, entry.path)
                if (!dest.canonicalPath.startsWith(discRoot)) throw IOException("unsafe path in the disc image: ${entry.path}")
                dest.parentFile?.mkdirs()
                val tmp = File(dest.parentFile, dest.name + ".part")
                FileOutputStream(tmp).use { fos ->
                    var left = entry.size
                    var off = entry.lba * SECTOR
                    while (left > 0) {
                        if (cancelled()) throw IOException("Cancelled")
                        val chunk = minOf(copyBuf.size.toLong(), left).toInt()
                        val got = src.readAt(off, copyBuf, 0, chunk)
                        if (got <= 0) throw IOException("Short read extracting ${entry.path}")
                        fos.write(copyBuf, 0, got)
                        off += got
                        left -= got
                        doneBytes += got
                        progress(0.4f + 0.6f * doneBytes / totalBytes, "prepare.step.extract")
                    }
                }
                if (dest.exists()) dest.delete()
                if (!tmp.renameTo(dest)) throw IOException("Failed to rename ${tmp.absolutePath} to ${dest.absolutePath}")
            }

            writeDiscLba(dataDir, entries)
            val treeErr = checkDiscTree(discDir, edition.key)
            if (treeErr != null) throw IOException("Extracted disc incomplete: $treeErr")

            writeAtomic(marker, JSONObject().put("iso_sha256", digest).put("disc_id", discId).toString().toByteArray())
            progress(1f, "prepare.step.extract")
            return ExtractResult(edition.key, discId, title, src.size, digest)
        }
    }
}
