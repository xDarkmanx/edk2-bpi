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

Verified on the board (BPI-R4, 8 GiB DDR4):

- EDK2 starts from BL31, RAM size detection, UART console, reset and shutdown through PSCI;
- SD card (MSDC) — boot from the ESP, FAT file systems in Shell and Setup;
- USB 3.0 (xHCI) together with the on-board VL822 hub: modem, card reader, hotplug, boot from USB;
- NVMe SSD in the M.2 slot (PCIe Gen3 x1 root complex of the SoC): the disk, its GPT partitions and a boot option;
- ID EEPROM (ONIE TlvInfo) — view and edit in Setup (Device Manager → ID EEPROM);
- device tree (DTB) for the OS: built into the firmware from the dtsi files of the vanilla
  Linux kernel (`make dts-sync`) and the board DTS of the firmware; how the board is
  populated (SD card or eMMC, SFP+ or 2.5GbE second port, Wi-Fi module) is chosen in
  Setup — "Board Options" — and merged as overlays; published through the EBBR
  configuration table, DTB and overlays can be overridden from the ESP;
- SMBIOS, UEFI Shell, Boot Manager, Front Page;
- non-volatile UEFI variables in the SPI NAND: BootOrder, Boot#### and the options set from
  the OS loader survive a reboot and a power cycle (the firmware itself is still loaded from SD).

Not yet:

- booting from the SPI NAND (only the UEFI variables live there so far; the firmware is loaded from SD);
- variables surviving the vendor image: its UBI partition covers the whole SPI NAND after 2 MiB, so once the
  vendor loader or its OS has run, the variables are gone (the firmware then starts an empty store);
- eMMC (the MSDC0 bus is shared with the SD slot — needs a pin switch and driver work);
- network (SNP/HTTP Boot), graphics.

## Components and versions

The sources are not stored in the repository — `make fetch-all` downloads exactly the
commits the project is built and verified with. Pins are in `configs/`:

| Component | Repository, branch | Commit | Provides |
|---|---|---|---|
| TF-A (MediaTek APSOC) | `frank-w/u-boot`, `mtk-atf-2026` | `5ef7f379d5d9` | BL2 + BL31, FIP |
| EDK2 | `tianocore/edk2`, `master` | `2970e5699ba6` | BL33, BaseTools |
| Platform | `sources/edk2-platforms/` (this repository) | — | `Silicon/MediaTek/MT7988`, `Platform/BananaPi/BPI-R4` |

Small changes to the upstream trees are kept as patches in `patches/` and applied at build time.

> The TF-A pin moved from `mtk-atf-2025` (`b03fcfbc2285`, TF-A 2.12, verified on the board)
> to `mtk-atf-2026` (`5ef7f379d5d9`, TF-A 2.14) on 2026-12-18 and is being verified on the board.
> If the new version behaves differently, revert `ATF_COMMIT` in `configs/atf-source.conf`.

## Requirements

- x86_64 Linux host with Docker (the build runs in a container), `git`, `make`, `python3`
  (for `make preflight`) and about 2 GiB for the sources;
- Banana Pi BPI-R4, SD card (≥ 1 GiB), the platform's USB-UART (USB-C port, 115200 8n1).

## Building

```bash
git clone https://github.com/xDarkmanx/edk2-bpi.git
cd edk2-bpi

make docker-build      # Docker image with the aarch64 cross compiler (once, ~10 minutes)
make fetch-all         # TF-A and EDK2 at the pinned commits (on the host, ~400 MiB)
make uefi-image        # EDK2 → BL2 + FIP → SD image
```

The full list of targets and parameters — `make help`. Results:

| File | What it is |
|---|---|
| `output/images/bpi-r4-sdmmc-8g-uefi-<date>.img` | ready firmware SD image, 24 MiB (GPT + BL2 + FIP) |
| `output/atf/bl2-sdmmc-8g-uefi.img` | BL2 — goes to the `bl2` partition |
| `output/atf/fip-sdmmc-8g-uefi.bin` | FIP: BL31 + BL33 (EDK2) — goes to the `fip` partition |
| `output/edk2/BL33_AP_UEFI.Fv` | EDK2 as BL33 (what goes into the FIP) |
| `output/edk2/build-DEBUG.log` | full EDK2 build log |

Parameters: `RAM=4g|8g` (default 8g), `EDK2_BUILD=DEBUG|RELEASE` (DEBUG — verbose UART log),
`IMAGE_MB=24`, `COMPRESS=1` (xz-compress BL31/BL33 inside the FIP, or the ready image for
`create-sd-image`). Building without an SD image: `make edk2-build` and `make atf-build`.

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
|  | free | 47104 … | for the OS: the installer creates the ESP (`EFI/BOOT/BOOTAA64.EFI`, `dtb/`) and the system partitions here |

The image is 24 MiB. Written onto a bigger card, the backup GPT stays at the 24 MiB mark;
`sudo sgdisk -e /dev/sdX` moves it to the real end of the card (the Debian installer does
this on its own).

## Project layout

```
configs/          source pins: <component>-source.conf (REPO, BRANCH, COMMIT)
patches/atf/      TF-A patches (series + *.patch, patch -p1 from the tree root)
patches/edk2/     patches for tianocore/edk2 (same)
scripts/          fetch, patch application, TF-A and EDK2 builds, SD image
tools/            preflight.py — static check of the platform without a build
sources/
  edk2-platforms/  our EDK2 platform (tracked in git):
    Silicon/MediaTek/MT7988/    drivers (MsdcDxe, Mt7988UsbDxe, FdtPlatformDxe), SoC libraries
    Silicon/MediaTek/           shared libraries (PlatformBootManagerLib, PlatformHookLib), FDF rules
    Platform/BananaPi/BPI-R4/   board DSC/FDF, HII (ID EEPROM), DeviceTree/ (DTS from the Linux kernel)
  atf/, edk2-core/ TF-A and EDK2 trees (created by make fetch-all, re-created at will)
docs/             installation, usage, development (Russian: *_ru.md);
                  board/ — reference captures from the board (device trees, kernel config, datasheet texts, BL2/FIP dumps)
output/           (created by the build) BL2, FIP, BL33, SD images, logs
```

Only `edk2-platforms/` under `sources/` is tracked in git — do not delete it (an accidentally
deleted copy is restored by `git checkout -- sources/edk2-platforms`). `atf/` and `edk2/` are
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
from the Linux kernel (the board DTS) keep their dual license `GPL-2.0-only OR MIT`;
the MIT option is used. The EDK2 patches are formatted for submission to tianocore
(which requires BSD-2-Clause-Patent). The `infra/` directory (aptly repository server,
gateway and panel) is MIT-licensed, see [infra/LICENSE](infra/LICENSE).
