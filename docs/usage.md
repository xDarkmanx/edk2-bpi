# Using the UEFI on the Banana Pi BPI-R4

English | [Русская версия](usage_ru.md)

## Console and keys

Everything is controlled over UART (USB-C, 115200 8n1), text interface.

| Moment | Key | Action |
|---|---|---|
| Front Page, line `Setup (ESC/F2)   Shell (F1)   Continue (Enter)` | `Esc` or `F2` | Boot Manager / Setup (UiApp) |
| same | `F1` | UEFI Shell |
| same | `Enter` | continue booting by BootOrder right away |
| same | nothing | after 5 seconds — auto boot |
| in the menus | arrows, `Enter`, `Esc` | navigation; `Esc` — back / exit; in the Shell — `exit` |

Terminal: any VT100+ emulator. In picocom the function keys work out of the box;
when sending from a script: F1 = `ESC O P`, F2 = `ESC O Q`, arrow down = `ESC [ B`, up = `ESC [ A`.

The Front Page shows a board banner: product name, manufacturer, CPU and speed,
firmware version, memory size — from the SMBIOS tables the firmware builds from the
ID EEPROM data.

## Setup (UiApp)

`Esc`/`F2` → the menu:

- **Continue** — continue booting; **Boot Manager** — the list of boot options;
- **Device Manager** → **Board Options** — how the board is populated: the storage device, the second
  network port, the Wi-Fi module (see "Device tree and overlays" below);
- **Device Manager** → **ID EEPROM** — the board data in the ID EEPROM (ONIE TlvInfo):
  Product Name, Part Number, Serial Number, Manufacturer, Vendor, Country Code,
  Base MAC, number of MAC addresses. The editable fields are written to the EEPROM when the
  changes are saved (in Setup: `F10` — save, `Y` — confirm). The fields marked "not editable"
  are read-only (Platform Name, number of MAC addresses);
- **Boot Maintenance Manager** — boot order, timeout, console.

Attention: **UEFI variables do not survive a reboot yet** (there is no non-volatile
storage — they live in RAM). Settings, BootOrder and `Boot####` entries are reset on every
power cycle. The OS therefore boots through the standard removable path, without variables.

## Booting an operating system

The firmware goes through all FAT file systems (SD, USB) and looks for
`\EFI\BOOT\BOOTAA64.EFI` on each — an entry for it appears in the Boot Manager as
"UEFI Misc Device" / "UEFI USB Device". The firmware image does not create an ESP — the installer
does (or you yourself: a partition with type EF00, FAT32). GRUB or another EFI loader just has
to be put at this path:

```
ESP
└── EFI
    └── BOOT
        └── BOOTAA64.EFI        ← GRUB (package grub-efi-arm64) or a kernel with the EFI stub
```

GRUB is installed the usual way: `grub-install --removable --target=aarch64-efi --efi-directory=/boot/efi`,
the configuration is `/boot/efi/EFI/BOOT/grub.cfg` (without `update-grub`, which writes
`Boot####` into the NVRAM — they would not survive anyway).

**The kernel must contain the MT7988 drivers** (`COMMON_CLK_MT7988`, `PINCTRL_MT7988`,
`MTK_ETH`, `MTK_SDIO/MTK_MMC`, `MTK_XHCI` …). The stock Debian kernel has none — the kernel
boots over EFI, sees the DTB and 4 CPUs, but "falls silent" without a console and disks.
The verified option is the netrix kernel (6.12.x) for this board.

The firmware hands the device tree to the OS through EBBR (configuration table `gFdtTableGuid`):
in the kernel log `EFI stub: Using DTB from configuration table`, `Machine model: Banana Pi BPI-R4`.
SMP (4 cores), EFI runtime (reboot/shutdown from the OS), SMBIOS work.

### Device tree and overlays

The DTB the OS gets is assembled by the firmware from
`sources/edk2-platforms/Platform/BananaPi/BPI-R4/DeviceTree/`:

- the board and SoC dtsi files of the vanilla Linux kernel named in `configs/dts-source.conf`
  (`make dts-sync` copies them unchanged; v7.3.8 at the moment);
- the board DTS of the firmware on top of them (`bpi-r4.dts`): what every BPI-R4 has and the
  SPI NAND layout of the firmware image;
- the overlays selected in Setup → Device Manager → **Board Options**, merged at ReadyToBoot:

| Option | Overlays |
|---|---|
| Storage device: SD card / eMMC | `bpi-r4-sd` / `bpi-r4-emmc` (MSDC0) |
| Port type: SFP+ cage / 2.5GbE | `bpi-r4-sfp2` / `bpi-r4-2g5` (gmac1) |
| Wi-Fi module fitted | `bpi-r4-wifi` (BPI-R4-NIC-BE14: two mt7996 radios, their MAC EEPROMs, 12 V) |

The selection is kept in the UEFI variable `BpiR4BoardOptions` (defaults: SD card, SFP+,
Wi-Fi fitted) and applies to the OS loader started after it is saved, no reset needed. The eMMC
choice describes the storage to the OS only: the firmware itself boots from the SD card until
`MsdcDxe` learns eMMC.

Overlays found on the file system the OS loader is loaded from are applied after them, and a DTB
found there replaces everything:

| Path on the ESP/USB (relative to the file system root) | What it does |
|---|---|
| `dtb\mt7988a-bananapi-bpi-r4.dtb` | replaces the built-in DTB completely |
| `dtb\overlays\*.dtbo` | applies the overlays in file name order |
| `dtb\overlays\mt7988a-bananapi-bpi-r4\*.dtbo` | board-specific overlays, after the common ones |

To check which DTB the OS will get and to look at it, use the Shell: `devtree` (list of
configuration tables), `dh -p SimpleFileSystem`, `map -r`.

## UEFI Shell

`F1` on the Front Page. Useful commands:

| Command | What it does |
|---|---|
| `map -r` | show partitions/disks (`FS0:`, `FS1:` …, `BLK2` etc.) |
| `FS0:` | switch to a partition; `ls`, `cd`, `type file` — the usual file operations |
| `dh -p UsbIo` | list the USB devices (modem, card reader, hub) |
| `devtree` | show the DTB from the configuration table |
| `nandupdate [-t] [-y]` | write the firmware into the SPI NAND from the SD card (partitions `bl2-snand`, `fip`): the FIP first, then BL2; the board boots from the NAND afterwards. `-t` checks only; `nandupdate -e` erases the first block of the NAND so the BootROM boots from the SD card again |
| `dmem <address> [size]` | memory dump; `mm <address> <value> -w 4` — write (careful!) |
| `reset` / `reset -s` | reboot / shutdown through PSCI (a check of ResetSystem) |
| `exit` | back to the menu |

## What works on the board (for a quick check)

- SD card: `map -r` shows the partitions, `FS0:` opens, `BOOTAA64.EFI` boots from SD;
- USB: the on-board VL822 hub — Quectel RM520N modem (M.2 B-key), card reader, hotplug
  (insert a card — a new `FSx:` appears), boot from a USB stick;
- NVMe: an SSD in the M.2 slot — `map -r` lists the disk and its partitions, a `UEFI <model>` boot option
  appears (to boot from it the SSD needs an ESP with `\EFI\BOOT\BOOTAA64.EFI`; the firmware creates nothing);
- EEPROM: Device Manager → ID EEPROM — the fields are read and saved;
- DTB: `devtree` shows the table; the OS starts with 4 CPUs;
- UEFI variables: `setvar Test -guid 2F8C4E6A-7B1D-4C93-A5E2-8D0B3F6C1A97 -nv -bs =0x42`, `reset`, then
  `dmpstore -guid 2F8C4E6A-7B1D-4C93-A5E2-8D0B3F6C1A97 Test` shows the value again (the log has
  `SnfiNand: image written to copy ...` and `SnfiNand: image loaded from copy ...`);
- SPI NAND: `nandupdate` from the SD card, `reset` — the board boots from the NAND at DIP 1/1 without
  the card (verified 2026-12-30, cold boot); `nandupdate -e`, `reset` — back to the SD card at the
  same position (verified the same day);
- reset/shutdown: `reset`, `reset -s`, `reboot` from the OS.

## Limitations of the current version

- eMMC does not work: the MSDC0 bus on the board is switched by pins between the SD slot and eMMC,
  the SD slot is selected by default;
- no network (PXE/HTTP Boot);
- under the firmware from the SPI NAND the SD slot does not work yet (BL2 built for the NAND does not
  set the MSDC pads and clocks up): the updates of the NAND go through the USB card reader;
- the UEFI variables live in the SPI NAND at 0x980000-0xB00000. The device tree published by the firmware
  declares the areas of the firmware (`fip`, `uefi-nv`) and starts the `ubi` partition of the OS at
  0xB00000, so an OS installed through this firmware leaves them alone. The vendor image thinks otherwise:
  its device tree spreads UBI over the whole flash from 2 MiB, so after the vendor loader or its OS has run,
  both copies are unreadable (`SnfiNand: copy N header unreadable` in the log) and the firmware starts
  with an empty store. A vendor image in the NAND and the UEFI variables do not coexist;
- text console only (UART).
