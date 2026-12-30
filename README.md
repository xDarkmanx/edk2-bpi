# edk2-bpi — UEFI firmware for the Banana Pi BPI-R4 (MediaTek MT7988A)

English | [Русская версия](README_ru.md)

EDK2-based UEFI firmware (BL33) for the Banana Pi BPI-R4 single-board computer
(MediaTek MT7988A, ARM64). TF-A (BL2 + BL31) initialises DRAM and starts EDK2 from the
FIP on the SD card; EDK2 provides a text UEFI over UART, SD/USB storage, an EBBR device
tree handover and boots any AArch64 EFI payload (GRUB, EFI stub, installers).

The firmware replaces U-Boot as BL33. Boot chain:

```
BootROM → BL2 (TF-A: DRAM init, reads the FIP from SD)
        → BL31 (TF-A: PSCI, runtime services)
        → BL33 = EDK2: UEFI environment (Shell, Setup, Boot Manager)
        → OS: GRUB / EFI stub / installer — by the UEFI standard, DTB through EBBR
```

The interface is text-only over UART (the board has no HDMI output): `Esc`/`F2` — Setup,
`F1` — UEFI Shell, `Enter` — continue booting.

## Status

Verified on the board (BPI-R4 with 8 GiB DDR4):

- EDK2 starts from BL31, RAM size detection, UART console, reset through PSCI;
- SD card (MSDC): the file systems in Shell and Setup, boot of an OS loader from the SD card;
- USB 3.0 (xHCI) together with the on-board VL822 hub: modem, card reader, hotplug, boot from USB;
- NVMe SSD in the M.2 slot (PCIe Gen3 x1 root complex of the SoC): the disk, its GPT partitions and a boot option;
- ID EEPROM (ONIE TlvInfo): read at start, viewed and edited in Setup (Device Manager → ID EEPROM);
- Setup: the Device Manager with the forms of the board, the Front Page with the banner of the board data,
  UEFI Shell, Boot Manager; SMBIOS from the EEPROM and the RAM;
- non-volatile UEFI variables in the SPI NAND: BootOrder, Boot#### and the options set from
  the OS loader survive a reboot and a power cycle;
- the GRUB of the Debian installer started from the SD card and from USB;
- booting from the SPI NAND (2026-12-30): `nandupdate` in the UEFI Shell takes the BL2 for the NAND and
  the FIP from the SD card into the NAND, and the board boots from the NAND at DIP 1/1 with the card
  removed (cold boot); the SD card stays the fallback while the NAND holds no valid BL2;
- the device tree (DTB) for the OS handed over through the EBBR configuration table — verified
  2026-12-17 with the DTB of the board kernel; a DTB and overlays of the user's own are taken
  from the file system the OS loader is started from.

Written, the board has not confirmed it yet:

- the device tree since 2026-12-29: the DTB is built from the dtsi files of the vanilla Linux kernel
  (v7.3.8, `make dts-sync`) and the board DTS of the firmware; how the board is populated (SD card
  or eMMC, SFP+ or 2.5GbE second port, the Wi-Fi module BPI-R4-NIC-BE14) is chosen in Setup —
  Device Manager → "Board Options" — and merged as overlays; the form is in the Device Manager
  (**verified 2026-12-29**), the vanilla kernel has not been started with this DTB yet;
- the variable store of the firmware reachable from the OS runtime;
- the update of the SPI NAND from the firmware running from it (through the USB card reader) and the
  SD slot under that firmware: BL2 built for the NAND does not set the MSDC pads up.

Not yet:

- powering off (`reset -s`): BL31 answers "unsupported" and panics — a real power-off goes through the PMIC;
- eMMC: the "Board Options" choice describes it to the OS; the firmware itself does not boot from eMMC;
- variables surviving the vendor image: its UBI partition covers the whole SPI NAND after 2 MiB, so once the
  vendor loader or its OS has run, the variables are gone (the firmware then starts an empty store);
- graphics (the interface is text over UART, the board has no HDMI output).

## Components and versions

The sources are not stored in the repository — `make fetch-all` downloads exactly the
commits the project is built and verified with. Pins are in `configs/`:

| Component | Repository, branch | Commit | Provides |
|---|---|---|---|
| TF-A (MediaTek APSOC) | `frank-w/u-boot`, `mtk-atf-2026` | `5ef7f379d5d9` | BL2 + BL31, FIP |
| Device tree sources | `torvalds`/stable, `linux-7.3.y` | `5c9866169944` (v7.3.8) | board and SoC dtsi files, dt-bindings headers — copied into the platform with `make dts-sync` |
| EDK2 | `tianocore/edk2`, `master` | `2970e5699ba6` | BL33, BaseTools |
| Platform | `sources/edk2-platforms/` (this repository) | — | `Silicon/MediaTek/MT7988`, `Platform/BananaPi/BPI-R4` |

Small changes to the upstream trees are kept as patches in `patches/` and applied at build time.

> The TF-A pin moved from `mtk-atf-2025` (`b03fcfbc2285`, TF-A 2.12) to `mtk-atf-2026`
> (`5ef7f379d5d9`, TF-A 2.14) on 2026-12-18 and is verified on the board since.
> If the new version behaves differently, revert `ATF_COMMIT` in `configs/atf-source.conf`.

## Requirements

- x86_64 Linux host with Docker (the build runs in a container), `git`, `make`, `python3`
  (for `make preflight`) and about 2 GiB for the sources;
- Banana Pi BPI-R4, SD card (≥ 1 GiB), the platform's USB-UART (USB-C port, 115200 8n1);
- for `make dts-sync` only: a clone of the stable kernel tree in `sources/linux` holding the commit of
  `configs/dts-source.conf` (the device tree sources are already in the repository; the clone is
  needed to move the pin only).

## Building

```bash
git clone https://github.com/xDarkmanx/edk2-bpi.git
cd edk2-bpi

make docker-build      # Docker image with the aarch64 cross compiler (once, ~10 minutes)
make fetch-all         # TF-A and EDK2 at the pinned commits (on the host, ~400 MiB)
make uefi-image        # EDK2 → BL2 + FIP → SD image (8 GiB board; RAM=4g for the 4 GiB one)
```

The full list of targets and parameters — `make help`. Results:

| File | What it is |
|---|---|
| `output/images/bpi-r4-sdmmc-<ram>-uefi-<date>.img` | ready firmware SD image, 25 MiB (GPT + BL2 + FIP + the BL2 for the SPI NAND) |
| `output/atf/bl2-sdmmc-<ram>-uefi.img` | BL2 — goes to the `bl2` partition |
| `output/atf/bl2-snand-<ram>-uefi.img` | BL2 for the SPI NAND — goes to the `bl2-snand` partition, from there into the NAND by `nandupdate` |
| `output/atf/fip-sdmmc-<ram>-uefi.bin` | FIP: BL31 + BL33 (EDK2) — goes to the `fip` partition |
| `output/edk2/BL33_AP_UEFI.Fv` | EDK2 as BL33 (what goes into the FIP) |
| `output/edk2/build-DEBUG.log` | full EDK2 build log |

`<ram>` is `8g` or `4g`, the DDR4 size the image is built for. Parameters: `RAM=4g|8g` (default 8g, see below), `EDK2_BUILD=DEBUG|RELEASE` (DEBUG — verbose UART log),
`IMAGE_MB=25`, `COMPRESS=1` (xz-compress BL31/BL33 inside the FIP, or the ready image for
`create-sd-image`). Building without an SD image: `make edk2-build` and `make atf-build`.

### Boards with 4 GiB and with 8 GiB

The BPI-R4 comes with 4 GiB or with 8 GiB of DDR4. For the firmware the two differ in the DRAM
initialisation only, which is BL2's job, so there is one image per size; `8g` is the default:

| Board | Build | Image |
|---|---|---|
| 8 GiB DDR4 (default) | `make uefi-image` | `output/images/bpi-r4-sdmmc-8g-uefi-<date>.img` |
| 4 GiB DDR4 | `make uefi-image RAM=4g` | `output/images/bpi-r4-sdmmc-4g-uefi-<date>.img` |

- The difference is the flag `DDR4_4BG_MODE` of the DRAM initialisation in BL2 (on for the 8 GiB
  board); BL31 and EDK2 are the same, EDK2 finds the real size of the RAM at start.
- What is on the card is read from the boot log: `BL2: ... bpi-r4-uefi-sdmmc-<4g|8g>-<commit>`; the
  amount of RAM EDK2 has found is shown by the Front Page banner and in SMBIOS.
- The images of both sizes live side by side in `output/`; `atf-build` and `create-sd-image` take
  `RAM=` as well.
- Verified on the board: the 8 GiB image. The 4 GiB build has not been tried on a board yet.

Step by step for a newcomer: [docs/installation.md](docs/installation.md) — write the card
and the first boot; [docs/usage.md](docs/usage.md) — working with the UEFI, booting an OS,
DTB and overlays; [docs/development.md](docs/development.md) — how the project is organised,
patches, changing versions. Russian versions of the documents: `*_ru.md` next to them
([README_ru.md](README_ru.md)).

## SD card layout

| # | Partition | Sectors (512 B) | Contents |
|---|---|---|---|
| 1 | `bl2` | 34 … 8191 | BL2 (GPT attribute 2 — what the BootROM looks for) |
| 2 | `u-boot-env` | 8192 … 9215 | reserved (unused) |
| 3 | `factory` | 9216 … 13311 | reserved (unused) |
| 4 | `fip` | 13312 … 46079 | FIP, 16 MiB (stock BL2 limits BL33 to 2 MiB — lifted by a patch) |
| 5 | `bl2-snand` | 47104 … 49151 | BL2 for the SPI NAND: `nandupdate` takes it into the NAND, from then on the board boots from there |
|  | free | 49152 … | for the OS: the installer creates the ESP (`EFI/BOOT/BOOTAA64.EFI`, `dtb/`) and the system partitions here |

The image is 25 MiB. Written onto a bigger card, the backup GPT stays at the 25 MiB mark;
`sudo sgdisk -e /dev/sdX` moves it to the real end of the card (the Debian installer does
this on its own).

The image is the installer for the SPI NAND too: boot from the card, `F1` for the UEFI Shell,
`nandupdate` — it writes the FIP and the BL2 of `bl2-snand` into the NAND (the FIP first, every page
read back, the UEFI variables untouched), and the board boots from the NAND from the next reset on, at
the DIP position 1/1. The SD card stays the fallback: the BootROM falls back to it while the NAND holds
no valid BL2 (`nandupdate -e` makes it so). Details: `docs/installation.md`.

## Project layout

```
configs/          source pins: <component>-source.conf (REPO, BRANCH, COMMIT);
                  dts-source.conf — the kernel the device tree sources come from
patches/atf/      TF-A patches (series + *.patch, patch -p1 from the tree root)
patches/edk2/     patches for tianocore/edk2 (same)
scripts/          fetch, patch application, TF-A and EDK2 builds, SD image
tools/            preflight.py — static check of the platform without a build;
                  sync-dts.py — the device tree sources of the kernel into the platform (make dts-sync)
sources/
  edk2-platforms/  our EDK2 platform (tracked in git):
    Silicon/MediaTek/MT7988/    drivers (MsdcDxe, Mt7988UsbDxe, FdtPlatformDxe, SnfiNandDxe, NandUpdateDxe), SoC libraries
    Silicon/MediaTek/           shared libraries (PlatformBootManagerLib, PlatformHookLib), FDF rules
    Platform/BananaPi/BPI-R4/   board DSC/FDF, the forms of the board (ID EEPROM, Board Options),
                                DeviceTree/ (dtsi of the vanilla kernel, the board DTS, the overlays)
  atf/, edk2-core/ TF-A and EDK2 trees (created by make fetch-all, re-created at will)
  linux/           the kernel clone for make dts-sync (not fetched by the Makefile)
infra/            APT repository server (aptly, gateway, panel) — see infra/README.md
docs/             installation, usage, development (Russian: *_ru.md);
                  board/ — reference captures from the board (device trees, kernel config, datasheet texts, BL2/FIP dumps)
output/           (created by the build) BL2, FIP, BL33, SD images, logs
```

Only `edk2-platforms/` under `sources/` is tracked in git — do not delete it (an accidentally
deleted copy is restored by `git checkout -- sources/edk2-platforms`). `atf/` and `edk2-core/` are
disposable: `make fetch-all` downloads them again.

## Patches

| Patch | Why |
|---|---|
| `atf/1001-bl33-16mb-size-limit` | BL2 limits BL33 to two mebibytes — EDK2 does not fit. The limit is raised to 16 MiB, the FIP decompression buffer to 8 MiB. A FIP with BL33 > 2 MiB only boots with this BL2 |
| `edk2/0001-UiApp-platform-hook` | platform hook in the UiApp Front Page (banner with board data through `FrontPageCustomizeLib`) |
| `edk2/0002-XhciDxe-MaxESITPayload` | `MaxESITPayload` of interrupt endpoints taken from the descriptor (needed for hubs on MT7988) |
| `edk2/0003-UsbBusDxe-power-on-SS-hub-ports` | port power of SuperSpeed hubs at enumeration (without it devices behind the VL822 are not seen) |
| `edk2/0004-XhciDxe-schedule-interrupt-EP-MediaTek` | interrupt endpoint scheduling for the MediaTek xHCI (parameters in the DW5/DW6 context fields, as in Linux `xhci-mtk-sch.c`) — without it interrupt devices (hubs, keyboards) do not work |
| `edk2/0005-DeviceManagerUiLib-blank-line` | an empty line between the "Devices List" heading and the entries of the Device Manager |

How to add or update a patch — [docs/development.md](docs/development.md).

## License

BSD-2-Clause-Patent — the same as EDK2 and TF-A ([LICENSE](LICENSE)). Files carried over
from the Linux kernel (the device tree sources) keep their dual license `GPL-2.0-only OR MIT`;
the MIT option is used. The EDK2 patches are formatted for submission to tianocore
(which requires BSD-2-Clause-Patent). The `infra/` directory (aptly repository server,
gateway and panel) is MIT-licensed, see [infra/LICENSE](infra/LICENSE).
