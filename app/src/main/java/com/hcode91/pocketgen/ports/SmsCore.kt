package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.util.zip.CRC32

/** Native side of Master System ports (cpp/jni_sms.c). */
object SmsNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 256
    const val HEIGHT = 192
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Input bits, matching board/sms.h
    const val UP = 1
    const val DOWN = 2
    const val LEFT = 4
    const val RIGHT = 8
    const val BUTTON1 = 16
    const val BUTTON2 = 32
    const val PAUSE = 64
    const val RESET = 128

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

    /** Checks a .sms image without starting it. */
    fun inspect(image: ByteArray): Info {
        // Some old dumps carry a 512-byte copier header.
        val offset = if (image.size % 0x4000 == 512) 512 else 0
        val size = image.size - offset
        if (size < 0x2000 || size > 0x100000) {
            return Info(false, "This doesn't look like a Master System cartridge (.sms) file.", 0)
        }
        val crc = CRC32().apply { update(image, offset, size) }.value
        val header = listOf(0x7FF0, 0x3FF0, 0x1FF0).firstOrNull { at ->
            at + 8 <= size && String(image, offset + at, 8, Charsets.US_ASCII) == "TMR SEGA"
        }
        val kb = size / 1024
        return Info(
            true,
            if (header != null) "Master System cartridge, $kb KB." else "Cartridge image, $kb KB (no Sega header, loading anyway).",
            crc,
        )
    }
}

/** Any Master System cartridge using the Sega mapper (or none). */
class SmsCore(override val title: String) : GameCore {
    private var handle = 0L
    private var crc = 0L

    override val width = SmsNative.WIDTH
    override val height = SmsNative.HEIGHT
    override val sampleRate = SmsNative.SAMPLE_RATE
    override val maxSamplesPerFrame = SmsNative.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = SmsNative.UP, down = SmsNative.DOWN, left = SmsNative.LEFT, right = SmsNative.RIGHT,
        actions = listOf("1" to SmsNative.BUTTON1, "2" to SmsNative.BUTTON2),
        topLeft = "RESET" to SmsNative.RESET,
        topRight = "PAUSE" to SmsNative.PAUSE,
    )
    override val contentId get() = "sms-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        val info = SmsNative.inspect(image)
        if (!info.ok) return info.message
        crc = info.crc
        handle = SmsNative.create(image)
        return if (handle == 0L) SmsNative.lastError() else null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        SmsNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return SmsNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) SmsNative.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        SmsNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = SmsNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) SmsNative.destroy(handle)
        handle = 0L
    }
}
