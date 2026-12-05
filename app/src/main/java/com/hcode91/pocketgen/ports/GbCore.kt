package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.util.zip.CRC32

/** Native side of Game Boy ports (cpp/jni_gb.c). */
object GbNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 160
    const val HEIGHT = 144
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Input bits, matching board/gb.h
    const val RIGHT = 1
    const val LEFT = 2
    const val UP = 4
    const val DOWN = 8
    const val A = 16
    const val B = 32
    const val SELECT = 64
    const val START = 128

    @JvmStatic external fun create(image: ByteArray): Long
    @JvmStatic external fun lastError(): String
    @JvmStatic external fun recompile(handle: Long, extraEntries: IntArray): String
    @JvmStatic external fun runFrame(handle: Long, inputs: Int, pixels: IntArray, audio: ShortArray): Int
    @JvmStatic external fun takeMissed(handle: Long): IntArray
    @JvmStatic external fun destroy(handle: Long)
    /** Tap-to-pick menus for the game with this content id; false if it has none. */
    @JvmStatic external fun setMenus(handle: Long, contentId: String): Boolean
    /** A tap on the picture, in game pixels. */
    @JvmStatic external fun touch(handle: Long, x: Int, y: Int)

    data class Info(val ok: Boolean, val message: String, val crc: Long)

    /** Checks a .gb image without starting it. */
    fun inspect(image: ByteArray): Info {
        val h = create(image)
        if (h == 0L) return Info(false, lastError(), 0)
        destroy(h)
        val crc = CRC32().apply { update(image) }.value
        return Info(true, "Game Boy cartridge, ${image.size / 1024} KB.", crc)
    }
}

/** Any original Game Boy cartridge (no MBC, MBC1, MBC3 or MBC5). */
class GbCore(override val title: String) : GameCore {
    private var handle = 0L
    private var crc = 0L

    override val width = GbNative.WIDTH
    override val height = GbNative.HEIGHT
    override val sampleRate = GbNative.SAMPLE_RATE
    override val maxSamplesPerFrame = GbNative.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = GbNative.UP, down = GbNative.DOWN, left = GbNative.LEFT, right = GbNative.RIGHT,
        actions = listOf("B" to GbNative.B, "A" to GbNative.A),
        topLeft = "SELECT" to GbNative.SELECT,
        topRight = "START" to GbNative.START,
    )
    override val contentId get() = "gb-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        val info = GbNative.inspect(image)
        if (!info.ok) return info.message
        crc = info.crc
        handle = GbNative.create(image)
        return if (handle == 0L) GbNative.lastError() else null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        GbNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return GbNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) GbNative.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        GbNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = GbNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) GbNative.destroy(handle)
        handle = 0L
    }
}
