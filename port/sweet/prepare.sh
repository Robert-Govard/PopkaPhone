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
deviceinfo_has_recovery_partition="true"
deviceinfo_use_unified_recovery="true"
EOF
cp "$SOURCE/xiaomi-sweet.dtb" "$STAGE/xiaomi-sweet.dtb"
cp "$SOURCE/dtbo.img" "$STAGE/dtbo.img"
rm -rf "$STAGE/overlay"
cp -R "$SOURCE/overlay" "$STAGE/overlay"
cp -R "$HERE/overlay/." "$STAGE/overlay/"

# No deviceinfo_use_overlaystore: in that mode every overlay file lands under
# /opt/halium-overlay and can only replace existing files, so new port files
# (udev rules, deviceinfo yaml) were silently dropped on the phone.
#
# The upstream port splits its Android vendor overrides between
# /opt/halium-overlay/vendor and /usr/share/halium-overlay/vendor. The 24.04
# mount-halium-overlay uses only the first directory it finds, and the tarball
# builder refuses both. Merge them into /opt/halium-overlay/vendor. Its
# init.qcom.usb.rc override is required: the stock vendor script reconfigures
# the USB gadget and hard-resets the phone ~10 s after the container starts.
SYS=$STAGE/overlay/system
if [ -d "$SYS/usr/share/halium-overlay" ]; then
    mkdir -p "$SYS/opt/halium-overlay"
    cp -R "$SYS/usr/share/halium-overlay/." "$SYS/opt/halium-overlay/"
    rm -rf "$SYS/usr/share/halium-overlay"
fi
[ -f "$SYS/opt/halium-overlay/vendor/etc/init/hw/init.qcom.usb.rc" ] || {
    echo 'Missing init.qcom.usb.rc override; the phone would reset on boot.' >&2
    exit 1
}

# The upstream audio policy has a route to "usb_surround_sound", a mixPort it
# never declares. Android skips such a route, but pulseaudio-modules-droid-30
# dereferences the missing port in pa_droid_profile_set_default_new and
# PulseAudio crashes on every start, leaving the phone without sound.
APC=$SYS/opt/halium-overlay/vendor/etc/audio_policy_configuration.xml
[ -f "$APC" ] || { echo "Missing $APC" >&2; exit 1; }
perl -0pi -e 's/[ \t]*<route\b[^>]*\bsink="usb_surround_sound"[^>]*\/>\n?//g' "$APC"
if grep -q 'usb_surround_sound' "$APC"; then
    echo 'Could not drop the usb_surround_sound route; PulseAudio would crash.' >&2
    exit 1
fi
# The same file leaves the built-in microphones out of "primary input", the
# only input PulseAudio records from, so recording got silence. The stock
# vendor policy lists them there; put them back.
perl -0pi -e 's/(<route\b[^>]*\bsink="primary input"[^>]*\bsources=")(?!Built-In Mic)/${1}Built-In Mic,Built-In Back Mic,/g' "$APC"
if ! perl -0ne 'exit(/<route\b[^>]*\bsink="primary input"[^>]*\bsources="Built-In Mic,/ ? 0 : 1)' "$APC"; then
    echo 'Could not add the built-in microphones to primary input.' >&2
    exit 1
fi
printf 'sweet source: %s\nadaptation tools: %s\nrelease: 24.04-2.x\n' \
    "$UPSTREAM_SHA" "$TOOLS_SHA" > "$STAGE/SOURCES.txt"
echo "Prepared: $STAGE"
