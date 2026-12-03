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
 * Game screen plus touch controls: an 8-way stick on the left, three action
 * buttons on the right, coin and start along the top.
 */
class ArcadeView(
    context: Context,
    private val frameWidth: Int,
    private val frameHeight: Int,
    private val buttonLabels: List<String>,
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
    private val buttons = mutableListOf<Pair<RectF, Int>>()  // area, input bit
    private val pointerBits = HashMap<Int, Int>()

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
        val bits = listOf(AppooohNative.B1, AppooohNative.B2, AppooohNative.B3)
        val cy = h - br * 1.5f - unit * 0.2f
        for (i in 0 until 3) {
            val cx = w - br * 1.3f - (2 - i) * br * 2.25f
            val y = if (i == 1) cy - br * 0.9f else cy
            buttons += RectF(cx - br, y - br, cx + br, y + br) to bits[i]
        }
        val sw = unit * 1.2f
        val sh = unit * 0.5f
        buttons += RectF(unit * 0.3f, unit * 0.25f, unit * 0.3f + sw, unit * 0.25f + sh) to AppooohNative.COIN
        buttons += RectF(w - unit * 0.3f - sw, unit * 0.25f, w - unit * 0.3f, unit * 0.25f + sh) to AppooohNative.START1
        label.textSize = unit * 0.32f
    }

    override fun onDraw(canvas: Canvas) {
        canvas.drawColor(Color.BLACK)
        synchronized(frame) {
            canvas.drawBitmap(frame, null, gameRect, pixelPaint)
        }
        val cur = inputs
        // stick
        canvas.drawCircle(stickCx, stickCy, stickR, padPaint)
        canvas.drawCircle(stickCx, stickCy, stickR, ring)
        val dx = (if (cur and AppooohNative.RIGHT != 0) 1 else 0) - (if (cur and AppooohNative.LEFT != 0) 1 else 0)
        val dy = (if (cur and AppooohNative.DOWN != 0) 1 else 0) - (if (cur and AppooohNative.UP != 0) 1 else 0)
        canvas.drawCircle(stickCx + dx * stickR * 0.5f, stickCy + dy * stickR * 0.5f, stickR * 0.38f,
            if (dx != 0 || dy != 0) padActive else padPaint)
        // buttons
        buttons.forEachIndexed { i, (r, bit) ->
            val on = cur and bit != 0
            if (i < 3) {
                canvas.drawCircle(r.centerX(), r.centerY(), r.width() / 2, if (on) padActive else padPaint)
                canvas.drawCircle(r.centerX(), r.centerY(), r.width() / 2, ring)
                canvas.drawText(buttonLabels.getOrElse(i) { "" }, r.centerX(), r.centerY() + label.textSize / 3, label)
            } else {
                canvas.drawRoundRect(r, r.height() / 2, r.height() / 2, if (on) padActive else padPaint)
                canvas.drawText(if (bit == AppooohNative.COIN) "COIN" else "START", r.centerX(),
                    r.centerY() + label.textSize / 3, label)
            }
        }
        overlayText?.let { text ->
            val lines = text.split('\n')
            val lh = overlayPaint.textSize * 1.3f
            canvas.drawRect(0f, 0f, width.toFloat(), lh * lines.size + 24f, overlayBg)
            lines.forEachIndexed { i, l -> canvas.drawText(l, 24f, 16f + lh * (i + 1) - lh * 0.25f, overlayPaint) }
        }
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN, MotionEvent.ACTION_MOVE -> {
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
        // Stick: anywhere in the lower-left area, measured from the stick centre.
        val d = hypot(x - stickCx, y - stickCy)
        if (d < stickR * 1.6f && x < width / 2f) {
            if (d < stickR * 0.22f) return 0
            val a = Math.toDegrees(atan2((y - stickCy).toDouble(), (x - stickCx).toDouble()))
            // 8 sectors of 45 degrees, 0 = right, clockwise (screen y grows down)
            return when (((a + 360 + 22.5) % 360 / 45).toInt()) {
                0 -> AppooohNative.RIGHT
                1 -> AppooohNative.RIGHT or AppooohNative.DOWN
                2 -> AppooohNative.DOWN
                3 -> AppooohNative.DOWN or AppooohNative.LEFT
                4 -> AppooohNative.LEFT
                5 -> AppooohNative.LEFT or AppooohNative.UP
                6 -> AppooohNative.UP
                else -> AppooohNative.UP or AppooohNative.RIGHT
            }
        }
        for ((r, bit) in buttons) {
            val pad = r.width() * 0.15f
            if (x >= r.left - pad && x <= r.right + pad && y >= r.top - pad && y <= r.bottom + pad) return bit
        }
        return 0
    }
}
