/** @file
  SnfiNandDxe - SPI NAND flash on the MT7988 SNFI controller.

  Stage one: bring the controller up, report the chip, and tell whether the
  flash is provisioned and how many bad blocks it has. Nothing is written:
  the driver only proves the controller driver on the board before the
  non-volatile UEFI variables move into the flash.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/Mt7988SnfiLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>

//
// At most this many bad block offsets are listed; the total is always given.
//
#define SNFI_NAND_MAX_REPORTED_BAD    8

STATIC struct mtk_snand            *mSnf;
STATIC struct mtk_snand_chip_info  mInfo;
STATIC EFI_EVENT                   mReadyToBootEvent;

/**
  Count the bad blocks of the chip and list the first ones.

  The marker is read from the first page of every block, so the scan costs
  one page read per block (about half a second for a 128 MiB chip).
**/
STATIC
VOID
EFIAPI
SnfiNandBadBlockScan (
  VOID
  )
{
  UINT64   Offset;
  UINT64   BadCount   = 0;
  UINT64   BadOffsets[SNFI_NAND_MAX_REPORTED_BAD];
  INTN     Ret;
  UINTN    Index;
  CHAR8    Line[SNFI_NAND_MAX_REPORTED_BAD * 12 + 1];
  UINTN    Len;

  SetMem (BadOffsets, sizeof (BadOffsets), 0xFF);

  for (Offset = 0; Offset < mInfo.chipsize; Offset += mInfo.blocksize) {
    Ret = mtk_snand_block_isbad (mSnf, Offset);
    if (Ret > 0) {
      if (BadCount < SNFI_NAND_MAX_REPORTED_BAD) {
        BadOffsets[BadCount] = Offset;
      }

      BadCount++;
    } else if (Ret < 0) {
      DEBUG ((DEBUG_WARN, "SnfiNand: bad block check failed at 0x%lx: %d\n", Offset, (INT32)Ret));
    }
  }

  Len = 0;
  Line[0] = '\0';
  for (Index = 0; Index < BadCount && Index < SNFI_NAND_MAX_REPORTED_BAD; Index++) {
    Len += (UINTN)AsciiSPrint (
             Line + Len,
             sizeof (Line) - Len,
             "%a0x%lx",
             (Index == 0) ? "" : " ",
             BadOffsets[Index]
             );
  }

  DEBUG ((
    DEBUG_INFO,
    "SnfiNand: bad blocks: %u of %u%s%a%a\n",
    (UINT32)BadCount,
    (UINT32)(mInfo.chipsize / mInfo.blocksize),
    (BadCount == 0) ? "" : ": ",
    Line,
    (BadCount > SNFI_NAND_MAX_REPORTED_BAD) ? " ..." : ""
    ));
}

STATIC
VOID
EFIAPI
SnfiNandReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);
  mReadyToBootEvent = NULL;

  if (mSnf != NULL) {
    SnfiNandBadBlockScan ();
  }
}

/** Hex dump of 16 bytes into a 33 character line (NUL terminated). **/
STATIC
VOID
SnfiNandHex16 (
  OUT CHAR8        *Line,
  IN  CONST UINT8  *Data
  )
{
  UINTN  Index;

  for (Index = 0; Index < 16; Index++) {
    AsciiSPrint (Line + 2 * Index, sizeof ("xx") + 1, "%02x", Data[Index]);
  }
}

STATIC
BOOLEAN
SnfiNandAllFF (
  IN CONST UINT8  *Data,
  IN UINTN        Length
  )
{
  UINTN  Index;

  for (Index = 0; Index < Length; Index++) {
    if (Data[Index] != 0xFF) {
      return FALSE;
    }
  }

  return TRUE;
}

/**
  Show the first page of the flash: it tells an erased chip, a vendor loader
  and a foreign ECC layout apart at a glance.
**/
STATIC
VOID
SnfiNandReportFirstPage (
  VOID
  )
{
  UINT8   *Page;
  UINT8   *Oob;
  INTN    Ret;
  CHAR8   Line[3 * 16 + 1];
  CHAR8   Line2[3 * 16 + 1];
  BOOLEAN Blank;

  Page = AllocatePool (mInfo.pagesize);
  Oob  = AllocatePool (mInfo.sparesize);
  if ((Page == NULL) || (Oob == NULL)) {
    goto Done;
  }

  SetMem (Page, mInfo.pagesize, 0xFF);
  Ret = mtk_snand_read_page (mSnf, 0, Page, NULL, false);
  if (Ret == 0) {
    SnfiNandHex16 (Line, Page);
    Blank = SnfiNandAllFF (Page, 16);
    DEBUG ((DEBUG_INFO, "SnfiNand: offset 0: %a%a\n", Line, Blank ? " (blank)" : ""));
    goto Done;
  }

  // Not decodable with our ECC layout. The raw content shows whether the
  // page carries data written in another layout (on-die ECC, other sector
  // size) or the read itself is broken (nothing readable at all).
  SetMem (Page, mInfo.pagesize, 0xFF);
  SetMem (Oob, mInfo.sparesize, 0xFF);
  Ret = mtk_snand_read_page (mSnf, 0, Page, Oob, true);
  SnfiNandHex16 (Line, Page);
  SnfiNandHex16 (Line2, Oob);
  Blank = SnfiNandAllFF (Page, 16) && SnfiNandAllFF (Oob, 16);
  DEBUG ((
    DEBUG_INFO,
    "SnfiNand: offset 0: ECC decode failed; raw data %a, raw OOB %a%a\n",
    Line,
    Line2,
    Blank ? " (blank)" : " (data in a foreign ECC layout)"
    ));

Done:
  if (Page != NULL) {
    FreePool (Page);
  }

  if (Oob != NULL) {
    FreePool (Oob);
  }
}

EFI_STATUS
EFIAPI
SnfiNandDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  Status = Mt7988SnfiInit (&mSnf);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "SnfiNand: no SPI NAND flash behind the SNFI controller (%r)\n", Status));
    return EFI_SUCCESS;
  }

  Status = Mt7988SnfiGetChipInfo (mSnf, &mInfo);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "SnfiNand: chip info unavailable (%r)\n", Status));
    Mt7988SnfiFree (mSnf);
    mSnf = NULL;
    return EFI_SUCCESS;
  }

  DEBUG ((
    DEBUG_INFO,
    "SnfiNand: %a: %u MiB, block %u KiB, page %u+%u, %u x %u B sectors, %u-bit ECC, %u spare bytes per sector\n",
    mInfo.model,
    (UINT32)(mInfo.chipsize >> 20),
    mInfo.blocksize >> 10,
    mInfo.pagesize,
    mInfo.sparesize,
    mInfo.num_sectors,
    mInfo.sector_size,
    mInfo.ecc_strength,
    mInfo.spare_per_sector
    ));

  SnfiNandReportFirstPage ();

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  SnfiNandReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &mReadyToBootEvent
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "SnfiNand: ReadyToBoot listener not installed: %r\n", Status));
  }

  return EFI_SUCCESS;
}
