#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NDK_DIR="${ANDROID_NDK_HOME:-/opt/homebrew/share/android-ndk}"
LLVM_BIN="$(echo "$NDK_DIR"/toolchains/llvm/prebuilt/*/bin)"

if [[ ! -x "$LLVM_BIN/aarch64-linux-android33-clang" ]]; then
  echo "ERROR: NDK compiler not found under $NDK_DIR" >&2
  exit 1
fi

export CC_aarch64_linux_android="$LLVM_BIN/aarch64-linux-android33-clang"
export AR_aarch64_linux_android="$LLVM_BIN/llvm-ar"
export CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$LLVM_BIN/aarch64-linux-android33-clang"
export RUSTFLAGS="-C link-arg=-Wl,-z,max-page-size=16384"

echo "Building pyxel_android_stage2 for aarch64-linux-android..."
cargo build --release --target aarch64-linux-android \
  --manifest-path "$SCRIPT_DIR/rust/Cargo.toml"

SO_SRC="$SCRIPT_DIR/rust/target/aarch64-linux-android/release/libpyxel_android_stage2.so"
SO_DST="$SCRIPT_DIR/app/src/main/jniLibs/arm64-v8a/libpyxel_stage2.so"

mkdir -p "$(dirname "$SO_DST")"
cp "$SO_SRC" "$SO_DST"

echo "Checking exported JNI symbols..."
"$LLVM_BIN/llvm-nm" -D "$SO_DST" | grep "Java_dev_haruka_pixel7a_pyxel_stage2_NativeBridge_"
ls -lh "$SO_DST"
