# Roadmap

English | [Русская версия](ROADMAP_ru.md)

What is done in edk2-bpi, what the board shows today, and what comes next. State of
2026-12-30, the code at ded7b86. The day-to-day instructions live in the documents named
at the bottom; this file follows the milestones only and is updated together with its
Russian twin.

## Done

Two states are told apart below:

- **verified** — the board has shown it working; the date of the check and the commit are named;
- **written** — the code is in the repository, the board has not confirmed it yet.

### Boot chain

- TF-A 2.14 (`mtk-atf-2026`, `5ef7f379d5d9`) as BL2 and BL31: DRAM of 8 GiB, the FIP read from
  the SD card, reset through PSCI — **verified 2026-12-18**. The previous pin `mtk-atf-2025`
  (TF-A 2.12) stays as a fallback: `make uefi-image ATF_COMMIT=<sha> ATF_BRANCH=<branch>`.
- The two kinds of the board, with 4 GiB and with 8 GiB of DDR4: the image is built per size
  (`RAM=4g|8g`, the default is `8g`); only the DRAM initialisation of BL2 differs
  (`DDR4_4BG_MODE`), BL31 and EDK2 are the same, EDK2 finds the real size at start. Everything
  below was verified on the 8 GiB board; the 4 GiB image (`make uefi-image RAM=4g`) has not been
  tried on a board — **written**.
- EDK2 `2970e5699ba6` as BL33, with all submodules, on a PEI-less SEC of the platform: RAM size
  detection, the console on UART (the UART is taken out of the MediaTek high-speed mode left by
  BL31), reset through PSCI — the first start on the board 2026-12-13.
- The TF-A patch `atf/1001`: the stock BL2 limits BL33 to 2 MiB — raised to 16 MiB, the FIP
  decompression buffer to 8 MiB. A FIP with EDK2 boots with this BL2 only.
- The SD image: a GPT with `bl2`, `u-boot-env`, `factory` and `fip`; the firmware only, no ESP
  (the OS partitions are created by the installer) — **verified**, every run boots from it. Since
  2026-12-30: 25 MiB with a fifth partition `bl2-snand`, the BL2 for the SPI NAND.
- Stale boot options are dropped at boot: an option whose `FvFile(...)` is not in the firmware any more
  is deleted from the variable store.

### Storage

- SD card (MSDC, `MsdcDxe`): the host initialises the card, `SdDxe` works on top of it; FAT in
  Shell and Setup, an OS loader booted from the card — **verified**.
- USB 3.0 (xHCI, `Mt7988UsbDxe`) with the on-board VL822 hub: the modem (Quectel RM520N), the card
  reader, hotplug, boot from USB — **verified 2026-12-17**; the patches `edk2/0002`–`0004`
  (interrupt endpoints of the MediaTek xHCI, port power of SuperSpeed hubs).
- NVMe SSD in the M.2 slot (PCIe Gen3 x1, `pcie3`: 0974b90, the clock fix cf4eefc): the link is
  up, the SSD is identified, its GPT is read, a boot option is created — **verified 2026-12-20**.
  An OS has not been booted from the SSD yet: the test disk carries no ESP.
- SPI NAND (W25N01GV, `Mt7988SnfiLib` and `SnfiNandDxe`): UEFI variables in two alternating copies,
  written with a read-back — **verified 2026-12-18** (ea6194e): a variable survives a reboot and a
  power cycle.
- Booting from the SPI NAND through `nandupdate`, a command of the shell (2026-12-30): the SD image
  carries the BL2 built for the NAND (`BOOT_DEVICE=snand`, its FIP window widened to the whole `fip`
  partition); `nandupdate` validates the images, writes the FIP at 0x580000 skipping bad blocks the way
  BL2 does, then BL2 into the first blocks, and reads every page back. `SnfiNandDxe` hands the flash
  out through `gMt7988SnfiFlashProtocolGuid` — **verified 2026-12-30**: after `nandupdate` from the SD
  card the board boots from the NAND at DIP 1/1 with the card removed, cold boot; `nandupdate -e`
  brings the board back to the SD card at the same position. Not tried yet: the update from the
  firmware running from the NAND (through the USB reader) and the SD slot under it.
- The variable store from the OS runtime: the registers of the controller are declared in the GCD as
  runtime memory, the pointers are converted (e51fc9a, 2026-12-22) — **written** after the installer
  kernel took a paging request in an EFI runtime service at the first erase.
- The areas of the firmware in the NAND are declared in the DTB (33bbe68): `fip` at 0x580000,
  `uefi-nv` at 0x980000, `ubi` from 0xB00000 — an OS started through the firmware leaves them alone.

### Board identification

- The ID EEPROM (ONIE TlvInfo, a 24C02 behind the PCA9545 on I2C2): read when the board driver is
  dispatched, the `BpiR4BoardId` protocol with the TLV table and `SetIdentity` — **verified 2026-12-16**.
- The form "ID EEPROM": the fields and the base MAC are edited, written on save — **verified
  2026-12-16**. It sits in the Device Manager since 2026-12-29 (before: on the Front Page).
- SMBIOS from the EEPROM and the RAM (types 0, 1, 2, 4, 16, 17, 19, 127), the banner of the Front Page
  with the board data (`edk2/0001`) — **verified**.

### Handover to the OS

- The device tree for the OS (EBBR), published through the configuration table (`FdtPlatformDxe`) —
  **verified 2026-12-17** with the DTB of the board kernel: the kernel 6.12.117 of the Debian
  installer started (4 CPUs, EFI runtime, SMBIOS).
- Since 2026-12-29 the DTB is built from the dtsi files of the vanilla kernel (v7.3.8,
  `configs/dts-source.conf`, `make dts-sync`) and the board DTS of the firmware; how the board is
  populated is chosen in Setup → Device Manager → "Board Options" (`BpiR4BoardOptionsDxe`) and merged
  at ReadyToBoot as overlays from the firmware volume: the SD card or eMMC on MSDC0, the second
  port as the SFP+ cage or 2.5GbE, the Wi-Fi module BPI-R4-NIC-BE14. The form is in the Device Manager,
  which was empty before: UiApp lists there the form sets of the category gEfiHiiPlatformSetupFormsetGuid
  only — **verified 2026-12-29**; the switching with an OS running is not tried yet.
- A DTB of the user's own (`\dtb\<name>.dtb`) and overlays (`\dtb\overlays\*.dtbo`,
  `\dtb\overlays\<name>\*.dtbo`) are taken from the file system of the image being started at
  ReadyToBoot — **verified**.
- The DTB is rebuilt when an included `.dtsi` changes (d5ed65d) — an incremental build used to keep
  the old one.
- The GRUB of the Debian installer started from the SD card and from USB — **verified**.

### Installer and infrastructure

- `infra/`: the stack of the repository server (aptly, the gateway, Caddy) on plain Docker Compose,
  `make infra-build|up|down|logs|ps|clean` (11f2013, 8cbee7d).
- The builder of the installer (`infra/installer`, 2026-12-22): cross-builds the arm64 kernel from the
  sources and makes a Debian netinst ISO with it — the kernel replaces `install.a64/vmlinuz`, its
  modules are appended to the initrd of debian-installer, the first GRUB entry installs over the serial
  console, `check-initrd.py` checks the initrd before it is packed (888334d, ac4d0e8, d62026d,
  1756f4c). The kernel is built as a `.deb` for the repository too.
- The ISO boots on the board up to the menu of debian-installer — **verified** (with the kernel 7.3.8
  of the mainline tree).
- The decision of 2026-12-24 (8571eba): the board has one device tree, owned by the firmware and handed
  to everything it starts — the installer and the installed system see the same board.
- The decision of 2026-12-27: the system is installed locally. The installer ISO is booted from the USB
  card reader or the SD card, the remote installation is dropped (5356b66).
- The decision of 2026-12-29: the OS moves to the vanilla kernel line. First the vanilla 7.3.8 is
  started with the device tree of the firmware, then the kernel is changed on top of it (the
  `7.4.y-netrix` branch of the `bpi-kernel` repository). The kernel `6.12-netrix` of the installed
  system does not understand this device tree; the installer is to be rebuilt on the new kernel —
  not done yet.

### Build and repository

- The build in Docker (`make uefi-image`): the sources are fetched at the pinned commits
  (`make fetch-all`, all submodules of EDK2), the patches are applied on the host from
  `patches/*/series` with `patch -p1`, idempotently; `<COMP>_COMMIT` and `<COMP>_BRANCH` override a pin
  for one run.
- `make preflight`: the static check of the platform without a build (the components of the DSC and FDF
  files, the apriori files, the PCD sections, the include directories of the DEC files, the source
  files of every INF, the GUIDs the device tree parts and the form sets name each other by).
- `make dts-sync` (`tools/sync-dts.py`, `configs/dts-source.conf`): the dtsi files and dt-bindings
  headers of the vanilla kernel are copied unchanged into the platform from the clone `sources/linux`
  at the pinned commit; the board DTS and the overlays of the firmware are the firmware's own.
- The README tells the two kinds of the board apart: 8 GiB DDR4 (the default build) and 4 GiB
  (`RAM=4g`).
- The layout of 2026-12-18: `sources/edk2-core` as the workspace of EDK2, the platform in
  `sources/edk2-platforms` tracked in git, the reference trees (`references/`) and the build artefacts
  (`output/`) out of git, `docs/board` with the captures from the board.
- The documentation in English with the `*_ru.md` twins: the README, installation, usage, development,
  the repository server.

## Known limitations

- Powering off (`reset -s`, `shutdown` from the OS) hangs the board: BL31 answers "Power-down
  unsupported" and panics. A real power-off goes through the PMIC RT5190A (I2C0, `0x64`) — not written.
- Under the firmware from the SPI NAND the SD slot does not work: BL2 built for the NAND does not set
  the MSDC pads and clocks up, `MsdcDxe` has to do it itself. Updates go through the USB reader. No DIP
  position skips the NAND: a valid BL2 with a broken FIP needs `nandupdate -e` from a firmware that
  still starts. The DIP position 0/1 reads the NAND with the SPI master and wants a BL2 of another
  format (`spim-nand`): the one written by `nandupdate` boots at 1/1 only.
- A vendor image with its own device tree lays UBI over the whole NAND after 2 MiB: once it has run, the
  variable store is gone.
- eMMC is not supported: MSDC0 is shared with the SD slot, a pin switch and the eMMC initialisation
  (CMD1, 8 bit) are needed. The eMMC choice of "Board Options" describes the storage to the OS only.
- The interface is text over UART; the board has no HDMI output.
- The 4 GiB board: the image `RAM=4g` is built, but no such board has been at hand to try it on.

## Next

1. The vanilla kernel 7.3.8 started with the DTB of the firmware, with the overlays of "Board Options"
   tried under a running OS: SD card or eMMC, the SFP+ cage or 2.5GbE, the Wi-Fi module.
2. The installer on the board with a kernel that understands the device tree of the firmware (the
   vanilla one first): the ISO booted from the USB card reader or the SD card, the menu on ttyS0; the
   installer leaves `bl2`, `fip` and `uefi-nv` alone.
3. The fixups of U-Boot in the published DTB: the MAC addresses from the ID EEPROM in the `gmac0..2`
   nodes (the kernel gets random ones under the firmware) and the ramoops node at 0x42ff0000.
4. Powering off through the PMIC RT5190A instead of the panic of BL31.
5. Four CPUs in Linux with the TF-A pin of 2026 (PSCI `CPU_ON`) — not checked yet.
6. An OS booted from the NVMe SSD, once the installer can put the ESP on it.
7. The board with 4 GiB of DDR4: the image `RAM=4g` tried on it.
8. The SD slot under the firmware from the NAND (`MsdcDxe` sets the pads and clocks up itself — needed
   for eMMC as well), the update of the NAND from the running firmware, a second FIP slot in BL2 as the
   way out of a valid BL2 with a broken FIP.
9. eMMC in `MsdcDxe`.
10. The OUI and the range of MAC addresses of the product boards in the ID EEPROM (the board carries the
    factory record for now).

## Documents

- [README.md](README.md) — the status, the build, the layout of the card;
- [docs/installation.md](docs/installation.md), [docs/usage.md](docs/usage.md),
  [docs/development.md](docs/development.md);
- [infra/README.md](infra/README.md) — the repository server.
