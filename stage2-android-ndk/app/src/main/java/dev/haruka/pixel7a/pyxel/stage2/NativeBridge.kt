package dev.haruka.pixel7a.pyxel.stage2

import android.view.Surface

object NativeBridge {
    init {
        System.loadLibrary("pyxel_stage2")
    }

    external fun nativeOnSurfaceCreated(surface: Surface, width: Int, height: Int)
    external fun nativeOnSurfaceChanged(width: Int, height: Int)
    external fun nativeOnSurfaceDestroyed()
    external fun nativeOnTouch(pointerCount: Int, xs: FloatArray, ys: FloatArray)
    external fun nativeStartGame()
    external fun nativePauseGame()
    external fun nativeResumeGame()
    external fun nativeStopGame()
}
