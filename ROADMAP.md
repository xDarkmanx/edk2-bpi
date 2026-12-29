# Roadmap

English | [Русская версия](ROADMAP_ru.md)

What is done in edk2-bpi, what the board shows today, and what comes next. State of
2026-12-27, the code at 5356b66. The day-to-day instructions live in the documents named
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
- EDK2 `2970e5699ba6` as BL33, with all submodules, on a PEI-less SEC of the platform: RAM size
  detection, the console on UART (the UART is taken out of the MediaTek high-speed mode left by
  BL31), reset through PSCI — the first start on the board 2026-12-13.
- The TF-A patch `atf/1001`: the stock BL2 limits BL33 to 2 MiB — raised to 16 MiB, the FIP
  decompression buffer to 8 MiB. A FIP with EDK2 boots with this BL2 only.
- The SD image: a GPT with `bl2`, `u-boot-env`, `factory` and `fip`; 24 MiB, the firmware only,
  no ESP (the OS partitions are created by the installer) — **verified**, every run boots from it.
- Stale boot options are dropped at boot: an option whose `FvFile(...)` is not in the firmware any more
  (for example "Install OS (HTTP)" left by the network firmware) is deleted from the variable store.

### Storage

- SD card (MSDC, `MsdcDxe`): the host initialises the card, `SdDxe` works on top of it; FAT in
  Shell and Setup, boot from the ESP — **verified**.
- USB 3.0 (xHCI, `Mt7988UsbDxe`) with the on-board VL822 hub: the modem (Quectel RM520N), the card
  reader, hotplug, boot from USB — **verified 2026-12-17**; the patches `edk2/0002`–`0004`
  (interrupt endpoints of the MediaTek xHCI, port power of SuperSpeed hubs).
- NVMe SSD in the M.2 slot (PCIe Gen3 x1, `pcie3`: 0974b90, the clock fix cf4eefc): the link is
  up, the SSD is identified, its GPT is read, a boot option is created — **verified 2026-12-20**.
  An OS has not been booted from the SSD yet: the test disk carries no ESP.
- SPI NAND (W25N01GV, `Mt7988SnfiLib` and `SnfiNandDxe`): UEFI variables in two alternating copies,
  written with a read-back — **verified 2026-12-18** (ea6194e): a variable survives a reboot and a
  power cycle.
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

### Network

- The network driver of the firmware (`Mt7988EthDxe`: gmac0 on the USXGMII path to the built-in switch,
  the RJ45 "WAN" jack, an SNP device) with the IPv4 stack and the HTTP boot option — **removed
  2026-12-27** (5356b66). It had brought the link up and passed the frames both ways (runs 8–10,
  2026-12-22), but DHCP never completed, and the remote installation was dropped: the installer and the
  OS bring their own driver up through the device tree.
- Found on the way, kept for whoever returns to it: MDIO through the switch (`GSW PHY_IAC`) is not usable
  on this board — the registers of the GPHYs are not written, the link state comes from the side-band
  registers.

### Installer and infrastructure

- `infra/`: the stack of the repository server (aptly, the gateway, Caddy) on plain Docker Compose,
  `make infra-build|up|down|logs|ps|clean` (11f2013, 8cbee7d). Its HTTP Boot part (the files under
  `/boot/`) is not used any more — see the decision below.
- The builder of the installer (`infra/installer`, 2026-12-22): cross-builds the arm64 kernel from the
  sources and makes a Debian netinst ISO with it — the kernel replaces `install.a64/vmlinuz`, its
  modules are appended to the initrd of debian-installer, the first GRUB entry installs over the serial
  console, `check-initrd.py` checks the initrd before it is packed (888334d, ac4d0e8, d62026d,
  1756f4c). The kernel is built as a `.deb` for the repository too.
- The ISO boots on the board up to the menu of debian-installer — **verified** (with the kernel 7.3.8
  of the mainline tree). Its driver has no USXGMII PCS for the XGMAC of the MT7988: the SFP+ MAC fails
  and takes the whole controller down, the RJ45 ports included.
- The decision of 2026-12-24 (8571eba): the board has one device tree, owned by the firmware and handed
  to everything it starts — the installer and the installed system see the same board. The overlay that
  hid the SFP+ MACs from the installer was reverted. The kernel of the installer is built from the tree
  of the board with its own `mt7988_eth` driver — **in progress**: the builder is being switched to the
  kernel tree of the board (6.12.92-netrix).
- The decision of 2026-12-27: the system is installed locally. The installer ISO is booted from the USB
  card reader or the SD card, the remote (HTTP Boot) installation is dropped, the network driver left
  the firmware (5356b66).

### Build and repository

- The build in Docker (`make uefi-image`): the sources are fetched at the pinned commits
  (`make fetch-all`, all submodules of EDK2), the patches are applied on the host from
  `patches/*/series` with `patch -p1`, idempotently; `<COMP>_COMMIT` and `<COMP>_BRANCH` override a pin
  for one run.
- `make preflight`: the static check of the platform without a build (the components of the DSC and FDF
  files, the apriori files, the PCD sections, the include directories of the DEC files).
- The layout of 2026-12-18: `sources/edk2-core` as the workspace of EDK2, the platform in
  `sources/edk2-platforms` tracked in git, the reference trees (`references/`) and the build artefacts
  (`output/`) out of git, `docs/board` with the captures from the board.
- The documentation in English with the `*_ru.md` twins: the README, installation, usage, development,
  the repository server.

## Known limitations

- Powering off (`reset -s`, `shutdown` from the OS) hangs the board: BL31 answers "Power-down
  unsupported" and panics. A real power-off goes through the PMIC RT5190A (I2C0, `0x64`) — not written.
- The firmware boots from the SD card only; the SPI NAND holds the UEFI variables, not the firmware.
- A vendor image with its own device tree lays UBI over the whole NAND after 2 MiB: once it has run, the
  variable store is gone.
- eMMC is not supported: MSDC0 is shared with the SD slot, a pin switch and the eMMC initialisation
  (CMD1, 8 bit) are needed. The eMMC choice of "Board Options" describes the storage to the OS only.
- The interface is text over UART; the board has no HDMI output.
- No network in UEFI: the driver was removed (see above); the firmware boots from the SD card and USB only.

## Next

1. The installer on the board: the kernel of the board in the ISO (in progress), the ISO booted from the
   USB card reader or the SD card, the network of the installer on its own driver, the menu on ttyS0; the
   installer leaves `bl2`, `fip` and `uefi-nv` alone.
2. The fixups of U-Boot in the published DTB: the MAC addresses from the ID EEPROM in the `gmac0..2`
   nodes (the kernel gets random ones under the firmware) and the ramoops node at 0x42ff0000.
3. Powering off through the PMIC RT5190A instead of the panic of BL31.
4. Four CPUs in Linux with the TF-A pin of 2026 (PSCI `CPU_ON`) — not checked yet.
5. An OS booted from the NVMe SSD, once the installer can put the ESP on it.
6. Booting from the SPI NAND: BL2 in the blocks 0–7, the FIP at 0x580000, the variables at 0x980000,
   installed with `nandupdate` from the SD image.
7. eMMC in `MsdcDxe`.
8. The OUI and the range of MAC addresses of the product boards in the ID EEPROM (the board carries the
   factory record for now).

## Documents

- [README.md](README.md) — the status, the build, the layout of the card;
- [docs/installation.md](docs/installation.md), [docs/usage.md](docs/usage.md),
  [docs/development.md](docs/development.md);
- [infra/README.md](infra/README.md) — the repository server.
