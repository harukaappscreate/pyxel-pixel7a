#!/usr/bin/env python3
"""Verify Stage 4 Slot B packed boot images before any flash operation."""
import pathlib
import struct
import sys

STOCK_MAX_ROLLBACK = 1788220800
OUT = pathlib.Path(__file__).resolve().parent / "out"

expected_sizes = {
    "boot_b.img": 67108864,
    "init_boot_b.img": 8388608,
}

ok = True
for name in ["boot_b.img", "init_boot_b.img", "dtbo_b.img", "vendor_boot_b.img", "vendor_kernel_boot_b.img"]:
    p = OUT / name
    if not p.exists() or p.stat().st_size == 0:
        print(f"FAIL: missing or empty {p}")
        ok = False
        continue
    b = p.read_bytes()
    magic = b[:8]
    print(f"{name}: size={len(b)} magic={magic!r}")
    if name in expected_sizes:
        if len(b) != expected_sizes[name]:
            print(f"  FAIL: expected size {expected_sizes[name]}")
            ok = False
        ftr = b[-64:]
        if ftr[:4] != b"AVBf":
            print(f"  FAIL: missing AVBf footer!")
            ok = False
        else:
            orig_sz, vb_off, vb_sz = struct.unpack(">QQQ", ftr[12:36])
            vb = b[vb_off : vb_off + vb_sz]
            if vb[:4] != b"AVB0":
                print(f"  FAIL: invalid AVB0 vbmeta block")
                ok = False
            else:
                rb_idx = struct.unpack(">Q", vb[112:120])[0]
                print(f"  AVBf OK: orig_sz={orig_sz} rollback_index={rb_idx} (max allowed {STOCK_MAX_ROLLBACK})")
                if rb_idx > STOCK_MAX_ROLLBACK:
                    print(f"  FAIL: rollback_index exceeds stock!")
                    ok = False
    elif name.startswith("vendor_"):
        if magic != b"VNDRBOOT":
            print(f"  FAIL: expected VNDRBOOT magic")
            ok = False
    elif name == "dtbo_b.img":
        if b[:4] != b"\xd7\xb7\xab\x1e":
            print(f"  FAIL: expected DTBO magic d7b7ab1e, got {b[:4].hex()}")
            ok = False

sys.exit(0 if ok else 1)
