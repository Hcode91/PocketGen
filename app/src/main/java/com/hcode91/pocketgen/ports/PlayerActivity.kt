package com.hcode91.pocketgen.ports

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.pm.ActivityInfo
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.net.Uri
import android.os.Bundle
import android.view.WindowManager
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File

/**
 * Runs a ported game. The game is recompiled on the phone from the user's own
 * files every time it starts; entry points that only the interpreter reached
 * are remembered so the next start translates them too.
 */
class PlayerActivity : Activity() {

    companion object {
        private const val EXTRA_GAME = "game"
        private const val EXTRA_URI = "uri"

        fun intent(context: Context, gameId: String, uri: Uri): Intent =
            Intent(context, PlayerActivity::class.java)
                .putExtra(EXTRA_GAME, gameId)
                .putExtra(EXTRA_URI, uri.toString())
    }

    private lateinit var view: ArcadeView
    private lateinit var core: GameCore
    private lateinit var uri: Uri
    @Volatile private var ready = false
    @Volatile private var running = false
    private var resumed = false
    private var loop: Thread? = null
    private var setup: Thread? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }

        val gameId = intent.getStringExtra(EXTRA_GAME) ?: return finish()
        uri = Uri.parse(intent.getStringExtra(EXTRA_URI) ?: return finish())
        val port = Ports.get(gameId) ?: return finish()
        core = port.newCore()

        view = ArcadeView(this, core.width, core.height, core.controls)
        view.overlayText = "Reading your files…"
        setContentView(view)
        setup = Thread({ prepare() }, "pocketgen-setup").also { it.start() }
    }

    private fun show(text: String?) {
        view.overlayText = text
        view.postInvalidate()
    }

    private fun prepare() {
        try {
            core.load(this, uri)?.let { error -> show("$error\nPress back to return."); return }
            show("Recompiling ${core.title} from your files…")
            val saved = loadEntries()
            val hints = core.hints(this)
            val entries = (saved.toSet() + hints.toSet()).toIntArray()
            val status = core.recompile(entries)
            val native = status.startsWith("native:")
            val learned = if (entries.isNotEmpty()) " (+${entries.size} known entry points)" else ""
            show((if (native) "Running as native code" else "Running on the interpreter") + learned + "\n" +
                status.substringAfter(':'))
            ready = true
            runOnUiThread { if (resumed && !isFinishing) startLoop() }
            view.postDelayed({ view.overlayText = null }, 6000)
        } catch (t: Throwable) {
            show("Could not load the game: ${t.message}")
        }
    }

    private fun startLoop() {
        if (!ready || running) return
        running = true
        loop = Thread({ runGame() }, "pocketgen-game").also { it.start() }
    }

    private fun runGame() {
        val pixels = IntArray(core.width * core.height)
        val audio = ShortArray(core.maxSamplesPerFrame)
        val minBuf = AudioTrack.getMinBufferSize(core.sampleRate, AudioFormat.CHANNEL_OUT_MONO,
            AudioFormat.ENCODING_PCM_16BIT)
        val track = AudioTrack.Builder()
            .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(AudioFormat.Builder().setSampleRate(core.sampleRate)
                .setChannelMask(AudioFormat.CHANNEL_OUT_MONO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
            .setBufferSizeInBytes(maxOf(minBuf, core.sampleRate / 60 * 2 * 4))
            .setTransferMode(AudioTrack.MODE_STREAM)
            .build()
        track.play()
        var frames = 0
        try {
            while (running) {
                while (true) { val t = view.taps.poll() ?: break; core.touch(t[0], t[1]) }
                val count = core.runFrame(view.inputs, pixels, audio)
                synchronized(view.frame) {
                    view.frame.setPixels(pixels, 0, core.width, 0, 0, core.width, core.height)
                }
                view.postInvalidate()
                // Blocking write: the audio clock paces the game.
                track.write(audio, 0, count)
                if (++frames % 1800 == 0) saveEntries()
            }
        } finally {
            track.stop()
            track.release()
            saveEntries()
        }
    }

    private fun stopLoop() {
        running = false
        loop?.join()
        loop = null
    }

    override fun onResume() {
        super.onResume()
        resumed = true
        startLoop()
    }

    override fun onPause() {
        resumed = false
        stopLoop()
        super.onPause()
    }

    override fun onDestroy() {
        stopLoop()
        setup?.join()
        if (::core.isInitialized) core.destroy()
        super.onDestroy()
    }

    // --- learned entry points, per game content -------------------------------

    private fun entriesFile() = File(File(filesDir, "ports").apply { mkdirs() }, "${core.contentId}.entries")

    private fun loadEntries(): IntArray = runCatching {
        entriesFile().readLines().mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    @Synchronized
    private fun saveEntries() {
        if (!ready) return
        val fresh = core.takeMissed()
        if (fresh.isEmpty()) return
        val all = (loadEntries().toSet() + fresh.toSet()).sorted()
        entriesFile().writeText(all.joinToString("\n") { Integer.toHexString(it) })
    }
}
