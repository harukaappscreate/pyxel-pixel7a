package dev.haruka.pixel7a.pyxel.stage1

import android.app.Activity
import android.os.Bundle
import android.view.WindowManager

class MainActivity : Activity() {
    private lateinit var synth: RetroSynth
    private lateinit var canvasView: TouchCanvasView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        synth = RetroSynth()
        canvasView = TouchCanvasView(this, synth)
        setContentView(canvasView)
    }

    override fun onResume() {
        super.onResume()
        synth.start()
        canvasView.resume()
    }

    override fun onPause() {
        canvasView.pause()
        synth.stop()
        super.onPause()
    }
}
