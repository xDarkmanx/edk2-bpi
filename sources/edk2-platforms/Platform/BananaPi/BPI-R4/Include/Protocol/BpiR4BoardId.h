/** @file
  Identity of the Banana Pi BPI-R4 board.

  BpiR4Dxe reads the ID EEPROM (ONIE TlvInfo over I2C2) when it is dispatched
  and publishes this protocol with the decoded result. Consumers: the "ID
  EEPROM" form (BpiR4HiiDxe), later the device tree overlays and the network
  stack (MAC addresses). SetIdentity() writes the EEPROM and updates BoardId
  and Table.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef BPI_R4_BOARD_ID_PROTOCOL_H_
#define BPI_R4_BOARD_ID_PROTOCOL_H_

#include <Uefi.h>
#include <Library/TlvEepromLib.h>

#define BPI_R4_BOARD_ID_STATUS_MAX  96   // CHAR16
#define BPI_R4_BOARD_ID_STRING_MAX  64   // CHAR16 per field

//
// The SoC has three GMACs: gmac0 feeds the internal switch with the four
// RJ45 ports, gmac1 and gmac2 the two SFP cages. The EEPROM allocates the
// addresses from the base one, in this order.
//
#define BPI_R4_GMAC_COUNT  3

//
// TLV 0x28 "Platform Name" is not editable: the EEPROM always gets this one.
//
#define BPI_R4_PLATFORM_NAME  "arm64-bananapi_bpi_r4-r0"

///
/// What is known about the board from its ID EEPROM.
///
typedef struct {
  BOOLEAN  Valid;                                      // table parsed, CRC-32 matched
  CHAR16   Status[BPI_R4_BOARD_ID_STATUS_MAX];         // one line for the console
  CHAR16   ProductName[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16   PartNumber[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16   PlatformName[BPI_R4_BOARD_ID_STRING_MAX];   // always BPI_R4_PLATFORM_NAME
  CHAR16   SerialNumber[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16   Manufacturer[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16   Vendor[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16   CountryCode[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16   MacBase[TLV_MAC_CHARS + 1];                 // "XX:XX:XX:XX:XX:XX", L"" when not set
  UINTN    MacCount;                                  // addresses allocated in the EEPROM (TLV 0x2A), 0 when not set
  CHAR16   Mac[BPI_R4_GMAC_COUNT][TLV_MAC_CHARS + 1];  // one per GMAC, base + index as in U-Boot tlv_data.c
} BPI_R4_BOARD_ID;

///
/// The identity as the user edits it: the fields that may be written to the
/// EEPROM, every string NUL terminated. An empty field is not stored: its
/// entry is dropped from the table. Platform Name and the number of MAC
/// addresses are not part of it: the first is always BPI_R4_PLATFORM_NAME,
/// the second is kept as the EEPROM has it (BPI_R4_GMAC_COUNT when the table
/// is created).
///
typedef struct {
  CHAR16  ProductName[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16  PartNumber[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16  SerialNumber[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16  Manufacturer[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16  Vendor[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16  CountryCode[BPI_R4_BOARD_ID_STRING_MAX];
  CHAR16  MacBase[TLV_MAC_CHARS + 1];
} BPI_R4_BOARD_IDENTITY;

typedef struct _EFI_BPI_R4_BOARD_ID_PROTOCOL {
  CONST BPI_R4_BOARD_ID  *BoardId;   // the decoded identity, never NULL
  CONST TLV_INFO_TABLE   *Table;     // the validated table for ASCII access, NULL when not valid

  ///
  /// Write the identity to the EEPROM and update BoardId and Table. The
  /// entries the identity does not cover are kept, the CRC-32 is recalculated.
  ///
  EFI_STATUS (EFIAPI *SetIdentity)(
    IN CONST BPI_R4_BOARD_IDENTITY  *Identity
    );
} EFI_BPI_R4_BOARD_ID_PROTOCOL;

extern EFI_GUID  gBpiR4BoardIdProtocolGuid;

#endif // BPI_R4_BOARD_ID_PROTOCOL_H_
