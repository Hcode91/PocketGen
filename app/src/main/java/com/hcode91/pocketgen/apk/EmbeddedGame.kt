package com.hcode91.pocketgen.apk

import android.content.Context
import android.net.Uri
import java.io.File
import org.json.JSONObject

/** The game inside an APK made by [GameApkMaker], if this is one. */
object EmbeddedGame {
    data class Info(val gameId: String, val title: String, val file: Uri)

    fun find(context: Context): Info? {
        val json = runCatching {
            context.assets.open("game/game.json").bufferedReader().use { it.readText() }
        }.getOrNull() ?: return null
        val o = JSONObject(json)
        val name = o.getString("file")
        val dir = File(context.filesDir, "game").apply { mkdirs() }
        val target = File(dir, name)
        // Unpack the game file and the learned entry points once.
        if (!target.exists()) {
            context.assets.open("game/$name").use { input -> target.outputStream().use { input.copyTo(it) } }
        }
        val ports = File(context.filesDir, "ports").apply { mkdirs() }
        context.assets.list("game/entries")?.forEach { f ->
            val out = File(ports, f)
            if (!out.exists()) context.assets.open("game/entries/$f").use { i -> out.outputStream().use { i.copyTo(it) } }
        }
        return Info(o.getString("gameId"), o.getString("title"), Uri.fromFile(target))
    }
}
