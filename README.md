# Pixel 7a で「上の層から下の層へ」降りていく Pyxel 3.0.8 移植

Google Pixel 7a（コード名 `lynx` / Tensor G2 `gs201` / Mali-G710）1 台を使い、**Android アプリの層から 1 段ずつ下の層へ降りていった**実験記録とソースコード一式です。Pyxel v3.0.8 の本体（Rust コア）は、段階2（Android NDK）と段階4（Android なしの Linux）で動かしました。最後の段階5 は OS なし（Linux も Android も通らず、ブートローダーから直接起動）で、Pyxel のパレットとフォントを使った小さな自作の描画でジャンプゲームを動かしています（Pyxel 本体ではありません）。

> **免責・非公式プロジェクト**
> 本リポジトリは個人の非公式な取り組みであり、[Pyxel](https://github.com/kitao/pyxel) の作者（Takashi Kitao 氏）、Google、LineageOS とは一切関係ありません。実行はすべて自己責任で行ってください。

> **試す前に（注意）**
> - 段階3〜5 は、ブートローダーのロックを解除した端末（この記録では LineageOS 23.2 を入れた Pixel 7a）が前提です。ロックを解除すると端末内のデータは消去されます。
> - 起動イメージの書き込みや差し替えは、手順を誤ると端末が起動しなくなる（文鎮化する）おそれがあります。
> - 手順・アドレス・数値は、この記録で使った 1 台（2026 年 12 月時点のビルド）で確かめたものです。ほかの端末やビルドで同じ結果になるとは限りません。
> - 本リポジトリは無保証です（[LICENSE](LICENSE) ほか各ライセンスの本文のとおり）。

## AI で作りました
コードと文書は AI アシスタントと一緒に作りました。方針を決め、実機で確かめたのは haruka_apps です。

---

## 全 5 段階のまとめ（いずれも実機 1 台で確認）

| 段階 | 内容 | 画面・入力・音 | ドキュメント / 証拠 |
|---|---|---|---|
| **段階1** | Android アプリ（Kotlin） | `SurfaceView` 60fps・マルチタッチ・`AudioTrack` 48kHz 合成音 | [stage1-android-kotlin/README.md](stage1-android-kotlin/README.md) |
| **段階2** | Android NDK + Pyxel v3.0.8 Rust コア | EGL/OpenGL ES 3.0（Mali-G710, 9 倍整数スケール）・AAudio（BGM+効果音） | [stage2-android-ndk/README.md](stage2-android-ndk/README.md) |
| **段階3** | root + 自作 GKI カーネル & 自作 LKM | `hello_lynx.ko`・`lynx_dev.ko`（`/dev/lynx_demo`）・`fastboot boot` 一時起動 | [stage3-kernel-module/README.md](stage3-kernel-module/README.md) |
| **段階4** | Android なし・素のメインライン Linux | `simpledrm` `/dev/fb0`（`0xfac00000`）・Goodix タッチ + GPIO ボタン・無音 | [stage4-linux/README.md](stage4-linux/README.md) |
| **段階5** | **OS なし・ベアメタル（最終目標）**：Pyxel のパレットとフォントを使った自作の描画（Pyxel 本体ではない） | `#![no_std]` ARM64 **54 KB**（LZ4 25 KB）・`NO OS EL2 T:3061 30FPS`・GPIO ボタン・無音 | [stage5-baremetal/README.md](stage5-baremetal/README.md) |

※ 段階5 で Slot B の `boot_b` から電源 ON 直接起動を確認した後、`fastboot --set-active=a` で Slot A の LineageOS 23.2 へ戻れることも実機で確認しました（[stage5-baremetal/evidence/stage5_rollback_to_lineageos.txt](stage5-baremetal/evidence/stage5_rollback_to_lineageos.txt)）。

---

## 守った安全ルールと復旧手順
1. `bootloader` パーティションを書き換えない。
2. 自作・改造イメージが入ったままブートローダーを再ロックしない（`fastboot flashing lock` 禁止）。
3. 電圧・クロック・温度制限・充電制御に触らない。
4. 各段階の前に元に戻す手順を [docs/RECOVERY.md](docs/RECOVERY.md) に記録・検証する。
5. 危険な操作の前には必ず内容・リスク・復旧方法を確認する。

---

## 公開リポジトリに含めていないもの
- 端末バックアップイメージ（`*.img`）、ビルド生成物（`*.ko`, `*.so`, `Image*`, `out/`, `target/`, `build/`）、AVB 署名鍵（`*.pem`）
- 端末から吸出したベンダーバイナリ（`sample_vendor.ko`）・生ログ（`dmesg*.txt`, `config.gz`）
- 実機シリアル番号（`<DEVICE_SERIAL>` に伏字化済み）

---

## ライセンスと出典
詳細な出典一覧は [docs/SOURCES_AND_LICENSES.md](docs/SOURCES_AND_LICENSES.md) を参照してください。

- **本リポジトリの自作部分（MIT）**: 下の 2 つを除き、MIT License（Copyright (c) 2026 haruka_apps）です。全文は [LICENSE](LICENSE)。
- **Pyxel コア（MIT）**: `third_party/pyxel-core/` は [kitao/pyxel](https://github.com/kitao/pyxel) `v3.0.8` 由来（[third_party/pyxel-core/LICENSE](third_party/pyxel-core/LICENSE) 保持、最小差分は [third_party/pyxel-core-port.patch](third_party/pyxel-core-port.patch)）。`platform_port` 設計は [harukaappscreate/pyxel-tab5](https://github.com/harukaappscreate/pyxel-tab5)（MIT）を参考。
- **段階3 カーネルモジュール（GPL-2.0）**: `stage3-kernel-module/modules/` 以下は Linux カーネルモジュールのため GPL-2.0 です（各 `.c` の先頭に `SPDX-License-Identifier: GPL-2.0`、`MODULE_LICENSE("GPL")`。全文は [stage3-kernel-module/modules/LICENSE](stage3-kernel-module/modules/LICENSE)）。MIT の部分とはフォルダを分けて置いています。
- **段階5 ベアメタル**: 自作部分（MIT）に加え、`DEFAULT_COLORS`・`FONT_DATA` は Pyxel v3.0.8（MIT, Copyright (c) 2018-2026 Takashi Kitao）由来です。依存クレートは `libm`（MIT OR Apache-2.0）のみです。
