/** @file
  Board specifics of the Ethernet driver of MT7988A for the Banana Pi
  BPI-R4: the MAC addresses of the GMACs come from the ID EEPROM, which
  BpiR4Dxe reads when it is dispatched and publishes through the board ID
  protocol.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/Mt7988EthPlatformLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/BpiR4BoardId.h>

/**
  "XX:XX:XX:XX:XX:XX" as the board driver formats it (upper case hex, colons).
**/
STATIC
BOOLEAN
ParseMac (
  IN CONST CHAR16     *Text,
  OUT EFI_MAC_ADDRESS  *Mac
  )
{
  UINTN  Index;
  UINTN  Digit;
  UINTN  Byte;

  for (Index = 0; Index < 6; Index++) {
    Byte = 0;
    for (Digit = 0; Digit < 2; Digit++) {
      CHAR16  Char = Text[Index * 3 + Digit];

      if ((Char >= L'0') && (Char <= L'9')) {
        Byte = Byte * 16 + (UINTN)(Char - L'0');
      } else if ((Char >= L'A') && (Char <= L'F')) {
        Byte = Byte * 16 + (UINTN)(Char - L'A') + 10;
      } else if ((Char >= L'a') && (Char <= L'f')) {
        Byte = Byte * 16 + (UINTN)(Char - L'a') + 10;
      } else {
        return FALSE;
      }
    }

    if ((Index < 5) && (Text[Index * 3 + 2] != L':')) {
      return FALSE;
    }

    Mac->Addr[Index] = (UINT8)Byte;
  }

  return Text[17] == L'\0';
}

EFI_STATUS
EFIAPI
Mt7988EthPlatformGetMacAddress (
  IN UINTN            GmacId,
  OUT EFI_MAC_ADDRESS  *Mac
  )
{
  EFI_STATUS                   Status;
  EFI_BPI_R4_BOARD_ID_PROTOCOL  *BoardId;

  if ((Mac == NULL) || (GmacId >= MT7988_ETH_GMAC_COUNT) || (GmacId >= BPI_R4_GMAC_COUNT)) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // BpiR4Dxe is listed in the DXE apriori file of the board, so the protocol
  // is there by the time the SoC drivers are dispatched. Otherwise the
  // caller goes on with a locally administered address.
  //
  Status = gBS->LocateProtocol (&gBpiR4BoardIdProtocolGuid, NULL, (VOID **)&BoardId);
  if (EFI_ERROR (Status)) {
    return EFI_NOT_READY;
  }

  if (!BoardId->BoardId->Valid || (BoardId->BoardId->Mac[GmacId][0] == L'\0')) {
    DEBUG ((DEBUG_WARN, "BpiR4Eth: no MAC for gmac%u in the ID EEPROM\n", GmacId));
    return EFI_NOT_FOUND;
  }

  if (!ParseMac (BoardId->BoardId->Mac[GmacId], Mac)) {
    DEBUG ((DEBUG_WARN, "BpiR4Eth: MAC of gmac%u in the ID EEPROM is malformed\n", GmacId));
    return EFI_NOT_FOUND;
  }

  return EFI_SUCCESS;
}
