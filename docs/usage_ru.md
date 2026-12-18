# Использование UEFI на Banana Pi BPI-R4

[English version](usage.md) | Русская версия

## Консоль и клавиши

Всё управление — по UART (USB-C, 115200 8n1), текстовый интерфейс.

| Момент | Клавиша | Действие |
|---|---|---|
| Front Page, строка `Setup (ESC/F2)   Shell (F1)   Continue (Enter)` | `Esc` или `F2` | Boot Manager / Setup (UiApp) |
| то же | `F1` | UEFI Shell |
| то же | `Enter` | сразу продолжить загрузку по BootOrder |
| то же | ничего | через 5 секунд — авто-загрузка |
| в меню | стрелки, `Enter`, `Esc` | навигация; `Esc` — назад / выход; в Shell — `exit` |

Терминал: любой эмулятор VT100+. В picocom функциональные клавиши работают из коробки;
при отправке из скрипта: F1 = `ESC O P`, F2 = `ESC O Q`, стрелка вниз = `ESC [ B`, вверх = `ESC [ A`.

Front Page показывает баннер платы: название продукта, производитель, CPU и частоту,
версию прошивки, объём памяти — из SMBIOS-таблиц, которые прошивка строит по данным
ID EEPROM.

## Setup (UiApp)

`Esc`/`F2` → меню:

- **Continue** — продолжить загрузку; **Boot Manager** — список вариантов загрузки;
- **Device Manager** → **ID EEPROM** — данные платы в ID EEPROM (ONIE TlvInfo):
  Product Name, Part Number, Serial Number, Manufacturer, Vendor, Country Code,
  Base MAC, количество MAC-адресов. Изменяемые поля записываются в EEPROM при сохранении
  (в Setup: `F10` — сохранить, `Y` — подтвердить). Поля со значением «not editable»
  только читаются (Platform Name, число MAC-адресов);
- **Boot Maintenance Manager** — порядок загрузки, задержка, консоль.

Внимание: **переменные UEFI пока не сохраняются между перезагрузками** (нет
энергонезависимого хранилища — они живут в RAM). Настройки, BootOrder и записи `Boot####`
сбрасываются при каждом включении. Загрузка ОС поэтому идёт по стандартному
removable-пути, без записи переменных.

## Загрузка операционной системы

Прошивка перебирает все файловые системы FAT (SD, USB) и на каждой ищет
`\EFI\BOOT\BOOTAA64.EFI` — запись об этом появляется в Boot Manager как
«UEFI Misc Device» / «UEFI USB Device». Образ прошивки ESP не создаёт — это делает установщик
(или вы сами: раздел с кодом EF00, FAT32). GRUB или другой EFI-загрузчик достаточно
положить по этому пути:

```
ESP
└── EFI
    └── BOOT
        └── BOOTAA64.EFI        ← GRUB (пакет grub-efi-arm64) или ядро с EFI stub
```

GRUB ставится штатно: `grub-install --removable --target=aarch64-efi --efi-directory=/boot/efi`,
конфигурация — `/boot/efi/EFI/BOOT/grub.cfg` (без `update-grub`, который пишет
`Boot####` в NVRAM — они всё равно не сохранятся).

**Ядро должно содержать драйверы MT7988** (`COMMON_CLK_MT7988`, `PINCTRL_MT7988`,
`MTK_ETH`, `MTK_SDIO/MTK_MMC`, `MTK_XHCI` …). В штатном ядре Debian их нет — ядро
загрузится по EFI, увидит DTB и 4 CPU, но «замолчит» без консоли и дисков.
Проверенный вариант — ядро netrix (6.12.x) для этой платы.

Прошивка отдаёт ОС устройство-дерево по EBBR (configuration table `gFdtTableGuid`):
в логе ядра `EFI stub: Using DTB from configuration table`, `Machine model: Banana Pi BPI-R4`.
SMP (4 ядра), EFI runtime (перезагрузка/выключение из ОС), SMBIOS работают.

### Устройство-дерево и оверлеи

В прошивку встроен DTB платы — `mt7988a-bananapi-bpi-r4.dts` из ядра Linux
(`sources/edk2-platforms/Platform/BananaPi/BPI-R4/DeviceTree/`). Перед загрузкой ОС
`FdtPlatformDxe` смотрит на файловую систему, с которой грузится образ, и применяет
(поверх встроенного):

| Путь на ESP/USB (относительно корня ФС) | Что делает |
|---|---|
| `dtb\mt7988a-bananapi-bpi-r4.dtb` | заменяет встроенный DTB целиком |
| `dtb\overlays\*.dtbo` | применяет оверлеи в порядке имён файлов |
| `dtb\overlays\mt7988a-bananapi-bpi-r4\*.dtbo` | оверлеи конкретной платы, после общих |

Проверить, какой DTB уйдёт ОС, и посмотреть его можно в Shell: `devtree` (список
configuration tables), `dh -p SimpleFileSystem`, `map -r`.

## UEFI Shell

`F1` на Front Page. Полезное:

| Команда | Что делает |
|---|---|
| `map -r` | показать разделы/диски (`FS0:`, `FS1:` …, `BLK2` и т. п.) |
| `FS0:` | перейти на раздел; `ls`, `cd`, `type файл` — обычные файловые операции |
| `dh -p UsbIo` | перечислить USB-устройства (модем, кардридер, хаб) |
| `devtree` | показать DTB из configuration table |
| `dmem <адрес> [размер]` | дамп памяти; `mm <адрес> <значение> -w 4` — запись (осторожно!) |
| `reset` / `reset -s` | перезагрузка / выключение через PSCI (проверка ResetSystem) |
| `exit` | назад в меню |

## Что работает на плате (для быстрой проверки)

- SD-карта: `map -r` показывает разделы, `FS0:` открывается, с SD грузится `BOOTAA64.EFI`;
- USB: встроенный хаб VL822 — модем Quectel RM520N (M.2 B-key), кардридер, hotplug
  (вставьте карту — появится новый `FSx:`), загрузка с USB-флэки;
- EEPROM: Device Manager → ID EEPROM — поля читаются и сохраняются;
- переменные UEFI: `setvar Test -guid 2F8C4E6A-7B1D-4C93-A5E2-8D0B3F6C1A97 -nv -bs =0x42`, `reset`, затем
  `dmpstore -guid 2F8C4E6A-7B1D-4C93-A5E2-8D0B3F6C1A97 Test` снова показывает значение (в логе —
  `SnfiNand: image written to copy ...` и `SnfiNand: image loaded from copy ...`);
- сброс/выключение: `reset`, `reset -s`, `reboot` из ОС.

## Ограничения текущей версии

- eMMC не работает: шина MSDC0 на плате переключается выводами между SD-слотом и eMMC,
  по умолчанию выбран слот SD;
- нет сети (PXE/HTTP Boot), NVMe/PCIe; сама прошивка грузится с SD-карты (загрузка с SPI NAND
  пока не сделана, там хранятся только переменные UEFI);
- только текстовая консоль (UART).
