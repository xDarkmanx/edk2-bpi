## @file
#
#  DXE modules of Banana Pi BPI-R4 dispatched first.
#
#  The identity of the board (the ID EEPROM over I2C) has to exist before
#  the SoC drivers that take their MAC addresses from it are dispatched:
#  the dispatcher is finished by the time the boot manager runs, a network
#  interface that shows up later never gets its protocol stack (21.12.2026).
#
#  Copyright (c) 2026, Netrix Team
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

  INF $(PLATFORM_DIRECTORY)/Drivers/BpiR4Dxe/BpiR4Dxe.inf
