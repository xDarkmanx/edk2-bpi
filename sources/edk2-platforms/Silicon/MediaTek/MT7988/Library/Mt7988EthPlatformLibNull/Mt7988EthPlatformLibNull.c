/** @file
  Board specifics of the Ethernet driver of MT7988A for boards that do not
  hand over an address: a locally administered one per GMAC.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Base.h>
#include <Library/BaseMemoryLib.h>
#include <Library/Mt7988EthPlatformLib.h>

EFI_STATUS
EFIAPI
Mt7988EthPlatformGetMacAddress (
  IN UINTN            GmacId,
  OUT EFI_MAC_ADDRESS  *Mac
  )
{
  if (Mac == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (GmacId >= MT7988_ETH_GMAC_COUNT) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (Mac, sizeof (*Mac));
  Mac->Addr[0] = 0x02;   // locally administered
  Mac->Addr[1] = (UINT8)GmacId;
  Mac->Addr[5] = 0x01;
  return EFI_SUCCESS;
}
