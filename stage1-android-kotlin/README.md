# Stage 1: Android アプリ（Kotlin）

Android 標準 API のみで **画面描画（SurfaceView）・マルチタッチ・リアルタイム PCM 音声合成（AudioTrack）** を動かす最小アプリ。段階2（NDK + Rust `pyxel-core`）へそのまま橋渡しできる構成。

## 構成
- `app/src/main/java/dev/haruka/pixel7a/pyxel/stage1/MainActivity.kt` — ライフサイクル管理（画面常時点灯、start/stop）
- `app/src/main/java/dev/haruka/pixel7a/pyxel/stage1/TouchCanvasView.kt` — `SurfaceView` 60fps 描画ループ、Pyxel 16色パレット、タッチ座標→音階・波形マッピング
- `app/src/main/java/dev/haruka/pixel7a/pyxel/stage1/RetroSynth.kt` — `AudioTrack` (`MODE_STREAM`, 48kHz, 16-bit mono, LOW_LATENCY) による矩形波・三角波・25%パルス波のリアルタイム合成

## ビルド・導入・元に戻す手順

```bash
export JAVA_HOME="$HOME/Library/Java/JavaVirtualMachines/jbr-21.0.11/Contents/Home"
export ANDROID_HOME="$HOME/Library/Android/sdk"

# ビルド
./gradlew assembleDebug

# インストール
adb install -r app/build/outputs/apk/debug/app-debug.apk

# 起動
adb shell am start -n dev.haruka.pixel7a.pyxel.stage1/.MainActivity

# 元に戻す（アンインストール）
adb uninstall dev.haruka.pixel7a.pyxel.stage1
```

## 動作確認結果（Pixel 7a / LineageOS 23.2）

- ビルド: `BUILD SUCCESSFUL`（JDK 21 / Gradle 8.9 / AGP 8.7.3 / Kotlin 2.0.21）
- 導入・元に戻す確認: `install` → `uninstall` → `install` すべて `Success`
- 画面: `1080x2400`、約 `60.3 FPS` で描画確認
- タッチ: 3点タップ `(300, 900)`, `(540, 1300)`, `(780, 1700)` が図形・HUD に反映
- 音: `AudioTrack` 起動（`48000 Hz`, `bufferBytes=7696`）および 3回の発音トリガをログ確認（実際の出音は実機タップで耳確認を推奨）
- クラッシュ: `AndroidRuntime` エラーなし

## 証拠ファイル
- スクリーンショット: [evidence/stage1_screenshot.png](evidence/stage1_screenshot.png)
- ログ: [evidence/stage1_logcat.txt](evidence/stage1_logcat.txt)

## 段階2に向けた学び
- `SurfaceView` + 描画スレッド（`1080x2400`, `format=4` = RGBX/RGBA 系）は、段階2の `ANativeWindow` + OpenGL ES / Vulkan へそのまま置き換えられる。
- `AudioTrack` への 512 サンプル PCM ストリーム供給は、段階2の AAudio コールバックに `pyxel-core` の音声出力を接続する構成と同じ。
- Mac 上はシステム既定 `java` が未設定で Android Studio 同梱 JBR が JDK 25 のため、AGP 8.x 系ビルドには `jbr-21.0.11` を `JAVA_HOME` に指定する必要がある。
