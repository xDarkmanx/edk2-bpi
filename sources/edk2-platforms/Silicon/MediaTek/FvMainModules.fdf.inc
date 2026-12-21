## @file
#
#  Firmware volume contents of FvMain (the compressed DXE volume).
#
#  Must match the component list in Silicon/MediaTek/MediaTek.dsc.inc.
#
#  Copyright (c) 2026, Netrix Team
#  Copyright (c) 2023-2024, Mario Bălănică <mariobalanica02@gmail.com>
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

  #
  # DXE Core
  #
  INF MdeModulePkg/Core/Dxe/DxeMain.inf

  #
  # PCD protocol. Nearly every driver below lists gEfiPcdProtocolGuid in its
  # DEPEX, so this must be in the volume (and not only in the apriori file):
  # without it the dispatcher never schedules a single driver.
  #
  INF MdeModulePkg/Universal/PCD/Dxe/Pcd.inf

  #
  # Architectural Protocols
  #
  INF ArmPkg/Drivers/CpuDxe/CpuDxe.inf
  INF MdeModulePkg/Core/RuntimeDxe/RuntimeDxe.inf
  INF MdeModulePkg/Universal/SecurityStubDxe/SecurityStubDxe.inf
  INF MdeModulePkg/Universal/CapsuleRuntimeDxe/CapsuleRuntimeDxe.inf
  INF EmbeddedPkg/EmbeddedMonotonicCounter/EmbeddedMonotonicCounter.inf
  INF MdeModulePkg/Universal/ResetSystemRuntimeDxe/ResetSystemRuntimeDxe.inf
  INF EmbeddedPkg/RealTimeClockRuntimeDxe/RealTimeClockRuntimeDxe.inf
  INF EmbeddedPkg/MetronomeDxe/MetronomeDxe.inf
  INF MdeModulePkg/Universal/HiiDatabaseDxe/HiiDatabaseDxe.inf
  INF MdeModulePkg/Universal/SmbiosDxe/SmbiosDxe.inf

  #
  # Variable services (RAM-backed)
  #
  # Non-volatile variables in the SPI NAND: SnfiNandDxe brings the controller
  # up and installs the firmware volume block protocol over the RAM image;
  # FTW and the variable driver wait for that protocol. The order here is the
  # order in which the dispatcher reaches them.
  INF Silicon/MediaTek/MT7988/Drivers/SnfiNandDxe/SnfiNandDxe.inf
  INF MdeModulePkg/Universal/FaultTolerantWriteDxe/FaultTolerantWriteDxe.inf
  INF MdeModulePkg/Universal/Variable/RuntimeDxe/VariableRuntimeDxe.inf

  #
  # Multiple Console IO support
  #
  INF MdeModulePkg/Universal/Console/ConPlatformDxe/ConPlatformDxe.inf
  INF MdeModulePkg/Universal/Console/ConSplitterDxe/ConSplitterDxe.inf
  INF MdeModulePkg/Universal/Console/TerminalDxe/TerminalDxe.inf
  INF MdeModulePkg/Universal/SerialDxe/SerialDxe.inf

  #
  # Arm GIC
  #
  INF ArmPkg/Drivers/ArmGicDxe/ArmGicV3Dxe.inf

  #
  # Timer
  #
  INF ArmPkg/Drivers/TimerDxe/TimerDxe.inf
  INF MdeModulePkg/Universal/WatchdogTimerDxe/WatchdogTimer.inf

  #
  # SD card: MSDC host driver and the generic SD card driver
  #
  INF Silicon/MediaTek/MT7988/Drivers/MsdcDxe/MsdcDxe.inf
  INF MdeModulePkg/Bus/Sd/SdDxe/SdDxe.inf

  #
  # USB: xHCI of ssusb1 as a non-discoverable device and the generic USB stack
  #
  INF Silicon/MediaTek/MT7988/Drivers/Mt7988UsbDxe/Mt7988UsbDxe.inf
  INF MdeModulePkg/Bus/Pci/NonDiscoverablePciDeviceDxe/NonDiscoverablePciDeviceDxe.inf
  INF MdeModulePkg/Bus/Pci/XhciDxe/XhciDxe.inf
  INF MdeModulePkg/Bus/Usb/UsbBusDxe/UsbBusDxe.inf
  INF MdeModulePkg/Bus/Usb/UsbMassStorageDxe/UsbMassStorageDxe.inf
  INF MdeModulePkg/Bus/Usb/UsbKbDxe/UsbKbDxe.inf

  #
  # Ethernet: gmac0 as a simple network protocol device, then the IPv4
  # stack for HTTP boot (module list follows the NETWORK_* switches of
  # MediaTek.dsc.inc). RngDxe and Hash2DxeCrypto have to be dispatched
  # before the stack: DxeNetLib depends on the EFI RNG protocol, TcpDxe on
  # the hash service binding protocol.
  #
  INF Silicon/MediaTek/MT7988/Drivers/Mt7988EthDxe/Mt7988EthDxe.inf
  INF  SecurityPkg/RandomNumberGenerator/RngDxe/RngDxe.inf
  INF  SecurityPkg/Hash2DxeCrypto/Hash2DxeCrypto.inf
!include NetworkPkg/Network.fdf.inc

  #
  # PCIe: pcie3 (M.2 key-M, NVMe) on the generic PCI stack. The IOMMU protocol
  # of NonCoherentIoMmuDxe must be installed before PciHostBridgeDxe starts.
  #
  INF UefiCpuPkg/CpuIo2Dxe/CpuIo2Dxe.inf
  INF EmbeddedPkg/Drivers/NonCoherentIoMmuDxe/NonCoherentIoMmuDxe.inf
  INF MdeModulePkg/Bus/Pci/PciHostBridgeDxe/PciHostBridgeDxe.inf
  INF MdeModulePkg/Bus/Pci/PciBusDxe/PciBusDxe.inf
  INF MdeModulePkg/Bus/Pci/NvmExpressDxe/NvmExpressDxe.inf

  #
  # Device tree for the OS loader: the board DTB is published as the EFI
  # configuration table, with optional override and overlays on the boot medium
  #
  INF Silicon/MediaTek/MT7988/Drivers/FdtPlatformDxe/FdtPlatformDxe.inf

  #
  # FAT filesystem + GPT/MBR partitioning
  #
  INF MdeModulePkg/Universal/Disk/DiskIoDxe/DiskIoDxe.inf
  INF MdeModulePkg/Universal/Disk/PartitionDxe/PartitionDxe.inf
  INF FatPkg/EnhancedFatDxe/Fat.inf
  INF MdeModulePkg/Universal/Disk/UnicodeCollation/EnglishDxe/EnglishDxe.inf

  #
  # Bds
  #
  INF MdeModulePkg/Universal/BootManagerPolicyDxe/BootManagerPolicyDxe.inf
  INF MdeModulePkg/Universal/DevicePathDxe/DevicePathDxe.inf
  INF MdeModulePkg/Universal/SetupBrowserDxe/SetupBrowserDxe.inf
  INF MdeModulePkg/Universal/DisplayEngineDxe/DisplayEngineDxe.inf
  INF MdeModulePkg/Universal/BdsDxe/BdsDxe.inf
  INF MdeModulePkg/Application/UiApp/UiApp.inf

  #
  # UEFI applications
  #
  INF ShellPkg/Application/Shell/Shell.inf
