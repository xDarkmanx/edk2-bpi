# Installing the firmware on the Banana Pi BPI-R4

English | [Русская версия](installation_ru.md)

What you need:

- Banana Pi BPI-R4 (this configuration is 8 GiB DDR4; for 4 GiB build with `RAM=4g`);
- an SD card (the firmware image is 24 MiB, the rest is for the OS);
- a Linux host with a card reader;
- the platform's USB-UART: the USB-C port on the board, shows up as `/dev/ttyACM0`,
  115200 8n1. The whole firmware console and the OS boot go through it — the board has no HDMI.

## 1. Build or download the firmware

```bash
make docker-build && make fetch-all && make uefi-image
```

The result is `output/images/bpi-r4-sdmmc-8g-uefi-<date>.img` (with a `.sha256` next to it).
Build details — in the [README](../README.md).

## 2. Write the image to the SD card

Find the card (`lsblk`, `dmesg | tail` after inserting it) — below it is `/dev/sdX`.
**Writing destroys the partitioning and the data on the whole medium, double-check the device name.**

```bash
cd output/images
sha256sum -c bpi-r4-sdmmc-8g-uefi-<date>.img.sha256
sudo dd if=bpi-r4-sdmmc-8g-uefi-<date>.img of=/dev/sdX bs=4M status=progress conv=fsync
```

For the compressed image (`make uefi-image COMPRESS=1`):

```bash
xzcat bpi-r4-sdmmc-8g-uefi-<date>.img.xz | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync
```

Sync and take the card out: `sync`.

What ends up on the card:

| # | Partition | Sectors | Contents |
|---|---|---|---|
| 1 | `bl2` | 34 … 8191 | BL2 (first-stage loader, the BootROM finds it by attribute 2) |
| 2 | `u-boot-env` | 8192 … 9215 | unused |
| 3 | `factory` | 9216 … 13311 | unused |
| 4 | `fip` | 13312 … 46079 | FIP: BL31 + EDK2 |
|  | free | from 47104 | for the OS: the installer creates the ESP and root partitions here |

Partitions 1–4 are "raw" (no file system), the firmware is written into them sector by sector;
there is no ESP in the image — the OS installer creates it together with the other partitions.
The image is 24 MiB: on a bigger card the backup GPT stays at the 24 MiB mark. `sudo sgdisk -e /dev/sdX`
moves it to the real end of the card (the Debian installer does this on its own; `parted` warns when forgotten).

## 3. Connect the console

Connect the USB-C UART to the host and start a terminal, logging to a file right away:

```bash
picocom -b 115200 /dev/ttyACM0 --logfile serial.log      # exit: Ctrl+A, Ctrl+X
# or without a terminal, log only:
stty -F /dev/ttyACM0 115200 raw -echo && cat /dev/ttyACM0 | tee serial.log
```

## 4. Set the boot switches and power the board on

Boot DIP switches — **all down** (BootROM: SNFI → SD — it looks for firmware in SPI NAND
first, then on the SD card). Put the card into the SD slot, power on.

Expected log:

```
NOTICE:  BL2: v2.14.0(release):bpi-r4-uefi-sdmmc-8g-5ef7f37
NOTICE:  EMI: DDR4 4BG mode
NOTICE:  EMI: Detected DRAM size: 8192 MB
NOTICE:  BL31: v2.14.0(release):bpi-r4-uefi-sdmmc-8g-5ef7f37
...                                                     ← EDK2: SEC → DXE (in a DEBUG build)
BPI-R4 MT7988A UEFI v0.0.1                              ← Front Page
Setup (ESC/F2)   Shell (F1)   Continue (Enter)          ← 5 seconds to choose
```

Next the firmware looks for `\EFI\BOOT\BOOTAA64.EFI` on the FAT partitions (SD, USB).
If there is none, it stays in the menu. What to do next — [usage.md](usage.md).

If something is wrong:

| Symptom | Cause / what to do |
|---|---|
| Silence after `BL31: Built ...` | EDK2 did not start. Rebuild as DEBUG, read the DXE log; roll back the TF-A version (see the README) |
| Nothing at all | Check the DIP switches, the card (is the `bl2` partition in place?), the UART cable, the 115200 speed |
| `BL2: ...` repeats, the BootROM restarts | BL2 did not find or did not verify the FIP on the card — write the image again |
| Firmware is there, the OS does not boot | No `\EFI\BOOT\BOOTAA64.EFI` on the ESP, or the kernel without MT7988 support (see usage.md) |

## 5. Update only the firmware, keeping the data

BL2 and FIP live in their own partitions and can be rewritten on a working card
(the ESP and the OS data are not touched):

```bash
sudo dd if=output/atf/bl2-sdmmc-8g-uefi.img of=/dev/sdX bs=512 seek=34 conv=notrunc,fsync
sudo dd if=output/atf/fip-sdmmc-8g-uefi.bin  of=/dev/sdX bs=512 seek=13312 conv=notrunc,fsync
sync
```

Check the sizes before writing: BL2 ≤ 4,176,896 bytes (the `bl2` partition), FIP ≤ 16 MiB
(the build stops by itself when it does not fit).

## 6. Recovery

- If the firmware does not start, the BootROM still looks for BL2 on the SD: write the image
  again (step 2) — SPI NAND is not involved.
- As a fallback on the same card, BL2 + FIP with U-Boot as BL33 works too (built by the system
  image project); the layout and the offsets are the same.
