# Заморозка программ стола на ядре без cgroup.freeze (Redmi sweet) — короткий дизайн

30 ноября 2026. Задача 7 из HANDOFF.md (часть «заморозка программ стола»).

## Зачем

Стол без зрителя замораживает свои программы ядром (docs/DESKTOP.md, «Выключатель»), чтобы браузер и прочие не
тратили батарею и ядра. На sweet (ядро 4.14) в cgroup v2 нет `cgroup.freeze` (появился в 5.2), и оболочка выключала
подгруппы программ стола целиком: «своей подгруппы процессов нет» — ни заморозки, ни своих подгрупп.

## Что выяснено

- `CONFIG_CGROUP_FREEZER=y`, в `/proc/cgroups` — `freezer`; cgroup2 смонтирован один, контроллеры `io memory pids`.
- Морозильник v1 монтируется отдельно рядом с cgroup2 (`mount -t cgroup -o freezer`), процесс одновременно в своей
  группе systemd и в группе морозильника. Проба: цикл на 100 тиков/с — заморожен 2 с: +0, оттаял: +101.

## Подходы

1. **Морозильник v1 тем же способом, что schedtune** (`shell-prepare` монтирует и отдаёт группу `desk`, оболочка
   кладёт pid ещё до exec) — выбран.
2. Перенос `cgroup.freeze` в ядро 4.14 — большой перенос кода ядра и прошивка boot; отвергнут.
3. SIGSTOP/SIGCONT — ненадёжно для потомков и программ, которые сами ловят сигналы; отвергнут.

## Дизайн

- `device/shell-prepare`: только если нет `/sys/fs/cgroup/system.slice/cgroup.freeze` и есть `freezer` —
  `/dev/freezer`, группа `desk`, `THAWED`, `chown phablet` на `cgroup.procs`, `tasks`, `freezer.state`.
- `AppLauncher`: подгруппы cgroup2 (`desk`, `apps`) остаются, если есть `cgroup.freeze` **или** морозильник v1;
  программа, которая морозится со столом, ещё до exec пишет себя и в `/dev/freezer/desk/cgroup.procs`;
  `freezeDesk` — `freezer.state` `FROZEN`/`THAWED` вместо `cgroup.freeze`. Pixel — без изменений.
- Юнит службы: второй `ExecStop` — оттаять v1 (замороженной в v1 программе не дойдёт и SIGKILL).

## Проверка

Оболочка с `NAOMI_WEB_FREEZE_S=20`, браузер стола по ссылке (`org.naomi.Web.Open`), без зрителя — в журнале
«программы стола заморожены ядром», `freezer.state` — `FROZEN`, процессы браузера в `/dev/freezer/desk`.
