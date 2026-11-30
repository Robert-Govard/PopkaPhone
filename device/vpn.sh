#!/bin/sh
# НаомиФон — VPN на Xray (docs/VPN.md). Xray-core — чужая программа как есть (github.com/XTLS/Xray-core): архив
# linux-arm64 последнего выпуска в ~/naomi/opt/xray (xray, geoip.dat, geosite.dat — базы «российское — напрямую»);
# службу naomi-vpn ставит install-shell.sh, включает и выключает naomid (org.naomi.Phone.Vpn).
#
#   sh vpn.sh install   поставить или обновить до новейшего выпуска (≈ 15 МБ архив)
#   sh vpn.sh status    что стоит и что новейшее
#   sh vpn.sh import    ссылки или подписка — со стандартного ввода (не аргументом: ссылка — секрет) в naomid;
#                       печатает только число добавленных
#
# Проверка: сумма SHA2-256 архива — из файла .dgst того же выпуска; не сошлась — ничего не ставим.
set -eu
DEST=/home/phablet/naomi/opt/xray
DL=/home/phablet/Downloads/xray
ASSET=Xray-linux-arm64-v8a.zip

# новейший выпуск: «тег адрес-архива адрес-dgst»
latest() {
    python3 - "$ASSET" <<'EOF'
import json, sys, urllib.request
asset = sys.argv[1]
rel = json.load(urllib.request.urlopen("https://api.github.com/repos/XTLS/Xray-core/releases/latest", timeout=20))
urls = {a["name"]: a["browser_download_url"] for a in rel["assets"]}
print(rel["tag_name"], urls[asset], urls[asset + ".dgst"])
EOF
}

installed() { cat "$DEST/VERSION" 2>/dev/null || true; }

case "${1:-status}" in
status)
    set -- $(latest)
    have=$(installed)
    if [ -n "$have" ]; then echo "xray $have (новейшая $1)"; else echo "xray не установлен (новейшая $1)"; fi
    ;;
install)
    set -- $(latest)
    tag=$1 zip=$2 dgst=$3
    if [ "$(installed)" = "$tag" ] && [ -x "$DEST/xray" ]; then
        echo "xray $tag уже стоит"
        exit 0
    fi
    mkdir -p "$DL"
    wget -q -O "$DL/$ASSET" "$zip"
    wget -q -O "$DL/$ASSET.dgst" "$dgst"
    want=$(awk -F'= ' '/^SHA2-256=/ { print $2; exit }' "$DL/$ASSET.dgst" | tr -d ' \r')
    got=$(sha256sum "$DL/$ASSET" | cut -d' ' -f1)
    [ -n "$want" ] && [ "$want" = "$got" ] || { echo "сумма архива не сошлась с .dgst — не ставлю" >&2; exit 1; }
    tmp=$(mktemp -d "$DL/unpack.XXXXXX")
    unzip -q -o "$DL/$ASSET" xray geoip.dat geosite.dat -d "$tmp"
    mkdir -p "$DEST"
    for f in xray geoip.dat geosite.dat; do mv -f "$tmp/$f" "$DEST/$f"; done
    rm -rf "$tmp"
    chmod 755 "$DEST/xray"
    echo "$tag" > "$DEST/VERSION"
    echo "xray $tag поставлен: $("$DEST/xray" version | head -1)"
    ;;
import)
    # ссылки — со стандартного ввода, в naomid — вызовом D-Bus из Python (не через аргументы gdbus: их видно в ps)
    python3 -c '
import sys, dbus
text = sys.stdin.read()
vpn = dbus.Interface(dbus.SystemBus().get_object("org.naomi.Phone", "/org/naomi/Phone/Vpn"), "org.naomi.Phone.Vpn")
print("добавлено: %d" % int(vpn.Import(text)))
'
    ;;
*)
    echo "vpn.sh install | status | import" >&2
    exit 2
    ;;
esac
