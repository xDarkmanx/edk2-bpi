/** @file
  Board identity of the Banana Pi BPI-R4: the ID EEPROM with an ONIE TlvInfo table.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef BPI_R4_BOARD_ID_H_
#define BPI_R4_BOARD_ID_H_

#include <Uefi.h>
#include <Protocol/BpiR4BoardId.h>

/**
  Bring up the path to the EEPROM: pins, I2C2 controller, reset of the mux.
  Safe to call more than once.
**/
EFI_STATUS
BpiR4BoardIdInit (
  VOID
  );

/**
  Read the ID EEPROM and decode it. The hardware is read by the first call
  only; later calls return the cached result.

  @param[out]  BoardId  filled in on every exit; when the table cannot be
                        read or validated, Status says why and Valid is FALSE

  @retval EFI_SUCCESS       the table was read and its CRC-32 matched
  @retval others            from the I2C layer, or EFI_CRC_ERROR for a table
                            that is present but malformed
**/
EFI_STATUS
BpiR4BoardIdLoad (
  OUT BPI_R4_BOARD_ID  *BoardId
  );

/**
  Return the cached result of BpiR4BoardIdLoad(), NULL before the first call.
**/
CONST BPI_R4_BOARD_ID *
BpiR4BoardIdGet (
  VOID
  );

/**
  Return the validated table of the cached result, for direct ASCII access
  to the entries (TlvInfoFind / TlvInfoFindAscii).

  @return  the table or NULL when the EEPROM was not read or not valid
**/
CONST TLV_INFO_TABLE *
BpiR4BoardIdGetTable (
  VOID
  );

#endif // BPI_R4_BOARD_ID_H_
