# Перенос на Redmi Note 10 Pro (`sweet`)

Статус (30 ноября 2026): **Ubuntu Touch 24.04 загружается, оболочка PopkaPhone работает, трансляция стола на Mac идёт.** Ниже — как это поставлено и что ещё не сделано. Pixel-команды `tools/images`, `tools/flash.sh stock`, `tools/flash.sh ubuntu` и `tools/naomi setup` к Redmi по-прежнему не применять: установка `sweet` — по разделу «Установка (30 ноября 2026)». Записи ниже от 28–29 ноября — история подготовки; где она расходится с этим разделом, верен он.

Проверка подключённого аппарата через ADB (28 ноября 2026): модель `M2101K6G`, MIUI `V14.0.8.0.TKFMIXM` на Android 13, ядро `4.14.190-perf-g7da93debc0ee`, 8 ГБ RAM, динамические разделы. Android сообщает режимы 1080 × 2400 при 60 и 120 Гц, логическую плотность 440 dpi и вырез камеры по центру в верхних 93 пикселях. На этой сборке есть `panel0-backlight` и `/dev/video0`…`/dev/video34`; чтение значений подсветки и батареи через непривилегированный ADB запрещено. Эти данные относятся к текущему Android: после установки Ubuntu Touch имена устройств и доступные функции нужно проверить снова.

Повторная проверка ADB 29 ноября: загрузчик сообщает `ro.boot.vbmeta.device_state=unlocked`, Verified Boot — `orange`; `ro.boot.dynamic_partitions=true`, суффикс слота пуст. Имена разделов: `boot` → `sde49`, `dtbo` → `sde45`, `recovery` → `sda30`, `super` → `sda25`; отдельных симлинков `system` и `vendor` нет. Android не разрешил читать размеры этих блоков через непривилегированный ADB, поэтому размеры из старого `deviceinfo` ещё не подтверждены по аппарату. Это не резервная копия.

По явному согласию пользователя 29 ноября скопировано доступное внутреннее хранилище в локальную игнорируемую Git папку `downloads/sweet/preflash-backup/sdcard`. `adb pull` завершился с кодом 0: 56 122 файла, 0 пропущенных, 24 318 005 680 байт; сообщений об ошибках нет. Локальный подсчёт числа файлов и суммы размеров совпал с отчётом ADB, число доступных файлов на телефоне также 56 122. Это **частичная** копия: ADB работает как `shell` без root и не включает закрытые данные приложений из `/data/user/0`. До форматирования необходимо отдельно сохранить нужные данные приложений и проверить восстановление. Личные файлы не добавлялись в Git и не публиковались.

На телефоне установлено 75 сторонних приложений (`pm list packages -3 | wc -l`); их личные данные этой копией не покрыты. Текущий `/data` занимает около 69 ГБ, доступные файлы внутреннего хранилища — около 23 ГБ. Разницу нельзя трактовать как объём доступных для восстановления данных: она включает закрытые данные и служебные файлы Android.

## Основа системы

Для `sweet/sweetin` существует [неофициальный порт Ubuntu Touch на Halium](https://github.com/CraftParking/ubuntu-touch-sweetin). Его установщик собирает прошивку из MIUI firmware, LineageOS 18.1 и UBports и использует TWRP; это **не** совместимые с Pixel `boot.img`, `vendor_boot.img`, `dtbo.img` и `ubuntu.img`. Порт не указан в [каталоге устройств UBports](https://devices.ubuntu-touch.io/). Архив `Craftparking-sweetin-v0.0.1.zip` скачан и сверен с SHA-256 из [latest.json](https://github.com/CraftParking/ubuntu-touch-sweetin/blob/master/latest.json): `26bb7f7cd652d40fa70305d7360a6c4c53b6db39cad0bf377a73f4f620312e26`. Внутри `data/ubuntu.img`, файл `/etc/lsb-release` указывает **Ubuntu 16.04.7 LTS (`xenial`)**. Это несовместимо с текущей сборкой НаомиФона: `device/devroot.sh` ставит пакеты Ubuntu Touch 24.04 и Qt 6.10, а `shell/CMakeLists.txt` собирает Qt 6. Для запуска потребуется новый порт Ubuntu Touch 24.04 на `sweet` либо масштабный перенос оболочки и зависимостей на старый Qt. Менять rootfs в архиве без переноса его Halium, ядра и служб нельзя.

[Документация старого установщика](https://github.com/CraftParking/ubuntu-touch-sweetin/tree/master/installer) прямо требует прошить MIUI firmware, затем LineageOS 18.1 и выполнить `format data` перед Ubuntu Touch. Текущий Android 13/MIUI нельзя считать готовой vendor-основой для этого Halium 11 кандидата. Установка без полной копии данных и проверенного пути возврата недопустима; новый образ ещё не превращён в проверенный установщик для такой последовательности.

Старый `single-zip` установщик распаковывает около 6,8 ГБ образов в `/external_sd/cp-extract` до форматирования `/data`. На подключённом аппарате `sm list-volumes all` показывает внешнюю карту `public:179,1` как `unmountable`, поэтому этот способ сейчас не готов к применению. Карту не форматировали. Нужен проверенный путь установки с рабочим внешним накопителем либо с передачей образов с компьютера без потери резервной копии.

Характеристики глобального аппарата по [Xiaomi](https://www.mi.com/global/product/redmi-note-10-pro/specs/): Snapdragon 732G/Adreno 618, AMOLED 1080 × 2400 до 120 Гц, 6 или 8 ГБ RAM. Из этого **не следует**, что конкретный порт Linux поддерживает 120 Гц, видеокодер, аппаратный вывод HWC2, USB NCM или зарядку через те же пути, что Pixel.

## Что уже подготовлено в коде

- `tools/redmi-preflight` читает модель, версию ОС, ядро и доступные системные пути через ADB. Не перезагружает и не прошивает телефон. Запустить на Mac/PC с platform-tools: `python3 tools/redmi-preflight`.
- `tools/flash.sh` отклоняет `sweet` ещё до перезагрузки из ADB и до распаковки заводского Pixel-образа.
- Драйвер экрана принимает измеренные ID режимов через `NAOMI_HWC_CONFIG_60`, `_90`, `_120`. При `NAOMI_DEVICE=sweet` не подставляет Pixel ID 0/1; без ID переключение частоты выключено. ID sweet сняты (раздел «120 Гц») и заданы в drop-in службы `90-sweet.conf`.
- Плитка частоты использует `NAOMI_HIGH_REFRESH` (для подтверждённых 120 Гц — `120`), а не надпись и значение 90 Гц, зашитые в интерфейс Pixel.
- Служба зарядки не применяет Pixel-пороги, калибровку и аварийное выключение, если на устройстве нет `soc:google,charger/charge_stop_level` и `charge_start_level`. Страница батареи сообщает, что управление зарядом не настроено.
- `device/shell-prepare` при `NAOMI_DEVICE=sweet` ограничивается доступом к проверяемому пути подсветки; настройки сенсора, прерывания отпечатка, планировщика и памяти Pixel на Redmi не применяет. Путь можно задать через `NAOMI_BACKLIGHT`, его же использует оболочка. Это ещё не означает, что оболочка готова к установке.
- `shell/app/power.cpp` на `sweet` не обращается к Pixel-командам сенсора и его датчику отпечатка; переход AOD в аппаратный режим малого питания пока отключён. Android `getevent -il` показывает сенсор `goodix_ts` (ABS_MT_POSITION_X 0–1079, Y 0–2399), `qpnp_pon` для питания/громкости вниз и `gpio-keys` для громкости вверх. Номера `event*` после загрузки Ubuntu могут измениться, поэтому привязываться следует к имени и возможностям устройства.
- CI успешно собрал пакет устройства и rootfs на Ubuntu Touch 24.04-2.x из ветки `redmi-sweet-port` (запуск 46183253735). Проверенный SHA-256 архива пакета устройства: `5560be48c38047fda536a8938e2a1d1b9f2988d1360a673df9706d53522d0587`. Внутри есть `boot.img`, `recovery.img`, `dtbo.img` и модули ядра; это подтверждает состав архива, **не** загрузку на телефоне. Следующая сборка дополнительно проверит ext4 и `/etc/os-release` готового rootfs.
- В первой сборке целиком заменялся overlay старого порта, поэтому в ней отсутствовали его аппаратные правила udev, настройки модема, звука и vendor. Подготовка исправлена: исходный overlay сохраняется, локальные файлы 24.04 накладываются поверх него. Образ после этого изменения ещё не проверен.
- Первые образы `boot.img` также содержали ошибочный `systempart=/dev/mapper/system`. Разбор их initramfs показал: при старой схеме `sweet` скрипт Halium ищет `/data/ubuntu.img`, а одновременное указание `systempart` считает ошибкой. Параметр удалён; нужен новый `boot.img` из CI. Текущий раздел `system` в MIUI имеет около 1,25 ГБ, тогда как образ Ubuntu создан размером 3,5 ГБ, поэтому записывать его прямо в `system` нельзя.

## Что требуется до запуска оболочки

1. Сохранить данные телефона и определить точную версию Android/MIUI, состояние загрузчика, разделы, способ восстановления. Никакие Pixel-образы на `sweet` не прошивать.
2. Получить или собрать совместимый порт Ubuntu Touch 24.04 именно для `sweet`; опубликованный архив v0.0.1 для запуска этого проекта слишком старый. Записать версию ядра, Qt, libhybris, имена сервисов и расположение HWC2. Установку выполнять только после проверки образов и плана восстановления.
3. Под порт адаптировать `device/devroot.sh`, `device/install-shell.sh`, `device/naomi-usb`, `shell/naomid/charge.cpp`, `shell/app/power.cpp`, ввод, звук и модем. В этих местах сейчас есть пути и настройки Pixel (`soc:google,charger`, `panel0-backlight`, `sec_touchscreen`, сервисы Android). До проверки всех пунктов не выключать Lomiri и не ставить службы НаомиФона.
4. Измерить режимы экрана, плотность, аппаратное сжатие H.264/HEVC и фактический предел кадров. Затем проверить отдельные службы и оболочку вручную, только после этого автоматизировать установку.

## Установка (30 ноября 2026)

Проверено на этом аппарате (M2101K6G, загрузчик открыт, **anti-rollback 3**). Прошивка загрузчика и модема — MIUI 14
V14.0.8.0 (Android 13); MIUI 12.5.9 firmware **не шить**: её индекс отката не проверен, ниже 3 — кирпич. Установка
стирает телефон.

1. fastbootd (из стокового recovery MIUI: `fastboot reboot fastboot`): `resize-logical-partition` system,
   system_ext, product, vendor, odm до 0, `delete-logical-partition mi_ext`, затем `fastboot flash` этих пяти
   разделов образами LineageOS 18.1 (`downloads/sweet/base/lineage-parts`, суммы — `downloads/sweet/install-SHA256SUMS`).
2. Загрузчик: `boot` и `dtbo` — Halium 11 из CI этой ветки, `fastboot --disable-verity --disable-verification flash
   vbmeta` (vbmeta Lineage), `recovery` — TWRP 3.7.1 (`twrp-3.7.1_12-0-sweet.img`).
3. TWRP: `twrp format data` (f2fs без шифрования), `adb push ubuntu.img /data/ubuntu.img`. Корень можно сразу
   увеличить: `e2fsck -fy`, `truncate -s 98G /data/ubuntu.img` (файл разреженный — место берётся по мере записи),
   `resize2fs`.
4. После первой загрузки — доступ (`tools/naomi access`, `device/dev-access.sh`), затем по шагам `tools/naomi setup`,
   кроме `tools/naomi usb install` (`naomi-usb` писался под Pixel). Окружение устройства — drop-in
   `/etc/systemd/system/naomi-shell.service.d/90-sweet.conf`:
   `[Service]` / `Environment=NAOMI_DEVICE=sweet NAOMI_BACKLIGHT=/sys/class/backlight/panel0-backlight/brightness`.
   Не в `~/naomi/shell.env` — его перезаписывает `tools/naomi run`. Без `NAOMI_DEVICE=sweet` оболочка шла по
   веткам Pixel и падала (SEGV): `getprop ro.product.device` здесь — `halium_arm64`.

### Цикл перезагрузок после старта Android

Первая установка (29 ноября) перезагружалась каждые ~10 с: журнал обрывался через 1–2 с после старта LXC-контейнера,
паники нет, pstore пуст (загрузчик Xiaomi стирает память). Причина найдена делением: контейнер держали
(`/userdata/.hold-container`, drop-in `lxc-android-config`), лог ядра писали с `O_SYNC` в `/userdata/diag` и
запускали контейнер вручную. Прошивки модема, ADSP и CDSP ни при чём; сброс уходит, если заменить пустым один файл —
vendor `init.qcom.usb.rc`: Android перенастраивал USB-гаджет, и аппарат сбрасывался. В оверлее upstream-порта замена
есть (`usr/share/halium-overlay/vendor`: свой `init.qcom.usb.rc`, `vndservicemanager`, `build.prop`), но с
`deviceinfo_use_overlaystore` 24.04-шный `mount-halium-overlay` её не применял (и новые файлы оверлея — правила udev,
`sweet.yaml` — не добавлял). `port/sweet/prepare.sh` теперь собирает без overlaystore и сливает оба каталога в
`/opt/halium-overlay/vendor`. Образ с этой правкой из CI на телефоне ещё не проверен; на установленном аппарате
оверлей разложен вручную тем же составом.

### Трансляция (кодер Venus на ядре 4.14)

Кодер старого `msm_vidc` (SDM732G, `sdmmagpie`) отличается от Pixel, `shell/stream/venus_encoder.cpp` узнаёт его сам
(`legacyDriver()`): раскладка NV12 — строка по 128, яркость по 32 строки, цветность по 16, в конце 4 КБ (драйвер
строку не называет); профиль H.264 — Main (Constrained Baseline драйвер принимает, а прошивка Venus
VIDEO.IR.1.2-00054 при запуске падает — HFI SYS_ERROR); вместо `GOP_SIZE`, упакованного `HEVC_MAX_QP` и
`FORCE_KEY_FRAME` — свои `NUM_P_FRAMES`/`IDR_PERIOD`, `I/P_FRAME_QP_MAX`, `REQUEST_IFRAME`; предел нагрузки —
1 281 600 блоков/с (`msm_vidc_platform.c`, у Pixel 1 958 400), иначе стол 1080p — «Core can't support this load».
Проверено: экран телефона 720 × 1600 (H.264) и стол 1920 × 1080 (H.264 и HEVC, 60 к/с), от кадра до сжатого
14–20 мс, окно Mac показывает стол по Wi-Fi.

### Звук (PulseAudio и политика аудио из оверлея)

`pulseaudio` падал (SEGV) при каждом старте, за ним — `audiosystem-passthrough-*`: звука, громкости и звонков не было.
Сообщения `dlopen failed: … is 32-bit instead of 64-bit` — шум, не причина. По gdb: `pa_droid_profile_set_default_new`
(`libdroid-util-30.so`, pulseaudio-modules-droid-30 14.2.109) разыменовывает порт маршрута, которого нет.
`audio_policy_configuration.xml` из оверлея upstream-порта (монтируется поверх vendor) ведёт маршрут в
`usb_surround_sound`, а такого `mixPort` в нём нет (в стоковом vendor он есть) — Android такой маршрут пропускает,
модули droid — падают. Тот же файл не включает встроенные микрофоны в `primary input` — единственный вход, с которого
пишет PulseAudio, — и запись шла тишиной. `port/sweet/prepare.sh` убирает этот маршрут и возвращает
`Built-In Mic,Built-In Back Mic` в `primary input`. Проверено 30 ноября: выход `sink.primary_output` (порт
`output-speaker`) играет (PCM `pcm13p` в RUNNING), встроенный микрофон пишет сигнал. На установленном аппарате файл
исправлен вручную: настоящий лежит в `/opt/halium-overlay/opt/halium-overlay/vendor/etc/`, его bind-монтирует
`mount-halium-overlay` в три места (писать — в тот же inode); оригинал — `/userdata/diag/`. Звонки не проверены.

### 120 Гц

Режимы панели (HWC2, оба 1080 × 2400): **id 0 — 120 Гц** (период 8 333 333 нс), **id 1 — 60 Гц** (16 666 666 нс).
В `libhwc2_compat_layer.so` Halium 11 нет `setActiveConfigWithConstraints`, которым частоту включает Pixel, — есть
старые `HWC2::Display::getConfigs`/`setActiveConfig`; драйвер оболочки берёт их, когда первого нет
([DISPLAY.md](DISPLAY.md), «Halium 11»). Разведка 30 ноября (оболочка остановлена, вывод через present fence):
120 Гц — 8,333 мс, 60 Гц — 16,666 мс, долгих кадров 0. Настройка — в
`/etc/systemd/system/naomi-shell.service.d/90-sweet.conf`:
`Environment=NAOMI_HWC_CONFIG_120=0 NAOMI_HWC_CONFIG_60=1 NAOMI_HIGH_REFRESH=120` (не в `shell.env`). Оболочка стартует
на 120; плитка «120 ГЦ» в «Настройках» переключает 120 ↔ 60. Проверено в оболочке: старт — «частота 120 Гц:
подтверждена, кадр 8.34 мс», 119–121 к/с, p95 8,35 мс; `NAOMI_REFRESH=60` — 60 Гц подтверждена после «толчка»
(панель сначала оставалась на 120); плиткой 120 → 60 → 120 — каждый раз подтверждено. Частота подтверждается только
по сплошным кадрам: на неподвижном экране строка «подтверждена» появляется с первым движением.

### adb после загрузки

`adbd` не поднимался после некоторых загрузок, хотя `/userdata/.force-adb` есть. Причина — гонка: без Lomiri
`usb-rescue-mode-off` срабатывает сразу, и `force-adb` (usb-moded-ubports-config) зовёт `set_mode`, пока usb-moded
ещё выходит из режима спасения: «Mode 'charging_only_adb' requested while busy». `set_config` при этом проходит, а
ошибку `set_mode` скрипт не видит (`gdbus | sed`, код — от `sed`). Режим остаётся `developer_mode` (только RNDIS) —
до следующей загрузки, на которой usb-moded сам включает записанный конфиг. Воспроизводится всегда: конфиг
`developer_mode` перед загрузкой → adb нет. Исправление — оверлей порта: `/usr/libexec/naomi-force-adb` и drop-in
`/usr/lib/systemd/system/force-adb.service.d/90-naomi-retry.conf` (не `/etc/systemd/system`: на UT это
каталог из `/userdata/system-data`, из образа он наполняется только при первой загрузке) — `force-adb` с повтором раз в секунду, пока режим не совпадёт с конфигом
(до 30 с; без кабеля режим `undefined` — выход сразу). Проверено 30 ноября перезагрузкой с тем же предусловием:
«режим USB charging_only_adb — с 4-й попытки», Mac видит телефон (`adb devices`), `adb shell` работает. С
`.force-adb` режим — `charging_only_adb`: сети RNDIS по кабелю нет, связь — по Wi-Fi или `adb`.

### Касания у нижнего края

Сенсор в Ubuntu — `goodix_ts` (`event4`, X 0…1079, Y 0…2399, 10 контактов). Та же ошибка, что у Pixel
([SHELL.md](SHELL.md), «Жест от самого края»): Qt округляет точку последних рядов за нижний край окна оболочки и
выбрасывает касание — смах «домой» из «Настроек» от самого края не срабатывал. Замер виртуальным пальцем с теми же
осями (`touchinject.py --size 1080x2400 --name naomi-virtual-goodix`, без калибровки): от рядов 2399 и 2398 — не
срабатывает (2399 — 0 из 3), от 2397 и выше — всегда. Правило `90-naomi-touch.rules` (`install-shell.sh`) теперь
сжимает высоту и для `goodix_ts|naomi-virtual-goodix`: `LIBINPUT_CALIBRATION_MATRIX="1 0 0 0 0.999 0"` (2399 →
2396,6; внизу сдвиг меньше точки экрана, вверху — ноль). Проверено 30 ноября: от 2399 — 3 из 3, от 2398 — домой;
касания выше (кнопка «Настройки») — как были.

### Заморозка программ стола

Ядро 4.14: в cgroup v2 нет `cgroup.freeze` (появился в 5.2; у Pixel — перенос из Android), и оболочка выключала
подгруппы программ стола целиком («своей подгруппы процессов нет») — ни заморозки без зрителя, ни своих подгрупп. В
ядре есть старый морозильник v1 (`CONFIG_CGROUP_FREEZER=y`): `shell-prepare` монтирует его в `/dev/freezer`, группу
`desk` отдаёт оболочке (так же, как schedtune у Pixel), только если `cgroup.freeze` нет. Программа стола, которая
морозится со столом, ещё до exec попадает и в `/dev/freezer/desk`; заморозка — `freezer.state` FROZEN/THAWED; второй
`ExecStop` службы оттаивает и его (замороженной в v1 программе не дойдёт и SIGKILL). Проверено 30 ноября (окно
NaomiPhone Mirror на Mac — зритель, `NAOMI_WEB_FREEZE_S=20`): ссылка → браузер, 7 процессов в группе; зритель ушёл —
FROZEN, 0 тиков процессора за 3 с; вернулся — THAWED; перезапуск оболочки при замороженном браузере — 0,9 с.
Подъёма на большие ядра (schedtune) в этом ядре нет.

### VPN

VPN на Xray ([VPN.md](VPN.md)): подписка и ссылки VLESS, туннель на весь трафик кроме локальной сети и российского,
страница «VPN» и плитка. Проверено на sweet с выдуманным сервером (без утечек DNS, SSH с Mac жив); с настоящим —
когда будет подписка пользователя. Через VPN откроется `repo.ubports.com` (сейчас — прокси на Mac).

### Что ещё на телефоне не так, как у Pixel

- Корень — только чтение (так в Ubuntu Touch); `apt` на установленном аппарате идёт через обёртки
  `/usr/local/bin/apt` и `apt-get` (открывают корень на время работы). Из сети пользователя `repo.ubports.com`
  недоступен — пакеты среды сборки UBports шли через прокси на Mac (`ssh -R`).
- Нет: USB/IP в ядре (платы ESP32), порогов заряда (`soc:google,charger`; у батареи Qualcomm свои ручки —
  `battery_charging_enabled`, `input_suspend`, `charge_control_limit`, не проверены),
  глубокого AOD и пробуждения отпечатком.
- Не проверены: звонки и SMS (SIM видна), камера, Bluetooth, сон и батарея, Waydroid, игры, приставка Pi и экраны
  через неё.
- Диагностика ещё стоит: `diag-kmsg.service`, drop-in `lxc-android-config.service.d/diag.conf`,
  `/userdata/.force-adb`.
