package com.hcode91.pocketgen.ports

/** Native side of the WWF Superstars port (cpp/jni_wwfsstar.c). */
object WwfSuperstarsNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 256
    const val HEIGHT = 240
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Input bits, matching board/wwfsstar.h
    const val UP = 1 shl 0
    const val DOWN = 1 shl 1
    const val LEFT = 1 shl 2
    const val RIGHT = 1 shl 3
    const val PUNCH = 1 shl 4
    const val KICK = 1 shl 5
    const val START_A = 1 shl 6
    const val START_B = 1 shl 7
    const val START_C = 1 shl 8
    const val COIN = 1 shl 9

    @JvmStatic external fun create(maincpu: ByteArray, audiocpu: ByteArray, oki: ByteArray, fgtiles: ByteArray,
                                   sprites: ByteArray, bgtiles: ByteArray): Long
    /** Returns "native:<status>" or "interp:<status>". */
    @JvmStatic external fun recompile(handle: Long, extraEntries: IntArray): String
    /** Returns the number of audio samples written. */
    @JvmStatic external fun runFrame(handle: Long, inputs: Int, pixels: IntArray, audio: ShortArray): Int
    @JvmStatic external fun takeMissed(handle: Long): IntArray
    @JvmStatic external fun destroy(handle: Long)
    /** Tap-to-pick menus for the game with this content id; false if it has none. */
    @JvmStatic external fun setMenus(handle: Long, contentId: String): Boolean
    /** A tap on the picture, in game pixels. */
    @JvmStatic external fun touch(handle: Long, x: Int, y: Int)

    /** MAME's ROM_START(wwfsstar), the European release. */
    val europe = RomSet(
        setName = "wwfsstar",
        regions = mapOf(
            "maincpu" to 0x40000, "audiocpu" to 0x8000, "oki" to 0x40000, "fgtiles" to 0x20000,
            "sprites" to 0x200000, "bgtiles" to 0x80000,
        ),
        files = listOf(
            RomFile("24ac-0_j-1.34", 0xec8fd2c9, 0x20000, "maincpu", 0x00000, step = 2),
            RomFile("24ad-0_j-1.35", 0x54e614e4, 0x20000, "maincpu", 0x00001, step = 2),
            RomFile("24ab-0.12", 0x1e44f8aa, 0x08000, "audiocpu", 0x00000),
            RomFile("24a9-0.46", 0x703ff08f, 0x20000, "oki", 0x00000),
            RomFile("24j8-0.45", 0x61138487, 0x20000, "oki", 0x20000),
            RomFile("24aa-0.58", 0xcb12ba40, 0x20000, "fgtiles", 0x00000),
            RomFile("c951.114", 0xfa76d1f0, 0x80000, "sprites", 0x000000),
            RomFile("24j4-0.115", 0xc4a589a3, 0x40000, "sprites", 0x080000),
            RomFile("24j5-0.116", 0xd6bca436, 0x40000, "sprites", 0x0c0000),
            RomFile("c950.117", 0xcca5703d, 0x80000, "sprites", 0x100000),
            RomFile("24j2-0.118", 0xdc1b7600, 0x40000, "sprites", 0x180000),
            RomFile("24j3-0.119", 0x3ba12d43, 0x40000, "sprites", 0x1c0000),
            RomFile("24j7-0.113", 0xe0a1909e, 0x40000, "bgtiles", 0x00000),
            RomFile("24j6-0.112", 0x77932ef8, 0x40000, "bgtiles", 0x40000),
        ),
    )

    /** MAME's ROM_START(wwfsstarb), the bootleg on smaller chips. */
    val bootleg = RomSet(
        setName = "wwfsstarb",
        regions = mapOf(
            "maincpu" to 0x40000, "audiocpu" to 0x8000, "oki" to 0x40000, "fgtiles" to 0x20000,
            "sprites" to 0x200000, "bgtiles" to 0x80000,
        ),
        files = listOf(
            RomFile("wwfs08.bin", 0x621df265, 0x10000, "maincpu", 0x00000, step = 2),
            RomFile("wwfs10.bin", 0xa3382dfe, 0x10000, "maincpu", 0x20000, step = 2),
            RomFile("wwfs07.bin", 0x369559e6, 0x10000, "maincpu", 0x00001, step = 2),
            RomFile("wwfs09.bin", 0x8cbcd5aa, 0x10000, "maincpu", 0x20001, step = 2),
            RomFile("wwfs01.bin", 0x1e44f8aa, 0x08000, "audiocpu", 0x00000),
            RomFile("wwfs02.bin", 0x6e63c457, 0x10000, "oki", 0x00000),
            RomFile("wwfs04.bin", 0xd7018a9c, 0x10000, "oki", 0x10000),
            RomFile("wwfs03.bin", 0x8a35a20e, 0x10000, "oki", 0x20000),
            RomFile("wwfs05.bin", 0x6df08962, 0x10000, "oki", 0x30000),
            RomFile("wwfs06.bin", 0x154ca5ce, 0x10000, "fgtiles", 0x00000),
            RomFile("wwfs11.bin", 0x3d4684dc, 0x10000, "fgtiles", 0x10000),
            RomFile("wwfs39.bin", 0xd807b09a, 0x010000, "sprites", 0x000000),
            RomFile("wwfs38.bin", 0xd8ea94d3, 0x010000, "sprites", 0x010000),
            RomFile("wwfs37.bin", 0x5e8d7407, 0x010000, "sprites", 0x020000),
            RomFile("wwfs36.bin", 0x9005e942, 0x010000, "sprites", 0x030000),
            RomFile("wwfs43.bin", 0xaafc4a38, 0x010000, "sprites", 0x040000),
            RomFile("wwfs42.bin", 0xe48b88fb, 0x010000, "sprites", 0x050000),
            RomFile("wwfs41.bin", 0xed7f69d5, 0x010000, "sprites", 0x060000),
            RomFile("wwfs40.bin", 0x4d75fd89, 0x010000, "sprites", 0x070000),
            RomFile("wwfs19.bin", 0x7426d444, 0x010000, "sprites", 0x080000),
            RomFile("wwfs18.bin", 0xaf11ad2a, 0x010000, "sprites", 0x090000),
            RomFile("wwfs17.bin", 0xef12069f, 0x010000, "sprites", 0x0a0000),
            RomFile("wwfs16.bin", 0x08343e7f, 0x010000, "sprites", 0x0b0000),
            RomFile("wwfs15.bin", 0xaac5a928, 0x010000, "sprites", 0x0c0000),
            RomFile("wwfs14.bin", 0x67eb7bea, 0x010000, "sprites", 0x0d0000),
            RomFile("wwfs13.bin", 0x970b6e76, 0x010000, "sprites", 0x0e0000),
            RomFile("wwfs12.bin", 0x242caff5, 0x010000, "sprites", 0x0f0000),
            RomFile("wwfs27.bin", 0xf3eb8ab9, 0x010000, "sprites", 0x100000),
            RomFile("wwfs26.bin", 0x2ca91eaf, 0x010000, "sprites", 0x110000),
            RomFile("wwfs25.bin", 0xbbf69c6a, 0x010000, "sprites", 0x120000),
            RomFile("wwfs24.bin", 0x76b08bcd, 0x010000, "sprites", 0x130000),
            RomFile("wwfs23.bin", 0x681f5b5e, 0x010000, "sprites", 0x140000),
            RomFile("wwfs22.bin", 0x81fe1bf7, 0x010000, "sprites", 0x150000),
            RomFile("wwfs21.bin", 0xc52eee5e, 0x010000, "sprites", 0x160000),
            RomFile("wwfs20.bin", 0xb2a8050e, 0x010000, "sprites", 0x170000),
            RomFile("wwfs35.bin", 0x9d648d82, 0x010000, "sprites", 0x180000),
            RomFile("wwfs34.bin", 0x742a79db, 0x010000, "sprites", 0x190000),
            RomFile("wwfs33.bin", 0xf6923db6, 0x010000, "sprites", 0x1a0000),
            RomFile("wwfs32.bin", 0x9becd621, 0x010000, "sprites", 0x1b0000),
            RomFile("wwfs31.bin", 0xf94c74d5, 0x010000, "sprites", 0x1c0000),
            RomFile("wwfs30.bin", 0x94094518, 0x010000, "sprites", 0x1d0000),
            RomFile("wwfs29.bin", 0x7b5b9d83, 0x010000, "sprites", 0x1e0000),
            RomFile("wwfs28.bin", 0x70fda626, 0x010000, "sprites", 0x1f0000),
            RomFile("wwfs51.bin", 0x51157385, 0x10000, "bgtiles", 0x00000),
            RomFile("wwfs50.bin", 0x7fc79df5, 0x10000, "bgtiles", 0x10000),
            RomFile("wwfs49.bin", 0xa14076b0, 0x10000, "bgtiles", 0x20000),
            RomFile("wwfs48.bin", 0x251372fd, 0x10000, "bgtiles", 0x30000),
            // the first dump of this chip (6fd7b6ea) is still common; it only spoils a few background tiles
            RomFile("wwfs47.bin", 0xb9edcb64, 0x10000, "bgtiles", 0x40000, altCrcs = listOf(0x6fd7b6ea)),
            RomFile("wwfs46.bin", 0x985e5180, 0x10000, "bgtiles", 0x50000),
            RomFile("wwfs45.bin", 0xb2fad792, 0x10000, "bgtiles", 0x60000),
            RomFile("wwfs44.bin", 0x4f965fa9, 0x10000, "bgtiles", 0x70000),
        ),
    )

    val sets = listOf(europe, bootleg)
}
