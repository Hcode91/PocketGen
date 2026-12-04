package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.util.zip.CRC32

/** Native side of Commodore 64 ports (cpp/jni_c64.c). */
object C64Native {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 384
    const val HEIGHT = 272
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1200

    // Input bits, matching board/c64.h
    const val UP = 1 shl 0
    const val DOWN = 1 shl 1
    const val LEFT = 1 shl 2
    const val RIGHT = 1 shl 3
    const val FIRE = 1 shl 4
    const val SPACE = 1 shl 5
    const val RETURN = 1 shl 6
    const val F1 = 1 shl 7
    const val F3 = 1 shl 8
    const val F5 = 1 shl 9
    const val F7 = 1 shl 10
    const val RUNSTOP = 1 shl 11
    const val KEY_Y = 1 shl 12
    const val KEY_N = 1 shl 13
    const val KEY_1 = 1 shl 14
    const val KEY_2 = 1 shl 15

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

    /** Checks a .d64 disk image without starting it. */
    fun inspect(image: ByteArray): Info {
        // 35- or 40-track images, with or without error bytes
        if (image.size !in setOf(174848, 175531, 196608, 197376)) {
            return Info(false, "This doesn't look like a C64 disk image (.d64).", 0)
        }
        val crc = CRC32().apply { update(image, 0, 174848) }.value
        return Info(true, "C64 disk image.", crc)
    }
}

/** A Commodore 64 game that loads from a .d64 disk. */
class C64Core(override val title: String) : GameCore {
    private var handle = 0L
    private var crc = 0L

    override val width = C64Native.WIDTH
    override val height = C64Native.HEIGHT
    override val sampleRate = C64Native.SAMPLE_RATE
    override val maxSamplesPerFrame = C64Native.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = C64Native.UP, down = C64Native.DOWN, left = C64Native.LEFT, right = C64Native.RIGHT,
        actions = listOf("FIRE" to C64Native.FIRE),
        topLeft = "F1" to C64Native.F1,
        topRight = "SPACE" to C64Native.SPACE,
        leftKeys = listOf("F3" to C64Native.F3, "F5" to C64Native.F5, "F7" to C64Native.F7, "STOP" to C64Native.RUNSTOP),
        rightKeys = listOf("RETURN" to C64Native.RETURN, "Y" to C64Native.KEY_Y, "N" to C64Native.KEY_N,
            "1" to C64Native.KEY_1, "2" to C64Native.KEY_2),
    )
    override val contentId get() = "c64-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        val info = C64Native.inspect(image)
        if (!info.ok) return info.message
        crc = info.crc
        handle = C64Native.create(image)
        return if (handle == 0L) C64Native.lastError() else null
    }

    // Code is learned from the game's own (unpacked) pages on this device, so
    // nothing is shipped: the first session runs on the interpreter.
    override fun recompile(extra: IntArray): String {
        C64Native.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return C64Native.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) C64Native.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        C64Native.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = C64Native.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) C64Native.destroy(handle)
        handle = 0L
    }
}
