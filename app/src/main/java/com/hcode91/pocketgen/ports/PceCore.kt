package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.util.zip.CRC32

/** Native side of PC Engine ports (cpp/jni_pce.c). */
object PceNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 256
    const val HEIGHT = 240
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Input bits, matching board/pce.h
    const val UP = 1
    const val RIGHT = 2
    const val DOWN = 4
    const val LEFT = 8
    const val I = 16
    const val II = 32
    const val SELECT = 64
    const val RUN = 128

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

    /** Checks a .pce image without starting it. */
    fun inspect(image: ByteArray): Info {
        // Some dumps carry a 512-byte copier header.
        val offset = if (image.size % 0x2000 == 512) 512 else 0
        val size = image.size - offset
        if (size < 0x2000 || size > 0x100000 || size % 0x2000 != 0) {
            return Info(false, "This doesn't look like a PC Engine HuCard (.pce) file.", 0)
        }
        val crc = CRC32().apply { update(image, offset, size) }.value
        return Info(true, "HuCard image, ${size / 1024} KB.", crc)
    }
}

/** Any PC Engine HuCard without extra hardware. */
class PceCore(override val title: String) : GameCore {
    private var handle = 0L
    private var crc = 0L

    override val width = PceNative.WIDTH
    override val height = PceNative.HEIGHT
    override val sampleRate = PceNative.SAMPLE_RATE
    override val maxSamplesPerFrame = PceNative.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = PceNative.UP, down = PceNative.DOWN, left = PceNative.LEFT, right = PceNative.RIGHT,
        // II on the left, I on the right, as on the pad
        actions = listOf("II" to PceNative.II, "I" to PceNative.I),
        topLeft = "SELECT" to PceNative.SELECT,
        topRight = "RUN" to PceNative.RUN,
    )
    override val contentId get() = "pce-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        val info = PceNative.inspect(image)
        if (!info.ok) return info.message
        crc = info.crc
        handle = PceNative.create(image)
        return if (handle == 0L) PceNative.lastError() else null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        PceNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return PceNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) PceNative.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        PceNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = PceNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) PceNative.destroy(handle)
        handle = 0L
    }
}
