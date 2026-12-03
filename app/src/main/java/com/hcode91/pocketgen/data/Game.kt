package com.hcode91.pocketgen.data

import android.content.Context
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

/** How a game is expected to end up running inside PocketGen. */
enum class PortType(val label: String, val blurb: String) {
    RECOMP(
        "Recomp port",
        "Planned as a native recompiled port built from your own copy of the game."
    ),
    ANDROID(
        "Already on Android",
        "This game already shipped on Android. PocketGen will launch your installed copy or APK."
    ),
    JAVA(
        "Java/BREW runtime",
        "An old feature-phone game. It needs a Java ME / BREW runtime rather than a recompiler."
    ),
    IOS(
        "iOS runtime",
        "An iOS-only game. It needs an iOS userland runtime to run on Android."
    ),
    SERVER(
        "Needs server",
        "An online-only game. Your files alone are not enough: it needs a replacement server."
    ),
    PAST_CUTOFF(
        "Past cutoff",
        "Newer than the 2K24-era cutoff. Kept on the list for now."
    );

    companion object {
        fun fromLabel(label: String): PortType =
            entries.firstOrNull { it.label == label } ?: RECOMP
    }
}

@Serializable
data class GameEntry(
    val id: String,
    val title: String,
    val year: Int? = null,
    val release: String = "",
    val platforms: List<String> = emptyList(),
    val system: String,
    val portType: String,
    val developer: String? = null,
    val infoUrl: String? = null,
)

@Serializable
private data class Catalogue(val version: Int, val games: List<GameEntry>)

data class Game(val entry: GameEntry) {
    val id get() = entry.id
    val title get() = entry.title
    val year get() = entry.year
    val system get() = entry.system
    val portType: PortType = PortType.fromLabel(entry.portType)

    /** Up to two letters for the placeholder tile art. */
    val monogram: String = entry.title
        .replace(Regex("[^A-Za-z0-9 ]"), " ")
        .split(' ')
        .filter { it.isNotBlank() && it.lowercase() !in setOf("the", "of", "vs", "and", "a") }
        .let { words ->
            when {
                words.isEmpty() -> "?"
                words.size == 1 -> words[0].take(2)
                else -> "${words[0][0]}${words[1][0]}"
            }
        }
        .uppercase()
}

object Catalog {
    private val json = Json { ignoreUnknownKeys = true }

    fun load(context: Context): List<Game> {
        val text = context.assets.open("games.json").bufferedReader().use { it.readText() }
        return json.decodeFromString<Catalogue>(text).games.map(::Game)
    }
}
