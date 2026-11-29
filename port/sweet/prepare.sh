#!/usr/bin/env bash
# Stage a reproducible sweet/Halium 11 port candidate. No phone commands.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
WORK=${SWEET_BUILD_WORK:-$ROOT/downloads/sweet/build-24.04}
UPSTREAM_SHA=f3334d5c4fe6fad51e8559d81b7f75cc88ac42ee
TOOLS_SHA=d1df556bd7ee4ba2c16eb4bb8e7d029b14833e60
mkdir -p "$WORK"

clone_at() {
    local url=$1 branch=$2 path=$3 expected=$4
    if [ ! -d "$path/.git" ]; then
        git clone --depth 1 --branch "$branch" "$url" "$path"
    fi
    local actual
    actual=$(git -C "$path" rev-parse HEAD)
    [ "$actual" = "$expected" ] || {
        echo "Unexpected revision in $path: $actual (expected $expected)" >&2
        exit 1
    }
}

clone_at https://gitlab.com/ubports-sweet/xiaomi-sweet.git halium-11.0 \
    "${SWEET_SOURCE_DIR:-$WORK/upstream}" "$UPSTREAM_SHA"
clone_at https://gitlab.com/ubports/porting/community-ports/halium-generic-adaptation-build-tools.git main \
    "${HALIUM_TOOLS_DIR:-$WORK/tools}" "$TOOLS_SHA"

SOURCE=${SWEET_SOURCE_DIR:-$WORK/upstream}
STAGE=$WORK/stage
mkdir -p "$STAGE"
cp "$SOURCE/deviceinfo" "$STAGE/deviceinfo"
cat >> "$STAGE/deviceinfo" <<'EOF'

# PopkaPhone candidate overrides for Ubuntu Touch 24.04.
deviceinfo_halium_version="11"
deviceinfo_ubuntu_touch_release="24.04-2.x"
deviceinfo_kernel_cmdline="${deviceinfo_kernel_cmdline} systempart=/dev/mapper/system"
deviceinfo_use_overlaystore="true"
deviceinfo_has_recovery_partition="true"
deviceinfo_use_unified_recovery="true"
EOF
cp "$SOURCE/xiaomi-sweet.dtb" "$STAGE/xiaomi-sweet.dtb"
cp "$SOURCE/dtbo.img" "$STAGE/dtbo.img"
rm -rf "$STAGE/overlay"
cp -R "$SOURCE/overlay" "$STAGE/overlay"
cp -R "$HERE/overlay/." "$STAGE/overlay/"
printf 'sweet source: %s\nadaptation tools: %s\nrelease: 24.04-2.x\n' \
    "$UPSTREAM_SHA" "$TOOLS_SHA" > "$STAGE/SOURCES.txt"
echo "Prepared: $STAGE"
