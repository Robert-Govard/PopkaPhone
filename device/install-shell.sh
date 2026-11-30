#!/bin/sh
# НаомиФон — установить оболочку в систему телефона (от root) или убрать.
#   sudo sh install-shell.sh install     службы naomid, naomi-shell и naomi-safe, автозапуск, repowerd — выкл.
#   sudo sh install-shell.sh uninstall   вернуть как было (кроме выключенного Lomiri — это lomiri.sh)
# Файлы берёт из того же каталога: shell-prepare, safescreen.py, hwcspike.py (их кладёт tools/naomi install).
# Сама оболочка — сборка в /home/phablet/naomi/build (tools/naomi build); службе нужен только путь.
# Служба железа naomid работает от root — её программа копируется из сборки в $LIB (из домашней папки
# root ничего не запускает).
set -eu
SRC=$(cd "$(dirname "$0")" && pwd)
LIB=/usr/local/lib/naomi
UNITS=/etc/systemd/system          # на Ubuntu Touch — в разделе данных, пишется без remount
BUILD=/home/phablet/naomi/build
BUS_POLICY=/etc/dbus-1/system.d/org.naomi.Phone.conf
TOUCH_RULE=/etc/udev/rules.d/90-naomi-touch.rules
PA_DROPIN=/etc/systemd/user/pulseaudio.service.d/90-naomi.conf
NM_WLAN1=/etc/NetworkManager/conf.d/90-naomi-wlan1.conf
BT_DROPIN=/etc/systemd/system/bluetooth.service.d/90-naomi.conf
# Пакеты, которых нет в системе, а оболочке-композитору нужны: Qt Wayland Compositor (библиотеки, QML,
# серверный плагин wayland-egl из qt6-wayland). Берутся .deb из кэша среды сборки (devroot.sh packages):
# той же версии, что в среде, без отдельного скачивания.
RUNTIME="libqt6waylandcompositor6 libqt6waylandcompositorxdgshell6 libqt6waylandcompositorpresentationtime6
  libqt6waylandcompositoriviapplication6 libqt6waylandcompositorwlshell6 libqt6wlshellintegration6
  qml6-module-qtwayland-compositor qt6-wayland"
DEBS=/userdata/naomi/devroot/var/cache/apt/archives

# Ставим только то, чего нет или другой версии: переустановка подменяет библиотеки под работающей
# оболочкой, их удалённые копии держат корень, и он не возвращается в «только чтение».
install_runtime() {
    files=""
    for p in $RUNTIME; do
        f=$(ls "$DEBS/${p}_"*_arm64.deb 2>/dev/null | tail -1)
        [ -n "$f" ] || { echo "нет $p в $DEBS — сначала devroot.sh packages" >&2; exit 1; }
        [ "$(dpkg-query -W -f='${Version}' "$p" 2>/dev/null)" = "$(dpkg-deb -f "$f" Version)" ] || files="$files $f"
    done
    [ -z "$files" ] || dpkg -i $files >/dev/null
    echo "рантайм композитора: $(echo $RUNTIME | wc -w) пакетов, поставлено сейчас $(echo $files | wc -w)"
}

rw() {
    mount -o remount,rw /
    trap 'sync; mount -o remount,ro / || echo "внимание: корень остался на запись" >&2' EXIT
}

case "${1:-}" in
install)
    rw
    # Журнал systemd — в памяти: на корне (3,4 ГБ, только для чтения) он дорос до 216 МБ и забил его
    # до 100% — писал, пока корень был открыт на запись.
    mkdir -p /etc/systemd/journald.conf.d
    printf '# НаомиФон: журнал в памяти (корень маленький и только для чтения)\n[Journal]\nStorage=volatile\nRuntimeMaxUse=64M\n' \
        > /etc/systemd/journald.conf.d/90-naomi.conf
    rm -rf /var/log/journal/*
    systemctl restart systemd-journald
    install_runtime
    mkdir -p "$LIB" /etc/systemd/logind.conf.d
    install -m 755 "$SRC/shell-prepare" "$LIB/shell-prepare"
    install -m 644 "$SRC/safescreen.py" "$SRC/hwcspike.py" "$SRC/blackbox.py" "$LIB/"
    [ -x "$BUILD/naomid/naomid" ] || { echo "нет $BUILD/naomid/naomid — сначала tools/naomi build" >&2; exit 1; }
    install -m 755 "$BUILD/naomid/naomid" "$LIB/naomid"

    # шина: имя org.naomi.Phone — только root, звать и слушать службу — только phablet и root
    cat > "$BUS_POLICY" <<'EOF'
<!-- НаомиФон — служба железа naomid (docs/NAOMID.md) -->
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-BUS Bus Configuration 1.0//EN"
  "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <policy context="default">
    <deny send_destination="org.naomi.Phone"/>
    <deny receive_sender="org.naomi.Phone"/>
  </policy>
  <policy user="root">
    <allow own="org.naomi.Phone"/>
    <allow send_destination="org.naomi.Phone"/>
    <allow receive_sender="org.naomi.Phone"/>
  </policy>
  <policy user="phablet">
    <allow send_destination="org.naomi.Phone"/>
    <allow receive_sender="org.naomi.Phone"/>
  </policy>
</busconfig>
EOF
    systemctl reload dbus

    cat > "$UNITS/naomid.service" <<'EOF'
# НаомиФон — служба железа (docs/NAOMID.md)
[Unit]
Description=NaomiPhone hardware service
After=dbus.service NetworkManager.service ofono.service upower.service bluetooth.service
Before=naomi-shell.service

[Service]
Type=dbus
BusName=org.naomi.Phone
# звук — в сеансе phablet: службе нужен его ключ PulseAudio, причём открываемый на запись (иначе
# libpulse его не берёт), а дом ей — только читать. Копия ключа — в /run/naomid (до запуска, без ограничений)
RuntimeDirectory=naomid
RuntimeDirectoryMode=0700
ExecStartPre=-+/usr/bin/install -m 600 /home/phablet/.config/pulse/cookie /run/naomid/pulse-cookie
# VPN (docs/VPN.md): ссылки и ключи — в ~/.config/naomi/vpn (700, phablet); дом службе — только читать, кроме него
ExecStartPre=-+/usr/bin/install -d -m 700 -o phablet -g phablet /home/phablet/.config/naomi/vpn
ReadWritePaths=-/home/phablet/.config/naomi/vpn
ExecStart=/usr/local/lib/naomi/naomid
Restart=on-failure
RestartSec=1
NoNewPrivileges=yes
ProtectHome=read-only
PrivateTmp=yes

[Install]
WantedBy=multi-user.target
EOF
    # кнопку питания обрабатывает оболочка; иначе logind по ней выключает телефон
    printf '# НаомиФон: кнопку питания обрабатывает оболочка (naomi-shell), не logind\n[Login]\nHandlePowerKey=ignore\nHandlePowerKeyLongPress=ignore\n' \
        > /etc/systemd/logind.conf.d/90-naomi.conf
    # второй интерфейс Wi-Fi (wlan1) — без NetworkManager: тот, пока wlan1 ни к чему не подключён, сам запускал на нём
    # поиск сетей — радио на 3 с уходило с рабочего канала, и трансляция стола по Wi-Fi вставала на 50–130 мс по
    # нескольку раз подряд (docs/STREAM.md, «Сканы wlan1»). Сеть телефона — wlan0, wlan1 ничем не занят
    mkdir -p /etc/NetworkManager/conf.d
    printf '%s\n' '# НаомиФон: wlan1 не занят — без поиска сетей на нём (docs/STREAM.md, «Сканы wlan1»)' '[keyfile]' \
        'unmanaged-devices=interface-name:wlan1' > "$NM_WLAN1"
    nmcli general reload conf >/dev/null 2>&1 || true
    nmcli device set wlan1 managed no >/dev/null 2>&1 || true
    # последний ряд сенсора (y 2339) — внутрь окна оболочки: Qt переводит его в точку 850,55 при окне в 851 точку и
    # округляет до 851 — касание «ниже окна» выбрасывается целиком, и смах «домой» от самого края не срабатывал
    # (docs/SHELL.md, «Жест от самого края»). Сжатие по высоте на 0,05 % — внизу меньше точки панели.
    # Redmi sweet (goodix_ts, 0…2399): не доходят два последних ряда, 2398 и 2399 — сжатие на 0,1 %, 2399 → 2396,6
    # (docs/REDMI-NOTE-10-PRO.md, «Касания у нижнего края»). Виртуальный палец — то же имя с naomi-virtual-.
    printf '%s\n' '# НаомиФон: последний ряд сенсора — внутрь окна оболочки (docs/SHELL.md, «Жест от самого края»)' \
        'ACTION=="add|change", KERNEL=="event*", ATTRS{name}=="sec_touchscreen|naomi-virtual-touch", ENV{LIBINPUT_CALIBRATION_MATRIX}="1 0 0 0 0.9995 0"' \
        'ACTION=="add|change", KERNEL=="event*", ATTRS{name}=="goodix_ts|naomi-virtual-goodix", ENV{LIBINPUT_CALIBRATION_MATRIX}="1 0 0 0 0.999 0"' \
        > "$TOUCH_RULE"
    udevadm control --reload
    udevadm trigger --action=change --subsystem-match=input
    # Громкость динамика — в PulseAudio, а не в драйвере (hw_volume=false у pulseaudio-modules-droid): драйвер Qualcomm
    # громкость, присланную, пока поток спит, при его запуске не применяет («Playback 9 Volume» = 0) — динамик после
    # 5 с тишины играл на 100 %, а шторка показывала, например, 20 % (docs/NAOMID.md, «Громкость динамика»).
    # Действует со следующего запуска PulseAudio (перезагрузка или systemctl --user restart pulseaudio)
    # Клавиатуры и мыши Bluetooth: в ядре порта нет HIDP (CONFIG_BT_HIDP), BlueZ ведёт их сам через /dev/uhid, а тот —
    # system:system 0660 (так его ставит Android). bluetoothd — root без CAP_DAC_OVERRIDE и без групп: открыть не мог
    # и молча уходил на HIDP («ioctl_connadd(): Protocol not supported») — docs/DESKTOP.md, «Клавиатура Bluetooth».
    # Действует со следующего запуска bluetoothd (перезагрузка или systemctl restart bluetooth)
    mkdir -p "$(dirname "$BT_DROPIN")"
    printf '%s\n' '# НаомиФон: bluetoothd открывает /dev/uhid (system:system) — клавиатуры и мыши Bluetooth' \
        '[Service]' 'SupplementaryGroups=system' > "$BT_DROPIN"
    mkdir -p "$(dirname "$PA_DROPIN")"
    printf '%s\n' '# НаомиФон: громкость динамика — в PulseAudio, не в драйвере (docs/NAOMID.md, «Громкость динамика»)' \
        '[Service]' 'Environment=PULSE_MODULES_DROID_EXTRA_CARD_ARGS=hw_volume=false' > "$PA_DROPIN"
    runuser -u phablet -- env XDG_RUNTIME_DIR=/run/user/32011 systemctl --user daemon-reload || true

    cat > "$UNITS/naomi-shell.service" <<'EOF'
# НаомиФон — оболочка (docs/SHELL.md, «Служба»)
[Unit]
Description=NaomiPhone shell
After=lxc-android-config.service user@32011.service
Wants=lxc-android-config.service user@32011.service
Conflicts=naomi-safe.service
StartLimitIntervalSec=60
StartLimitBurst=4
OnFailure=naomi-safe.service

[Service]
Type=simple
User=phablet
Group=phablet
SupplementaryGroups=android_input android_graphics video audio input
WorkingDirectory=/home/phablet/naomi
Environment=EGL_PLATFORM=hwcomposer QT_QPA_PLATFORM=eglfs QT_QPA_EGLFS_INTEGRATION=eglfs_naomi
Environment=QT_QPA_EGLFS_HIDECURSOR=1 QT_PLUGIN_PATH=/home/phablet/naomi/build/plugins
Environment=XDG_RUNTIME_DIR=/run/user/32011 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/32011/bus
Environment=NAOMI_FRAMESTATS=1
EnvironmentFile=-/home/phablet/naomi/shell.env
ExecStartPre=+/usr/local/lib/naomi/shell-prepare
ExecStart=/home/phablet/naomi/build/app/naomi-shell
# Оболочка закрепляет в памяти свой код (shell/app/code_pin.h): под нехватку памяти он не уходит на диск
LimitMEMLOCK=infinity
# Группа процессов службы — оболочке: программы стола (браузер) живут в её подгруппе desk, и стол без зрителя
# замораживает их ядром (docs/DESKTOP.md, «Выключатель»). Перед остановкой — оттаять: замороженная программа SIGTERM
# не прочтёт, и остановка (и перезапуск после падения) ждала бы её до SIGKILL
Delegate=yes
ExecStop=-/bin/sh -c 'echo 0 > /sys/fs/cgroup/system.slice/naomi-shell.service/desk/cgroup.freeze'
# ядро без cgroup.freeze (Redmi sweet) — морозильник v1: замороженной там программе не дойдёт и SIGKILL
ExecStop=-/bin/sh -c '[ ! -w /dev/freezer/desk/freezer.state ] || echo THAWED > /dev/freezer/desk/freezer.state'
Restart=on-failure
RestartSec=1
# 75 — оболочка просит перезапуск (новая ширина кадра из «Настроек»): не падение
RestartForceExitStatus=75
SuccessExitStatus=75

[Install]
WantedBy=graphical.target
EOF

    cat > "$UNITS/naomi-safe.service" <<'EOF'
# НаомиФон — безопасный режим: оболочка упала 4 раза за минуту. Экран-заглушка, SSH и ADB работают.
# Выйти: tools/naomi run (оболочка стартует и гасит заглушку).
[Unit]
Description=NaomiPhone safe mode screen
Conflicts=naomi-shell.service

[Service]
Type=simple
ExecStart=/usr/bin/python3 /usr/local/lib/naomi/safescreen.py
EOF

    cat > "$UNITS/naomi-blackbox.service" <<'EOF'
# НаомиФон — «чёрный ящик» (docs/XRAY.md): раз в минуту состояние телефона — в /userdata/naomi/blackbox.
# Журнал systemd у нас в памяти; запись на диске переживает перезагрузку. Разбор — tools/naomi blackbox
[Unit]
Description=NaomiPhone black box recorder

[Service]
ExecStart=/usr/bin/python3 /usr/local/lib/naomi/blackbox.py
Restart=always
RestartSec=10
Nice=10

[Install]
WantedBy=multi-user.target
EOF

    # VPN (docs/VPN.md): Xray со входом TUN; запускает и останавливает naomid (org.naomi.Phone.Vpn), в загрузку не
    # включена. От phablet (его Xray и базы — в закрытом для других доме) и только с сетевыми правами: TUN, маршруты,
    # привязка сокетов к интерфейсу (SO_BINDTODEVICE). Журнал Xray — warning, без журнала доступа: адреса сайтов не
    # пишем
    cat > "$UNITS/naomi-vpn.service" <<'EOF'
[Unit]
Description=NaomiPhone VPN (Xray)
After=network-online.target

[Service]
User=phablet
Environment=XRAY_LOCATION_ASSET=/home/phablet/naomi/opt/xray
ExecStart=/home/phablet/naomi/opt/xray/xray run -c /run/naomi/vpn/config.json
AmbientCapabilities=CAP_NET_ADMIN CAP_NET_RAW CAP_NET_BIND_SERVICE
CapabilityBoundingSet=CAP_NET_ADMIN CAP_NET_RAW CAP_NET_BIND_SERVICE
NoNewPrivileges=yes
Restart=on-failure
RestartSec=2
EOF

    systemctl mask repowerd.service >/dev/null
    # «новости дня» Ubuntu: раз в сутки ходит на сервер Canonical за текстом для входа в консоль — показывать его негде
    # (mask, а не disable: таймер включён ссылкой в /usr/lib — после перезагрузки disable с него слетал)
    systemctl stop motd-news.timer >/dev/null 2>&1 || true
    systemctl mask motd-news.timer >/dev/null 2>&1 || true
    systemctl daemon-reload
    systemctl kill -s HUP systemd-logind
    systemctl enable naomid.service naomi-shell.service naomi-blackbox.service >/dev/null 2>&1
    systemctl restart naomid.service naomi-blackbox.service
    echo "установлено: naomid ($(systemctl is-active naomid)), naomi-shell (автозапуск), naomi-safe; repowerd выключен"
    ;;
uninstall)
    rw
    systemctl disable --now naomi-shell.service naomid.service naomi-blackbox.service >/dev/null 2>&1 || true
    systemctl stop naomi-safe.service 2>/dev/null || true
    # пороги заряда, что ставила naomid (docs/NAOMID.md, «Заряд»), — как с завода: без предела, защита ядра от жары
    # «вхолостую»
    CHG=/sys/devices/platform/soc/soc:google,charger
    echo 0 > "$CHG/charge_start_level" 2>/dev/null || true
    echo 100 > "$CHG/charge_stop_level" 2>/dev/null || true
    echo 1 > "$CHG/bd_temp_dry_run" 2>/dev/null || true
    systemctl stop naomi-vpn.service 2>/dev/null || true
    rm -f /run/NetworkManager/conf.d/95-naomi-vpn.conf
    rm -f "$UNITS/naomi-shell.service" "$UNITS/naomi-safe.service" "$UNITS/naomid.service" "$UNITS/naomi-blackbox.service" \
          "$UNITS/naomi-vpn.service" /etc/systemd/logind.conf.d/90-naomi.conf /etc/systemd/journald.conf.d/90-naomi.conf "$BUS_POLICY" "$TOUCH_RULE" \
          "$PA_DROPIN" "$NM_WLAN1" "$BT_DROPIN"
    nmcli general reload conf >/dev/null 2>&1 || true
    nmcli device set wlan1 managed yes >/dev/null 2>&1 || true
    udevadm control --reload
    systemctl reload dbus
    rm -rf "$LIB"
    systemctl unmask repowerd.service >/dev/null
    systemctl unmask motd-news.timer >/dev/null 2>&1 || true
    systemctl daemon-reload
    systemctl kill -s HUP systemd-logind
    echo "убрано; repowerd вернётся при загрузке"
    ;;
*)
    echo "использование: $0 install|uninstall" >&2
    exit 2
    ;;
esac
