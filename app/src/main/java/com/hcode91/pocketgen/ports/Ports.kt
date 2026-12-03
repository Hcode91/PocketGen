package com.hcode91.pocketgen.ports

/** Games with a working port, keyed by catalogue id. */
object Ports {
    data class Port(
        val romSet: RomSet,
        /** What the user needs to add, in plain words. */
        val filesHint: String,
        /** Labels for the three action buttons, left to right (Appoooh: confirmed in play). */
        val buttons: List<String>,
    )

    private val ports = mapOf(
        "appoooh" to Port(
            romSet = AppooohNative.romSet,
            filesHint = "your Appoooh arcade ROM set as a zip (MAME set name \"appoooh\")",
            buttons = listOf("Kick", "Hold", "Ground"),
        ),
    )

    fun get(gameId: String): Port? = ports[gameId]
}
