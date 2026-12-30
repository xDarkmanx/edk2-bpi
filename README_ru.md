# edk2-bpi — UEFI-прошивка для Banana Pi BPI-R4 (MediaTek MT7988A)

[English](README.md) | Русская версия

UEFI-прошивка на базе EDK2 (BL33) для одноплатного компьютера Banana Pi BPI-R4
(MediaTek MT7988A, ARM64). TF-A (BL2 + BL31) инициализирует DRAM и запускает EDK2 из
FIP на SD-карте; EDK2 предоставляет текстовый UEFI по UART, SD/USB-накопители, передачу
устройства-дерева по EBBR и загружает любой EFI-образ AArch64 (GRUB, EFI stub, установщики).

Прошивка заменяет U-Boot в роли BL33. Цепочка загрузки:

```
BootROM → BL2 (TF-A: инициализация DRAM, читает FIP с SD)
        → BL31 (TF-A: PSCI, runtime-сервисы)
        → BL33 = EDK2: UEFI-окружение (Shell, Setup, Boot Manager)
        → ОС: GRUB / EFI stub / установщик — по стандарту UEFI, DTB через EBBR
```

Интерфейс — текстовый, по UART (HDMI на плате нет): `Esc`/`F2` — Setup, `F1` — UEFI Shell,
`Enter` — продолжить загрузку.

## Статус

Проверено на плате (BPI-R4 с 8 GiB DDR4):

- старт EDK2 из BL31, определение объёма RAM, UART-консоль, сброс через PSCI;
- SD-карта (MSDC): файловые системы в Shell и Setup, загрузка загрузчика ОС с SD-карты;
- USB 3.0 (xHCI) вместе с впаянным в плату хабом VL822: модем, кардридер, hotplug, загрузка с USB;
- NVMe SSD в слоте M.2 (PCIe Gen3 x1 — корневой комплекс SoC): диск, его GPT-разделы и пункт загрузки;
- ID EEPROM (ONIE TlvInfo): читается при старте, просмотр и правка в Setup (Device Manager → ID EEPROM);
- Setup: Device Manager с формами платы, Front Page с баннером данных платы, UEFI Shell, Boot Manager;
  SMBIOS из EEPROM и RAM;
- энергонезависимые переменные UEFI в SPI NAND: BootOrder, Boot#### и опции, заданные загрузчиком ОС,
  переживают перезагрузку и снятие питания;
- GRUB установщика Debian стартовал с SD-карты и с USB;
- загрузка с SPI NAND (30.12.2026): `nandupdate` в UEFI Shell переносит BL2 для NAND и FIP с SD-карты
  в NAND, и плата грузится с NAND в положении DIP 1/1 без карты (холодный старт); SD-карта остаётся
  запасным вариантом, пока в NAND нет валидного BL2;
- устройство-дерево (DTB) для ОС отдаётся через EBBR configuration table — проверено 17.12.2026
  на DTB ядра платы; свой DTB и оверлеи берутся с файловой системы, с которой запускается загрузчик ОС.

Написано, плата ещё не подтвердила:

- устройство-дерево с 29.12.2026: DTB собирается из dtsi-файлов ванильного ядра Linux (v7.3.8,
  `make dts-sync`) и DTS платы самой прошивки; комплектация платы (SD-карта или eMMC, второй порт
  SFP+ или 2.5GbE, модуль Wi-Fi BPI-R4-NIC-BE14) выбирается в Setup — Device Manager → «Board Options» —
  и подмешивается оверлеями; форма видна в Device Manager (**проверено 29.12.2026**), ванильное ядро
  с этим DTB ещё не запускалось;
- доступ к хранилищу переменных прошивки из ОС в runtime;
- обновление SPI NAND из прошивки, работающей с него (через USB-ридер), и слот SD под этой прошивкой:
  BL2 для NAND не настраивает пады MSDC.

Пока нет:

- выключения (`reset -s`): BL31 отвечает «unsupported» и паникует — настоящее выключение идёт через PMIC;
- eMMC: вариант в «Board Options» описывает накопитель для ОС, сама прошивка с eMMC не грузится;
- сохранности переменных при запуске заводского образа: его раздел UBI накрывает весь SPI NAND после 2 МиБ, и
  после запуска заводского загрузчика или его ОС переменные пропадают (прошивка заводит чистое хранилище);
- графики (интерфейс текстовый, по UART; HDMI на плате нет).

## Компоненты и версии

Исходники не хранятся в репозитории — `make fetch-all` скачивает ровно те коммиты,
на которых проект собирается и проверяется. Пины — в `configs/`:

| Компонент | Репозиторий, ветка | Коммит | Что даёт |
|---|---|---|---|
| TF-A (MediaTek APSOC) | `frank-w/u-boot`, `mtk-atf-2026` | `5ef7f379d5d9` | BL2 + BL31, FIP |
| Исходники устройства-дерева | `torvalds`/stable, `linux-7.3.y` | `5c9866169944` (v7.3.8) | dtsi платы и SoC, заголовки dt-bindings — копируются в платформу через `make dts-sync` |
| EDK2 | `tianocore/edk2`, `master` | `2970e5699ba6` | BL33, BaseTools |
| Платформа EDK2 | `sources/edk2-platforms/` (в этом репозитории, в git) | — | `Silicon/MediaTek/MT7988`, `Platform/BananaPi/BPI-R4` |

Небольшие правки upstream-деревьев лежат патчами в `patches/` и применяются при сборке.

> Пин TF-A переведён с `mtk-atf-2025` (`b03fcfbc2285`, TF-A 2.12) на `mtk-atf-2026`
> (`5ef7f379d5d9`, TF-A 2.14) 18.12.2026 и с тех пор проверен на плате.
> Если новая версия ведёт себя иначе — откатите `ATF_COMMIT` в `configs/atf-source.conf`.

## Что нужно

- хост x86_64 с Linux, Docker (сборка идёт в контейнере), `git`, `make`, `python3`
  (для `make preflight`) и около 2 ГиБ под исходники;
- Banana Pi BPI-R4, SD-карта (≥ 1 ГиБ), USB-UART платформы (порт USB-C, 115200 8n1);
- только для `make dts-sync`: клон stable-дерева ядра в `sources/linux` с коммитом из
  `configs/dts-source.conf` (исходники устройства-дерева уже лежат в репозитории, клон нужен
  лишь чтобы сдвинуть пин).

## Сборка

```bash
git clone https://github.com/xDarkmanx/edk2-bpi.git
cd edk2-bpi

make docker-build      # образ Docker с кросс-компилятором aarch64 (один раз, ~10 минут)
make fetch-all         # TF-A и EDK2 на запиненных коммитах (на хосте, ~400 МиБ)
make uefi-image        # EDK2 → BL2 + FIP → образ SD (плата 8 GiB; RAM=4g — для платы с 4 GiB)
```

Полный список целей и параметров — `make help`. Результаты:

| Файл | Что это |
|---|---|
| `output/images/bpi-r4-sdmmc-<ram>-uefi-<дата>.img` | готовый образ прошивки, 25 МиБ (GPT + BL2 + FIP + BL2 для SPI NAND) |
| `output/atf/bl2-sdmmc-<ram>-uefi.img` | BL2 — в раздел `bl2` |
| `output/atf/bl2-snand-<ram>-uefi.img` | BL2 для SPI NAND — в раздел `bl2-snand`, оттуда в NAND командой `nandupdate` |
| `output/atf/fip-sdmmc-<ram>-uefi.bin` | FIP: BL31 + BL33 (EDK2) — в раздел `fip` |
| `output/edk2/BL33_AP_UEFI.Fv` | EDK2 как BL33 (то, что кладётся в FIP) |
| `output/edk2/build-DEBUG.log` | полный лог сборки EDK2 |

`<ram>` — `8g` или `4g`, объём DDR4, под который собран образ. Параметры: `RAM=4g|8g` (по умолчанию 8g, см. ниже), `EDK2_BUILD=DEBUG|RELEASE` (DEBUG — подробный лог
в UART), `IMAGE_MB=25`, `COMPRESS=1` (сжать BL31/BL33 внутри FIP либо готовый образ для
`create-sd-image`). Сборка без образа SD: `make edk2-build` и `make atf-build`.

### Плата с 4 GiB и плата с 8 GiB

BPI-R4 выпускается с 4 GiB и с 8 GiB DDR4. Для прошивки они различаются только инициализацией DRAM —
это дело BL2, поэтому под каждый объём собирается свой образ; `8g` — по умолчанию:

| Плата | Сборка | Образ |
|---|---|---|
| 8 GiB DDR4 (по умолчанию) | `make uefi-image` | `output/images/bpi-r4-sdmmc-8g-uefi-<дата>.img` |
| 4 GiB DDR4 | `make uefi-image RAM=4g` | `output/images/bpi-r4-sdmmc-4g-uefi-<дата>.img` |

- Различие — флаг `DDR4_4BG_MODE` инициализации DRAM в BL2 (включён для платы с 8 GiB); BL31 и EDK2
  одинаковы, настоящий объём RAM EDK2 определяет сам при старте.
- Что записано на карте, видно в загрузочном логе: `BL2: ... bpi-r4-uefi-sdmmc-<4g|8g>-<коммит>`;
  найденный объём RAM показывают баннер Front Page и SMBIOS.
- Образы обоих объёмов лежат в `output/` рядом; `atf-build` и `create-sd-image` тоже принимают `RAM=`.
- Проверено на плате: образ для 8 GiB. Сборка для 4 GiB на плате ещё не пробовалась.

Пошагово для новичка: [docs/installation_ru.md](docs/installation_ru.md) — записать карту
и первый запуск; [docs/usage_ru.md](docs/usage_ru.md) — работа с UEFI, загрузка ОС, DTB и оверлеи;
[docs/development_ru.md](docs/development_ru.md) — как устроен проект, патчи, смена версий.
(Английские версии — там же, без суффикса `_ru`.)

## Разметка SD-карты

| № | Раздел | Сектора (512 Б) | Содержимое |
|---|---|---|---|
| 1 | `bl2` | 34 … 8191 | BL2 (атрибут GPT 2 — его ищет BootROM) |
| 2 | `u-boot-env` | 8192 … 9215 | зарезервировано (не используется) |
| 3 | `factory` | 9216 … 13311 | зарезервировано (не используется) |
| 4 | `fip` | 13312 … 46079 | FIP, 16 МиБ (стоковый BL2 режет BL33 до 2 МиБ — снято патчем) |
| 5 | `bl2-snand` | 47104 … 49151 | BL2 для SPI NAND: `nandupdate` переносит его в NAND, с этого момента плата грузится оттуда |
|  | свободно | с 49152 | под ОС: установщик создаёт здесь ESP (`EFI/BOOT/BOOTAA64.EFI`, `dtb/`) и системные разделы |

Образ занимает 25 МиБ. На карте большего размера резервная GPT остаётся на отметке 25 МиБ;
`sudo sgdisk -e /dev/sdX` переносит её на реальный конец карты (Debian-установщик делает это сам).

Этот же образ — установщик прошивки в SPI NAND: загрузитесь с карты, `F1` — UEFI Shell, `nandupdate` —
команда записывает в NAND FIP и BL2 из раздела `bl2-snand` (сначала FIP, каждая страница читается назад,
переменные UEFI не трогаются), и со следующего сброса плата грузится с NAND — в положении DIP 1/1.
SD-карта остаётся запасным вариантом: BootROM уходит на неё, пока в NAND нет валидного BL2
(`nandupdate -e` делает именно это). Подробности — `docs/installation_ru.md`.

## Структура проекта

```
configs/          пины исходников: <компонент>-source.conf (REPO, BRANCH, COMMIT);
                  dts-source.conf — ядро, из которого берутся исходники устройства-дерева
patches/atf/      патчи TF-A (series + *.patch, patch -p1 из корня дерева)
patches/edk2/     патчи tianocore/edk2 (то же)
scripts/          fetch, применение патчей, сборка TF-A и EDK2, образ SD
tools/            preflight.py — статическая проверка платформы без сборки;
                  sync-dts.py — исходники устройства-дерева из ядра в платформу (make dts-sync)
sources/
  edk2-platforms/  наша платформа EDK2 (в git):
    Silicon/MediaTek/MT7988/    драйверы (MsdcDxe, Mt7988UsbDxe, FdtPlatformDxe, SnfiNandDxe, NandUpdateDxe), библиотеки SoC
    Silicon/MediaTek/           общие библиотеки (PlatformBootManagerLib, PlatformHookLib), FDF-правила
    Platform/BananaPi/BPI-R4/   DSC/FDF платы, формы платы (ID EEPROM, Board Options),
                                DeviceTree/ (dtsi ванильного ядра, DTS платы, оверлеи)
  atf/, edk2-core/ деревья TF-A и EDK2 (создаются make fetch-all, пересоздаются)
  linux/           клон ядра для make dts-sync (Makefile его не скачивает)
infra/            APT-сервер (aptly, гейтвей, панель) — см. infra/README_ru.md
docs/             установка, использование, разработка (английский; *_ru.md — русский);
                  board/ — эталонные снимки с платы (устройства-деревья, config ядра, тексты даташита, дампы BL2/FIP)
output/           (создаётся при сборке) BL2, FIP, BL33, образы SD, логи
```

Из `sources/` в git лежит только `edk2-platforms/` — его не удалять (случайно удалённый возвращает
`git checkout -- sources/edk2-platforms`). `atf/` и `edk2-core/` — одноразовые: `make fetch-all` скачает заново.

## Патчи

| Патч | Зачем |
|---|---|
| `atf/1001-bl33-16mb-size-limit` | BL2 режет BL33 двумя мебибайтами — EDK2 в них не помещается. Лимит поднят до 16 МиБ, буфер распаковки FIP — до 8 МиБ. FIP с BL33 > 2 МиБ грузится только с этим BL2 |
| `edk2/0001-UiApp-platform-hook` | хук платформы в Front Page UiApp (баннер с данными платы через `FrontPageCustomizeLib`) |
| `edk2/0002-XhciDxe-MaxESITPayload` | `MaxESITPayload` interrupt-эндпоинтов берётся из дескриптора (нужно для хабов MT7988) |
| `edk2/0003-UsbBusDxe-power-on-SS-hub-ports` | питание портов SuperSpeed-хаба при перечислении (без него устройства за VL822 не видны) |
| `edk2/0004-XhciDxe-schedule-interrupt-EP-MediaTek` | планировщик interrupt-эндпоинтов для xHCI MediaTek (параметры из DW5/DW6 контекста, как в `xhci-mtk-sch.c` Linux) — без него interrupt-устройства (хабы, клавиатура) не работают |
| `edk2/0005-DeviceManagerUiLib-blank-line` | пустая строка между заголовком «Devices List» и пунктами Device Manager |

Как добавить или обновить патч — [docs/development_ru.md](docs/development_ru.md).

## Лицензия

BSD-2-Clause-Patent — как у EDK2 и TF-A ([LICENSE](LICENSE)). Файлы, перенесённые из ядра
Linux (исходники устройства-дерева), сохраняют двойную лицензию `GPL-2.0-only OR MIT`; используется вариант MIT.
Патчи к EDK2 оформлены для отправки в tianocore (там требуется BSD-2-Clause-Patent).
Каталог `infra/` (APT-сервер aptly, гейтвей и панель) — MIT, см. [infra/LICENSE](infra/LICENSE).
