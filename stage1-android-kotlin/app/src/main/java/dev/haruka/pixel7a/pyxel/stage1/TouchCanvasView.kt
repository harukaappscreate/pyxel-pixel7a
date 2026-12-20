package dev.haruka.pixel7a.pyxel.stage1

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Typeface
import android.os.SystemClock
import android.util.Log
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import kotlin.math.min

/**
 * SurfaceView render loop (~60 fps) mapping multi-touch input to
 * Pyxel 16-color palette shapes and RetroSynth notes.
 */
class TouchCanvasView(
    context: Context,
    private val synth: RetroSynth,
) : SurfaceView(context), SurfaceHolder.Callback {

    companion object {
        private const val TAG = "PyxelStage1"
        private const val MAX_STAMPS = 24
        private const val HUD_TOP_PX = 140f
        private const val TARGET_FRAME_MS = 16L

        // Standard Pyxel 16-color palette
        private val PYXEL_PALETTE = intArrayOf(
            Color.rgb(0x00, 0x00, 0x00), // 0 black
            Color.rgb(0x2B, 0x33, 0x5F), // 1 dark blue
            Color.rgb(0x7E, 0x20, 0x72), // 2 purple
            Color.rgb(0x19, 0x95, 0x9C), // 3 teal
            Color.rgb(0x8B, 0x48, 0x52), // 4 brown
            Color.rgb(0x39, 0x5C, 0x98), // 5 dark grey-blue
            Color.rgb(0xA9, 0xC1, 0xFF), // 6 light grey-blue
            Color.rgb(0xEE, 0xEE, 0xEE), // 7 white
            Color.rgb(0xD4, 0x18, 0x6C), // 8 red-pink
            Color.rgb(0xD3, 0x84, 0x41), // 9 orange
            Color.rgb(0xE9, 0xC3, 0x5B), // 10 yellow
            Color.rgb(0x70, 0xC6, 0xA9), // 11 green
            Color.rgb(0x76, 0x96, 0xDE), // 12 blue
            Color.rgb(0xA3, 0xA3, 0xA3), // 13 indigo/grey
            Color.rgb(0xFF, 0x97, 0x98), // 14 pink
            Color.rgb(0xED, 0xC7, 0xB0), // 15 peach
        )

        // C4..C6 pentatonic notes (Hz)
        private val SCALE_HZ = floatArrayOf(
            261.63f, 293.66f, 329.63f, 392.00f, 440.00f,
            523.25f, 587.33f, 659.25f, 783.99f, 880.00f,
            1046.50f,
        )

        private val STAMP_COLORS = intArrayOf(8, 9, 10, 11, 12, 14, 3, 6)
    }

    private data class Stamp(
        val x: Float,
        val y: Float,
        val wave: Int,
        val color: Int,
        val freqHz: Float,
        val bornMs: Long,
    )

    private data class Ripple(
        val x: Float,
        val y: Float,
        val color: Int,
        val bornMs: Long,
    )

    private data class ActivePointer(
        val id: Int,
        val x: Float,
        val y: Float,
        val color: Int,
        val wave: Int,
    )

    private val stateLock = Any()
    private val stamps = ArrayList<Stamp>()
    private val ripples = ArrayList<Ripple>()
    private val activePointers = HashMap<Int, ActivePointer>()

    private var tapCount = 0
    private var lastX = 0f
    private var lastY = 0f
    private var lastFreqHz = 0f
    private var lastWave = 0

    @Volatile
    private var surfaceReady = false

    @Volatile
    private var running = false
    private var renderThread: Thread? = null

    private var viewW = 0
    private var viewH = 0
    private var fps = 0f
    private var frameCounter = 0
    private var fpsStartMs = 0L

    private val bgPaint = Paint().apply {
        color = PYXEL_PALETTE[1]
        style = Paint.Style.FILL
    }
    private val gridPaint = Paint().apply {
        color = Color.argb(60, 0xA9, 0xC1, 0xFF)
        strokeWidth = 2f
        style = Paint.Style.STROKE
    }
    private val shapePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.FILL
    }
    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeWidth = 6f
    }
    private val hudBgPaint = Paint().apply {
        color = Color.argb(200, 0x00, 0x00, 0x00)
        style = Paint.Style.FILL
    }
    private val hudTitlePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = PYXEL_PALETTE[10]
        textSize = 46f
        typeface = Typeface.MONOSPACE
        isFakeBoldText = true
    }
    private val hudTextPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = PYXEL_PALETTE[7]
        textSize = 32f
        typeface = Typeface.MONOSPACE
    }
    private val hintPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = PYXEL_PALETTE[6]
        textSize = 36f
        typeface = Typeface.MONOSPACE
        textAlign = Paint.Align.CENTER
    }
    private val diamondPath = Path()

    init {
        holder.addCallback(this)
        isFocusable = true
    }

    fun resume() {
        if (running) return
        running = true
        if (surfaceReady) {
            startRenderThread()
        }
    }

    fun pause() {
        running = false
        stopRenderThread()
    }

    private fun startRenderThread() {
        if (renderThread != null) return
        fpsStartMs = SystemClock.uptimeMillis()
        frameCounter = 0
        renderThread = Thread(::renderLoop, "TouchCanvasRender").also { it.start() }
    }

    private fun stopRenderThread() {
        val t = renderThread ?: return
        renderThread = null
        try {
            t.join(1000)
        } catch (_: InterruptedException) {
            Thread.currentThread().interrupt()
        }
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        surfaceReady = true
        val frame = holder.surfaceFrame
        viewW = frame.width()
        viewH = frame.height()
        Log.i(TAG, "SurfaceView created ${viewW}x${viewH}")
        if (running) {
            startRenderThread()
        }
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        viewW = width
        viewH = height
        Log.i(TAG, "SurfaceView changed ${width}x${height} format=$format")
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        surfaceReady = false
        stopRenderThread()
        Log.i(TAG, "SurfaceView destroyed")
    }

    private fun mapFreqHz(x: Float): Float {
        val w = maxOf(1, viewW).toFloat()
        val ratio = (x / w).coerceIn(0f, 0.9999f)
        val idx = (ratio * SCALE_HZ.size).toInt().coerceIn(0, SCALE_HZ.lastIndex)
        return SCALE_HZ[idx]
    }

    private fun mapWave(y: Float): Int {
        val h = maxOf(1, viewH).toFloat()
        val ratio = (y / h).coerceIn(0f, 0.9999f)
        return (ratio * 3f).toInt().coerceIn(0, 2)
    }

    private fun mapColor(x: Float, y: Float): Int {
        val w = maxOf(1, viewW).toFloat()
        val h = maxOf(1, viewH).toFloat()
        val idx = (((x / w) * 5f).toInt() + ((y / h) * 3f).toInt()) % STAMP_COLORS.size
        return PYXEL_PALETTE[STAMP_COLORS[idx.coerceIn(0, STAMP_COLORS.lastIndex)]]
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        val now = SystemClock.uptimeMillis()
        val actionIndex = event.actionIndex
        val pointerId = event.getPointerId(actionIndex)

        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val x = event.getX(actionIndex)
                val y = event.getY(actionIndex)
                val freq = mapFreqHz(x)
                val wave = mapWave(y)
                val color = mapColor(x, y)

                synchronized(stateLock) {
                    tapCount++
                    lastX = x
                    lastY = y
                    lastFreqHz = freq
                    lastWave = wave

                    if (stamps.size >= MAX_STAMPS) {
                        stamps.removeAt(0)
                    }
                    stamps.add(Stamp(x, y, wave, color, freq, now))
                    ripples.add(Ripple(x, y, color, now))
                    activePointers[pointerId] = ActivePointer(pointerId, x, y, color, wave)
                }

                synth.triggerTap(freq, wave)
                Log.i(
                    TAG,
                    "Touch DOWN id=$pointerId x=${x.toInt()} y=${y.toInt()} freq=${"%.1f".format(freq)}Hz wave=${RetroSynth.WAVE_NAMES[wave]} count=$tapCount",
                )
            }

            MotionEvent.ACTION_MOVE -> {
                var newestFreq = -1f
                var newestWave = 0
                synchronized(stateLock) {
                    for (i in 0 until event.pointerCount) {
                        val id = event.getPointerId(i)
                        val x = event.getX(i)
                        val y = event.getY(i)
                        val wave = mapWave(y)
                        val color = mapColor(x, y)
                        activePointers[id] = ActivePointer(id, x, y, color, wave)
                        if (i == event.pointerCount - 1) {
                            lastX = x
                            lastY = y
                            newestFreq = mapFreqHz(x)
                            newestWave = wave
                            lastFreqHz = newestFreq
                            lastWave = wave
                        }
                    }
                }
                if (newestFreq > 0f) {
                    synth.updateHold(newestFreq, newestWave)
                }
            }

            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val remaining: Boolean
                synchronized(stateLock) {
                    activePointers.remove(pointerId)
                    remaining = activePointers.isNotEmpty()
                }
                if (!remaining) {
                    synth.releaseHold()
                }
            }

            MotionEvent.ACTION_CANCEL -> {
                synchronized(stateLock) {
                    activePointers.clear()
                }
                synth.releaseHold()
            }
        }
        return true
    }

    private fun renderLoop() {
        while (running && surfaceReady) {
            val frameStart = SystemClock.uptimeMillis()
            val surface = holder.surface
            if (surface != null && surface.isValid) {
                var canvas: Canvas? = null
                try {
                    canvas = holder.lockCanvas()
                    if (canvas != null) {
                        drawFrame(canvas, frameStart)
                    }
                } catch (e: IllegalArgumentException) {
                    Log.w(TAG, "lockCanvas skipped: ${e.message}")
                } catch (e: IllegalStateException) {
                    Log.w(TAG, "lockCanvas skipped: ${e.message}")
                } finally {
                    if (canvas != null) {
                        try {
                            holder.unlockCanvasAndPost(canvas)
                        } catch (e: IllegalArgumentException) {
                            Log.w(TAG, "unlockCanvas skipped: ${e.message}")
                        } catch (e: IllegalStateException) {
                            Log.w(TAG, "unlockCanvas skipped: ${e.message}")
                        }
                    }
                }
            }

            frameCounter++
            val elapsedFps = SystemClock.uptimeMillis() - fpsStartMs
            if (elapsedFps >= 500L) {
                fps = frameCounter * 1000f / elapsedFps
                frameCounter = 0
                fpsStartMs = SystemClock.uptimeMillis()
            }

            val frameCost = SystemClock.uptimeMillis() - frameStart
            val sleepMs = TARGET_FRAME_MS - frameCost
            if (sleepMs > 0L) {
                try {
                    Thread.sleep(sleepMs)
                } catch (_: InterruptedException) {
                    Thread.currentThread().interrupt()
                    break
                }
            }
        }
    }

    private fun drawShape(canvas: Canvas, x: Float, y: Float, radius: Float, wave: Int, color: Int) {
        shapePaint.color = color
        strokePaint.color = PYXEL_PALETTE[7]
        when (wave) {
            0 -> {
                canvas.drawRect(x - radius, y - radius, x + radius, y + radius, shapePaint)
                canvas.drawRect(x - radius, y - radius, x + radius, y + radius, strokePaint)
            }
            1 -> {
                canvas.drawCircle(x, y, radius, shapePaint)
                canvas.drawCircle(x, y, radius, strokePaint)
            }
            else -> {
                diamondPath.reset()
                diamondPath.moveTo(x, y - radius)
                diamondPath.lineTo(x + radius, y)
                diamondPath.lineTo(x, y + radius)
                diamondPath.lineTo(x - radius, y)
                diamondPath.close()
                canvas.drawPath(diamondPath, shapePaint)
                canvas.drawPath(diamondPath, strokePaint)
            }
        }
    }

    private fun drawFrame(canvas: Canvas, nowMs: Long) {
        val w = canvas.width
        val h = canvas.height
        canvas.drawRect(0f, 0f, w.toFloat(), h.toFloat(), bgPaint)

        // Subtle pixel-grid background
        val step = 120
        var gx = 0
        while (gx < w) {
            canvas.drawLine(gx.toFloat(), 0f, gx.toFloat(), h.toFloat(), gridPaint)
            gx += step
        }
        var gy = 0
        while (gy < h) {
            canvas.drawLine(0f, gy.toFloat(), w.toFloat(), gy.toFloat(), gridPaint)
            gy += step
        }

        // Snapshot mutable state safely
        val stampsCopy: List<Stamp>
        val ripplesCopy: List<Ripple>
        val pointersCopy: List<ActivePointer>
        val countCopy: Int
        val lastXCopy: Float
        val lastYCopy: Float
        val lastFreqCopy: Float
        val lastWaveCopy: Int

        synchronized(stateLock) {
            ripples.removeAll { nowMs - it.bornMs > 700L }
            stampsCopy = ArrayList(stamps)
            ripplesCopy = ArrayList(ripples)
            pointersCopy = ArrayList(activePointers.values)
            countCopy = tapCount
            lastXCopy = lastX
            lastYCopy = lastY
            lastFreqCopy = lastFreqHz
            lastWaveCopy = lastWave
        }

        if (stampsCopy.isEmpty()) {
            canvas.drawText("TAP ANYWHERE", w / 2f, h / 2f, hintPaint)
            canvas.drawText("X: Pitch  /  Y: Wave", w / 2f, h / 2f + 56f, hintPaint)
        }

        for (r in ripplesCopy) {
            val t = ((nowMs - r.bornMs) / 700f).coerceIn(0f, 1f)
            val radius = 36f + t * 220f
            val alpha = ((1f - t) * 230f).toInt().coerceIn(0, 255)
            strokePaint.color = Color.argb(alpha, Color.red(r.color), Color.green(r.color), Color.blue(r.color))
            strokePaint.strokeWidth = 8f * (1f - t * 0.6f)
            canvas.drawCircle(r.x, r.y, radius, strokePaint)
        }

        strokePaint.strokeWidth = 5f
        for (i in stampsCopy.indices) {
            val s = stampsCopy[i]
            val ageFactor = 0.65f + 0.35f * ((i + 1).toFloat() / stampsCopy.size.toFloat())
            val radius = 48f * ageFactor
            drawShape(canvas, s.x, s.y, radius, s.wave, s.color)
        }

        for (p in pointersCopy) {
            val radius = min(w, h) * 0.06f
            drawShape(canvas, p.x, p.y, radius, p.wave, p.color)
        }

        // HUD below camera cutout
        val hudBottom = HUD_TOP_PX + 210f
        canvas.drawRect(32f, HUD_TOP_PX, w - 32f, hudBottom, hudBgPaint)
        strokePaint.color = PYXEL_PALETTE[10]
        strokePaint.strokeWidth = 4f
        canvas.drawRect(32f, HUD_TOP_PX, w - 32f, hudBottom, strokePaint)

        canvas.drawText("Pyxel Stage 1 (Kotlin)", 58f, HUD_TOP_PX + 58f, hudTitlePaint)
        canvas.drawText(
            "RES ${w}x${h}   FPS ${"%.1f".format(fps)}   TAPS $countCopy",
            58f,
            HUD_TOP_PX + 114f,
            hudTextPaint,
        )
        val waveLabel = RetroSynth.WAVE_NAMES[lastWaveCopy]
        canvas.drawText(
            "LAST (${lastXCopy.toInt()}, ${lastYCopy.toInt()})  ${"%.1f".format(lastFreqCopy)}Hz  $waveLabel",
            58f,
            HUD_TOP_PX + 168f,
            hudTextPaint,
        )
    }
}
