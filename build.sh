#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

# Auto-detect NUGGET_DIR if not set
if [ -z "${NUGGET_DIR:-}" ]; then
    for cand in "../!nugget/main" "../nugget/main" "../nugget" "../../nugget/main"; do
        if [ -f "$cand/innilib/include/innilib.h" ]; then
            NUGGET_DIR="$cand"
            break
        fi
    done
fi

if [ -z "${NUGGET_DIR:-}" ] || [ ! -f "$NUGGET_DIR/innilib/include/innilib.h" ]; then
    echo "Error: Could not find Nugget (innilib). Set NUGGET_DIR=/path/to/nugget/main" >&2
    exit 1
fi

FFMPEG_DIR="${FFMPEG_DIR:-third_party/ffmpeg_arm_static}"
if [ ! -f "$FFMPEG_DIR/lib/libavcodec.a" ]; then
    echo "Error: Could not find static ARM FFmpeg in $FFMPEG_DIR. Set FFMPEG_DIR=/path/to/ffmpeg_arm_static" >&2
    exit 1
fi

if ! command -v "${CROSS_COMPILE:-arm-linux-gnueabihf-}gcc" >/dev/null 2>&1; then
    echo "Error: Cross-compiler ${CROSS_COMPILE:-arm-linux-gnueabihf-}gcc not found." >&2
    echo "Install on Ubuntu/Debian: sudo apt install gcc-arm-linux-gnueabihf" >&2
    exit 1
fi

echo "Building pear (NUGGET_DIR=$NUGGET_DIR, FFMPEG_DIR=$FFMPEG_DIR)..."
make -j"$(nproc)" NUGGET_DIR="$NUGGET_DIR" FFMPEG_DIR="$FFMPEG_DIR" "$@"
echo "Done: build/pear"
