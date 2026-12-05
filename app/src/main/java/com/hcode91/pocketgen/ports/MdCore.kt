package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri

/** Native side of Mega Drive ports (cpp/jni_md.c). */
object MdNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 320
    const val HEIGHT = 224
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Pad bits, matching board/md.h
    const val UP = 1
    const val DOWN = 2
    const val LEFT = 4
    const val RIGHT = 8
    const val B = 16
    const val C = 32
    const val A = 64
    const val START = 128

    @JvmStatic external fun create(image: ByteArray): Long
    @JvmStatic external fun lastError(): String
    @JvmStatic external fun recompile(handle: Long, extraEntries: IntArray): String
    @JvmStatic external fun runFrame(handle: Long, inputs: Int, pixels: IntArray, audio: ShortArray): Int
    @JvmStatic external fun takeMissed(handle: Long): IntArray
    /** CRC-32 of the cartridge as loaded (interleaved .smd dumps are put in order first). */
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
        val kb = (if (image.size % 0x4000 == 0x200) image.size - 0x200 else image.size) / 1024
        return Info(true, "Mega Drive cartridge, $kb KB.")
    }
}

/** Any Mega Drive / Genesis cartridge without extra hardware. */
class MdCore(override val title: String) : GameCore {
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
    override val contentId get() = "md-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        handle = MdNative.create(image)
        if (handle == 0L) return MdNative.lastError()
        crc = MdNative.romCrc(handle)
        return null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        MdNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return MdNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) MdNative.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        MdNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = MdNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) MdNative.destroy(handle)
        handle = 0L
    }
}
