package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri

class WwfSuperstarsCore : GameCore {
    private var handle = 0L
    private var setName = "wwfsstar"

    override val width = WwfSuperstarsNative.WIDTH
    override val height = WwfSuperstarsNative.HEIGHT
    override val sampleRate = WwfSuperstarsNative.SAMPLE_RATE
    override val maxSamplesPerFrame = WwfSuperstarsNative.MAX_SAMPLES
    override val title = "WWF Superstars"
    override val contentId get() = setName
    override val controls = ControlLayout(
        tapMenus = true,
        up = WwfSuperstarsNative.UP, down = WwfSuperstarsNative.DOWN,
        left = WwfSuperstarsNative.LEFT, right = WwfSuperstarsNative.RIGHT,
        actions = listOf(
            "Punch" to WwfSuperstarsNative.PUNCH,
            "Run" to (WwfSuperstarsNative.PUNCH or WwfSuperstarsNative.KICK),
            "Kick" to WwfSuperstarsNative.KICK,
        ),
        topLeft = "COIN" to WwfSuperstarsNative.COIN,
        topRight = "START" to WwfSuperstarsNative.START_A,
    )

    override fun load(context: Context, uri: Uri): String? {
        var best: Pair<RomSet, RomSet.Loaded>? = null
        for (set in WwfSuperstarsNative.sets) {
            val loaded = set.load(context, uri)
            if (loaded.complete) { best = set to loaded; break }
            if (best == null || loaded.matched > best.second.matched) best = set to loaded
        }
        val (set, loaded) = best!!
        if (!loaded.complete) {
            return "This zip is missing ${loaded.missing.size} of ${set.files.size} files:\n" +
                loaded.missing.take(6).joinToString(", ") { it.name } +
                (if (loaded.missing.size > 6) ", …" else "") +
                "\nAdd a complete \"wwfsstar\" or \"wwfsstarb\" set."
        }
        setName = set.setName
        val r = loaded.regions
        handle = WwfSuperstarsNative.create(r.getValue("maincpu"), r.getValue("audiocpu"), r.getValue("oki"),
            r.getValue("fgtiles"), r.getValue("sprites"), r.getValue("bgtiles"))
        return if (handle == 0L) "Could not start the game (bad ROM layout)." else null
    }

    override fun hints(context: Context): IntArray = runCatching {
        context.assets.open("hints/$contentId.txt").bufferedReader().readLines()
            .mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    override fun recompile(extra: IntArray): String {
        WwfSuperstarsNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return WwfSuperstarsNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) WwfSuperstarsNative.touch(handle, x, y) }

    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray): Int =
        WwfSuperstarsNative.runFrame(handle, inputs, pixels, audio)

    override fun takeMissed(): IntArray = WwfSuperstarsNative.takeMissed(handle)

    override fun destroy() {
        if (handle != 0L) WwfSuperstarsNative.destroy(handle)
        handle = 0L
    }
}
