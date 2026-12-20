package dev.haruka.pixel7a.pyxel.stage2

import android.app.Activity
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.os.Bundle
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.WindowManager
import android.widget.FrameLayout

class MainActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var surfaceView: SurfaceView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        surfaceView = SurfaceView(this).apply {
            holder.addCallback(this@MainActivity)
            setOnTouchListener { _, event -> handleTouch(event) }
        }

        val root = FrameLayout(this).apply {
            setBackgroundColor(Color.rgb(12, 12, 20))
            addView(
                surfaceView,
                FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT,
                ),
            )
            addView(
                ControlsOverlayView(this@MainActivity),
                FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT,
                ),
            )
        }

        setContentView(root)
        NativeBridge.nativeStartGame()
    }

    override fun onResume() {
        super.onResume()
        hideSystemBars()
        NativeBridge.nativeResumeGame()
    }

    override fun onPause() {
        NativeBridge.nativePauseGame()
        super.onPause()
    }

    override fun onDestroy() {
        NativeBridge.nativeStopGame()
        super.onDestroy()
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        val f = holder.surfaceFrame
        NativeBridge.nativeOnSurfaceCreated(holder.surface, f.width(), f.height())
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        NativeBridge.nativeOnSurfaceChanged(width, height)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        NativeBridge.nativeOnSurfaceDestroyed()
    }

    private fun handleTouch(event: MotionEvent): Boolean {
        val action = event.actionMasked
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            NativeBridge.nativeOnTouch(0, FloatArray(0), FloatArray(0))
            return true
        }

        val skipIdx = if (action == MotionEvent.ACTION_POINTER_UP) event.actionIndex else -1
        val count = event.pointerCount - if (skipIdx >= 0) 1 else 0
        val xs = FloatArray(count)
        val ys = FloatArray(count)
        var out = 0
        for (i in 0 until event.pointerCount) {
            if (i == skipIdx) continue
            xs[out] = event.getX(i)
            ys[out] = event.getY(i)
            out++
        }
        NativeBridge.nativeOnTouch(count, xs, ys)
        return true
    }

    private fun hideSystemBars() {
        window.insetsController?.hide(
            android.view.WindowInsets.Type.statusBars() or
                android.view.WindowInsets.Type.navigationBars(),
        )
    }

    /**
     * Non-intercepting visual guide showing the touch regions mapped to Pyxel keys:
     * Left side (0..22% width): LEFT / RIGHT
     * Right side (78..100% width): JUMP (SPACE)
     */
    private class ControlsOverlayView(context: Context) : View(context) {
        private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.argb(45, 255, 255, 255)
            style = Paint.Style.FILL
        }
        private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.argb(120, 169, 193, 255)
            style = Paint.Style.STROKE
            strokeWidth = 4f
        }
        private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.argb(190, 238, 238, 238)
            textSize = 44f
            typeface = Typeface.MONOSPACE
            textAlign = Paint.Align.CENTER
            isFakeBoldText = true
        }
        private val rect = RectF()

        override fun onDraw(canvas: Canvas) {
            super.onDraw(canvas)
            val w = width.toFloat()
            val h = height.toFloat()
            val leftW = w * 0.22f
            val pad = 28f
            val btnTop = h * 0.56f
            val btnBottom = h - 72f

            // LEFT button
            rect.set(pad, btnTop, leftW * 0.5f - 8f, btnBottom)
            canvas.drawRoundRect(rect, 28f, 28f, fillPaint)
            canvas.drawRoundRect(rect, 28f, 28f, strokePaint)
            canvas.drawText("<", rect.centerX(), rect.centerY() + 16f, textPaint)

            // RIGHT button
            rect.set(leftW * 0.5f + 8f, btnTop, leftW - pad * 0.4f, btnBottom)
            canvas.drawRoundRect(rect, 28f, 28f, fillPaint)
            canvas.drawRoundRect(rect, 28f, 28f, strokePaint)
            canvas.drawText(">", rect.centerX(), rect.centerY() + 16f, textPaint)

            // JUMP button
            val rightStart = w * 0.78f + pad * 0.4f
            rect.set(rightStart, btnTop, w - pad, btnBottom)
            canvas.drawRoundRect(rect, 28f, 28f, fillPaint)
            canvas.drawRoundRect(rect, 28f, 28f, strokePaint)
            canvas.drawText("JUMP", rect.centerX(), rect.centerY() + 16f, textPaint)
        }
    }
}
