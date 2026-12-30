# Installing the firmware on the Banana Pi BPI-R4

English | [Русская версия](installation_ru.md)

What you need:

- Banana Pi BPI-R4 (this configuration is 8 GiB DDR4; for 4 GiB build with `RAM=4g`);
- an SD card (the firmware image is 25 MiB, the rest is for the OS);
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
| 5 | `bl2-snand` | 47104 … 49151 | BL2 for the SPI NAND (section 6 puts it into the NAND) |
|  | free | from 49152 | for the OS: the installer creates the ESP and root partitions here |

Partitions 1–5 are "raw" (no file system), the firmware is written into them sector by sector;
there is no ESP in the image — the OS installer creates it together with the other partitions.
The image is 25 MiB: on a bigger card the backup GPT stays at the 25 MiB mark. `sudo sgdisk -e /dev/sdX`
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

The same position boots from the SPI NAND once the firmware is there (section 6): the BootROM
tries the NAND first and falls back to the SD card only while the NAND holds no valid BL2.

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
sudo dd if=output/atf/bl2-sdmmc-8g-uefi.img  of=/dev/sdX bs=512 seek=34 conv=notrunc,fsync
sudo dd if=output/atf/fip-sdmmc-8g-uefi.bin   of=/dev/sdX bs=512 seek=13312 conv=notrunc,fsync
sync
```

A card with the layout of this image (since 2026-12-30) carries the BL2 for the SPI NAND as
well, the one `nandupdate` installs into the NAND — rewrite it too:

```bash
sudo dd if=output/atf/bl2-snand-8g-uefi.img   of=/dev/sdX bs=512 seek=47104 conv=notrunc,fsync
sync
```

Check the sizes before writing: BL2 ≤ 4,176,896 bytes (the `bl2` partition), FIP ≤ 16 MiB,
the BL2 for the SPI NAND ≤ 1 MiB (the build stops by itself when it does not fit).

**A card written before 2026-12-30 has the OS partitions from sector 47104 and no `bl2-snand`
partition: write nothing at sector 47104 there — that is the start of the ESP.** For such a
card the images for `nandupdate` come from a USB stick (section 6), or the card is written
anew with the image.

## 6. Put the firmware into the SPI NAND

With the firmware in the SPI NAND the board boots without the SD card: the BootROM reads BL2
from the NAND — verified on the board 2026-12-30 (cold boot, DIP 1/1, no card); `nandupdate -e`
brings the board back to the SD card at the same position (verified the same day). The DIP switches
stay **1/1** (`SD` on the silkscreen): the BootROM tries the NAND first and falls back to the SD card
only while the NAND holds no valid BL2. The position 0/1 (`NAND`) reads the NAND differently and wants
a BL2 of another format: the one `nandupdate` writes boots at 1/1 only.

1. Boot from the SD card written in step 2. If the board keeps booting from the NAND, run
   `nandupdate -e` there first and `reset`.
2. `F1` → UEFI Shell → `nandupdate -t`: shows the chip, the sizes and what would be written.
3. `nandupdate`, answer `y`. The FIP goes to 0x580000 first, then BL2 into the first blocks;
   every page is read back; the UEFI variables are not touched.
4. `reset`.

To update later: start the firmware from the NAND, put the new image on a card and insert it
into the USB card reader (or the SD slot, once the firmware from the NAND reads it — not done
yet), `F1` → `nandupdate` → `reset`. When more than one disk carries the firmware, the command
lists them and asks for `-d <n>`. The images can also come from files on any FAT stick:
`nandupdate -b fs0:\bl2-snand-8g-uefi.img -f fs0:\fip-sdmmc-8g-uefi.bin`.

`nandupdate` keeps the SD card usable as a way back: as long as the FIP is not written
completely, BL2 is not written at all, and the board boots as before; a BL2 that fails on the
read-back gets its block erased, so the BootROM goes to the SD card.

## 7. Recovery

- If the firmware does not start, the BootROM still looks for BL2 on the SD: write the image
  again (step 2). With a valid BL2 in the NAND the BootROM prefers the NAND — no switch position
  skips it — so run `nandupdate -e` from the firmware that still starts.
- As a fallback on the same card, BL2 + FIP with U-Boot as BL33 works too (built by the system
  image project); the layout and the offsets are the same.
