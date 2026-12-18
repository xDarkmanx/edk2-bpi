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

  # Board device tree (RAW section, published by FdtPlatformDxe)
  INF RuleOverride = DTB $(PLATFORM_DIRECTORY)/DeviceTree/BpiR4.inf
