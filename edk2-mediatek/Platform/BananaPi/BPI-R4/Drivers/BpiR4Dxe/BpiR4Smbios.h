/** @file
  SMBIOS tables of the Banana Pi BPI-R4, built from the ID EEPROM.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef BPI_R4_SMBIOS_H_
#define BPI_R4_SMBIOS_H_

#include <Uefi.h>
#include "BpiR4BoardId.h"

/**
  Publish the SMBIOS tables: BIOS (0), System (1), Baseboard (2),
  Processor (4), Memory Array (16), Memory Device (17), Memory Array Mapped
  Address (19) and End of Table (127).

  The identity strings come from the ID EEPROM; whatever is missing there
  gets "Unknown". The front page of the boot manager reads the tables and
  shows product name, CPU, firmware version and memory size in its banner.

  @param[in]  BoardId  cached result of BpiR4BoardIdLoad(), may be NULL
  @param[in]  Table    validated TlvInfo table, may be NULL
  @param[in]  RamSize  bytes of installed memory

  @retval EFI_SUCCESS        all records were added
  @retval EFI_UNSUPPORTED    no SMBIOS protocol (the driver's DEPEX should prevent this)
  @retval others             from the SMBIOS protocol
**/
EFI_STATUS
BpiR4SmbiosPublish (
  IN CONST BPI_R4_BOARD_ID  *BoardId  OPTIONAL,
  IN CONST TLV_INFO_TABLE   *Table    OPTIONAL,
  IN UINT64                 RamSize
  );

#endif // BPI_R4_SMBIOS_H_
