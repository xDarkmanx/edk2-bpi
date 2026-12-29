/** @file
  Private definitions of BpiR4BoardOptionsDxe: the "Board Options" formset.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef BPI_R4_BOARD_OPTIONS_H_
#define BPI_R4_BOARD_OPTIONS_H_

//
// Formset "Board Options" (gBpiR4BoardOptionsFormSetGuid in BPI_R4.dec). The
// VFR needs a literal: it sees the macros of this header and the GUID names
// the INF lists in [Guids] (the build turns those into macros of
// <BASE_NAME>StrDefs.h), but not the DEC.
//
#define BPI_R4_OPTIONS_FORM_SET_GUID  { 0x67cf0e2d, 0x9a34, 0x457e, { 0xb6, 0xa4, 0x1d, 0xbf, 0xad, 0x89, 0xc4, 0xfa } }

#define BPI_R4_OPTIONS_FORM_ID  0x1000

//
// The buffer storage of the form (the varstore of the VFR). The driver keeps
// it in the UEFI variable of the same name and GUID.
//
#define BPI_R4_OPTIONS_VARSTORE_ID    0x1000
#define BPI_R4_OPTIONS_VARSTORE_NAME  L"BpiR4BoardOptions"

//
// Question ids. FORM_OPEN belongs to the hidden statement that gets the
// browser to call the driver every time the form is entered.
//
#define BPI_R4_OPTIONS_KEY_FORM_OPEN  0x0001
#define BPI_R4_OPTIONS_KEY_STORAGE    0x0002
#define BPI_R4_OPTIONS_KEY_PORT       0x0003
#define BPI_R4_OPTIONS_KEY_WIFI       0x0004

//
// The values of the storage; of a one-of question they are its option values.
//
#define BPI_R4_STORAGE_SD    0    // the SD card slot on MSDC0
#define BPI_R4_STORAGE_EMMC  1    // eMMC on MSDC0

#define BPI_R4_PORT_SFP2     0    // the second SFP+ cage, on gmac1
#define BPI_R4_PORT_2G5      1    // the 2.5GbE jack, on the internal PHY through gmac1

#define BPI_R4_WIFI_OFF      0
#define BPI_R4_WIFI_ON       1    // BPI-R4-NIC-BE14 fitted

//
// The buffer storage: one byte per question. Keep in sync with the varstore
// of the VFR.
//
typedef struct {
  UINT8  Storage;
  UINT8  Port;
  UINT8  Wifi;
} BPI_R4_BOARD_OPTIONS;

#endif // BPI_R4_BOARD_OPTIONS_H_
