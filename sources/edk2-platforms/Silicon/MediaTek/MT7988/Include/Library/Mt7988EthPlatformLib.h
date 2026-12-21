/** @file
  What the board contributes to the Ethernet driver of MT7988A.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_ETH_PLATFORM_LIB_H_
#define MT7988_ETH_PLATFORM_LIB_H_

#include <Uefi/UefiBaseType.h>

//
// The GMACs of the SoC: gmac0 is inside the switch with the RJ45 jacks,
// gmac1 and gmac2 serve the two SFP cages.
//
#define MT7988_ETH_GMAC_SWITCH  0
#define MT7988_ETH_GMAC_SFP1    1
#define MT7988_ETH_GMAC_SFP2    2
#define MT7988_ETH_GMAC_COUNT   3

/**
  The MAC address a GMAC of the board runs with.

  @param[in]   GmacId  one of MT7988_ETH_GMAC_*
  @param[out]  Mac     the address

  @retval EFI_SUCCESS            the address is in Mac
  @retval EFI_INVALID_PARAMETER  GmacId is out of range
  @retval EFI_NOT_READY          the board has not published its identity yet.
                                 The driver runs with a locally administered
                                 address then: it is dispatched exactly once,
                                 so the board driver has to be dispatched
                                 first (the DXE apriori file of the board)
  @retval EFI_NOT_FOUND          the board does not know the address
**/
EFI_STATUS
EFIAPI
Mt7988EthPlatformGetMacAddress (
  IN UINTN            GmacId,
  OUT EFI_MAC_ADDRESS  *Mac
  );

#endif // MT7988_ETH_PLATFORM_LIB_H_
