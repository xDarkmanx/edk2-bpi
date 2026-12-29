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

Проверено на плате (BPI-R4, 8 GiB DDR4):

- старт EDK2 из BL31, определение объёма RAM, UART-консоль, сброс и выключение через PSCI;
- SD-карта (MSDC) — загрузка с ESP, файловые системы FAT в Shell и Setup;
- USB 3.0 (xHCI) вместе с впаянным в плату хабом VL822: модем, кардридер, hotplug, загрузка с USB;
- NVMe SSD в слоте M.2 (PCIe Gen3 x1 — корневой комплекс SoC): диск, его GPT-разделы и пункт загрузки;
- ID EEPROM (ONIE TlvInfo) — просмотр и правка в Setup (Device Manager → ID EEPROM);
- устройство-дерево (DTB) для ОС: собирается в прошивку из dtsi-файлов ванильного ядра Linux
  (`make dts-sync`) и DTS платы самой прошивки; комплектация платы (SD-карта или eMMC, второй
  порт SFP+ или 2.5GbE, модуль Wi-Fi) выбирается в Setup — «Board Options» — и подмешивается
  оверлеями; отдаётся через EBBR configuration table, DTB и оверлеи можно переопределять с ESP;
- энергонезависимые переменные UEFI в SPI NAND: BootOrder, Boot#### и опции, заданные загрузчиком ОС,
  переживают перезагрузку и снятие питания (сама прошивка пока грузится с SD).

Пока нет:

- загрузки с SPI NAND (там пока живут только переменные UEFI; прошивка грузится с SD);
- сохранности переменных при запуске заводского образа: его раздел UBI накрывает весь SPI NAND после 2 МиБ, и
  после запуска заводского загрузчика или его ОС переменные пропадают (прошивка заводит чистое хранилище);
- eMMC (шина MSDC0 делится с SD-картой — нужен переключатель выводов и правка драйвера);
- сеть (SNP/HTTP Boot), графика.

## Компоненты и версии

Исходники не хранятся в репозитории — `make fetch-all` скачивает ровно те коммиты,
на которых проект собирается и проверяется. Пины — в `configs/`:

| Компонент | Репозиторий, ветка | Коммит | Что даёт |
|---|---|---|---|
| TF-A (MediaTek APSOC) | `frank-w/u-boot`, `mtk-atf-2026` | `5ef7f379d5d9` | BL2 + BL31, FIP |
| EDK2 | `tianocore/edk2`, `master` | `2970e5699ba6` | BL33, BaseTools |
| Платформа EDK2 | `sources/edk2-platforms/` (в этом репозитории, в git) | — | `Silicon/MediaTek/MT7988`, `Platform/BananaPi/BPI-R4` |

Небольшие правки upstream-деревьев лежат патчами в `patches/` и применяются при сборке.

> Пин TF-A переведён с `mtk-atf-2025` (`b03fcfbc2285`, TF-A 2.12, проверен на плате)
> на `mtk-atf-2026` (`5ef7f379d5d9`, TF-A 2.14) 18.12.2026 и проходит проверку на плате.
> Если новая версия ведёт себя иначе — откатите `ATF_COMMIT` в `configs/atf-source.conf`.

## Что нужно

- хост x86_64 с Linux, Docker (сборка идёт в контейнере), `git`, `make`, `python3`
  (для `make preflight`) и около 2 ГиБ под исходники;
- Banana Pi BPI-R4, SD-карта (≥ 1 ГиБ), USB-UART платформы (порт USB-C, 115200 8n1).

## Сборка

```bash
git clone https://github.com/xDarkmanx/edk2-bpi.git
cd edk2-bpi

make docker-build      # образ Docker с кросс-компилятором aarch64 (один раз, ~10 минут)
make fetch-all         # TF-A и EDK2 на запиненных коммитах (на хосте, ~400 МиБ)
make uefi-image        # EDK2 → BL2 + FIP → образ SD
```

Полный список целей и параметров — `make help`. Результаты:

| Файл | Что это |
|---|---|
| `output/images/bpi-r4-sdmmc-8g-uefi-<дата>.img` | готовый образ прошивки, 24 МиБ (GPT + BL2 + FIP) |
| `output/atf/bl2-sdmmc-8g-uefi.img` | BL2 — в раздел `bl2` |
| `output/atf/fip-sdmmc-8g-uefi.bin` | FIP: BL31 + BL33 (EDK2) — в раздел `fip` |
| `output/edk2/BL33_AP_UEFI.Fv` | EDK2 как BL33 (то, что кладётся в FIP) |
| `output/edk2/build-DEBUG.log` | полный лог сборки EDK2 |

Параметры: `RAM=4g|8g` (по умолчанию 8g), `EDK2_BUILD=DEBUG|RELEASE` (DEBUG — подробный лог
в UART), `IMAGE_MB=24`, `COMPRESS=1` (сжать BL31/BL33 внутри FIP либо готовый образ для
`create-sd-image`). Сборка без образа SD: `make edk2-build` и `make atf-build`.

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
|  | свободно | с 47104 | под ОС: установщик создаёт здесь ESP (`EFI/BOOT/BOOTAA64.EFI`, `dtb/`) и системные разделы |

Образ занимает 24 МиБ. На карте большего размера резервная GPT остаётся на отметке 24 МиБ;
`sudo sgdisk -e /dev/sdX` переносит её на реальный конец карты (Debian-установщик делает это сам).

## Структура проекта

```
configs/          пины исходников: <компонент>-source.conf (REPO, BRANCH, COMMIT)
patches/atf/      патчи TF-A (series + *.patch, patch -p1 из корня дерева)
patches/edk2/     патчи tianocore/edk2 (то же)
scripts/          fetch, применение патчей, сборка TF-A и EDK2, образ SD
tools/            preflight.py — статическая проверка платформы без сборки
sources/
  edk2-platforms/  наша платформа EDK2 (в git):
    Silicon/MediaTek/MT7988/    драйверы (MsdcDxe, Mt7988UsbDxe, FdtPlatformDxe), библиотеки SoC
    Silicon/MediaTek/           общие библиотеки (PlatformBootManagerLib, PlatformHookLib), FDF-правила
    Platform/BananaPi/BPI-R4/   DSC/FDF платы, HII (ID EEPROM), DeviceTree/ (DTS из ядра Linux)
  atf/, edk2-core/ деревья TF-A и EDK2 (создаются make fetch-all, пересоздаются)
infra/            APT-сервер (aptly + гейтвей + панель) и будущий HTTP Boot — см. infra/README_ru.md
docs/             установка, использование, разработка (английский; *_ru.md — русский);
                  board/ — эталонные снимки с платы (устройства-деревья, config ядра, тексты даташита, дампы BL2/FIP)
output/           (создаётся при сборке) BL2, FIP, BL33, образы SD, логи
```

Из `sources/` в git лежит только `edk2-platforms/` — его не удалять (случайно удалённый возвращает
`git checkout -- sources/edk2-platforms`). `atf/` и `edk2/` — одноразовые: `make fetch-all` скачает заново.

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
Linux (DTS платы), сохраняют двойную лицензию `GPL-2.0-only OR MIT`; используется вариант MIT.
Патчи к EDK2 оформлены для отправки в tianocore (там требуется BSD-2-Clause-Patent).
Каталог `infra/` (APT-сервер aptly, гейтвей и панель) — MIT, см. [infra/LICENSE](infra/LICENSE).
