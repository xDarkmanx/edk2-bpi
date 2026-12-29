## @file
#
#  Firmware volume modules specific to Banana Pi BPI-R4.
#
#  Copyright (c) 2026, Netrix Team
#  Copyright (c) 2023-2024, Mario Bălănică <mariobalanica02@gmail.com>
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

  # Board support
  INF $(PLATFORM_DIRECTORY)/Drivers/BpiR4Dxe/BpiR4Dxe.inf
  INF $(PLATFORM_DIRECTORY)/Drivers/BpiR4HiiDxe/BpiR4HiiDxe.inf
  INF $(PLATFORM_DIRECTORY)/Drivers/BpiR4BoardOptionsDxe/BpiR4BoardOptionsDxe.inf

  # Board device tree (RAW section, published by FdtPlatformDxe) and the
  # overlays the "Board Options" form selects from (RAW sections as well)
  INF RuleOverride = DTB $(PLATFORM_DIRECTORY)/DeviceTree/BpiR4.inf
  INF RuleOverride = DTB $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR4Sd.inf
  INF RuleOverride = DTB $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR4Emmc.inf
  INF RuleOverride = DTB $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR4Sfp2.inf
  INF RuleOverride = DTB $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR42g5.inf
  INF RuleOverride = DTB $(PLATFORM_DIRECTORY)/DeviceTree/overlays/BpiR4Wifi.inf
