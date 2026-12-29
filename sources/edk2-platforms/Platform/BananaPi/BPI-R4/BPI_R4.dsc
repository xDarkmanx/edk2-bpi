## @file
#
#  UEFI firmware for Banana Pi BPI-R4 (MediaTek MT7988A, 8 GiB DDR4).
#
#  Copyright (c) 2026, Netrix Team
#  Copyright (c) 2023, Molly Sophia <mollysophia379@gmail.com>
#  Copyright (c) 2023-2024, Mario Bălănică <mariobalanica02@gmail.com>
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################
[Defines]
  PLATFORM_NAME                  = BPI_R4
  PLATFORM_VENDOR                = BananaPi
  PLATFORM_GUID                  = D1E7B3A5-2C49-4D86-B0F4-9A6C8E2F5D31
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  VENDOR_DIRECTORY               = Platform/$(PLATFORM_VENDOR)
  PLATFORM_DIRECTORY             = $(VENDOR_DIRECTORY)/BPI-R4
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Silicon/MediaTek/MT7988/MT7988.fdf
  PLATFORM_MODULES               = $(PLATFORM_DIRECTORY)/BPI_R4.Modules.fdf.inc

  #
  # Firmware name and version. Shown in the boot prompt and in the banner of
  # the boot manager front page (BpiR4FrontPageLib, line 4, left).
  #
!ifndef $(FIRMWARE_VER)
  DEFINE FIRMWARE_VER            = UEFI v0.0.1
!endif

!include Silicon/MediaTek/MediaTek.dsc.inc

################################################################################
#
# Pcd Section - list of all PCD Entries defined by this Platform.
#
################################################################################

[PcdsFixedAtBuild.common]
  #
  # Device tree handed to the OS loader. The DTB is compiled from DeviceTree/:
  # the dtsi files of the vanilla kernel (tools/sync-dts.py) plus the board
  # DTS of the firmware; the "Board Options" form selects overlays compiled
  # next to it (DeviceTree/overlays). The GUID is the FILE_GUID of
  # DeviceTree/BpiR4.inf, written as its 16 memory bytes (Data1..3
  # little-endian, then Data4). The OS loader may replace the DTB with
  # \dtb\mt7988a-bananapi-bpi-r4.dtb on its own medium and add overlays
  # from \dtb\overlays.
  #
  gMT7988TokenSpaceGuid.PcdDeviceTreeName|"mt7988a-bananapi-bpi-r4"|VOID*
  gMT7988TokenSpaceGuid.PcdDeviceTreeFileGuid|{ 0x1C, 0x2F, 0x3A, 0x6D, 0x7E, 0x4B, 0x8A, 0x4E, 0x9C, 0x5D, 0x2A, 0x1F, 0x7B, 0x3E, 0x9D, 0x42 }|VOID*

################################################################################
#
# Components Section - list of all EDK II Modules needed by this Platform.
#
################################################################################
[Components.common]
  # Board support
  $(PLATFORM_DIRECTORY)/Drivers/BpiR4Dxe/BpiR4Dxe.inf
  $(PLATFORM_DIRECTORY)/Drivers/BpiR4HiiDxe/BpiR4HiiDxe.inf
  $(PLATFORM_DIRECTORY)/Drivers/BpiR4BoardOptionsDxe/BpiR4BoardOptionsDxe.inf

  # Board device tree compiled into the firmware volume, and the overlays
  # the "Board Options" form selects from
  $(PLATFORM_DIRECTORY)/DeviceTree/BpiR4.inf
  $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR4Sd.inf
  $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR4Emmc.inf
  $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR4Sfp2.inf
  $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR42g5.inf
  $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR4Wifi.inf

  # Publishes the DTB as the EFI configuration table for the OS loader
  Silicon/MediaTek/MT7988/Drivers/FdtPlatformDxe/FdtPlatformDxe.inf
