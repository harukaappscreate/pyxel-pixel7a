#!/usr/bin/env python3
"""
Pack a custom Android Boot Image Header v4 (boot_custom.img) using metadata
copied from the backed-up stock boot_a.img and a newly built Image.lz4.

Does NOT flash anything. Never touches bootloader partitions.
"""
import argparse
import pathlib
import struct
import sys

BOOT_MAGIC = b"ANDROID!"
PAGE_SIZE = 4096


def align_up(n: int, align: int) -> int:
    return (n + align - 1) // align * align


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--stock", required=True, help="Path to backed-up stock boot_a.img")
    ap.add_argument("--kernel", required=True, help="Path to built Image.lz4")
    ap.add_argument("--out", required=True, help="Output boot_custom.img path")
    args = ap.parse_args()

    stock = pathlib.Path(args.stock).read_bytes()
    kernel = pathlib.Path(args.kernel).read_bytes()

    if len(stock) < PAGE_SIZE or stock[:8] != BOOT_MAGIC:
        print("ERROR: stock boot image does not start with ANDROID!", file=sys.stderr)
        return 1

    orig_ksize, orig_rsize, os_version, header_size = struct.unpack("<4I", stock[8:24])
    header_version = struct.unpack("<I", stock[40:44])[0]
    cmdline = stock[44 : 44 + 1536]

    if header_version != 4 or orig_rsize != 0:
        print(
            f"ERROR: unexpected header_version={header_version} or ramdisk_size={orig_rsize}",
            file=sys.stderr,
        )
        return 1

    orig_kmagic = stock[PAGE_SIZE : PAGE_SIZE + 4]
    new_kmagic = kernel[:4]
    print(f"Stock kernel: size={orig_ksize} magic={orig_kmagic.hex()}")
    print(f"New kernel:   size={len(kernel)} magic={new_kmagic.hex()}")
    if orig_kmagic != new_kmagic:
        print("WARNING: kernel compression magic differs from stock!", file=sys.stderr)

    # Header v4 (1584 bytes, padded to 4096-byte page). signature_size = 0 (unlocked bootloader).
    hdr = bytearray(PAGE_SIZE)
    hdr[0:8] = BOOT_MAGIC
    struct.pack_into("<4I", hdr, 8, len(kernel), 0, os_version, header_size)
    struct.pack_into("<4I", hdr, 24, 0, 0, 0, 0)
    struct.pack_into("<I", hdr, 40, 4)
    hdr[44 : 44 + 1536] = cmdline
    struct.pack_into("<I", hdr, 1580, 0)

    k_padded = kernel + b"\x00" * (align_up(len(kernel), PAGE_SIZE) - len(kernel))
    out_bytes = bytes(hdr) + k_padded

    out_path = pathlib.Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(out_bytes)
    print(f"Wrote {out_path} ({len(out_bytes)} bytes, header_version=4, sig_size=0)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
