package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri

/** Native side of Super Nintendo ports (cpp/jni_snes.c). */
object SnesNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 256
    const val HEIGHT = 224
    const val SAMPLE_RATE = 32000
    const val MAX_SAMPLES = 1024

    // Pad bits, matching board/snes.h (the console's own $4218 layout)
    const val R = 1 shl 4
    const val L = 1 shl 5
    const val X = 1 shl 6
    const val A = 1 shl 7
    const val RIGHT = 1 shl 8
    const val LEFT = 1 shl 9
    const val DOWN = 1 shl 10
    const val UP = 1 shl 11
    const val START = 1 shl 12
    const val SELECT = 1 shl 13
    const val Y = 1 shl 14
    const val B = 1 shl 15

    @JvmStatic external fun create(image: ByteArray): Long
    @JvmStatic external fun lastError(): String
    @JvmStatic external fun recompile(handle: Long, extraEntries: IntArray): String
    @JvmStatic external fun runFrame(handle: Long, inputs: Int, pixels: IntArray, audio: ShortArray): Int
    @JvmStatic external fun takeMissed(handle: Long): IntArray
    /** CRC-32 of the cartridge without a copier header. */
    @JvmStatic external fun romCrc(handle: Long): Int
    @JvmStatic external fun destroy(handle: Long)
    /** Tap-to-pick menus for the game with this content id; false if it has none. */
    @JvmStatic external fun setMenus(handle: Long, contentId: String): Boolean
    /** A tap on the picture, in game pixels. */
    @JvmStatic external fun touch(handle: Long, x: Int, y: Int)

    data class Info(val ok: Boolean, val message: String)

    /** Checks a cartridge image without starting it. */
    fun inspect(image: ByteArray): Info {
        val h = create(image)
        if (h == 0L) return Info(false, lastError())
        destroy(h)
        val kb = (if (image.size % 1024 == 512) image.size - 512 else image.size) / 1024
        return Info(true, "Super Nintendo cartridge, $kb KB.")
    }
}

/** Any Super Nintendo / Super Famicom cartridge without extra chips (LoROM or HiROM). */
class SnesCore(override val title: String) : GameCore {
    private var handle = 0L
    private var crc = 0

    override val width = SnesNative.WIDTH
    override val height = SnesNative.HEIGHT
    override val sampleRate = SnesNative.SAMPLE_RATE
    override val maxSamplesPerFrame = SnesNative.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = SnesNative.UP, down = SnesNative.DOWN, left = SnesNative.LEFT, right = SnesNative.RIGHT,
        actions = listOf("Y" to SnesNative.Y, "B" to SnesNative.B, "X" to SnesNative.X, "A" to SnesNative.A),
        topLeft = "SELECT" to SnesNative.SELECT,
        topRight = "START" to SnesNative.START,
        leftKeys = listOf("L" to SnesNative.L),
        rightKeys = listOf("R" to SnesNative.R),
    )
    override val contentId get() = "snes-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        handle = SnesNative.create(image)
        if (handle == 0L) return SnesNative.lastError()
        crc = SnesNative.romCrc(handle)
        return null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toLongOrNull(16)?.toInt() }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        SnesNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return SnesNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) SnesNative.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        SnesNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = SnesNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) SnesNative.destroy(handle)
        handle = 0L
    }
}
