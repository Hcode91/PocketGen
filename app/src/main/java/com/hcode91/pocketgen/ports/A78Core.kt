package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.util.zip.CRC32

/** Native side of 7800 ports (cpp/jni_a78.c). */
object A78Native {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 320
    const val HEIGHT = 224
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Input bits, matching board/a78.h
    const val UP = 1
    const val DOWN = 2
    const val LEFT = 4
    const val RIGHT = 8
    const val BUTTON1 = 16
    const val BUTTON2 = 32
    const val SELECT = 64
    const val RESET = 128
    const val PAUSE = 256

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

    /** Checks a .a78 file (header optional) without starting it. */
    fun inspect(image: ByteArray): Info {
        val headered = image.size >= 128 && String(image, 1, 9, Charsets.US_ASCII) == "ATARI7800"
        val offset = if (headered) 128 else 0
        val size = image.size - offset
        if (size > 0xC000) return Info(false, "Bank-switched 7800 cartridges aren't supported yet.", 0)
        if (size != 0x2000 && size != 0x4000 && size != 0x8000 && size != 0xC000) {
            return Info(false, "This doesn't look like a 7800 cartridge (.a78) file.", 0)
        }
        val crc = CRC32().apply { update(image, offset, size) }.value
        return Info(true, "7800 cartridge, ${size / 1024} KB.", crc)
    }
}

/** Any unbanked 7800 cartridge (up to 48 KB). */
class A78Core(override val title: String) : GameCore {
    private var handle = 0L
    private var crc = 0L

    override val width = A78Native.WIDTH
    override val height = A78Native.HEIGHT
    override val sampleRate = A78Native.SAMPLE_RATE
    override val maxSamplesPerFrame = A78Native.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = A78Native.UP, down = A78Native.DOWN, left = A78Native.LEFT, right = A78Native.RIGHT,
        actions = listOf("1" to A78Native.BUTTON1, "2" to A78Native.BUTTON2, "PAUSE" to A78Native.PAUSE),
        topLeft = "SELECT" to A78Native.SELECT,
        topRight = "RESET" to A78Native.RESET,
    )
    override val contentId get() = "a78-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        val info = A78Native.inspect(image)
        if (!info.ok) return info.message
        crc = info.crc
        handle = A78Native.create(image)
        return if (handle == 0L) A78Native.lastError() else null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        A78Native.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return A78Native.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) A78Native.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        A78Native.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = A78Native.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) A78Native.destroy(handle)
        handle = 0L
    }
}
