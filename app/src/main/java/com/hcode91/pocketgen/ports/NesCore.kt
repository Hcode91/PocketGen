package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.util.zip.CRC32

/** Native side of NES ports (cpp/jni_nes.c). */
object NesNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 256
    const val HEIGHT = 224
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Pad bits, matching board/nes.h
    const val A = 1
    const val B = 2
    const val SELECT = 4
    const val START = 8
    const val UP = 16
    const val DOWN = 32
    const val LEFT = 64
    const val RIGHT = 128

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

    data class Info(val ok: Boolean, val message: String, val prgCrc: Long)

    /** Checks an iNES image without starting it. */
    fun inspect(image: ByteArray): Info {
        if (image.size < 16 || image[0] != 'N'.code.toByte() || image[1] != 'E'.code.toByte() ||
            image[2] != 'S'.code.toByte() || image[3].toInt() != 0x1A) {
            return Info(false, "This isn't an NES ROM (.nes) file.", 0)
        }
        val prgBanks = image[4].toInt() and 0xFF
        val chrBanks = image[5].toInt() and 0xFF
        // Old dumps sometimes carry junk in bytes 7-15 ("DiskDude!"); only trust the
        // upper mapper nibble when that tail is clean or the header is NES 2.0.
        val nes2 = image[7].toInt() and 0x0C == 0x08
        val cleanTail = (12..15).all { image[it].toInt() == 0 }
        val upper = if (nes2 || cleanTail) image[7].toInt() and 0xF0 else 0
        val mapper = ((image[6].toInt() and 0xFF) shr 4) or upper
        val trainer = if (image[6].toInt() and 4 != 0) 512 else 0
        val prgSize = prgBanks * 0x4000
        if (image.size < 16 + trainer + prgSize + chrBanks * 0x2000) {
            return Info(false, "The file is shorter than its header says.", 0)
        }
        val crc = CRC32().apply { update(image, 16 + trainer, prgSize) }.value
        val graphics = if (chrBanks == 0) "CHR RAM" else "${chrBanks * 8} KB graphics"
        return when {
            mapper == 0 && prgBanks in 1..2 && chrBanks <= 1 ->
                Info(true, "NROM cartridge, ${prgSize / 1024} KB program, $graphics.", crc)
            mapper == 2 && prgBanks in 2..16 && chrBanks <= 1 ->
                Info(true, "UxROM cartridge, ${prgSize / 1024} KB program, $graphics.", crc)
            mapper == 4 && prgBanks in 2..32 && prgBanks and (prgBanks - 1) == 0 && chrBanks <= 32 ->
                Info(true, "MMC3 cartridge, ${prgSize / 1024} KB program, $graphics.", crc)
            mapper == 7 && prgBanks in 2..16 && prgBanks % 2 == 0 && chrBanks == 0 ->
                Info(true, "AxROM cartridge, ${prgSize / 1024} KB program, $graphics.", crc)
            else -> Info(false, "This cartridge uses mapper $mapper, which isn't supported yet.", crc)
        }
    }
}

/** Any NROM, UxROM, MMC3 or AxROM cartridge (mappers 0, 2, 4, 7); the game decides the content. */
class NesCore(override val title: String) : GameCore {
    private var handle = 0L
    private var prgCrc = 0L

    override val width = NesNative.WIDTH
    override val height = NesNative.HEIGHT
    override val sampleRate = NesNative.SAMPLE_RATE
    override val maxSamplesPerFrame = NesNative.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = NesNative.UP, down = NesNative.DOWN, left = NesNative.LEFT, right = NesNative.RIGHT,
        actions = listOf("B" to NesNative.B, "A" to NesNative.A),
        topLeft = "SELECT" to NesNative.SELECT,
        topRight = "START" to NesNative.START,
    )
    override val contentId get() = "nes-%08x".format(prgCrc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        val info = NesNative.inspect(image)
        if (!info.ok) return info.message
        prgCrc = info.prgCrc
        handle = NesNative.create(image)
        return if (handle == 0L) NesNative.lastError() else null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        NesNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return NesNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) NesNative.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        NesNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = NesNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) NesNative.destroy(handle)
        handle = 0L
    }
}
