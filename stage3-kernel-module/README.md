# Stage 3: root・自作カーネル・自作カーネルモジュール

Pixel 7a（`lynx` / LineageOS `23.2-20261009-NIGHTLY-lynx`）で `adb root` を取得し、パーティションを書き換えずにバックアップ・自作カーネルビルド・自作 LKM 2本の読み込み・自作カーネルの `fastboot boot` 一時起動まで成功した段階。

## 構成
- `backup/` — `adb root` で吸出したスロット `_a` 6パーティション（`SHA256SUMS.txt` 付き）
- `hardware_dump/` — 稼働中カーネルの `config.gz`、`dmesg.txt`、`iomem.txt`、`modules.txt`、`selinux.txt`、`devicetree_summary.txt`、`sample_vendor.ko`
- `modules/hello_lynx/` — `dmesg` 出力のみの最小 LKM（GPL-2.0）
- `modules/lynx_dev/` — 安全な DT 参照＋メモ読み書き `/dev/lynx_demo` LKM（GPL-2.0、電源・クロック・熱・充電には触らない）
- `pack_boot_img.py` — `backup/boot_a.img` の Header v4 メタデータ＋自作 `Image.lz4` から `out/boot_custom.img` を生成
- `out/` — `Image.lz4`, `boot_custom.img`, `hello_lynx.ko`, `lynx_dev.ko`, `Module.symvers`, `kmi_check.txt`

※ 公開版に入っているのは `SHA256SUMS.txt` やテキストのダンプなどです。イメージ（`*.img`）・`.ko`・生ログ（`config.gz`、`dmesg.txt`）・`sample_vendor.ko`・`out/` は含めていません（[トップの README](../README.md) 参照）。

## ビルド・検証結果
- ビルド環境: Lima `lynx-build`（Ubuntu 24.04 ARM64 / `clang-17.0.6` / AOSP `kernel/common` `edaaac4d5c85` = 6.1.145）
- KMI / CRC 照合: `_printk` (`0x92997ed8`) と `module_layout` (`0xea759d7f`) が実機 `at24.ko` と一致（[evidence/kmi_check.txt](evidence/kmi_check.txt)）
- ① 未改造カーネル上での LKM 検証: `hello_lynx.ko`・`lynx_dev.ko` の読み込み・`/dev/lynx_demo` 読み書き・`dmesg`・`rmmod` すべて成功（[evidence/stage3_lkm_stock_kernel.txt](evidence/stage3_lkm_stock_kernel.txt)）
- ② 自作カーネル `fastboot boot` 一時起動: **フラッシュなし**（`0.419s` 送信 → `32s` で起動）、ベンダーモジュール全読込、両 LKM 動作確認、`adb reboot` で元の LineageOS カーネルへ自動復帰（[evidence/stage3_custom_kernel.txt](evidence/stage3_custom_kernel.txt)）

## 段階4・5に向けた重要な発見
1. **Pixel 7a (`lynx`) の ABL は署名なし Header v4 `boot.img` の `fastboot boot`（RAM 一時起動）を受理する！** 段階4（素の Linux）も段階5（ベアメタル）も、まずフラッシュせず RAM 上で安全にテストできる。
2. 液晶パネルは **`samsung,s6e3fc5`**（`panel@3`, `1080x2400x60`）、表示コントローラは **`drmdecon@1C242000`** / **`drmdsim@1C2C0000`**。
3. タッチドライバは `goodix_brl_touch`（および `focal_touch` モジュールが存在）。
4. `reserved-memory` に `cont_splash_mem` ノードは無く、`abl@f8800000`（16 MB）などが予約されている（段階4・5で実際のフレームバッファ位置を調査する）。
5. 元の LineageOS `boot_a.img` の `sig_size=0`、`ramdisk_size=0`、カーネルは **`Image.lz4`（legacy frame `02214c18`）**。

## 元に戻す手順
- LKM: `adb shell rmmod lynx_dev` / `rmmod hello_lynx`
- 自作カーネル（一時起動）: 通常の再起動（`adb reboot`）だけで元に戻る
- 万一フラッシュした場合: `fastboot flash boot_a stage3-kernel-module/backup/boot_a.img && fastboot reboot`（`bootloader` は触らない・再ロックしない）
