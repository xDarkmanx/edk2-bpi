/** @file
  Private definitions of BpiR4HiiDxe: the "ID EEPROM" form of the board.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef BPI_R4_HII_H_
#define BPI_R4_HII_H_

//
// Formset "ID EEPROM" (gBpiR4BoardFormSetGuid in BPI_R4.dec). The VFR needs a
// literal: it sees the macros of this header and the GUID names the INF
// lists in [Guids] (the build turns those into macros of <BASE_NAME>StrDefs.h),
// but not the DEC.
//
#define BPI_R4_FORM_SET_GUID  { 0x6a411578, 0x04e7, 0x40fc, { 0x96, 0x9a, 0xc5, 0xb7, 0x0f, 0xeb, 0xdd, 0x04 } }

#define BPI_R4_FORM_ID_BOARD  0x1000

//
// The buffer storage of the form (the varstore of the VFR).
//
#define BPI_R4_VARSTORE_ID    0x1000
#define BPI_R4_VARSTORE_NAME  L"BpiR4IdData"

//
// Question ids. FORM_OPEN belongs to the hidden statement that gets the
// browser to call the driver every time the form is entered.
//
#define BPI_R4_KEY_FORM_OPEN       0x0001
#define BPI_R4_KEY_PRODUCT_NAME    0x0002
#define BPI_R4_KEY_PART_NUMBER     0x0003
#define BPI_R4_KEY_SERIAL_NUMBER   0x0004
#define BPI_R4_KEY_MANUFACTURER    0x0005
#define BPI_R4_KEY_VENDOR          0x0006
#define BPI_R4_KEY_COUNTRY_CODE    0x0007
#define BPI_R4_KEY_BASE_MAC        0x0008

//
// Characters per editable field: the maxsize of the string questions, i.e.
// how the browser stores them. With these limits the table fits into the
// 256 bytes of the EEPROM next to the entries the form does not show. The
// MAC length is that of TLV_MAC_CHARS (checked in the C file).
//
#define BPI_R4_FIELD_CHARS   31
#define BPI_R4_PART_CHARS    15
#define BPI_R4_VENDOR_CHARS  15
#define BPI_R4_COUNTRY_CHARS 7
#define BPI_R4_MAC_CHARS     17

//
// The buffer storage: one field per editable entry. CHAR16 without a
// terminator when a field is used to the last character, the C side copies
// with care. Keep in sync with the varstore of the VFR.
//
typedef struct {
  CHAR16  ProductName[BPI_R4_FIELD_CHARS];
  CHAR16  PartNumber[BPI_R4_PART_CHARS];
  CHAR16  SerialNumber[BPI_R4_FIELD_CHARS];
  CHAR16  Manufacturer[BPI_R4_PART_CHARS];
  CHAR16  Vendor[BPI_R4_VENDOR_CHARS];
  CHAR16  CountryCode[BPI_R4_COUNTRY_CHARS];
  CHAR16  BaseMac[BPI_R4_MAC_CHARS];
} BPI_R4_ID_DATA;

#endif // BPI_R4_HII_H_
