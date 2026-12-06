package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import androidx.documentfile.provider.DocumentFile
import java.io.File
import java.util.zip.CRC32
import java.util.zip.ZipInputStream

/** Native side of Mega-CD / Sega CD ports (cpp/jni_segacd.c). */
object SegaCdNative {
    init {
        System.loadLibrary("pocketgen")
    }

    @JvmStatic external fun create(cuePath: String): Long
    @JvmStatic external fun lastError(): String
    /** CRC-32 of the disc's first 16 sectors (its header and boot programs). */
    @JvmStatic external fun contentCrc(handle: Long): Int
    @JvmStatic external fun recompile(handle: Long, extraEntries: IntArray): String
    @JvmStatic external fun runFrame(handle: Long, inputs: Int, pixels: IntArray, audio: ShortArray): Int
    @JvmStatic external fun takeMissed(handle: Long): IntArray
    @JvmStatic external fun destroy(handle: Long)
    /** Tap-to-pick menus for the game with this content id; false if it has none. */
    @JvmStatic external fun setMenus(handle: Long, contentId: String): Boolean
    /** A tap on the picture, in game pixels. */
    @JvmStatic external fun touch(handle: Long, x: Int, y: Int)

    private fun isFolder(uri: Uri) = DocumentsContract.isTreeUri(uri)

    /** A zip's file names (folders flattened when everything sits in one top folder). */
    private fun zipNames(context: Context, uri: Uri): List<String> =
        context.contentResolver.openInputStream(uri)?.use { input ->
            val names = mutableListOf<String>()
            ZipInputStream(input).use { zip ->
                while (true) {
                    val e = zip.nextEntry ?: break
                    if (!e.isDirectory) names += e.name.replace('\\', '/')
                }
            }
            names
        } ?: emptyList()

    /** The folder holding a .cue: the picked folder itself, or its only subfolder that has one. */
    private fun discFolder(context: Context, uri: Uri): DocumentFile? {
        val root = DocumentFile.fromTreeUri(context, uri) ?: return null
        fun hasCue(d: DocumentFile) = d.listFiles().any { it.isFile && it.name?.endsWith(".cue", ignoreCase = true) == true }
        if (hasCue(root)) return root
        return root.listFiles().filter { it.isDirectory }.firstOrNull { hasCue(it) }
    }

    /** Checks the user's disc (a zip, or a folder, with a .cue sheet and its .bin files). */
    fun check(context: Context, uri: Uri): Pair<Boolean, String> = runCatching {
        if (isFolder(uri)) {
            val dir = discFolder(context, uri) ?: return false to "The folder has no .cue file."
            val bins = dir.listFiles().count { it.name?.endsWith(".bin", ignoreCase = true) == true }
            if (bins == 0) false to "The folder has a .cue but no .bin files." else true to "Disc image found ($bins .bin files)."
        } else {
            val names = zipNames(context, uri)
            if (names.isEmpty()) return false to "This doesn't look like a zip file."
            if (names.none { it.endsWith(".cue", ignoreCase = true) }) false to "The zip has no .cue file."
            else true to "Disc image found (${names.size} files)."
        }
    }.getOrElse { false to "Could not read it: ${it.message}" }

    /**
     * Copies the disc into app storage (once) and returns its .cue. The folder
     * is named after the .cue's size and name, so different discs don't mix.
     */
    fun unpack(context: Context, uri: Uri): File {
        val root = File(context.filesDir, "segacd").apply { mkdirs() }
        if (isFolder(uri)) {
            val src = discFolder(context, uri) ?: error("The folder has no .cue file")
            val cue = src.listFiles().first { it.isFile && it.name?.endsWith(".cue", ignoreCase = true) == true }
            val dir = File(root, key(cue.name ?: "disc", cue.length())).apply { mkdirs() }
            for (f in src.listFiles()) {
                val name = f.name ?: continue
                if (!f.isFile) continue
                val out = File(dir, name)
                if (out.exists() && out.length() == f.length()) continue
                context.contentResolver.openInputStream(f.uri)!!.use { input -> out.outputStream().use { input.copyTo(it, 1 shl 16) } }
            }
            return File(dir, cue.name!!)
        }
        val names = zipNames(context, uri)
        val cueName = names.first { it.endsWith(".cue", ignoreCase = true) }
        val crc = CRC32().apply { update(cueName.toByteArray()) }.value
        val dir = File(root, "%08x".format(crc)).apply { mkdirs() }
        context.contentResolver.openInputStream(uri)!!.use { input ->
            ZipInputStream(input).use { zip ->
                while (true) {
                    val e = zip.nextEntry ?: break
                    if (e.isDirectory) continue
                    val name = e.name.replace('\\', '/').substringAfterLast('/')
                    if (name.isEmpty() || name == "..") continue
                    val out = File(dir, name)
                    if (out.exists() && (e.size < 0 || out.length() == e.size)) continue
                    out.outputStream().use { zip.copyTo(it, 1 shl 16) }
                }
            }
        }
        return File(dir, cueName.substringAfterLast('/'))
    }

    private fun key(name: String, size: Long) = "%08x".format(CRC32().apply { update("$name:$size".toByteArray()) }.value)

    /** Zips a disc folder (for building a game APK, which carries one file). */
    fun zipFolder(context: Context, uri: Uri, out: File): File {
        val cue = unpack(context, uri)
        java.util.zip.ZipOutputStream(out.outputStream().buffered()).use { zip ->
            cue.parentFile!!.listFiles()!!.filter { it.isFile }.forEach { f ->
                zip.putNextEntry(java.util.zip.ZipEntry(f.name))
                f.inputStream().use { it.copyTo(zip) }
                zip.closeEntry()
            }
        }
        return out
    }
}

/**
 * A Mega-CD / Sega CD game from its disc image (.cue with .bin files). Both
 * 68000s load their code from the disc, so it is recompiled as it arrives.
 */
class SegaCdCore(override val title: String) : GameCore {
    private var handle = 0L
    private var crc = 0

    override val width = MdNative.WIDTH
    override val height = MdNative.HEIGHT
    override val sampleRate = MdNative.SAMPLE_RATE
    override val maxSamplesPerFrame = MdNative.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = MdNative.UP, down = MdNative.DOWN, left = MdNative.LEFT, right = MdNative.RIGHT,
        actions = listOf("A" to MdNative.A, "B" to MdNative.B, "C" to MdNative.C),
        topLeft = "A+B+C" to (MdNative.A or MdNative.B or MdNative.C),
        topRight = "START" to MdNative.START,
    )
    override val contentId get() = "scd-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val cue = runCatching { SegaCdNative.unpack(context, uri) }
            .getOrElse { return "Could not copy the disc: ${it.message}" }
        handle = SegaCdNative.create(cue.absolutePath)
        if (handle == 0L) return SegaCdNative.lastError()
        crc = SegaCdNative.contentCrc(handle)
        return null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toLongOrNull(16)?.toInt() }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        SegaCdNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return SegaCdNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) SegaCdNative.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        SegaCdNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = SegaCdNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) SegaCdNative.destroy(handle)
        handle = 0L
    }
}
