package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.io.File
import java.util.zip.CRC32
import java.util.zip.ZipInputStream

/** Native side of DOS ports (cpp/jni_dos.c). */
object DosNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 640
    const val HEIGHT = 200
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Input bits, matching board/dos.h
    const val UP = 1
    const val DOWN = 2
    const val LEFT = 4
    const val RIGHT = 8
    const val SELECT = 16
    const val ESC = 32
    const val F1 = 64
    const val F2 = 128
    const val F3 = 256
    const val F4 = 512
    const val F5 = 1024
    const val DISK = 2048

    @JvmStatic external fun create(root: String, exe: String): Long
    @JvmStatic external fun lastError(): String
    @JvmStatic external fun recompile(handle: Long, extraEntries: IntArray): String
    @JvmStatic external fun runFrame(handle: Long, inputs: Int, pixels: IntArray, audio: ShortArray): Int
    @JvmStatic external fun takeMissed(handle: Long): IntArray
    @JvmStatic external fun destroy(handle: Long)

    /** A zip's file names (folders flattened when everything sits in one top folder). */
    private fun entries(context: Context, uri: Uri): List<String> =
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

    private fun commonTop(names: List<String>): String {
        val tops = names.map { it.substringBefore('/', "") }.toSet()
        return if (tops.size == 1 && tops.first().isNotEmpty() && names.all { it.contains('/') }) tops.first() + "/" else ""
    }

    /** Checks a zipped DOS game for its program file. */
    fun check(context: Context, uri: Uri, exe: String): Pair<Boolean, String> = runCatching {
        val names = entries(context, uri)
        if (names.isEmpty()) return false to "This doesn't look like a zip file."
        val top = commonTop(names)
        val found = names.any { it.removePrefix(top).equals(exe, ignoreCase = true) }
        if (!found) false to "The zip doesn't contain $exe."
        else true to "Game files found (${names.size} files)."
    }.getOrElse { false to "Could not read the zip: ${it.message}" }

    /**
     * Unpacks the zip into app storage (once; files the game writes, like
     * saves, are kept) and returns the folder and the program's CRC.
     */
    fun unpack(context: Context, uri: Uri, exe: String): Pair<File, Long> {
        val names = entries(context, uri)
        val top = commonTop(names)
        val exeCrc = CRC32()
        // Key the folder by the program's contents so different games don't mix.
        context.contentResolver.openInputStream(uri)!!.use { input ->
            ZipInputStream(input).use { zip ->
                while (true) {
                    val e = zip.nextEntry ?: break
                    if (e.name.replace('\\', '/').removePrefix(top).equals(exe, ignoreCase = true)) {
                        val buf = ByteArray(65536)
                        while (true) { val n = zip.read(buf); if (n < 0) break; exeCrc.update(buf, 0, n) }
                    }
                }
            }
        }
        val dir = File(File(context.filesDir, "dos"), "%08x".format(exeCrc.value)).apply { mkdirs() }
        context.contentResolver.openInputStream(uri)!!.use { input ->
            ZipInputStream(input).use { zip ->
                while (true) {
                    val e = zip.nextEntry ?: break
                    val rel = e.name.replace('\\', '/').removePrefix(top)
                    if (rel.isEmpty() || rel.split('/').any { it == ".." }) continue
                    val out = File(dir, rel)
                    if (e.isDirectory) { out.mkdirs(); continue }
                    // Keep what is already there (the game may have written to it).
                    if (out.exists() && (e.size < 0 || out.length() == e.size)) continue
                    out.parentFile?.mkdirs()
                    out.outputStream().use { zip.copyTo(it) }
                }
            }
        }
        return dir to exeCrc.value
    }
}

/** A DOS game run from its zipped files: [exe] is the program to start. */
class DosCore(override val title: String, private val exe: String) : GameCore {
    private var handle = 0L
    private var crc = 0L

    override val width = DosNative.WIDTH
    override val height = DosNative.HEIGHT
    override val sampleRate = DosNative.SAMPLE_RATE
    override val maxSamplesPerFrame = DosNative.MAX_SAMPLES
    override val controls = ControlLayout(
        up = DosNative.UP, down = DosNative.DOWN, left = DosNative.LEFT, right = DosNative.RIGHT,
        actions = listOf("ESC" to DosNative.ESC, "SELECT" to DosNative.SELECT),
        topLeft = "F1 DISK" to DosNative.DISK,
        topRight = "F5" to DosNative.F5,
        leftKeys = listOf("F2" to DosNative.F2),
        rightKeys = listOf("F3" to DosNative.F3, "F4" to DosNative.F4),
    )
    override val contentId get() = "dos-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val (dir, c) = runCatching { DosNative.unpack(context, uri, exe) }
            .getOrElse { return "Could not unpack the game: ${it.message}" }
        crc = c
        handle = DosNative.create(dir.absolutePath, exe)
        return if (handle == 0L) DosNative.lastError() else null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toLongOrNull(16)?.toInt() }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray) = DosNative.recompile(handle, extra)
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        DosNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = DosNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) DosNative.destroy(handle)
        handle = 0L
    }
}
