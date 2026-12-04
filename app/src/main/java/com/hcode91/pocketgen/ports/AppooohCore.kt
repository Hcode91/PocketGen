package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri

class AppooohCore : GameCore {
    private var handle = 0L

    override val width = AppooohNative.WIDTH
    override val height = AppooohNative.HEIGHT
    override val sampleRate = AppooohNative.SAMPLE_RATE
    override val maxSamplesPerFrame = AppooohNative.SAMPLES_PER_FRAME
    override val title = "Appoooh"
    override val contentId = "appoooh"
    override val controls = ControlLayout(
        tapMenus = true,
        up = AppooohNative.UP, down = AppooohNative.DOWN, left = AppooohNative.LEFT, right = AppooohNative.RIGHT,
        actions = listOf("Kick" to AppooohNative.B1, "Hold" to AppooohNative.B2, "Ground" to AppooohNative.B3),
        topLeft = "COIN" to AppooohNative.COIN,
        topRight = "START" to AppooohNative.START1,
    )

    override fun load(context: Context, uri: Uri): String? {
        val set = AppooohNative.romSet
        val loaded = set.load(context, uri)
        if (!loaded.complete) {
            return "This zip is missing ${loaded.missing.size} of ${set.files.size} files:\n" +
                loaded.missing.take(6).joinToString(", ") { it.name } +
                (if (loaded.missing.size > 6) ", …" else "") + "\nAdd a complete \"${set.setName}\" set."
        }
        val r = loaded.regions
        handle = AppooohNative.create(r.getValue("maincpu"), r.getValue("gfx1"), r.getValue("gfx2"),
            r.getValue("proms"), r.getValue("adpcm"))
        return if (handle == 0L) "Could not start the game (bad ROM layout)." else null
    }

    override fun recompile(extra: IntArray): String {
        AppooohNative.setMenus(handle, contentId)  // tap-to-pick for this game's menus, if it has any
        return AppooohNative.recompile(handle, extra)
    }

    override fun touch(x: Int, y: Int) { if (handle != 0L) AppooohNative.touch(handle, x, y) }

    override fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray): Int {
        AppooohNative.runFrame(handle, inputs, pixels, audio)
        return AppooohNative.SAMPLES_PER_FRAME
    }

    override fun takeMissed(): IntArray = AppooohNative.takeMissed(handle)

    override fun destroy() {
        if (handle != 0L) AppooohNative.destroy(handle)
        handle = 0L
    }
}
