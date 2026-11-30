#!/usr/bin/env bash
# Verify the Ubuntu image while it is still a raw ext4 file. No device access.
set -euo pipefail
IMAGE=${1:?image path required}
REPORT=${2:?report path required}

[ -f "$IMAGE" ] || { echo "Missing image: $IMAGE" >&2; exit 1; }
os_release=$(debugfs -R 'cat /etc/os-release' "$IMAGE" 2>/dev/null || true)
if ! printf '%s\n' "$os_release" | grep -Eq '^VERSION_ID="?24\.04([".\-]|$)'; then
    # Ubuntu commonly symlinks /etc/os-release to /usr/lib/os-release.
    os_release=$(debugfs -R 'cat /usr/lib/os-release' "$IMAGE" 2>/dev/null || true)
fi
printf '%s\n' "$os_release" | grep -Eq '^VERSION_ID="?24\.04([".\-]|$)' || {
    printf 'The image does not identify as Ubuntu 24.04. Found:\n%s\n' "$os_release" >&2
    exit 1
}
# Port files the phone needs at boot (overlay/system must land in the rootfs itself).
for f in /usr/libexec/naomi-force-adb /usr/lib/systemd/system/force-adb.service.d/90-naomi-retry.conf; do
    debugfs -R "stat $f" "$IMAGE" 2>/dev/null | grep -q '^Inode:' || {
        echo "Missing port file in image: $f" >&2
        exit 1
    }
done
e2fsck -fn "$IMAGE" > "${REPORT}.fsck" 2>&1 || {
    cat "${REPORT}.fsck" >&2
    exit 1
}
{
    printf 'Image: %s\n' "$(basename "$IMAGE")"
    printf 'Bytes: %s\n' "$(stat -c %s "$IMAGE")"
    printf 'SHA-256: %s\n' "$(sha256sum "$IMAGE" | cut -d ' ' -f 1)"
    printf '\n/etc/os-release:\n%s\n\n' "$os_release"
    printf 'Ext4 check:\n'
    tail -n 6 "${REPORT}.fsck"
} > "$REPORT"
rm -f "${REPORT}.fsck"
cat "$REPORT"
