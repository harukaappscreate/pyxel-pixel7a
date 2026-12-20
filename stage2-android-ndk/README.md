# Stage 2: NDK + Pyxel v3.0.8 Rust コア（OpenGL ES 3.0 + AAudio）

本家 `kitao/pyxel` **v3.0.8** の Rust コア（`crates/pyxel-core`）を最小パッチ（`platform_port` feature）で `aarch64-linux-android` 向けにビルドし、**EGL + OpenGL ES 3.0（Mali-G710）** と **AAudio** で動かした段階。

## 構成
- `../third_party/pyxel-core/` — `kitao/pyxel` v3.0.8 の `crates/pyxel-core`（MIT、`LICENSE` 同梱）
  - `src/platform/port.rs` — `pyxel_port_*` C ABI を呼ぶ共通プラットフォーム層（段階4/5で再利用予定）
  - `../third_party/pyxel-core-port.patch` — 本家 v3.0.8 との差分
- `rust/` — `pyxel_android_stage2` (`cdylib`)
  - `src/lib.rs` — Pyxel v3.0.8 Rust API で書いたジャンプ＆コインゲーム（MML BGM + 効果音 + スプライト）と JNI エクスポート
  - `c/port_android.c` — EGL/GLES3 描画・AAudio コールバック・マルチタッチ実装
- `app/` — Kotlin ラッパー（`SurfaceView` + タッチ操作ガイドオーバーレイ）
- `build_native.sh` — `libpyxel_stage2.so` のビルド & JNI シンボル確認

## ビルド・導入・元に戻す手順

```bash
# 1. ネイティブライブラリ（Rust + C）ビルド
./build_native.sh

# 2. APK ビルド
export JAVA_HOME="$HOME/Library/Java/JavaVirtualMachines/jbr-21.0.11/Contents/Home"
export ANDROID_HOME="$HOME/Library/Android/sdk"
./gradlew assembleDebug

# 3. インストール・起動
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n dev.haruka.pixel7a.pyxel.stage2/.MainActivity

# 4. 元に戻す（アンインストール）
adb uninstall dev.haruka.pixel7a.pyxel.stage2
```

## 動作確認結果（Pixel 7a / LineageOS 23.2）
- クロスビルド: `pyxel-core v3.0.8` → `aarch64-linux-android` 成功（`libpyxel_stage2.so` 1.1 MB、8 つの JNI シンボル公開確認済み）
- 導入・元に戻す確認: `install` → `uninstall` → `install` すべて `Success`
- 描画: `EGL/GLES3`（`renderer=Mali-G710`）、`160x120` → `2400x1080` に **9倍整数スケール**（`pos=(480,0)`、`GL_NEAREST`）
- 音: `AAudio`（`reqRate=22050 actualRate=22050 ch=1 burst=45 cap=705`）で非ゼロ音声バッファ出力を確認（実機スピーカーで MML BGM と効果音の確認を推奨）
- クラッシュ: `AndroidRuntime` エラーなし

## 証拠ファイル
- スクリーンショット: [evidence/stage2_screenshot.png](evidence/stage2_screenshot.png)
- ログ: [evidence/stage2_logcat.txt](evidence/stage2_logcat.txt)
- 本家差分: [../third_party/pyxel-core-port.patch](../third_party/pyxel-core-port.patch)

## 段階4・5に向けた学び
- `platform/port.rs` の `pyxel_port_*` C ABI は Android 固有コードを含まないため、段階4（`/dev/fb0` + `/dev/input`）でそのまま再利用した。段階5 は Pyxel 本体を載せていないので使っていない。
- Rust の `cdylib` はリンク時のバージョン設定により静的リンクした C 側の JNI シンボルを隠すため、Rust 側で `#[no_mangle] pub extern "C"` ラッパーを置くのが確実。
- AAudio の停止・破棄（`requestStop` / `close`）はコールバックと共有するミューテックスを保持せずに行う必要がある（デッドロック防止）。
