/** @file
  Mt7988SnfiLib.h - SPI NAND flash behind the MT7988 SNFI controller.

  The controller driver is the MTK SPI-NAND core from TF-A (see Snfi/); this
  library adds the MT7988 glue: reset, clocks and pins, memory and logging.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef __MT7988_SNFI_LIB_H__
#define __MT7988_SNFI_LIB_H__

#include <Uefi.h>

#include <mtk-snand.h>

/**
  Bring up the SNFI controller and probe the chip: reset, clocks and pins,
  then the controller and ECC engine are set up for the detected flash.

  Read-only with respect to the flash contents: the driver only issues reset,
  read-ID and read-status commands during initialisation. The handle and its
  buffers live in runtime memory, so the flash stays accessible after
  ExitBootServices once Mt7988SnfiConvertPointers has run.

  @param[out] Snf  Handle for the mtk_snand_* functions of Snfi/mtk-snand.h.

  @retval EFI_SUCCESS          Chip detected, the controller is ready.
  @retval EFI_INVALID_PARAMETER  Snf is NULL.
  @retval EFI_DEVICE_ERROR      No chip answered or the controller failed.
**/
EFI_STATUS
EFIAPI
Mt7988SnfiInit (
  OUT struct mtk_snand  **Snf
  );

/**
  Geometry of the detected chip as the controller driver sees it.
**/
EFI_STATUS
EFIAPI
Mt7988SnfiGetChipInfo (
  IN  struct mtk_snand            *Snf,
  OUT struct mtk_snand_chip_info  *Info
  );

/**
  Convert the pointers of the handle after the OS set its virtual memory
  map. Call it from the driver's EVT_SIGNAL_VIRTUAL_ADDRESS_CHANGE handler.

  @param[in, out] Snf  The handle, converted in place.
**/
VOID
EFIAPI
Mt7988SnfiConvertPointers (
  IN OUT struct mtk_snand  **Snf
  );

/**
  Release the controller and the memory of the handle.
**/
VOID
EFIAPI
Mt7988SnfiFree (
  IN struct mtk_snand  *Snf
  );

#endif /* __MT7988_SNFI_LIB_H__ */
