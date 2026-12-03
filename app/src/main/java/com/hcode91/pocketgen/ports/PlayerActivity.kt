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
    private lateinit var gameId: String
    private lateinit var uri: Uri
    @Volatile private var handle = 0L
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

        gameId = intent.getStringExtra(EXTRA_GAME) ?: return finish()
        uri = Uri.parse(intent.getStringExtra(EXTRA_URI) ?: return finish())
        val port = Ports.get(gameId) ?: return finish()

        view = ArcadeView(this, AppooohNative.WIDTH, AppooohNative.HEIGHT, port.buttons)
        view.overlayText = "Reading your ROM set…"
        setContentView(view)

        setup = Thread({ prepare(port) }, "pocketgen-setup").also { it.start() }
    }

    private fun prepare(port: Ports.Port) {
        try {
            val loaded = port.romSet.load(this, uri)
            if (!loaded.complete) {
                view.overlayText = "This zip is missing ${loaded.missing.size} of ${port.romSet.files.size} files:\n" +
                    loaded.missing.take(6).joinToString(", ") { it.name } +
                    (if (loaded.missing.size > 6) ", …" else "") + "\nPress back and add a complete \"${port.romSet.setName}\" set."
                view.postInvalidate()
                return
            }
            val r = loaded.regions
            val h = AppooohNative.create(r.getValue("maincpu"), r.getValue("gfx1"), r.getValue("gfx2"),
                r.getValue("proms"), r.getValue("adpcm"))
            if (h == 0L) {
                view.overlayText = "Could not start the game (bad ROM layout)."
                view.postInvalidate()
                return
            }
            view.overlayText = "Recompiling Appoooh from your ROM…"
            view.postInvalidate()
            val saved = loadEntries()
            val status = AppooohNative.recompile(h, saved)
            val native = status.startsWith("native:")
            val text = status.substringAfter(':')
            view.overlayText = (if (native) "Running as native code" else "Running on the interpreter") +
                (if (saved.isNotEmpty()) " (+${saved.size} learned entry points)" else "") + "\n" + text
            view.postInvalidate()
            handle = h
            runOnUiThread { if (resumed && !isFinishing) startLoop() }
            view.postDelayed({ view.overlayText = null }, 6000)
        } catch (t: Throwable) {
            view.overlayText = "Could not load the game: ${t.message}"
            view.postInvalidate()
        }
    }

    private fun startLoop() {
        if (handle == 0L || running) return
        running = true
        loop = Thread({ runGame() }, "pocketgen-game").also { it.start() }
    }

    private fun runGame() {
        val h = handle
        val pixels = IntArray(AppooohNative.WIDTH * AppooohNative.HEIGHT)
        val audio = ShortArray(AppooohNative.SAMPLES_PER_FRAME)
        val minBuf = AudioTrack.getMinBufferSize(AppooohNative.SAMPLE_RATE, AudioFormat.CHANNEL_OUT_MONO,
            AudioFormat.ENCODING_PCM_16BIT)
        val track = AudioTrack.Builder()
            .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(AudioFormat.Builder().setSampleRate(AppooohNative.SAMPLE_RATE)
                .setChannelMask(AudioFormat.CHANNEL_OUT_MONO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
            .setBufferSizeInBytes(maxOf(minBuf, AppooohNative.SAMPLES_PER_FRAME * 2 * 4))
            .setTransferMode(AudioTrack.MODE_STREAM)
            .build()
        track.play()
        var frames = 0
        try {
            while (running) {
                AppooohNative.runFrame(h, view.inputs, pixels, audio)
                synchronized(view.frame) {
                    view.frame.setPixels(pixels, 0, AppooohNative.WIDTH, 0, 0, AppooohNative.WIDTH, AppooohNative.HEIGHT)
                }
                view.postInvalidate()
                // Blocking write: the audio clock paces the game at 60 frames a second.
                track.write(audio, 0, audio.size)
                if (++frames % 1800 == 0) saveEntries(h)
            }
        } finally {
            track.stop()
            track.release()
            saveEntries(h)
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
        if (handle != 0L) {
            AppooohNative.destroy(handle)
            handle = 0L
        }
        super.onDestroy()
    }

    // --- learned entry points -------------------------------------------------

    private fun entriesFile() = File(File(filesDir, "ports").apply { mkdirs() }, "$gameId.entries")

    private fun loadEntries(): IntArray = runCatching {
        entriesFile().readLines().mapNotNull { it.trim().toIntOrNull(16) }.toIntArray()
    }.getOrDefault(IntArray(0))

    @Synchronized
    private fun saveEntries(h: Long) {
        val fresh = AppooohNative.takeMissed(h)
        if (fresh.isEmpty()) return
        val all = (loadEntries().toSet() + fresh.toSet()).sorted()
        entriesFile().writeText(all.joinToString("\n") { Integer.toHexString(it) })
    }
}
