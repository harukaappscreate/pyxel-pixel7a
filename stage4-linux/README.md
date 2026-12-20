# Stage 4: Android を素の Linux に置き換える

Android を一切通らずに、メインライン Linux（**`omamobile/linux-omamobile` v7.3-rc6**）＋最小 BusyBox initramfs（1.7 MB）を Pixel 7a（`lynx`）の **Slot B** から直接起動し、**段階2と無改造の `third_party/pyxel-core` v3.0.8** を `/dev/fb0`（`simpledrm`）＋Goodix `GT9895` タッチ＆GPIO 物理ボタンで動かした段階。

## 構成
- `backup_slot_b/` — Slot B 元パーティション退避（6 個、`SHA256SUMS.txt` 付き）
- `pyxel-linux/` — 段階2 と同じ `pyxel-core` v3.0.8（ポート用パッチ適用済み）をそのまま再利用した静的 ARM64 バイナリ（1.1 MB、`aarch64-unknown-linux-musl`）
  - `c/port_linux.c` — `/dev/fb0`（`1080x2400` 32bpp 90°回転・9倍整数スケール）＋ `/dev/input/event*`（マルチタッチ＋音量/電源ボタン）
  - `src/main.rs` — ジャンプ＆コインゲーム
- `initramfs/init` — Android なし最小 `/init`（DECON0 `TRIG_CON` `0x1c240030=0x3061`、USB NCM+ACM シリアルシェル、`pyxel-linux` 起動）
- `verify_images.py` — 書き込み前のサイズ・マジック・AVB `rollback_index` 検証
- `out/` — Slot B 5 イメージ（`boot_b`, `init_boot_b`, `dtbo_b`, `vendor_boot_b`, `vendor_kernel_boot_b`）、`Image.lz4`、`initramfs.cpio.lz4`、`pyxel-linux`

※ 公開版に入っているのは `SHA256SUMS.txt` とソース・テキストです。イメージ（`*.img`）と `out/` は含めていません（[トップの README](../README.md) 参照）。

## 安全設計
- **UFS ドライバ無効**（`/dev/sd*` が存在しないことを実機確認済み → Slot A / `userdata` / `efs` には書き込まない）
- **MAX77759 充電・バッテリー・熱制御無効**
- **AVB ロールバック値 `1783209600` ≤ 現行 `1788220800`**
- **`bootloader` パーティション・再ロックには触らない**

## 実機検証結果（Pixel 7a / Slot B）
証拠ログ: [evidence/stage4_linux_boot.txt](evidence/stage4_linux_boot.txt)（USB シリアル `/dev/cu.usbmodemlynx_stage43` から実測）
- カーネル: `Linux (none) 7.3.0-rc6-pyxel-stage4-g03ca262b00fe #1 SMP PREEMPT Sun Dec 20 17:46:02 JST 2026 aarch64 GNU/Linux`
- 画面: `DECON0 TRIG_CON 0x1c240030: 0x00003070 -> 0x00003061` → `/dev/fb0`（`1080x2400 bpp=32 stride=4320 rgb_off=16/8/0`）、起動約 **2.5 秒** で Pyxel 3.0.8 表示
- 入力: `/dev/input/event0`（`gpio-keys`: 音量下/上・電源）、`/dev/input/event1`（`Goodix Berlin Capacitive TouchScreen`, `1079x2399`）ともに実機操作で動作確認
- 制限（正直な記録）:
  - **フレーム落ち**: 毎フレーム 10.3 MB（`1080×2400×4`）のシャドウバッファ全消去＋`memcpy`＋90°ストライド回転を行っているため重い（段階5ではゲーム領域のみ連続行書き込み or 差分描画にする）。
  - **音声なし**: `lynx` の内蔵スピーカーは AoC コプロセッサ＋Google 独自 FW 依存でメインライン未対応のため無音スタブ。

## 元に戻す手順（Slot A LineageOS への復帰）
```bash
# 音量下 + 電源長押しで Fastboot に入った後:
fastboot --set-active=a
fastboot reboot
```

## 段階5（OS なし / ベアメタル）に向けた決定的な知見
1. フレームバッファ物理アドレス: **`0xfac00000`**（`1080×2400`、`a8r8g8b8`、`stride=4320`）。
2. コマンドモード OLED 更新トリガ: DECON0 `TRIG_CON`（**`0x1c240030`**）が `0x3070` のままだと更新が止まっている → **`0x3061`** を 1 回書き込むと画面が連続更新される。
3. クラスタウォッチドッグ: **`0x10060000`** / **`0x10070000`**（`s3c2410-wdt`）はブートローダーが ON のまま渡してくるため、ベアメタル起動直後に必ず停止する必要がある（止めないと約 60 秒で自動リセット）。
4. 段階3で確認済み: Pixel 7a ABL は署名なし Header v4 `boot.img` の **`fastboot boot`（RAM 一時起動）** を受理する → 段階5はまず **フラッシュなし** でテストできる。
