package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri

/** Native side of the WWF WrestleFest port (cpp/jni_wwfwfest.c). */
object WwfWrestleFestNative {
    init {
        System.loadLibrary("pocketgen")
    }

    const val WIDTH = 320
    const val HEIGHT = 240
    const val SAMPLE_RATE = 48000
    const val MAX_SAMPLES = 1024

    // Input bits, matching board/wwfwfest.h
    const val UP = 1 shl 0
    const val DOWN = 1 shl 1
    const val LEFT = 1 shl 2
    const val RIGHT = 1 shl 3
    const val PUNCH = 1 shl 4
    const val KICK = 1 shl 5
    const val START = 1 shl 6
    const val COIN = 1 shl 9

    @JvmStatic external fun create(maincpu: ByteArray, audiocpu: ByteArray, oki: ByteArray, gfx1: ByteArray,
                                   gfx2: ByteArray, gfx3: ByteArray): Long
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

    private val regions = mapOf(
        "maincpu" to 0x80000, "audiocpu" to 0x10000, "oki" to 0x80000, "gfx1" to 0x20000,
        "gfx2" to 0x800000, "gfx3" to 0x80000,
    )

    // Files every official set shares: sound, samples, sprites and background tiles.
    private fun common(audio: String) = listOf(
        RomFile(audio, 0x5ddebfea, 0x10000, "audiocpu", 0x00000),
        RomFile("31j10.ic73", 0x6c522edb, 0x80000, "oki", 0x00000),
        RomFile("31j3.ic9", 0xe395cf1d, 0x100000, "gfx2", 0x000000),
        RomFile("31j2.ic8", 0xb5a97465, 0x100000, "gfx2", 0x100000),
        RomFile("31j5.ic11", 0x2ce545e8, 0x100000, "gfx2", 0x200000),
        RomFile("31j4.ic10", 0x00edb66a, 0x100000, "gfx2", 0x300000),
        RomFile("31j6.ic12", 0x79956cf8, 0x100000, "gfx2", 0x400000),
        RomFile("31j7.ic13", 0x74d774c3, 0x100000, "gfx2", 0x500000),
        RomFile("31j9.ic15", 0xdd387289, 0x100000, "gfx2", 0x600000),
        RomFile("31j8.ic14", 0x44abe127, 0x100000, "gfx2", 0x700000),
        RomFile("31j0.ic1", 0x8a12b450, 0x40000, "gfx3", 0x40000),
        RomFile("31j1.ic2", 0x82ed7155, 0x40000, "gfx3", 0x00000),
    )

    private fun set(name: String, even: Pair<String, Long>, odd: Pair<String, Long>, text: Pair<String, Long>,
                    audio: String = "31a11-2.ic42") = RomSet(
        setName = name,
        regions = regions,
        files = listOf(
            RomFile(even.first, even.second, 0x40000, "maincpu", 0x00000, step = 2),
            RomFile(odd.first, odd.second, 0x40000, "maincpu", 0x00001, step = 2),
            RomFile(text.first, text.second, 0x20000, "gfx1", 0x00000),
        ) + common(audio),
    )

    /** MAME's wwfwfest (World), wwfwfestu (US rev 2), wwfwfestu1 (US) and wwfwfestj (Japan). */
    val sets = listOf(
        set("wwfwfest", "31e14-0.ic18" to 0x933ea1a0L, "31e13-0.ic19" to 0xbd02e3c4L, "31e12-0.ic33" to 0x06f22615L),
        set("wwfwfestu", "31a14-2.ic18" to 0x5d06bfd1L, "31a13-2.ic19" to 0x7175bca7L, "31a12-0.ic33" to 0xd0803e20L),
        set("wwfwfestu1", "31a14-0.ic18" to 0x30824d0bL, "31a13-0.ic19" to 0xa01c7c95L, "31a12-0.ic33" to 0xd0803e20L,
            audio = "31a11-0.ic42"),
        set("wwfwfestj", "31j14-0.ic18" to 0xd76fc747L, "31j13-0.ic19" to 0x2147780dL, "31j12-0.ic33" to 0xf4821fe0L),
    )
}

class WwfWrestleFestCore : GameCore {
    private var handle = 0L
    private var setName = "wwfwfest"

    override val width = WwfWrestleFestNative.WIDTH
    override val height = WwfWrestleFestNative.HEIGHT
    override val sampleRate = WwfWrestleFestNative.SAMPLE_RATE
    override val maxSamplesPerFrame = WwfWrestleFestNative.MAX_SAMPLES
    override val title = "WWF WrestleFest"
    override val contentId get() = setName
    override val controls = ControlLayout(
        tapMenus = true,
        up = WwfWrestleFestNative.UP, down = WwfWrestleFestNative.DOWN,
        left = WwfWrestleFestNative.LEFT, right = WwfWrestleFestNative.RIGHT,
        actions = listOf(
            "Punch" to WwfWrestleFestNative.PUNCH,
            "Run" to (WwfWrestleFestNative.PUNCH or WwfWrestleFestNative.KICK),
            "Kick" to WwfWrestleFestNative.KICK,
        ),
        topLeft = "COIN" to WwfWrestleFestNative.COIN,
        topRight = "START" to WwfWrestleFestNative.START,
    )

    override fun load(context: Context, uri: Uri): String? {
        var best: Pair<RomSet, RomSet.Loaded>? = null
        for (set in WwfWrestleFestNative.sets) {
            val loaded = set.load(context, uri)
            if (loaded.complete) { best = set to loaded; break }
            if (best == null || loaded.matched > best.second.matched) best = set to loaded
        }
        val (set, loaded) = best!!
        if (!loaded.complete) {
            return "This zip is missing ${loaded.missing.size} of ${set.files.size} files:\n" +
                loaded.missing.take(6).joinToString(", ") { it.name } +
                (if (loaded.missing.size > 6) ", …" else "") +
                "\nAdd a complete \"wwfwfest\" set (or wwfwfestu, wwfwfestu1, wwfwfestj)."
        }
        setName = set.setName
        val r = loaded.regions
        handle = WwfWrestleFestNative.create(r.getValue("maincpu"), r.getValue("audiocpu"), r.getValue("oki"),
            r.getValue("gfx1"), r.getValue("gfx2"), r.getValue("gfx3"))
        return if (handle == 0L) "Could not start the game (bad ROM layout)." else null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        WwfWrestleFestNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus
        return WwfWrestleFestNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) WwfWrestleFestNative.touch(handle, x, y) }

    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray): Int =
        WwfWrestleFestNative.runFrame(handle, inputs, pixels, audio)

    override fun takeMissed(): IntArray = WwfWrestleFestNative.takeMissed(handle)

    override fun destroy() {
        if (handle != 0L) WwfWrestleFestNative.destroy(handle)
        handle = 0L
    }
}
