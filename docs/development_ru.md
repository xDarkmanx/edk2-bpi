# Устройство проекта и разработка

[English version](development.md) | Русская версия

## Как собирается прошивка

Проект — «надстройка» над двумя upstream-деревьями. В репозитории лежат только
платформа EDK2 (`sources/edk2-platforms/`, по раскладке tianocore edk2-platforms), патчи и скрипты; исходники TF-A и EDK2 скачиваются по фиксированным
коммитам.

```
configs/<comp>-source.conf   REPO, BRANCH, COMMIT — что скачивать
scripts/fetch.sh             скачивает ровно COMMIT (git init + fetch --depth 1 <sha>)
sources/atf, sources/edk2-core рабочие деревья (не в git проекта, пересоздаются fetch)
sources/edk2-platforms       наша платформа (в git проекта; единственное в sources/, что нельзя удалять)
patches/<comp>/series        список патчей, применяются patch -p1 из корня дерева
scripts/build-atf.sh         TF-A: make PLAT=mt7988 BOOT_DEVICE=sdmmc DRAM_USE_DDR4=1 ... → BL2 + FIP
scripts/build-edk2.sh        EDK2: BaseTools + build -p Platform/BananaPi/BPI-R4/BPI_R4.dsc → BL33_AP_UEFI.Fv
scripts/create-sd-image.sh   GPT-образ с bl2/bl2-snand/fip (разделы под ОС делает установщик)
```

Дерево ядра называется `edk2-core`, а не `edk2`: EDK2 сверяет пути с WORKSPACE по строковому префиксу,
и соседний `edk2-platforms` был бы принят за каталог внутри `edk2`. Сборка отказывается работать при таких
префиксах (`scripts/build-edk2.sh`).

Компиляция — в Docker-контейнере (`Dockerfile`: Debian trixie, `gcc-aarch64-linux-gnu`,
device-tree-compiler, u-boot-tools (mkimage), parted/gdisk и т. д.),
чтобы результат не зависел от хоста. Загрузка исходников и патчи работают на хосте.

Что от чего зависит:

- BL2 (TF-A) читает FIP с SD по смещению раздела `fip`, грузит BL31 в TZRAM и BL33
  по адресу `0x41e00000` (столько же, сколько считает EDK2 своим `PcdFdBaseAddress`).
- EDK2 собирается как BL33: SEC → PrePi (PrePiLib платформы поднимает UART, память,
  MMU, готовит HOB) → DXE → BDS. Все драйверы SoC — наши, в `sources/edk2-platforms/`.
- FIP собирает TF-A из `BL33=uefi-bl33.Fv` (копия `output/edk2/BL33_AP_UEFI.Fv`).

## Пины исходников

Версии фиксируются в `configs/atf-source.conf` и `configs/edk2-source.conf`. Дерево
никогда не «едет» за веткой: `make fetch-all` приводит его ровно к `COMMIT`.

Обновить версию:

```bash
# 1. Новый коммит в configs/<comp>-source.conf
make <comp>-fetch               # дерево переключится
make <comp>-clean               # снять старые патчи и сборку
make <comp>-patches-apply       # если патч не лёг — поправить (см. ниже)
make uefi-image                 # проверить на плате
```

TF-A берётся из дерева Frank Wunderlich (`frank-w/u-boot`, ветки `mtk-atf-*`):
upstream TF-A плюс платформенные патчи MediaTek APSOC (BL2 с DRAM, драйверы загрузки).
Сборка не использует его `build.sh`, а вызывает `make` с явными флагами:

| Флаг | Значение |
|---|---|
| `PLAT=mt7988` | SoC |
| `BOOT_DEVICE=sdmmc` | где BL2 ищет FIP (также `spim-nand`, `emmc`, `nor` — в проекте не отлаживались) |
| `DRAM_USE_DDR4=1` | плата с DDR4 (не DDR3) |
| `DRAM_USE_COMB=1` | комбинированный модуль DRAM (сам определяет чипы, вместо раздельных модулей по размерам) |
| `DDR4_4BG_MODE=1` | 8 GiB (4-bank-group чипы); `RAM=4g` убирает флаг |
| `USE_MKIMAGE=1`, `MKIMAGE=/usr/bin/mkimage` | BL2 в формате, который принимает BootROM |
| `BUILD_STRING=…` | строка после версии в `NOTICE: BL2: v2.14.0(release):…` |

## Патчи

Патч — обычный `git diff` (или `diff -u`) относительно чистого дерева на запиненном
коммите. Файлы лежат в `patches/<comp>/`, порядок и состав задаёт `series`
(по одному имени файла на строку, `#` — комментарий). Применение идемпотентно:
`make <comp>-patches-apply` можно запускать повторно, уже применённые патчи пропускаются.

### Сделать новый патч

```bash
make atf-clean                         # чистое дерево на COMMMIT (то же для edk2)
make atf-patches-apply                 # applied: всё, что уже в series
cd sources/atf && <правки> && git diff > ../../patches/atf/1002-краткое-имя.patch
```

Затем добавить имя файла в `patches/atf/series` и проверить с чистого дерева:

```bash
make atf-patches-apply-safe && make atf-info
```

Требования к патчу:

- Заголовок в стиле git: `Subject: [PATCH 1/1] <пакет>: <что сделано>` и текст
  **почему** (что наблюдается на плате без патча), затем `Signed-off-by: Имя <email>`.
  Патчи EDK2 оформлены так, чтобы их можно было отправить в tianocore как есть.
- Один патч — одна логическая правка; нумерация `NNNN-<пакет>-<суть>.patch`.
- Правки в EDK2: файлы upstream в CRLF. Добавляемые строки (`+`) должны оставаться
  CRLF — `git diff` изнутри дерева сохраняет байты как есть; не «нормализуйте» патч
  редактором. После правки патча руками проверяйте число строк в заголовках хуков
  (`@@ -a,b +c,d @@`) — `patch` не применит хук, если счётчик не совпадает.

### Что сейчас в патчах

`patches/atf/1001-bl33-16mb-size-limit.patch` — BL2 ограничивает BL33 двумя мебибайтами
(`image_max_size = 0x200000`), EDK2 туда не помещается. Лимит поднят до 16 МиБ (до
ramoops/TZRAM там свободно ~18 МиБ), буфер распаковки FIP — с 4 до 8 МиБ (до буфера
блочного ввода-вывода `0x41000000`, больше нельзя). FIP с BL33 > 2 МиБ грузится только
этим BL2. Числа (`0x41e00000`, `0x40800000`, `0x41000000`) — из
`plat/mediatek/apsoc_common/bl2/bl2_plat_setup.*` дерева TF-A.

`patches/edk2/` — перечислены в README. Платформа при этом рассчитана на пропатченное
дерево: например, `FrontPageCustomizeLib` (библиотечный класс из патча 0001) нужна
`BpiR4FrontPageLib`; на чистом EDK2 сборка не пройдёт.

## Платформа EDK2 (`sources/edk2-platforms/`)

Раскладка повторяет edk2-platforms: пакеты `Silicon/<вендор>/<SoC>` и `Platform/<плата>`.

| Каталог | Содержимое |
|---|---|
| `Silicon/MediaTek/MT7988/MT7988.dec` | PCD SoC: адреса блоков, частоты, `PcdDeviceTreeName` |
| `Silicon/MediaTek/MT7988/Library/` | `PlatformLib` (PrePi: память, UART, MMU), `MemoryInitPeiLib`, `ResetSystemLib` (PSCI), `Mt7988I2cLib`, `Mt7988GpioLib`, `TlvEepromLib` |
| `Silicon/MediaTek/MT7988/Drivers/` | `MsdcDxe` (SD), `Mt7988UsbDxe` (xHCI), `FdtPlatformDxe` (DTB и оверлеи), `SnfiNandDxe` (переменные UEFI в SPI NAND, протокол флэша), `NandUpdateDxe` (команда Shell `nandupdate`) |
| `Silicon/MediaTek/MT7988/MT7988.fdf` | состав FV: DXE FV, компактный FV, apriori |
| `Silicon/MediaTek/MediaTek.dsc.inc` | общая часть DSC: библиотеки, PCD, модули ядра (MdeModulePkg) |
| `Silicon/MediaTek/Library/` | `PlatformBootManagerLib` (клавиши, баннер, порядок загрузки), `PlatformHookLib` |
| `Platform/BananaPi/BPI-R4/BPI_R4.dsc` | DSC платы: подключает `MediaTek.dsc.inc`, библиотеки платы, `FvMainModules` |
| `Platform/BananaPi/BPI-R4/Library/` | `BpiR4FrontPageLib` (баннер Front Page из SMBIOS/EEPROM) |
| `Platform/BananaPi/BPI-R4/Drivers/` | `BpiR4Dxe` (ID EEPROM по I2C, SMBIOS, протокол board id), `BpiR4HiiDxe` (форма «ID EEPROM»), `BpiR4BoardOptionsDxe` (форма «Board Options»: накопитель, второй порт, Wi-Fi — список оверлеев для `FdtPlatformDxe`) |
| `Platform/BananaPi/BPI-R4/DeviceTree/` | устройство-дерево, которое публикует прошивка: `devicetree/` и `include/` — dtsi-файлы и заголовки dt-bindings ванильного ядра (`tools/sync-dts.py`, `make dts-sync`; пин в `configs/dts-source.conf`), `bpi-r4.dts` — DTS платы самой прошивки, `overlays/` — оверлеи, из которых выбирает «Board Options»; EDK2 DTC собирает их в RAW-файлы тома |

Правила кода:

- комментарии и идентификаторы — на английском; стиль EDK2 (отступ 2, `IN/OUT/OPTIONAL`,
  имя функции на отдельной строке); каждый файл с `/** @file … */`, `Copyright` и
  `SPDX-License-Identifier: BSD-2-Clause-Patent`;
- TF-A-стиль макросов `BIT(n)`, `U(x)`, `GENMASK` в EDK2 не существует — используйте
  `BITn`, `SIZE_…`, `BASE_…`;
- EFI-протоколы: `UsbIo->UsbControlTransfer(This, Request, Direction, Timeout, Data,
  DataLength /*по значению*/, &Status)` — семь аргументов;
- PCD типа `VOID*` с GUID — 16 байт в памяти (Data1–Data3 в LE), не struct-инициализатор;
- VFR: `<Uefi/UefiMultiPhase.h>` вместо `<Uefi.h>`; `class` — ключевые слова VfrCompile
  (`DISK_DEVICE`, `NON_DEVICE`…), а не `EFI_*_CLASS`; результат VFR — `<имя>.c` с массивом
  `<имя>Bin[]`, для него нужен `extern UINT8 <имя>Bin[];`.

### Статическая проверка без сборки

```bash
make edk2-fetch && make edk2-patches-apply    # один раз
make preflight
```

`tools/preflight.py` обходит DSC/FDF платформы и проверяет: разрешаются ли библиотечные
классы и INF, объявлены ли PCD/GUID/протоколы в пакетах модуля, все ли компоненты DSC
попали в FV, нет ли TF-A-макросов, вызовов необъявленных функций, неиспользуемых
переменных, типичных ошибок VFR и точки входа. Ожидаемый результат — `problems: 0`.
Проверка написана по ошибкам, которые до этого находились только на плате, и экономит
цикл «сборка → прошивка → UART».

## Отладка на плате

- Собирайте `EDK2_BUILD=DEBUG`: в UART идёт журнал SEC/DXE (`DEBUG ((DEBUG_INFO, …))`).
  `RELEASE` — молчит, только Front Page.
- Лог пишите в файл с самого старта — так проще искать, где остановились:
  `stty -F /dev/ttyACM0 115200 raw -echo; cat /dev/ttyACM0 | tee serial.log &`.
- Если после `BL31: …` тишина — EDK2 упал до инициализации UART (PrePi) или BL2 не
  загрузил BL33 (неверный размер/адрес FIP). `dmem` в Shell, `devtree`, `dh -p …`.
- Смотреть, что видит Linux на том же железе, удобно с ядром netrix по SSH:
  топология USB (`lsusb -t`), DTS (`/proc/device-tree`), регистры (`devmem`).

## Лицензия и вклад

Код проекта — BSD-2-Clause-Patent (как EDK2/TF-A). Новые файлы — с этим SPDX.
Перенесённое из ядра Linux (DTS) остаётся под `GPL-2.0-only OR MIT`, используется MIT.
Из Linux/U-Boot (GPL) в платформу переносится только знание регистров и алгоритмов,
свой текст; дословный перенос кода делал бы файл GPL.
