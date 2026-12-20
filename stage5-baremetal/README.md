# Stage 5: OS なしで Pyxel 風のゲームを起動する（ベアメタル）

Android も Linux も通らずに、Pixel 7a（`lynx` / Tensor G2 `gs201`）のブートローダー（ABL）から直接 ARM64 `#![no_std]` のプログラムを起動し、画面表示・GPIO 物理ボタン操作・30 FPS 描画まで確認した最終段階。

> Pyxel 本体（`third_party/pyxel-core`）はここでは使っていません。Pyxel v3.0.8 から写したのは 16 色のパレット（`DEFAULT_COLORS`）と 4×6 のフォント（`FONT_DATA`）だけで、`cls`・`pset`・`rect`・`elli`・`tri`・`text` などの描画は [src/pyxel_nostd.rs](src/pyxel_nostd.rs) に自作しています。

## 成果物サイズ（`out/`）
- `Image`（生 ARM64 ベアメタル実行体）: **55,000 B（54 KB）**（`0xa0000000..0xa0030000`、`total span = 192 KiB`）
- `Image.lz4`（レガシー LZ4 圧縮）: **25,543 B（25 KB）**
- `boot_baremetal.img`（Header v4・署名なし、`fastboot boot` 一時起動用）: **32,768 B（32 KB）**
- `boot_b_baremetal.img`（Header v4・AVB RSA4096 フッター付き、Slot B 直接起動用）: **67,108,864 B（64 MB）**（`rollback_index=1783209600` ≤ 現行 `1788220800`）

## 検証済みハードウェアマップ（安全に利用したもののみ）
| 項目 | アドレス / レジスタ | 用途 |
|---|---|---|
| フレームバッファ | `0xfac00000`（`1080×2400` ARGB, `stride=4320`） | Write-Combining 連続行転送で `1440×1080`（9 倍整数スケール）描画 |
| DECON0 更新トリガ | `0x1c240030` ← `0x3061` | コマンドモード OLED の連続リフレッシュ有効化（段階4で実機特定） |
| クラスタウォッチドッグ | `0x10060000` / `0x10070000` | 起動直後に `~0x25` で停止（約 60 秒リセット回避） |
| GPIO 物理ボタン（読み取り専用） | `0x180d00e4`（`gpa10`: bit 0=電源, bit 1=音量下）<br>`0x180e0044`（`gpa8`: bit 5=音量上） | 音量下＝左、音量上＝右、電源＝ジャンプ（Active Low） |
| タイマー | `CNTPCT_EL0` / `CNTFRQ_EL0` | ARM Generic Timer による 30 FPS 制御・FPS 計測 |

## 安全設計
- **UFS ドライバなし**（ストレージを読み書きしない → Slot A LineageOS / `userdata` / `efs` には書き込まない）
- **PMIC・電圧・クロック・充電・温度制限には触れない**
- **`bootloader` パーティション未変更・再ロックなし**
- 書き込み対象は **Slot B の `boot_b` のみ**

## デバッグで判明した重要ポイント（v1 → v2）
初回の `fastboot boot`（v1）は Google ロゴで停止。逆アセンブルと `dmesg` から原因を特定し v2 で解決：
1. **D-cache 無効化（`dc civac`）**: リロケート先・BSS・ページテーブル・スタックを MMU 有効化前にクリーン＆無効化し、ABL の古いキャッシュライン混入を排除。
2. **未使用アロケータの排除**: `linked_list_allocator::LockedHeap` の `ldaxrb`/`stxrb` スピンロックが画面初期化前に走っていた問題を削除（`ldaxr`/`stxr` ゼロを確認）。
3. **VHE 対応 EL2 → EL1 切替**: `SCTLR_EL2` リセット、`HCR_EL2` 後の `isb`、`CPTR_EL2=0x33ff`、`MDCR_EL2`/`HSTR_EL2`/`VTTBR_EL2=0`、`VBAR_EL2`/`VBAR_EL1` 設定を追加。
4. **Linux `"MZ"` ヘッダ互換**: `0x00` に `0xfa405a4d`（段階3/4 と同一）を配置。
5. **視覚チェックポイント & 例外トラップ**: 上部 5 色帯（赤→橙→黄→緑→水色）と 2KB 整列 `_vectors` の下部ピンク例外帯、`dsb st` による WC ストア確定を追加。

## 実機検証結果（Pixel 7a）
証拠ログ:
- v1 初回 RAM 起動: [evidence/stage5_fastboot_boot.txt](evidence/stage5_fastboot_boot.txt)（Google ロゴ停止・記録保存）
- v2 修正版 RAM 起動: [evidence/stage5_fastboot_boot_v2.txt](evidence/stage5_fastboot_boot_v2.txt)（**0.039 秒**で起動成功）
- ③ Slot B `boot_b` 書き込み＆再起動: [evidence/stage5_flash_boot_b.txt](evidence/stage5_flash_boot_b.txt)（**1.662 秒**で書き込み成功）

実機確認内容:
- 画面下部テレメトリ: **`NO OS EL2 T:3061 30FPS ...`**（EL2 起動・DECON0 連続更新・**30 FPS 安定**、段階4のフレーム落ち解消）
- 操作: **音量下＝左 / 音量上＝右 / 電源＝ジャンプ** でゲーム動作確認
- 安定性: **108 秒以上** 連続稼働（ウォッチドッグ停止を確認）
- 意図的な制限: タッチ（SPI/PMIC 依存）と音声（AoC 独自 FW 依存）は安全ルール・最小構成のため未対応

## 元に戻す手順
```bash
# 電源 + 音量下を 15〜30 秒長押し → 暗転したら電源だけ離し Fastboot へ入った後:

# 1. Slot A（LineageOS 23.2）に戻す:
fastboot --set-active=a
fastboot reboot

# 2. Slot B を段階4（素の Linux）に戻す:
fastboot flash boot_b stage4-linux/out/boot_b.img

# 3. Slot B を初期退避イメージに戻す:
fastboot flash boot_b stage4-linux/backup_slot_b/boot_b.img
```

## ライセンス・出典
- `src/pyxel_nostd.rs` の `DEFAULT_COLORS`・`FONT_DATA` は [kitao/pyxel](https://github.com/kitao/pyxel) v3.0.8（`third_party/pyxel-core/src/settings.rs`）より流用（**MIT**, `third_party/pyxel-core/LICENSE` 保持）。
- 数値計算クレート: `libm` (`0.2`, **MIT OR Apache-2.0**)。
- 上記以外は自作（MIT）。詳細は [docs/SOURCES_AND_LICENSES.md](../docs/SOURCES_AND_LICENSES.md) を参照。
