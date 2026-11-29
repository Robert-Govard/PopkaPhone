#!/usr/bin/env bash
# Build the candidate on x86_64 Linux. Never flashes the device.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
WORK=${SWEET_BUILD_WORK:-$ROOT/downloads/sweet/build-24.04}

[ "$(uname -s)" = Linux ] && [ "$(uname -m)" = x86_64 ] || {
    echo 'The Halium toolchain requires x86_64 Linux for this build.' >&2
    exit 1
}
PHASE=${1:-all}
case "$PHASE" in all|device|rootfs) ;; *) echo 'Usage: build.sh [all|device|rootfs]' >&2; exit 2;; esac
"$HERE/prepare.sh"
TOOLS=${HALIUM_TOOLS_DIR:-$WORK/tools}
STAGE=$WORK/stage
OUT=$WORK/out
mkdir -p "$OUT"
cd "$STAGE"
if [ "$PHASE" = all ] || [ "$PHASE" = device ]; then
    "$TOOLS/build.sh" -b "$WORK/workdir" -o "$OUT"
fi
if [ "$PHASE" = all ] || [ "$PHASE" = rootfs ]; then
    [ -f "$OUT/device_sweet.tar.xz" ] || {
        echo 'Missing device_sweet.tar.xz; build the device phase first.' >&2
        exit 1
    }
    "$TOOLS/prepare-fake-ota.sh" "$OUT/device_sweet.tar.xz" "$WORK/ota"
    "$TOOLS/system-image-from-ota.sh" "$WORK/ota/ubuntu_command" "$OUT"
    mv "$OUT/rootfs.img" "$OUT/ubuntu.img"
    "$HERE/verify-rootfs.sh" "$OUT/ubuntu.img" "$OUT/VERIFICATION.txt"
    zstd -T0 -12 --rm "$OUT/ubuntu.img"
    # system.img is a sparse duplicate; it can be regenerated from ubuntu.img.
    rm -f "$OUT/system.img"
fi
cd "$OUT"
find . -maxdepth 1 -type f \( -name '*.img' -o -name '*.img.zst' -o -name 'device_sweet.tar.xz' \) \
    -print0 | sort -z | xargs -0 -r sha256sum > SHA256SUMS
echo "Candidate artifacts: $OUT"
