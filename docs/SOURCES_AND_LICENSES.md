# Sources and Licenses

このプロジェクトで使用・参照する外部リポジトリ・ライブラリ・資料の出典とライセンス一覧。

本リポジトリの自作部分は MIT License（Copyright (c) 2026 haruka_apps、[LICENSE](../LICENSE)）です。`stage3-kernel-module/modules/` 以下だけは GPL-2.0（[stage3-kernel-module/modules/LICENSE](../stage3-kernel-module/modules/LICENSE)）です。

| 段階 | 名称 / 出典 | 用途 | ライセンス | 備考 |
|---|---|---|---|---|
| 段階1 | 本リポジトリ内 `stage1-android-kotlin/` | 最小 Kotlin アプリ（画面・タッチ・合成音） | オリジナル（MIT） | サードパーティ依存なし |
| 段階1–2 | Android SDK / Platform Tools (`adb`, `fastboot`) / Kotlin stdlib | ビルド・実行基盤 | Apache-2.0（一部 BSD 等） | — |
| 段階2 | [kitao/pyxel](https://github.com/kitao/pyxel) `v3.0.8`（`third_party/pyxel-core/`） | Pyxel Rust コア（最小パッチ: `third_party/pyxel-core-port.patch`） | **MIT** | `third_party/pyxel-core/LICENSE` 保持 |
| 段階2 | [harukaappscreate/pyxel-tab5](https://github.com/harukaappscreate/pyxel-tab5) | `pyxel_port_*` C ABI 設計・最小パッチ構成の参考 | **MIT** | 元 Pyxel（Takashi Kitao）+ Tab5（haruka_apps） |
| 段階2 | Android NDK 30 (`EGL`, `GLESv3`, `AAudio`, `android`, `log`) | ネイティブビルド・描画・音声基盤 | Apache-2.0（一部 BSD 等） | Homebrew Cask `android-ndk` |
| 段階3 | AOSP `kernel/common`（コミット `edaaac4d5c85cb9fb220767a9e5f859cb730fb27`, 6.1.145） | 稼働中 GKI 6.1 と同一ソースのカーネルビルド | **GPL-2.0-only** | ビルド VM 内 `~/kernel/common` |
| 段階3 | 本リポジトリ内 `stage3-kernel-module/modules/{hello_lynx,lynx_dev}/` | 自作カーネルモジュール（`dmesg` 出力・DT 参照 misc device） | **GPL-2.0** | `MODULE_LICENSE("GPL")`、MIT の部分とはフォルダを分けて配置 |
| 段階3 | Lima (`2.3.1`, Homebrew) | macOS 上の Linux ARM64 ビルド VM (`lynx-build`) | Apache-2.0 | ゲスト OS: Ubuntu 24.04 ARM64 |
| 段階3（参照） | [LineageOS/android_device_google_lynx-kernels](https://github.com/LineageOS/android_device_google_lynx-kernels) (`lineage-23.2`) | `lynx` モジュール一覧参照 | Apache-2.0 | — |
| 段階3（予定） | [LineageOS/android_device_google_lynx](https://github.com/LineageOS/android_device_google_lynx) | Pixel 7a (`lynx`) デバイス定義参照 | Apache-2.0 | — |
| 段階4 | [omamobile/linux-omamobile](https://github.com/omamobile/linux-omamobile)（`v7.3-rc6`） | Pixel 7a (`lynx` / `gs201`) メインライン Linux カーネル・DTB | **GPL-2.0-only** | UFS・MAX77759 充電・熱制御は無効化 |
| 段階4 | [omamobile/omamobile](https://github.com/omamobile/omamobile) | `omamobile.config`、`lynx-m1-overlay.dts`、起動手順（`SIMPLEFB_TRIG_CON`）参照 | **MIT** | `lynx-m1-overlay.dts` は GPL-2.0 |
| 段階4 | AOSP `mkbootimg.py` / `avbtool.py` / `mkdtboimg.py` | Header v4・DTBO・AVB フッター作成 | Apache-2.0 | — |
| 段階4 | BusyBox (`busybox-static 1.36.1`, Ubuntu 24.04) | 最小 initramfs ユーザーランド（Android なし） | **GPL-2.0** | Pyxel バイナリとは別プロセスで分離 |
| 段階4 | 本リポジトリ内 `stage4-linux/pyxel-linux/` | `pyxel-core` v3.0.8 + `/dev/fb0` + `/dev/input/event*` 静的 ARM64 バイナリ | オリジナル（MIT、`pyxel-core` も MIT） | 段階2 と同じ `third_party/pyxel-core/`（ポート用パッチ適用済み）をそのまま再利用 |
| 段階5 | 本リポジトリ内 `stage5-baremetal/` | ARM64 `#![no_std]` ベアメタルの自作プログラム（Pyxel 本体は使わず、`DEFAULT_COLORS`・`FONT_DATA` だけ `kitao/pyxel` v3.0.8 より流用） | オリジナル（MIT）+ **MIT**（Pyxel 由来） | `third_party/pyxel-core/LICENSE` 保持 |
| 段階5 | `libm` (`0.2`) | `no_std` 数値計算 | MIT OR Apache-2.0 | Cargo crates.io |
