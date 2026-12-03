package com.hcode91.pocketgen

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.hcode91.pocketgen.apk.EmbeddedGame
import com.hcode91.pocketgen.data.Catalog
import com.hcode91.pocketgen.ports.PlayerActivity
import com.hcode91.pocketgen.data.ImportStore
import com.hcode91.pocketgen.ui.GameScreen
import com.hcode91.pocketgen.ui.LibraryScreen
import com.hcode91.pocketgen.ui.PocketGenTheme

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // An APK made for a single game opens straight into it.
        EmbeddedGame.find(this)?.let { game ->
            startActivity(PlayerActivity.intent(this, game.gameId, game.file))
            finish()
            return
        }
        enableEdgeToEdge()
        val games = Catalog.load(this)
        val store = ImportStore(applicationContext)

        setContent {
            PocketGenTheme {
                val imports by store.imports.collectAsStateWithLifecycle()
                var openId by rememberSaveable { mutableStateOf<String?>(null) }
                val byId = remember(games) { games.associateBy { it.id } }
                val open = openId?.let(byId::get)

                // The library stays composed underneath so search, filters and
                // scroll position survive opening a game.
                LibraryScreen(games = games, imports = imports, onOpen = { openId = it.id })
                if (open != null) {
                    BackHandler { openId = null }
                    GameScreen(
                        game = open,
                        imported = imports[open.id],
                        store = store,
                        onBack = { openId = null },
                    )
                }
            }
        }
    }
}
