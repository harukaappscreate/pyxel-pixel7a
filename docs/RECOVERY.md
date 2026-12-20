# Recovery Guide（元に戻す手順）

## 守る安全ルール
1. **`bootloader` パーティションを書き換えない。**
2. **自作・改造イメージが入った状態で `fastboot flashing lock`（再ロック）を実行しない。**
3. **電圧、クロック、温度制限、充電制御には触らない。**
4. 各段階へ進む前に、元に戻す手順をこのファイルに記録し、可能な範囲で動作確認してから進む。
5. 危険がある操作は、実行前に必ず内容・リスク・復旧方法を確認する。

---

## 現在の実機ベースライン（2026-12-20 取得）

`adb shell getprop` / `uname -a`（読み取り専用）で確認した値：

| 項目 | 値 |
|---|---|
| `ro.product.model` | `Pixel 7a` |
| `ro.product.device` | `lynx` |
| `ro.build.display.id` | `BP4A.251205.006` |
| `ro.build.fingerprint` | `google/lynx/lynx:16/BP4A.260205.001/14624666:user/release-keys` |
| `ro.lineage.version` | `23.2-20261009-NIGHTLY-lynx` |
| `ro.lineage.build.version` | `23.2` |
| `ro.build.version.release` | `16` |
| `ro.build.version.security_patch` | `2026-09-01` |
| `ro.boot.slot_suffix` | `_a` |
| `ro.boot.bootloader` | `lynx-16.4-14097579` |
| `ro.boot.verifiedbootstate` | `orange`（ブートローダー解除済み） |
| `uname -a` | `Linux localhost 6.1.145-android14-11-gedaaac4d5c85-ab16017558 #1 SMP PREEMPT Tue Aug  4 16:45:08 UTC 2026 aarch64 Toybox` |

※ シリアル番号はここには記載せず、手元でのみ管理。

---

## 段階1（Android アプリ / Kotlin）の元に戻す手順

ユーザー空間のデバッグ APK を入れるだけで、OS・パーティション・カーネルは変更しない。

```bash
adb uninstall dev.haruka.pixel7a.pyxel.stage1
```

または端末の「設定 → アプリ → Pyxel Stage 1 → アンインストール」。

---

## 段階2（NDK + Pyxel v3.0.8 Rust コア）の元に戻す手順

ユーザー空間のデバッグ APK を入れるだけで、OS・パーティション・カーネルは変更しない。

```bash
adb uninstall dev.haruka.pixel7a.pyxel.stage2
```

---

## 段階3（root / カーネルモジュール）のバックアップと復旧手順

### 現行パーティションバックアップ（正確なバイト一致・2026-12-20 `adb root` で吸出し済み）
LineageOS 公式配信は `24.0` のみに進んでいるため、稼働中の `23.2-20261009-NIGHTLY-lynx` の **Slot A（稼働中）と Slot B（段階4用退避）** を `status=none` で厳密バイト一致バックアップ済み。

#### Slot A（[SHA256SUMS.txt](../stage3-kernel-module/backup/SHA256SUMS.txt)）
| ファイル | サイズ | SHA-256 |
|---|---|---|
| `stage3-kernel-module/backup/boot_a.img` | 67,108,864 B | `7546b2dcdc5c3a125384bb58f8010e854d2cd4ad37d8aed5a44b12df627a573a` |
| `stage3-kernel-module/backup/dtbo_a.img` | 16,777,216 B | `823b46a2aeaa7a05701efcd08fc7641b703a5208526d75e5072b2e1e84bb2f19` |
| `stage3-kernel-module/backup/init_boot_a.img` | 8,388,608 B | `d09192a2495bdd32608bec6d0af71013a7598b0e34355d95c3151f486d3471ae` |
| `stage3-kernel-module/backup/vbmeta_a.img` | 65,536 B | `8674a7daed828b62ee62ad6dcb5f5c48adea0a590c609adf2877da86abad458f` |
| `stage3-kernel-module/backup/vendor_boot_a.img` | 67,108,864 B | `101f53f684dd8763a41f99c753c2046795b54d8bd0b48377ff1cc4c7aacac142` |
| `stage3-kernel-module/backup/vendor_kernel_boot_a.img` | 67,108,864 B | `33e1ffc94d9d87e4d6953602066e18b8344fb012df5cb2ceec55635dd8f04c58` |

#### Slot B 退避（[SHA256SUMS.txt](../stage4-linux/backup_slot_b/SHA256SUMS.txt)）
| ファイル | サイズ | SHA-256 |
|---|---|---|
| `stage4-linux/backup_slot_b/boot_b.img` | 67,108,864 B | `7b474d0a695b154fba063d3ec5b696fcbb1ef66c0a7231affa1def23a73338e1` |
| `stage4-linux/backup_slot_b/dtbo_b.img` | 16,777,216 B | `6b8f3fa128d222a3b477d8ba6ffa3363e04038072aff3f57800b4fc8e0e81ee9` |
| `stage4-linux/backup_slot_b/init_boot_b.img` | 8,388,608 B | `a2cdbc18a722e4e799c5099328936a446daa22deedf282e97848a6ddfbadab06` |
| `stage4-linux/backup_slot_b/vbmeta_b.img` | 65,536 B | `7f6e6b532b80147dfc7ce719f340c15c6569e1746c9c80a2e57a8f733ea17be6` |
| `stage4-linux/backup_slot_b/vendor_boot_b.img` | 67,108,864 B | `0c6e28618fe65eff184c56ae5f062e1f03a348123ec55ac8cd8fe35f0f586f20` |
| `stage4-linux/backup_slot_b/vendor_kernel_boot_b.img` | 67,108,864 B | `6929defdbc2a990f714a490aca619e09a852441ad4ead08191bce9d039c5abd2` |

- LKM のみの戻し方: `adb shell rmmod hello_lynx` / `rmmod lynx_dev`（または再起動）
- 自作 `boot` を書き込んだ場合の戻し方（**`bootloader` は触らない・再ロックしない**）:
  ```bash
  fastboot flash boot_a stage3-kernel-module/backup/boot_a.img
  fastboot reboot
  ```

---

## 段階4（素の Linux / Slot B）の元に戻す手順

段階4は **Slot B の 5 パーティションのみ** を使用し、**Slot A（LineageOS）と `userdata` には触れない**（カーネル側でも UFS ドライバを無効化）。

1. 電源オフ（または強制再起動）→ **音量下 + 電源長押し** で Fastboot モードへ起動。
2. **`bootloader` には触れず**、アクティブスロットを Slot A に戻して再起動：
   ```bash
   fastboot --set-active=a
   fastboot reboot
   ```
3. Slot B 自体も元に戻したい場合：
   ```bash
   fastboot flash boot_b stage4-linux/backup_slot_b/boot_b.img
   fastboot flash init_boot_b stage4-linux/backup_slot_b/init_boot_b.img
   fastboot flash dtbo_b stage4-linux/backup_slot_b/dtbo_b.img
   fastboot flash vendor_boot_b stage4-linux/backup_slot_b/vendor_boot_b.img
   fastboot flash vendor_kernel_boot_b stage4-linux/backup_slot_b/vendor_kernel_boot_b.img
   ```

---

## 段階5（OS なし / ベアメタル Pyxel）の元に戻す手順

- **② 一時起動テスト（`fastboot boot boot_baremetal.img`）のみの場合**：
  フラッシュなし。電源ボタン長押し（またはリセット）だけで直前の起動状態へ自動復帰。
- **③ Slot B `boot_b` 書き込み後（電源 ON 直接起動）の場合**：
  **Slot A（LineageOS）と `userdata` は無傷、`bootloader` も未変更。**
  音量下 + 電源長押しで Fastboot に入り、以下を実行：
  ```bash
  fastboot --set-active=a
  fastboot reboot
  ```
  Slot B を段階4（素の Linux）に戻す場合：`fastboot flash boot_b stage4-linux/out/boot_b.img`
  Slot B を工場/初期退避に戻す場合：`fastboot flash boot_b stage4-linux/backup_slot_b/boot_b.img`

---

## 段階3〜5 に備えた復旧手順（OS・ブート領域）

段階3へ進む前に、`23.2-20261009-NIGHTLY-lynx`（または同じ系統の公式 LineageOS `lynx` ビルド）の配布イメージ一式を手元に保管しておくこと。

- `boot.img`
- `dtbo.img`
- `vendor_kernel_boot.img`
- `vendor_boot.img`
- `lineage-23.2-20261009-NIGHTLY-lynx-signed.zip`（または対応する `lineage-*.zip`）

### A. LineageOS への書き戻し（標準の復旧手順）
1. 端末を電源オフにし、**音量下 + 電源長押し** で Fastboot モードに入る。
2. **`bootloader` には触れず**、ブート関連パーティションのみを書き戻す：
   ```bash
   fastboot flash boot boot.img
   fastboot flash dtbo dtbo.img
   fastboot flash vendor_kernel_boot vendor_kernel_boot.img
   fastboot flash vendor_boot vendor_boot.img
   ```
3. `boot` 等のみが原因なら `fastboot reboot` で起動を確認する。
4. システム全体まで戻す場合は Fastboot メニューから **Recovery mode** を選び、Lineage Recovery の `Apply update → Apply from ADB` で以下を実行：
   ```bash
   adb sideload lineage-23.2-20261009-NIGHTLY-lynx-signed.zip
   ```

### B. Google 公式ファクトリーイメージへの書き戻し（最終手段）
> [!CAUTION]
> Google 公式ファクトリーイメージ（`lynx`）同梱の `flash-all.sh` は **デフォルトで `fastboot flash bootloader ...` を実行します**。
> 安全ルール1（「`bootloader` を書き換えない」）を守るため、`flash-all.sh` を無改造で実行しないこと。
> 書き戻しが必要になった場合は、現在の `bootloader`（`lynx-16.4-14097579`）との互換性を確認した上で、**事前にユーザー確認を取ってから** `bootloader` 更新を除いたコマンド（または承認済みの復旧手順）で実行すること。
> ブラウザ版 Android Flash Tool (`https://flash.android.com`) も同様に bootloader 更新を伴う場合があるため、事前確認なしに使用しないこと。
