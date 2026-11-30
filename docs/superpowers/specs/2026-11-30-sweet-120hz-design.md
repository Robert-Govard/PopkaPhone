# 120 Гц на Redmi Note 10 Pro (sweet) — короткий дизайн

30 ноября 2026. Задача 3 из HANDOFF.md.

## Зачем

Экран телефона — плавно, как Pixel на 90 Гц (ROADMAP: «плавные 90 Гц»): плитка частоты в «Настройках» переключает
60 ↔ 120 и подписана «120 ГЦ». Сейчас sweet всегда на 60: драйвер экрана не знает ID режимов и не умеет их включать.

## Что выяснено

- Панель: два режима HWC2, оба 1080 × 2400: **id 0 — 120 Гц** (8 333 333 нс), **id 1 — 60 Гц** (16 666 666 нс).
- В `libhwc2_compat_layer.so` Halium 11 нет `HWC2::impl::Display::setActiveConfigWithConstraints` (путь Pixel).
  Есть старый `HWC2::Display`: `getConfigs() const` → `std::vector<std::shared_ptr<const Config>>` и
  `setActiveConfig(const std::shared_ptr<const Config>&)`.
- Разведка (`oldhwc.py` поверх `device/hwcspike.py`, оболочка остановлена): `setActiveConfig` → 0 в обе стороны;
  вывод на панель (present fence) — 8,333 мс / 120,0 Гц и 16,666 мс / 60,0 Гц, 0 долгих кадров.
  Раскладка `Config` (libc++, arm64): `+8` id (u32), `+12` ширина, `+16` высота, `+24` период vsync (i64),
  `+32/+36` dpi (float).

## Подходы

1. **Старый API как запасной путь в `naomi_hwc.cpp`** — выбран. Pixel не трогается; на sweet тот же
   `driveRefresh` (подтверждение по интервалам, «толчок»).
2. Прямой вызов композитора (HIDL `IComposerClient::setActiveConfig` через hwbinder) — состояние слоя HWC2 и
   композитора расходится; отвергнут.
3. Через ядро/sysfs — частотой владеет HWC; отвергнут.

## Дизайн

- `platformInit`: нет символа с constraints → ищем `_ZNK4HWC27Display10getConfigsEv` и
  `_ZN4HWC27Display15setActiveConfigERKNSt3__110shared_ptrIKNS0_6ConfigEEE`. `getConfigs` вызываем один раз и
  держим вектор (24 байта: begin/end/cap; возврат через x8) всю жизнь процесса — указатели на `shared_ptr` в нём
  живы, утечки на каждом переключении нет.
- `applyConfig(hz)`: путь constraints, иначе — найти в векторе элемент с id `m_refreshConfigs[hz]` и вызвать
  `setActiveConfig(display, &elem)`. `requestRefresh` разрешает любой из двух путей.
- ID — из окружения, как уже заведено: `NAOMI_HWC_CONFIG_120=0 NAOMI_HWC_CONFIG_60=1 NAOMI_HIGH_REFRESH=120` в
  `/etc/systemd/system/naomi-shell.service.d/90-sweet.conf` (рядом с `NAOMI_DEVICE=sweet`). Плитка подпишется сама
  (`naomiHighRefresh`). Начальная частота — как у Pixel: наибольшая (120), если `NAOMI_REFRESH` не задан.
- Документация: `docs/REDMI-NOTE-10-PRO.md` (ID, путь, проверка), `docs/DISPLAY.md` — абзац о старом API.

## Не цели

- Автоопределение ID по периоду из `getConfigs` (правило проекта: ID меряем, не угадываем) — можно потом.
- Ставить `90-sweet.conf` из `install-shell.sh` — отдельная работа (устройство там не определяется).
- Кадр 720 × 1600 с растяжением — общий режим `NAOMI_RENDER`, не трогаем.

## Проверка

Сборка на телефоне (`tools/naomi build`), журнал `naomi.hwc: частота 120 Гц: подтверждена, кадр 8.33 мс`, плитка
«120 ГЦ» → 60 → 120 с подтверждением в журнале, Pixel-путь не изменился (тот же символ constraints).
