package com.hcode91.pocketgen.ports

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.RectF
import android.view.MotionEvent
import android.view.View
import kotlin.math.atan2
import kotlin.math.hypot
import kotlin.math.min

/**
 * Game screen plus touch controls: a D-pad (or a stick, for games made for one)
 * on the left, the game's action buttons on the right, two system buttons along the top.
 */
class ArcadeView(
    context: Context,
    frameWidth: Int,
    frameHeight: Int,
    private val controls: ControlLayout,
) : View(context) {

    val frame: Bitmap = Bitmap.createBitmap(frameWidth, frameHeight, Bitmap.Config.ARGB_8888)
    @Volatile var inputs: Int = 0
        private set
    @Volatile var overlayText: String? = null

    private val pixelPaint = Paint().apply { isFilterBitmap = false }
    private val padPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(70, 255, 255, 255) }
    private val padActive = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(140, 232, 68, 58) }
    private val ring = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE; strokeWidth = 4f; color = Color.argb(110, 255, 255, 255)
    }
    private val label = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.WHITE; textAlign = Paint.Align.CENTER; isFakeBoldText = true
    }
    private val overlayPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.WHITE; textSize = 34f }
    private val overlayBg = Paint().apply { color = Color.argb(160, 0, 0, 0) }

    private val gameRect = Rect()
    private var stickCx = 0f; private var stickCy = 0f; private var stickR = 0f
    private val buttons = mutableListOf<Triple<RectF, Int, String>>()  // area, input bit, label
    private val actionCount = controls.actions.size
    private val pointerBits = HashMap<Int, Int>()

    /** Taps on the picture (game pixels), for games played by touch. */
    val taps = java.util.concurrent.ConcurrentLinkedQueue<IntArray>()
    private val frameW = frameWidth
    private val frameH = frameHeight
    // Touch-played games: the pad and buttons show only when asked for.
    private var showPad = !controls.touchScreen
    private val keysToggle = RectF()

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        // Arcade monitors are 4:3; keep that shape, centred.
        val gh = h
        val gw = min(w, gh * 4 / 3)
        val left = (w - gw) / 2
        gameRect.set(left, 0, left + gw, gh)

        val unit = min(w, h) / 6f
        stickR = unit * 1.15f
        stickCx = stickR + unit * 0.35f
        stickCy = h - stickR - unit * 0.35f

        buttons.clear()
        val br = unit * 0.62f
        val cy = h - br * 1.5f - unit * 0.2f
        val n = controls.actions.size
        controls.actions.forEachIndexed { i, (label, bit) ->
            val cx = w - br * 1.3f - (n - 1 - i) * br * 2.25f
            // a gentle arc: the middle buttons sit a little higher
            val y = if (n == 3 && i == 1) cy - br * 0.9f else if (n == 2 && i == 1) cy - br * 0.5f else cy
            buttons += Triple(RectF(cx - br, y - br, cx + br, y + br), bit, label)
        }
        val sw = unit * 1.2f
        val sh = unit * 0.5f
        buttons += Triple(RectF(unit * 0.3f, unit * 0.25f, unit * 0.3f + sw, unit * 0.25f + sh),
            controls.topLeft.second, controls.topLeft.first)
        buttons += Triple(RectF(w - unit * 0.3f - sw, unit * 0.25f, w - unit * 0.3f, unit * 0.25f + sh),
            controls.topRight.second, controls.topRight.first)
        controls.leftKeys.forEachIndexed { i, (name, bit) ->
            val top = unit * 0.25f + (i + 1) * sh * 1.35f
            buttons += Triple(RectF(unit * 0.3f, top, unit * 0.3f + sw, top + sh), bit, name)
        }
        controls.rightKeys.forEachIndexed { i, (name, bit) ->
            val top = unit * 0.25f + (i + 1) * sh * 1.35f
            buttons += Triple(RectF(w - unit * 0.3f - sw, top, w - unit * 0.3f, top + sh), bit, name)
        }
        label.textSize = unit * 0.32f
        keysToggle.set(unit * 0.3f, h - unit * 0.75f, unit * 0.3f + sw, h - unit * 0.25f)
    }

    override fun onDraw(canvas: Canvas) {
        canvas.drawColor(Color.BLACK)
        synchronized(frame) {
            canvas.drawBitmap(frame, null, gameRect, pixelPaint)
        }
        val cur = inputs
        if (showPad) { if (controls.analogStick) drawStick(canvas, cur) else drawDpad(canvas, cur) }
        if (controls.touchScreen) {
            canvas.drawRoundRect(keysToggle, keysToggle.height() / 2, keysToggle.height() / 2, if (showPad) padActive else padPaint)
            canvas.drawText(if (showPad) "HIDE" else "KEYS", keysToggle.centerX(), keysToggle.centerY() + label.textSize / 3, label)
        }
        // buttons
        buttons.forEachIndexed { i, (r, bit, text) ->
            if (!showPad && i != actionCount && i != actionCount + 1) return@forEachIndexed
            val on = cur and bit != 0
            if (i < actionCount) {
                canvas.drawCircle(r.centerX(), r.centerY(), r.width() / 2, if (on) padActive else padPaint)
                canvas.drawCircle(r.centerX(), r.centerY(), r.width() / 2, ring)
            } else {
                canvas.drawRoundRect(r, r.height() / 2, r.height() / 2, if (on) padActive else padPaint)
            }
            canvas.drawText(text, r.centerX(), r.centerY() + label.textSize / 3, label)
        }
        overlayText?.let { text ->
            val lines = text.split('\n')
            val lh = overlayPaint.textSize * 1.3f
            canvas.drawRect(0f, 0f, width.toFloat(), lh * lines.size + 24f, overlayBg)
            lines.forEachIndexed { i, l -> canvas.drawText(l, 24f, 16f + lh * (i + 1) - lh * 0.25f, overlayPaint) }
        }
    }

    private fun drawStick(canvas: Canvas, cur: Int) {
        canvas.drawCircle(stickCx, stickCy, stickR, padPaint)
        canvas.drawCircle(stickCx, stickCy, stickR, ring)
        val dx = (if (cur and controls.right != 0) 1 else 0) - (if (cur and controls.left != 0) 1 else 0)
        val dy = (if (cur and controls.down != 0) 1 else 0) - (if (cur and controls.up != 0) 1 else 0)
        canvas.drawCircle(stickCx + dx * stickR * 0.5f, stickCy + dy * stickR * 0.5f, stickR * 0.38f,
            if (dx != 0 || dy != 0) padActive else padPaint)
    }

    private fun drawDpad(canvas: Canvas, cur: Int) {
        val arm = stickR * 0.36f   // half the width of each arm
        val r = stickR
        val cx = stickCx; val cy = stickCy
        val corner = arm * 0.35f
        // the cross outline
        canvas.drawRoundRect(RectF(cx - r, cy - arm, cx + r, cy + arm), corner, corner, padPaint)
        canvas.drawRoundRect(RectF(cx - arm, cy - r, cx + arm, cy - arm), corner, corner, padPaint)
        canvas.drawRoundRect(RectF(cx - arm, cy + arm, cx + arm, cy + r), corner, corner, padPaint)
        // pressed arms
        val c = controls
        if (cur and c.up != 0) canvas.drawRoundRect(RectF(cx - arm, cy - r, cx + arm, cy - arm * 0.2f), corner, corner, padActive)
        if (cur and c.down != 0) canvas.drawRoundRect(RectF(cx - arm, cy + arm * 0.2f, cx + arm, cy + r), corner, corner, padActive)
        if (cur and c.left != 0) canvas.drawRoundRect(RectF(cx - r, cy - arm, cx - arm * 0.2f, cy + arm), corner, corner, padActive)
        if (cur and c.right != 0) canvas.drawRoundRect(RectF(cx + arm * 0.2f, cy - arm, cx + r, cy + arm), corner, corner, padActive)
        // arrows
        val t = arm * 0.45f
        fun tri(x: Float, y: Float, dx: Float, dy: Float) {
            val path = android.graphics.Path()
            path.moveTo(x + dx * t, y + dy * t)
            path.lineTo(x - dx * t * 0.6f + dy * t, y - dy * t * 0.6f + dx * t)
            path.lineTo(x - dx * t * 0.6f - dy * t, y - dy * t * 0.6f - dx * t)
            path.close()
            canvas.drawPath(path, ring)
        }
        val o = r - arm * 0.9f
        tri(cx, cy - o, 0f, -1f); tri(cx, cy + o, 0f, 1f); tri(cx - o, cy, -1f, 0f); tri(cx + o, cy, 1f, 0f)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN, MotionEvent.ACTION_MOVE -> {
                if ((controls.touchScreen || controls.tapMenus) && event.actionMasked != MotionEvent.ACTION_MOVE) {
                    val i = event.actionIndex
                    val x = event.getX(i); val y = event.getY(i)
                    if (controls.touchScreen && keysToggle.contains(x, y)) {
                        showPad = !showPad
                        pointerBits[event.getPointerId(i)] = 0
                        invalidate()
                        return true
                    }
                    if (hit(x, y) == 0 && gameRect.contains(x.toInt(), y.toInt())) {
                        val gx = ((x - gameRect.left) * frameW / gameRect.width()).toInt()
                        val gy = ((y - gameRect.top) * frameH / gameRect.height()).toInt()
                        taps.add(intArrayOf(gx, gy))
                        pointerBits[event.getPointerId(i)] = 0
                        return true
                    }
                }
                for (i in 0 until event.pointerCount) {
                    pointerBits[event.getPointerId(i)] = hit(event.getX(i), event.getY(i))
                }
            }
            MotionEvent.ACTION_POINTER_UP -> pointerBits.remove(event.getPointerId(event.actionIndex))
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> pointerBits.clear()
        }
        inputs = pointerBits.values.fold(0) { acc, b -> acc or b }
        invalidate()
        return true
    }

    private fun hit(x: Float, y: Float): Int {
        if (!showPad) {
            // only the two top buttons are on screen
            for (i in listOf(actionCount, actionCount + 1)) {
                val (r, bit, _) = buttons.getOrNull(i) ?: continue
                if (r.contains(x, y)) return bit
            }
            return 0
        }
        // Stick: anywhere in the lower-left area, measured from the stick centre.
        val d = hypot(x - stickCx, y - stickCy)
        if (d < stickR * 1.6f && x < width / 2f) {
            if (d < stickR * (if (controls.analogStick) 0.22f else 0.15f)) return 0
            val a = Math.toDegrees(atan2((y - stickCy).toDouble(), (x - stickCx).toDouble()))
            val c = controls
            if (!controls.analogStick) {
                // D-pad: wide straight directions (60 degrees each), narrow diagonals (30),
                // so a tap on an arm never slips into a diagonal.
                val deg = (a + 360) % 360
                fun near(centre: Double, half: Double) =
                    Math.abs(((deg - centre + 540) % 360) - 180) <= half
                return when {
                    near(0.0, 30.0) -> c.right
                    near(90.0, 30.0) -> c.down
                    near(180.0, 30.0) -> c.left
                    near(270.0, 30.0) -> c.up
                    near(45.0, 15.0) -> c.right or c.down
                    near(135.0, 15.0) -> c.down or c.left
                    near(225.0, 15.0) -> c.left or c.up
                    else -> c.up or c.right
                }
            }
            // stick: 8 sectors of 45 degrees, 0 = right, clockwise (screen y grows down)
            return when (((a + 360 + 22.5) % 360 / 45).toInt()) {
                0 -> c.right
                1 -> c.right or c.down
                2 -> c.down
                3 -> c.down or c.left
                4 -> c.left
                5 -> c.left or c.up
                6 -> c.up
                else -> c.up or c.right
            }
        }
        for ((r, bit, _) in buttons) {
            val pad = r.width() * 0.15f
            if (x >= r.left - pad && x <= r.right + pad && y >= r.top - pad && y <= r.bottom + pad) return bit
        }
        return 0
    }
}
