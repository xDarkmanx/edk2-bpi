/** @file
  The SPI NAND behind the SNFI controller, page by page.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_SNFI_FLASH_PROTOCOL_H_
#define MT7988_SNFI_FLASH_PROTOCOL_H_

#include <Uefi.h>

///
/// Raw access to the SPI NAND that SnfiNandDxe keeps the UEFI variables in.
/// The protocol is installed next to the firmware volume block protocol and
/// only while boot services run. Offsets are byte offsets into the chip and
/// must be page aligned (block aligned for the block operations). A page
/// written with Raw set to FALSE gets the ECC of the controller, which is
/// how the variable store, the FIP and the BL2 of the BootROM are written.
/// While one call runs, the flush of the variable store cannot start.
///
typedef struct _MT7988_SNFI_FLASH_PROTOCOL MT7988_SNFI_FLASH_PROTOCOL;

typedef struct {
  UINT32    PageSize;
  UINT32    OobSize;
  UINT32    BlockSize;
  UINT32    BlockCount;
  UINT64    ChipSize;
  CHAR8     Model[32];
} MT7988_SNFI_FLASH_INFO;

typedef
EFI_STATUS
(EFIAPI *MT7988_SNFI_FLASH_GET_INFO)(
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  OUT  MT7988_SNFI_FLASH_INFO      *Info
  );

typedef
EFI_STATUS
(EFIAPI *MT7988_SNFI_FLASH_READ_PAGE)(
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset,
  OUT  VOID                        *Data,
  OUT  VOID                        *Oob    OPTIONAL,
  IN   BOOLEAN                     Raw
  );

typedef
EFI_STATUS
(EFIAPI *MT7988_SNFI_FLASH_WRITE_PAGE)(
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset,
  IN   CONST VOID                  *Data,
  IN   CONST VOID                  *Oob    OPTIONAL,
  IN   BOOLEAN                     Raw
  );

typedef
EFI_STATUS
(EFIAPI *MT7988_SNFI_FLASH_ERASE_BLOCK)(
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset
  );

typedef
EFI_STATUS
(EFIAPI *MT7988_SNFI_FLASH_IS_BLOCK_BAD)(
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset,
  OUT  BOOLEAN                     *Bad
  );

typedef
EFI_STATUS
(EFIAPI *MT7988_SNFI_FLASH_MARK_BLOCK_BAD)(
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset
  );

struct _MT7988_SNFI_FLASH_PROTOCOL {
  MT7988_SNFI_FLASH_GET_INFO          GetInfo;
  MT7988_SNFI_FLASH_READ_PAGE         ReadPage;
  MT7988_SNFI_FLASH_WRITE_PAGE        WritePage;
  MT7988_SNFI_FLASH_ERASE_BLOCK       EraseBlock;
  MT7988_SNFI_FLASH_IS_BLOCK_BAD      IsBlockBad;
  MT7988_SNFI_FLASH_MARK_BLOCK_BAD    MarkBlockBad;
};

extern EFI_GUID  gMt7988SnfiFlashProtocolGuid;

#endif // MT7988_SNFI_FLASH_PROTOCOL_H_
