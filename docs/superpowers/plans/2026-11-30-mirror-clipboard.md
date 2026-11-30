# Буфер обмена Mac ⇄ телефон — план реализации

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** текст из буфера телефона сразу попадает в буфер Mac; ⌘V в окне вставляет буфер Mac целиком обычной вставкой.

**Architecture:** новое сообщение `Clipboard = 47`; телефон — `StreamService` (поток интерфейса: `QClipboard`,
рабочий поток: рассылка и приём), окно Mac — `renderer.js` + ipc `clipboard-write` в `main.js`.

**Tech Stack:** C++17/Qt 6 (оболочка), Electron (окно Mac).

**Spec:** `docs/superpowers/specs/2026-11-30-mirror-clipboard-design.md`

## Global Constraints

- Текст ≤ **1 000 000 байт** UTF-8 в обе стороны (телефон рвёт путь на сообщении > 1 МиБ).
- Телефон → только живым зрителям с именем `mac`; содержимое буфера в журнал не пишется (только длина).
- Mac → телефон только по ⌘V (без опроса буфера Mac).
- Номер сообщения 47; тело `u8 флаги` (1 — сразу вставить) + UTF-8.

## Review Focus

- Эхо: текст, пришедший с Mac, не уходит обратно на Mac (сравнение с последним принятым).
- Пустой буфер Mac на ⌘V — ничего не шлётся и не вставляется.
- Текст > 1 000 000 байт с Mac — путь не рвётся, вставки нет; с телефона — не шлётся.
- Не текст в буфере телефона (только картинка) — ничего не шлётся.
- Ctrl+V после `setText` — программа стола получает новый текст (композитор предлагает его до клавиши).

---

### Task 1: протокол и телефон

**Files:** `shell/stream/stream_protocol.h` (тип 47), `shell/stream/stream_service.{h,cpp}` (общее состояние
`clipboardText`/`clipboardDirty`, `case stream::Clipboard`, рассылка в цикле рядом с `cursorDirty`, слот
`onClipboard(QString text, bool paste)`, подписка на `QClipboard::dataChanged`).

**Interfaces:** Produces — `Clipboard = 47`; Ctrl+V для вставки — тот же вызов, что обрабатывает клавишу зрителя
(`StreamInput`, нажатие и отпускание `Qt::Key_V` с `Qt::ControlModifier`, без текста).

- [ ] RED: журнал оболочки при смене буфера (поле + Ctrl+C виртуальной клавиатурой) — нет строки «буфер → Mac».
- [ ] Реализация, сборка `tools/naomi build`.
- [ ] GREEN: строка «буфер → Mac: N байт» при открытом окне Mac; без окна — нет.

### Task 2: окно Mac

**Files:** `mirror/main.js` (ipc `clipboard-write` → `clipboard.writeText`), `mirror/renderer.js` (`T.CLIPBOARD = 47`,
приём → `clipboard-write`; ⌘V → `Clipboard` с флагом 1, предел 1 000 000 байт), сборка `mirror/build.sh`.

- [ ] RED: `pbpaste` после копирования на телефоне — старое.
- [ ] Реализация, `mirror/build.sh`.
- [ ] GREEN: `pbpaste` — текст с телефона (кириллица, перенос, эмодзи); ⌘V в окне — поле телефона получает буфер Mac.

### Task 3: документация

- [ ] `docs/STREAM.md` (сообщение 47), `docs/DESKTOP.md` «Копировать и вставить» — Mac ⇄ телефон, предел, эхо.
