package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.util.zip.CRC32

/** Native side of Amiga ports (cpp/jni_amiga.c). */
object AmigaNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 640
    const val HEIGHT = 256
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024
    const val DISK_SIZE = 901120

    // Input bits, matching board/amiga.h
    const val UP = 1
    const val DOWN = 2
    const val LEFT = 4
    const val RIGHT = 8
    const val FIRE = 16
    const val FIRE2 = 32
    const val SPACE = 64
    const val RETURN = 128
    const val ESC = 256
    const val F1 = 512
    const val F2 = 1024
    const val KEY1 = 2048
    const val KEY2 = 4096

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

    /** Checks an .adf disk image without starting it. */
    fun inspect(image: ByteArray): Info {
        if (image.size != DISK_SIZE) return Info(false, "This doesn't look like an Amiga disk image (an 880 KB .adf file).", 0)
        val crc = CRC32().apply { update(image) }.value
        return Info(true, "Amiga disk image.", crc)
    }
}

/**
 * An Amiga 500 game that boots from its .adf disk. The disk's own loader
 * runs (with a stand-in for the few Kickstart calls a boot block makes), and
 * the game's code is recompiled as it loads.
 */
class AmigaCore(override val title: String) : GameCore {
    private var handle = 0L
    private var crc = 0L

    override val width = AmigaNative.WIDTH
    override val height = AmigaNative.HEIGHT
    override val sampleRate = AmigaNative.SAMPLE_RATE
    override val maxSamplesPerFrame = AmigaNative.MAX_SAMPLES
    override val controls = ControlLayout(
        tapMenus = true,
        up = AmigaNative.UP, down = AmigaNative.DOWN, left = AmigaNative.LEFT, right = AmigaNative.RIGHT,
        actions = listOf("FIRE" to AmigaNative.FIRE),
        topLeft = "ESC" to AmigaNative.ESC,
        topRight = "SPACE" to AmigaNative.SPACE,
        leftKeys = listOf("F1" to AmigaNative.F1, "F2" to AmigaNative.F2),
        rightKeys = listOf("RETURN" to AmigaNative.RETURN, "1" to AmigaNative.KEY1, "2" to AmigaNative.KEY2),
    )
    override val contentId get() = "amiga-%08x".format(crc)

    override fun load(context: Context, uri: Uri): String? {
        val image = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: return "Could not open the file."
        val info = AmigaNative.inspect(image)
        if (!info.ok) return info.message
        crc = info.crc
        handle = AmigaNative.create(image)
        return if (handle == 0L) AmigaNative.lastError() else null
    }

    // The game loads its code from disk, so it is learned on this device: the
    // board recompiles as code arrives, and learned addresses come back as hints.
    override fun recompile(extra: IntArray): String {
        AmigaNative.setMenus(handle, contentId)  // tap-to-pick for this game's screens, if it has any
        return AmigaNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) AmigaNative.touch(handle, x, y) }
    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray) =
        AmigaNative.runFrame(handle, inputs, pixels, audio)
    override fun takeMissed(): IntArray = AmigaNative.takeMissed(handle)
    override fun destroy() {
        if (handle != 0L) AmigaNative.destroy(handle)
        handle = 0L
    }
}
