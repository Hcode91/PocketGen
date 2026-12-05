package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import androidx.documentfile.provider.DocumentFile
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
    const val KEY1 = 4096
    const val KEY2 = 8192

    @JvmStatic external fun create(root: String, exe: String): Long
    @JvmStatic external fun lastError(): String
    @JvmStatic external fun recompile(handle: Long, extraEntries: IntArray): String
    @JvmStatic external fun runFrame(handle: Long, inputs: Int, pixels: IntArray, audio: ShortArray): Int
    @JvmStatic external fun takeMissed(handle: Long): IntArray
    @JvmStatic external fun destroy(handle: Long)
    @JvmStatic external fun touch(handle: Long, x: Int, y: Int)
    @JvmStatic external fun configure(handle: Long, cpu: Int, speed: Int, dynamic: Boolean, joystick: Boolean, keys: IntArray)
    /** Tap-to-pick menus for the game with this content id; false if it has none. */
    @JvmStatic external fun setMenus(handle: Long, contentId: String): Boolean

    /** A key map entry: [bit] holds down up to two keys (PC scancodes). */
    fun key(bit: Int, scancode: Int, second: Int = 0) = bit or (scancode shl 16) or (second shl 24)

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

    private fun checkZip(context: Context, uri: Uri, exe: String): Pair<Boolean, String> = runCatching {
        val names = entries(context, uri)
        if (names.isEmpty()) return false to "This doesn't look like a zip file."
        val top = commonTop(names)
        val found = names.any { it.removePrefix(top).equals(exe, ignoreCase = true) }
        if (!found) false to "The zip doesn't contain $exe."
        else true to "Game files found (${names.size} files)."
    }.getOrElse { false to "Could not read the zip: ${it.message}" }

    private fun unpackZip(context: Context, uri: Uri, exe: String): Pair<File, Long> {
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

    private fun isFolder(uri: Uri) = DocumentsContract.isTreeUri(uri)

    /** The folder holding [exe]: the picked folder itself, or its only subfolder that has it. */
    private fun gameFolder(context: Context, uri: Uri, exe: String): DocumentFile? {
        val root = DocumentFile.fromTreeUri(context, uri) ?: return null
        val kids = root.listFiles()
        if (kids.any { it.isFile && it.name.equals(exe, ignoreCase = true) }) return root
        return kids.filter { it.isDirectory }.firstOrNull { d ->
            d.listFiles().any { it.isFile && it.name.equals(exe, ignoreCase = true) }
        }
    }

    /** Checks the game's files (a zip or a folder) for its program. */
    fun check(context: Context, uri: Uri, exe: String): Pair<Boolean, String> =
        if (!isFolder(uri)) checkZip(context, uri, exe)
        else runCatching {
            val dir = gameFolder(context, uri, exe) ?: return false to "The folder doesn't contain $exe."
            true to "Game folder found (${dir.listFiles().size} items)."
        }.getOrElse { false to "Could not read the folder: ${it.message}" }

    /**
     * Copies the game into app storage (once; files the game writes, like
     * saves, are kept) and returns the folder and the program's CRC.
     */
    fun unpack(context: Context, uri: Uri, exe: String): Pair<File, Long> =
        if (!isFolder(uri)) unpackZip(context, uri, exe) else copyFolder(context, uri, exe)

    private fun copyFolder(context: Context, uri: Uri, exe: String): Pair<File, Long> {
        val src = gameFolder(context, uri, exe) ?: error("The folder doesn't contain $exe")
        val exeFile = src.listFiles().first { it.isFile && it.name.equals(exe, ignoreCase = true) }
        val crc = CRC32()
        context.contentResolver.openInputStream(exeFile.uri)!!.use { input ->
            val buf = ByteArray(65536)
            while (true) { val n = input.read(buf); if (n < 0) break; crc.update(buf, 0, n) }
        }
        val dir = File(File(context.filesDir, "dos"), "%08x".format(crc.value)).apply { mkdirs() }
        fun copy(from: DocumentFile, to: File) {
            for (f in from.listFiles()) {
                val name = f.name ?: continue
                if (name == "." || name == "..") continue
                val out = File(to, name)
                if (f.isDirectory) { out.mkdirs(); copy(f, out); continue }
                // Keep what is already there (the game may have written to it).
                if (out.exists() && out.length() == f.length()) continue
                context.contentResolver.openInputStream(f.uri)!!.use { input ->
                    out.outputStream().use { input.copyTo(it, 65536) }
                }
            }
        }
        copy(src, dir)
        return dir to crc.value
    }

    /** Zips a game folder (for building a game APK, which carries one file). */
    fun zipFolder(context: Context, uri: Uri, exe: String, out: File): File {
        val (dir, _) = copyFolder(context, uri, exe)
        java.util.zip.ZipOutputStream(out.outputStream().buffered()).use { zip ->
            dir.walkTopDown().filter { it.isFile }.forEach { f ->
                zip.putNextEntry(java.util.zip.ZipEntry(f.relativeTo(dir).path))
                f.inputStream().use { it.copyTo(zip) }
                zip.closeEntry()
            }
        }
        return out
    }
}

/**
 * The PC a DOS game expects. [cpu286]: an 80286 (186/286 instructions);
 * [speed]: CPU clock as a multiple of the PC's 4.77 MHz; [dynamic]: the
 * program unpacks or loads its code, so it is recompiled as it appears;
 * [joystick]: plug one in; [keys]: what the pad and buttons press (empty: the
 * defaults, see board/dos.h); [controls]: the on-screen layout.
 */
data class DosSetup(
    val cpu286: Boolean = false,
    val speed: Int = 1,
    val dynamic: Boolean = false,
    val joystick: Boolean = true,
    val keys: IntArray = IntArray(0),
    val controls: ControlLayout? = null,
)

/** A DOS game run from its zipped files: [exe] is the program to start. */
class DosCore(override val title: String, private val exe: String, private val setup: DosSetup = DosSetup()) : GameCore {
    private var handle = 0L
    private var crc = 0L

    override val width = DosNative.WIDTH
    override val height = DosNative.HEIGHT
    override val sampleRate = DosNative.SAMPLE_RATE
    override val maxSamplesPerFrame = DosNative.MAX_SAMPLES
    override val controls = setup.controls ?: ControlLayout(
        up = DosNative.UP, down = DosNative.DOWN, left = DosNative.LEFT, right = DosNative.RIGHT,
        actions = listOf("ESC" to DosNative.ESC, "SELECT" to DosNative.SELECT),
        topLeft = "F1 DISK" to DosNative.DISK,
        topRight = "F5" to DosNative.F5,
        leftKeys = listOf("F2" to DosNative.F2, "1" to DosNative.KEY1, "2" to DosNative.KEY2),
        rightKeys = listOf("F3" to DosNative.F3, "F4" to DosNative.F4),
        touchScreen = true,
    )
    override val contentId get() = "dos-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val (dir, c) = runCatching { DosNative.unpack(context, uri, exe) }
            .getOrElse { return "Could not copy the game's files: ${it.message}" }
        crc = c
        handle = DosNative.create(dir.absolutePath, exe)
        if (handle == 0L) return DosNative.lastError()
        DosNative.configure(handle, if (setup.cpu286) 1 else 0, setup.speed, setup.dynamic, setup.joystick, setup.keys)
        DosNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toLongOrNull(16)?.toInt() }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray) = DosNative.recompile(handle, extra)
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        DosNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = DosNative.takeMissed(handle)
    override fun touch(x: Int, y: Int) { if (handle != 0L) DosNative.touch(handle, x, y) }
    override fun destroy() {
        if (handle != 0L) DosNative.destroy(handle)
        handle = 0L
    }
}
