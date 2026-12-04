package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri

/** Where the on-screen controls go and which input bit each one sets. */
data class ControlLayout(
    val up: Int,
    val down: Int,
    val left: Int,
    val right: Int,
    /** Action buttons, left to right. */
    val actions: List<Pair<String, Int>>,
    val topLeft: Pair<String, Int>,
    val topRight: Pair<String, Int>,
    /** True only for games made for an analogue stick; everything else gets a D-pad. */
    val analogStick: Boolean = false,
    /** Extra small keys stacked under the top-left and top-right buttons (computer games). */
    val leftKeys: List<Pair<String, Int>> = emptyList(),
    val rightKeys: List<Pair<String, Int>> = emptyList(),
    /**
     * The game is played by tapping the picture: the pad and buttons stay
     * hidden until the KEYS button shows them.
     */
    val touchScreen: Boolean = false,
    /** Taps on the picture pick menu items (the pad and buttons stay on screen). */
    val tapMenus: Boolean = false,
)

/** One ported game's native side, as the player screen sees it. */
interface GameCore {
    val width: Int
    val height: Int
    val sampleRate: Int
    val maxSamplesPerFrame: Int
    val controls: ControlLayout
    /** Short name for status lines, e.g. "Appoooh". */
    val title: String

    /** Loads the user's files. Returns an error message, or null when ready. */
    fun load(context: Context, uri: Uri): String?
    /** A stable id for the loaded game (used to keep learned entry points apart). */
    val contentId: String
    /** Entry points known ahead of time for this exact game, if any. */
    fun hints(context: Context): IntArray = IntArray(0)
    /** Returns "native:<status>" or "interp:<status>". */
    fun recompile(extra: IntArray): String
    /** Runs one frame; returns the number of audio samples written. */
    fun runFrame(inputs: Int, pixels: IntArray, audio: ShortArray): Int

    /** A tap on the picture, in game pixels (layouts with touchScreen or tapMenus). Game thread. */
    fun touch(x: Int, y: Int) {}
    fun takeMissed(): IntArray
    fun destroy()
}
