package com.hcode91.pocketgen.ports

/** Native side of the Appoooh port (cpp/jni_appoooh.c). */
object AppooohNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 256
    const val HEIGHT = 224
    const val SAMPLE_RATE = 48000
    const val SAMPLES_PER_FRAME = 800

    // Input bits, matching board/appoooh.h
    const val UP = 1 shl 0
    const val RIGHT = 1 shl 1
    const val DOWN = 1 shl 2
    const val LEFT = 1 shl 3
    const val B1 = 1 shl 4
    const val B2 = 1 shl 5
    const val B3 = 1 shl 6
    const val COIN = 1 shl 7
    const val START1 = 1 shl 8
    const val START2 = 1 shl 9

    @JvmStatic external fun create(cpu: ByteArray, gfx1: ByteArray, gfx2: ByteArray, proms: ByteArray, adpcm: ByteArray): Long
    /** Returns "native:<status>" or "interp:<status>". */
    @JvmStatic external fun recompile(handle: Long, extraEntries: IntArray): String
    @JvmStatic external fun runFrame(handle: Long, inputs: Int, pixels: IntArray, audio: ShortArray)
    @JvmStatic external fun takeMissed(handle: Long): IntArray
    /** [interpreter steps, translated instructions, frames, native(1/0)] */
    @JvmStatic external fun stats(handle: Long): LongArray
    @JvmStatic external fun destroy(handle: Long)
    /** Tap-to-pick menus for the game with this content id; false if it has none. */
    @JvmStatic external fun setMenus(handle: Long, contentId: String): Boolean
    /** A tap on the picture, in game pixels. */
    @JvmStatic external fun touch(handle: Long, x: Int, y: Int)

    /** ROM layout from MAME's ROM_START(appoooh). */
    val romSet = RomSet(
        setName = "appoooh",
        regions = mapOf(
            "maincpu" to 0x14000, "gfx1" to 0xC000, "gfx2" to 0xC000, "proms" to 0x220, "adpcm" to 0x10000,
        ),
        files = listOf(
            RomFile("epr-5906.bin", 0xfffae7fe, 0x2000, "maincpu", 0x00000),
            RomFile("epr-5907.bin", 0x57696cd6, 0x2000, "maincpu", 0x02000),
            RomFile("epr-5908.bin", 0x4537cddc, 0x2000, "maincpu", 0x04000),
            RomFile("epr-5909.bin", 0xcf82718d, 0x2000, "maincpu", 0x06000),
            RomFile("epr-5910.bin", 0x312636da, 0x2000, "maincpu", 0x08000),
            RomFile("epr-5911.bin", 0x0bc2acaa, 0x2000, "maincpu", 0x0a000),
            RomFile("epr-5913.bin", 0xf5a0e6a7, 0x2000, "maincpu", 0x0c000),
            RomFile("epr-5912.bin", 0x3c3915ab, 0x2000, "maincpu", 0x10000),
            RomFile("epr-5914.bin", 0x58792d4a, 0x2000, "maincpu", 0x12000),
            RomFile("epr-5895.bin", 0x4b0d4294, 0x4000, "gfx1", 0x0000),
            RomFile("epr-5896.bin", 0x7bc84d75, 0x4000, "gfx1", 0x4000),
            RomFile("epr-5897.bin", 0x745f3ffa, 0x4000, "gfx1", 0x8000),
            RomFile("epr-5898.bin", 0xcf01644d, 0x4000, "gfx2", 0x0000),
            RomFile("epr-5899.bin", 0x885ad636, 0x4000, "gfx2", 0x4000),
            RomFile("epr-5900.bin", 0xa8ed13f3, 0x4000, "gfx2", 0x8000),
            RomFile("pr5921.prm", 0xf2437229, 0x020, "proms", 0x000),
            RomFile("pr5922.prm", 0x85c542bf, 0x100, "proms", 0x020),
            RomFile("pr5923.prm", 0x16acbd53, 0x100, "proms", 0x120),
            RomFile("epr-5901.bin", 0x170a10a4, 0x2000, "adpcm", 0x0000),
            RomFile("epr-5902.bin", 0xf6981640, 0x2000, "adpcm", 0x2000),
            RomFile("epr-5903.bin", 0x0439df50, 0x2000, "adpcm", 0x4000),
            RomFile("epr-5904.bin", 0x9988f2ae, 0x2000, "adpcm", 0x6000),
            RomFile("epr-5905.bin", 0xfb5cd70e, 0x2000, "adpcm", 0x8000),
        ),
    )
}
