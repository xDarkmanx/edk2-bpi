/** @file
 * SnfiNandDxe - non-volatile UEFI variables in the SPI NAND behind the MT7988
 * SNFI controller.
 *
 * The firmware volume block protocol that the variable and fault tolerant
 * write drivers use is served from a RAM image (the recipe of OvmfPkg
 * EmuVariableFvbRuntimeDxe: variable store, FTW working space and FTW spare
 * area laid out as one firmware volume). NAND cannot be written in place and
 * FTW issues small writes at arbitrary offsets, so the image is only mirrored
 * into the flash as a whole: each flush erases the inactive copy of the
 * region, writes the image, reads it back and then writes the header page
 * with a sequence number and a CRC. The newest copy with a valid header and CRC is loaded at start.
 * A power loss during a flush leaves the previous copy intact.
 *
 * Flushes happen when the OS resets the platform (ResetSystem is hooked),
 * at ReadyToBoot and ExitBootServices, once a second while boot services
 * run, and right after every write at runtime.
 *
 * Copyright (c) 2026, Netrix Team
 * Copyright (c) 2006 - 2013, Intel Corporation. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Pi/PiFirmwareVolume.h>
#include <Guid/EventGroup.h>
#include <Guid/SystemNvDataGuid.h>
#include <Guid/VariableFormat.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/Mt7988SnfiLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiRuntimeLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/DevicePath.h>
#include <Protocol/FirmwareVolumeBlock.h>
#include <Protocol/Mt7988SnfiFlash.h>

//
// Not in MdePkg/Include/Guid/VariableFormat.h, which is the one picked up
// for the VARIABLE_STORE_HEADER; same definition as in MdeModulePkg.dec.
//
#define EFI_AUTHENTICATED_VARIABLE_GUID \
  { 0xaaf32c78, 0x947b, 0x439a, { 0xa1, 0x80, 0x2e, 0x14, 0x4e, 0xc3, 0x77, 0x92 } }

#define SNFI_NAND_SIGNATURE         SIGNATURE_32 ('S', 'N', 'F', 'B')
#define SNFI_NAND_FVB_BLOCK_SIZE    EFI_PAGE_SIZE
#define ERASED_UINT8                0xff

//
// NVRAM region of the NAND: the first good blocks of the span form copy A,
// the next ones copy B. Each copy takes as many blocks as the image needs.
//
#define SNFI_NAND_NVRAM_BASE        0x980000
#define SNFI_NAND_NVRAM_SPAN        12
#define SNFI_NAND_HDR_MAGIC         SIGNATURE_32 ('S', 'N', 'V', 'R')
#define SNFI_NAND_HDR_VERSION       1
#define SNFI_NAND_FLUSH_PERIOD      10000000    // 1 s, in 100 ns units
#define SNFI_NAND_MAX_REPORTED_BAD  8

typedef struct {
  UINT32  Magic;
  UINT32  Version;
  UINT32  Sequence;
  UINT32  PayloadSize;
  UINT32  PayloadCrc;
  UINT32  HeaderCrc;
  UINT8   Reserved[40];
} SNFI_NAND_HEADER;

#pragma pack (1)
typedef struct {
  EFI_FIRMWARE_VOLUME_HEADER    FvHdr;
  EFI_FV_BLOCK_MAP_ENTRY        EndBlockMap;
  VARIABLE_STORE_HEADER         VarHdr;
} SNFI_NAND_FV_TEMPLATE;

typedef struct {
  MEMMAP_DEVICE_PATH          MemMapDevPath;
  EFI_DEVICE_PATH_PROTOCOL    EndDevPath;
} SNFI_NAND_DEVICE_PATH;
#pragma pack ()

typedef struct {
  UINTN                               Signature;
  SNFI_NAND_DEVICE_PATH               DevicePath;
  VOID                                *BufferPtr;
  UINTN                               BlockSize;
  UINTN                               Size;
  EFI_FIRMWARE_VOLUME_BLOCK_PROTOCOL  FwVolBlockInstance;
} SNFI_NAND_FVB_DEVICE;

#define SNFI_NAND_FVB_FROM_THIS(a) \
  CR (a, SNFI_NAND_FVB_DEVICE, FwVolBlockInstance, SNFI_NAND_SIGNATURE)

STATIC struct mtk_snand            *mSnf;
STATIC struct mtk_snand_chip_info  mInfo;
STATIC BOOLEAN                     mNandUsable;
STATIC SNFI_NAND_FVB_DEVICE        mFvb;
STATIC VOID                        *mRamBuffer;
STATIC UINTN                       mRamSize;
STATIC UINT8                       *mScratchPage;
STATIC BOOLEAN                     mDirty;
STATIC BOOLEAN                     mFlushing;
STATIC BOOLEAN                     mCopyBroken[2];
STATIC UINT64                      mCopyBlocks[2 * SNFI_NAND_NVRAM_SPAN];
STATIC UINTN                       mBlocksPerCopy;
STATIC UINTN                       mCopies;
STATIC INTN                        mActiveCopy;
STATIC UINT32                      mSequence;
STATIC UINT32                      mPayloadPages;
STATIC EFI_RESET_SYSTEM            mSavedResetSystem;
STATIC EFI_EVENT                   mTimerEvent;
STATIC EFI_EVENT                   mReadyToBootEvent;
STATIC EFI_EVENT                   mExitBootServicesEvent;
STATIC EFI_EVENT                   mVirtualAddressEvent;

//
// Firmware volume block protocol over the RAM image
//

EFI_STATUS
SnfiNandFlush (
  VOID
  );

STATIC
VOID
SnfiNandHex (
  OUT CHAR8        *Line,
  IN  CONST UINT8  *Data,
  IN  UINTN        Length
  );

/**
 * Show the first bytes of a page: an erased page, a foreign loader and a
 * foreign ECC layout are told apart at a glance.
**/
STATIC
VOID
SnfiNandReportPage (
  IN UINT64        Address,
  IN CONST CHAR8  *Label
  );

/**
 * A page read back differs from the image: show where they differ and what
 * the flash holds in the end of the page and in its spare area, read raw,
 * without ECC. The raw page needs a buffer from the pool: boot services only.
**/
STATIC
VOID
SnfiNandReportMismatch (
  IN UINTN        Page,
  IN UINT64       Address,
  IN CONST UINT8  *Image,
  IN CONST UINT8  *Read
  )
{
  UINTN   First = mInfo.pagesize;
  UINTN   Last  = 0;
  UINTN   Count = 0;
  UINTN   Index;
  UINTN   Shown;
  UINT8   *Raw;
  UINT8   *Oob;
  CHAR8   Line[3 * 32 + 1];
  INTN    Ret;

  for (Index = 0; Index < mInfo.pagesize; Index++) {
    if (Image[Index] != Read[Index]) {
      if (First == mInfo.pagesize) {
        First = Index;
      }

      Last = Index;
      Count++;
    }
  }

  if (First == mInfo.pagesize) {
    return;
  }

  Shown = MIN ((UINTN)32, (UINTN)mInfo.pagesize - First);
  DEBUG ((
    DEBUG_ERROR,
    "SnfiNand: verify: page %u differs at 0x%x..0x%x, %u byte%a\n",
    (UINT32)Page,
    (UINT32)First,
    (UINT32)Last,
    (UINT32)Count,
    (Count == 1) ? "" : "s"
    ));
  SnfiNandHex (Line, Image + First, Shown);
  DEBUG ((DEBUG_ERROR, "SnfiNand:   image 0x%03x: %a\n", (UINT32)First, Line));
  SnfiNandHex (Line, Read + First, Shown);
  DEBUG ((DEBUG_ERROR, "SnfiNand:   read  0x%03x: %a\n", (UINT32)First, Line));
  SnfiNandHex (Line, Image + mInfo.pagesize - 32, 32);
  DEBUG ((DEBUG_ERROR, "SnfiNand:   image tail : %a\n", Line));
  SnfiNandHex (Line, Read + mInfo.pagesize - 32, 32);
  DEBUG ((DEBUG_ERROR, "SnfiNand:   read  tail : %a\n", Line));

  if (EfiAtRuntime ()) {
    return;
  }

  Raw = AllocatePool (mInfo.pagesize + mInfo.sparesize);
  if (Raw == NULL) {
    return;
  }

  Oob = Raw + mInfo.pagesize;
  Ret = mtk_snand_read_page (mSnf, Address, Raw, Oob, true);
  DEBUG ((DEBUG_ERROR, "SnfiNand:   raw page at 0x%lx: %d\n", Address, (INT32)Ret));
  SnfiNandHex (Line, Raw + mInfo.pagesize - 32, 32);
  DEBUG ((DEBUG_ERROR, "SnfiNand:   raw data end : %a\n", Line));
  SnfiNandHex (Line, Oob, 32);
  DEBUG ((DEBUG_ERROR, "SnfiNand:   raw OOB 0-31 : %a\n", Line));
  SnfiNandHex (Line, Oob + 32, 32);
  DEBUG ((DEBUG_ERROR, "SnfiNand:   raw OOB 32-63: %a\n", Line));
  FreePool (Raw);
}


/**
 * Attributes of the image: readable and writable.
**/
STATIC
EFI_STATUS
EFIAPI
FvbGetAttributes (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK2_PROTOCOL  *This,
  OUT EFI_FVB_ATTRIBUTES_2                      *Attributes
  )
{
  *Attributes = EFI_FVB2_READ_ENABLED_CAP | EFI_FVB2_READ_STATUS |
                EFI_FVB2_WRITE_ENABLED_CAP | EFI_FVB2_WRITE_STATUS |
                EFI_FVB2_MEMORY_MAPPED;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
FvbSetAttributes (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK2_PROTOCOL  *This,
  IN OUT EFI_FVB_ATTRIBUTES_2                   *Attributes
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
FvbGetPhysicalAddress (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK2_PROTOCOL  *This,
  OUT EFI_PHYSICAL_ADDRESS                      *Address
  )
{
  *Address = (EFI_PHYSICAL_ADDRESS)(UINTN)mRamBuffer;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
FvbGetBlockSize (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK2_PROTOCOL  *This,
  IN EFI_LBA                                   Lba,
  OUT UINTN                                    *BlockSize,
  OUT UINTN                                    *NumberOfBlocks
  )
{
  if (Lba >= mRamSize / SNFI_NAND_FVB_BLOCK_SIZE) {
    return EFI_INVALID_PARAMETER;
  }

  *BlockSize     = SNFI_NAND_FVB_BLOCK_SIZE;
  *NumberOfBlocks = mRamSize / SNFI_NAND_FVB_BLOCK_SIZE;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
FvbRead (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK2_PROTOCOL  *This,
  IN EFI_LBA                                   Lba,
  IN UINTN                                     Offset,
  IN OUT UINTN                                 *NumBytes,
  OUT UINT8                                    *Buffer
  )
{
  UINT8  *Data;

  if ((Lba >= mRamSize / SNFI_NAND_FVB_BLOCK_SIZE) ||
      (Offset > SNFI_NAND_FVB_BLOCK_SIZE))
  {
    return EFI_INVALID_PARAMETER;
  }

  if (*NumBytes > SNFI_NAND_FVB_BLOCK_SIZE - Offset) {
    *NumBytes = SNFI_NAND_FVB_BLOCK_SIZE - Offset;
  }

  Data = (UINT8 *)mRamBuffer + (UINTN)Lba * SNFI_NAND_FVB_BLOCK_SIZE + Offset;
  CopyMem (Buffer, Data, *NumBytes);
  return EFI_SUCCESS;
}

/**
 * A write, an erase or a flush is pending: the image in RAM is newer than
 * the one in the flash.
**/
STATIC
VOID
FvbChanged (
  VOID
  )
{
  EFI_STATUS  Status;

  mDirty = TRUE;

  // At runtime no event will come to flush, and the OS may power off: write
  // at once. While boot services run the events below do it.
  if (EfiAtRuntime ()) {
    Status = SnfiNandFlush ();
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "SnfiNand: flush at runtime failed: %r\n", Status));
    }
  }
}

STATIC
EFI_STATUS
EFIAPI
FvbWrite (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK2_PROTOCOL  *This,
  IN EFI_LBA                                   Lba,
  IN UINTN                                     Offset,
  IN OUT UINTN                                 *NumBytes,
  IN UINT8                                     *Buffer
  )
{
  UINT8       *Data;
  EFI_STATUS  Status;

  if ((Lba >= mRamSize / SNFI_NAND_FVB_BLOCK_SIZE) ||
      (Offset > SNFI_NAND_FVB_BLOCK_SIZE))
  {
    return EFI_INVALID_PARAMETER;
  }

  Status = EFI_SUCCESS;
  if (*NumBytes > SNFI_NAND_FVB_BLOCK_SIZE - Offset) {
    *NumBytes = SNFI_NAND_FVB_BLOCK_SIZE - Offset;
    Status    = EFI_BAD_BUFFER_SIZE;
  }

  Data = (UINT8 *)mRamBuffer + (UINTN)Lba * SNFI_NAND_FVB_BLOCK_SIZE + Offset;
  CopyMem (Data, Buffer, *NumBytes);
  FvbChanged ();
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
FvbEraseBlocks (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK2_PROTOCOL  *This,
  ...
  )
{
  VA_LIST  Args;
  EFI_LBA  StartingLba;
  UINTN    NumOfLba;
  UINT8    *ErasePtr;

  VA_START (Args, This);
  do {
    StartingLba = VA_ARG (Args, EFI_LBA);
    if (StartingLba == EFI_LBA_LIST_TERMINATOR) {
      break;
    }

    NumOfLba = VA_ARG (Args, UINTN);
    if ((StartingLba > mRamSize / SNFI_NAND_FVB_BLOCK_SIZE) ||
        (NumOfLba > mRamSize / SNFI_NAND_FVB_BLOCK_SIZE - StartingLba))
    {
      VA_END (Args);
      return EFI_INVALID_PARAMETER;
    }
  } while (TRUE);

  VA_END (Args);
  VA_START (Args, This);
  do {
    StartingLba = VA_ARG (Args, EFI_LBA);
    if (StartingLba == EFI_LBA_LIST_TERMINATOR) {
      break;
    }

    NumOfLba = VA_ARG (Args, UINTN);
    ErasePtr = (UINT8 *)mRamBuffer + (UINTN)StartingLba * SNFI_NAND_FVB_BLOCK_SIZE;
    SetMem (ErasePtr, NumOfLba * SNFI_NAND_FVB_BLOCK_SIZE, ERASED_UINT8);
  } while (TRUE);

  VA_END (Args);
  FvbChanged ();
  return EFI_SUCCESS;
}

STATIC SNFI_NAND_FVB_DEVICE  mFvbTemplate = {
  SNFI_NAND_SIGNATURE,
  {
    // MemMapDevPath
    {
      {
        HARDWARE_DEVICE_PATH,
        HW_MEMMAP_DP,
        {
          (UINT8)sizeof (MEMMAP_DEVICE_PATH),
          0
        }
      },
      EfiMemoryMappedIO,
      0,
      0,
    },
    // EndDevPath
    {
      END_DEVICE_PATH_TYPE,
      END_ENTIRE_DEVICE_PATH_SUBTYPE,
      {
        (UINT8)sizeof (EFI_DEVICE_PATH_PROTOCOL),
        0
      }
    }
  },
  NULL,                           // BufferPtr
  SNFI_NAND_FVB_BLOCK_SIZE,
  0,                              // Size
  {
    FvbGetAttributes,
    FvbSetAttributes,
    FvbGetPhysicalAddress,
    FvbGetBlockSize,
    FvbRead,
    FvbWrite,
    FvbEraseBlocks,
    NULL
  }
};

//
// Image contents: firmware volume header and variable store header
//

STATIC
EFI_STATUS
ValidateFvHeader (
  IN EFI_FIRMWARE_VOLUME_HEADER  *FvHdr
  )
{
  if ((FvHdr->Signature != EFI_FVH_SIGNATURE) ||
      (FvHdr->Revision != EFI_FVH_REVISION) ||
      (FvHdr->FvLength != mRamSize) ||
      (FvHdr->HeaderLength != OFFSET_OF (SNFI_NAND_FV_TEMPLATE, VarHdr)) ||
      (CalculateSum16 ((UINT16 *)FvHdr, FvHdr->HeaderLength) != 0))
  {
    return EFI_NOT_FOUND;
  }

  return EFI_SUCCESS;
}

/**
 * A formatted, empty variable store, as the variable driver expects it at
 * PcdFlashNvStorageVariableBase64. The FTW working space is left erased: the
 * FTW driver recognises that and initialises it itself.
**/
STATIC
VOID
InitializeImage (
  IN VOID  *Ptr
  )
{
  STATIC SNFI_NAND_FV_TEMPLATE  Template = {
    {   // EFI_FIRMWARE_VOLUME_HEADER
      { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },     // ZeroVector
      EFI_SYSTEM_NV_DATA_FV_GUID,                            // FileSystemGuid
      0,                                                     // FvLength
      EFI_FVH_SIGNATURE,                                     // Signature
      0x4feff,                                               // Attributes
      0,                                                     // HeaderLength
      0,                                                     // Checksum
      0,                                                     // ExtHeaderOffset
      { 0 },                                                 // Reserved
      EFI_FVH_REVISION,                                      // Revision
      {
        { 0, SNFI_NAND_FVB_BLOCK_SIZE }                      // BlockMap[1]
      }
    },
    { 0, 0 },                                                // EndBlockMap
    {   // VARIABLE_STORE_HEADER
      EFI_AUTHENTICATED_VARIABLE_GUID,                       // Signature
      0,                                                     // Size
      VARIABLE_STORE_FORMATTED,                              // Format
      VARIABLE_STORE_HEALTHY,                                // State
      0,                                                     // Reserved
      0                                                      // Reserved1
    }
  };

  EFI_FIRMWARE_VOLUME_HEADER  *Fv;

  CopyMem (Ptr, &Template, sizeof (Template));

  Fv               = (EFI_FIRMWARE_VOLUME_HEADER *)Ptr;
  Fv->FvLength     = mRamSize;
  Fv->HeaderLength = OFFSET_OF (SNFI_NAND_FV_TEMPLATE, VarHdr);
  Fv->BlockMap[0].NumBlocks = mRamSize / SNFI_NAND_FVB_BLOCK_SIZE;
  Fv->Checksum      = CalculateCheckSum16 (Ptr, Fv->HeaderLength);
  // The variable store starts right after the FV header and fills the rest of
  // the variable size
  ((VARIABLE_STORE_HEADER *)((UINT8 *)Ptr + Fv->HeaderLength))->Size =
    FixedPcdGet32 (PcdFlashNvStorageVariableSize) - Fv->HeaderLength;
}

//
// NAND side: copies, header, load and flush
//

/**
 * Address of a page of a copy: the copy's blocks are its good blocks in
 * order, as byte offsets; page 0 of a copy carries the header, the pages of
 * a copy run over its blocks.
**/
STATIC
UINT64
NvramPageAddress (
  IN UINTN  Copy,
  IN UINTN  Page
  )
{
  UINTN  PagesPerBlock = mInfo.blocksize / mInfo.pagesize;
  // mCopyBlocks holds byte offsets, which is what mtk_snand_* take
  UINT64  BlockOffset = mCopyBlocks[Copy * mBlocksPerCopy + Page / PagesPerBlock];

  return BlockOffset + (Page % PagesPerBlock) * (UINT64)mInfo.pagesize;
}

/**
 * Read the header of a copy. The caller checks Magic and HeaderCrc.
**/
STATIC
EFI_STATUS
NvramReadHeader (
  IN  UINTN             Copy,
  OUT SNFI_NAND_HEADER  *Header
  )
{
  if (mtk_snand_read_page (mSnf, NvramPageAddress (Copy, 0), mScratchPage, NULL, false) != 0) {
    return EFI_DEVICE_ERROR;
  }

  CopyMem (Header, mScratchPage, sizeof (*Header));
  if ((Header->Magic != SNFI_NAND_HDR_MAGIC) ||
      (Header->Version != SNFI_NAND_HDR_VERSION) ||
      (Header->PayloadSize != mRamSize) ||
      (Header->HeaderCrc != CalculateCrc32 (Header, OFFSET_OF (SNFI_NAND_HEADER, HeaderCrc))))
  {
    return EFI_NOT_FOUND;
  }

  return EFI_SUCCESS;
}

/**
 * Read the image of a copy into the RAM buffer and check its CRC.
**/
STATIC
EFI_STATUS
NvramReadPayload (
  IN UINTN  Copy
  )
{
  UINTN  Page;
  UINTN  Offset;
  UINTN  Length;

  for (Page = 1; Page <= mPayloadPages; Page++) {
    Offset = (Page - 1) * mInfo.pagesize;
    Length = MIN ((UINTN)mInfo.pagesize, mRamSize - Offset);
    if (Length == (UINTN)mInfo.pagesize) {
      if (mtk_snand_read_page (mSnf, NvramPageAddress (Copy, Page), (UINT8 *)mRamBuffer + Offset, NULL, false) != 0) {
        return EFI_DEVICE_ERROR;
      }
    } else {
      // Last page of the image is short: read the whole page into scratch
      if (mtk_snand_read_page (mSnf, NvramPageAddress (Copy, Page), mScratchPage, NULL, false) != 0) {
        return EFI_DEVICE_ERROR;
      }

      CopyMem ((UINT8 *)mRamBuffer + Offset, mScratchPage, Length);
    }
  }

  return EFI_SUCCESS;
}

/**
 * Load the newest valid copy. Without one, a new empty image is created and
 * marked dirty so that the first flush writes it.
**/
STATIC
EFI_STATUS
NvramLoad (
  VOID
  )
{
  SNFI_NAND_HEADER  Header;
  SNFI_NAND_HEADER  Best;
  EFI_STATUS        Status;
  INTN              Copy;

  mActiveCopy = -1;
  mSequence   = 0;
  Best.Magic  = 0;

  for (Copy = 0; Copy < (INTN)mCopies; Copy++) {
    Status = NvramReadHeader ((UINTN)Copy, &Header);
    if (EFI_ERROR (Status)) {
      if (Status == EFI_DEVICE_ERROR) {
        CHAR8  Label[24];

        AsciiSPrint (Label, sizeof (Label), "copy %u header", (UINT32)Copy);
        DEBUG ((DEBUG_WARN, "SnfiNand: %a unreadable\n", Label));
        // Who else writes here (a vendor loader, an OS) is seen in the raw page
        SnfiNandReportPage (NvramPageAddress ((UINTN)Copy, 0), Label);
      } else {
        DEBUG ((DEBUG_INFO, "SnfiNand: copy %u is empty or not ours\n", (UINT32)Copy));
      }

      continue;
    }

    if ((Best.Magic == SNFI_NAND_HDR_MAGIC) && (Header.Sequence <= Best.Sequence)) {
      continue;
    }

    if (EFI_ERROR (NvramReadPayload ((UINTN)Copy))) {
      DEBUG ((DEBUG_WARN, "SnfiNand: copy %u payload unreadable\n", (UINT32)Copy));
      continue;
    }

    if (CalculateCrc32 (mRamBuffer, mRamSize) != Header.PayloadCrc) {
      DEBUG ((DEBUG_WARN, "SnfiNand: copy %u: CRC mismatch\n", (UINT32)Copy));
      continue;
    }

    Best        = Header;
    mActiveCopy = Copy;
  }

  if (mActiveCopy >= 0) {
    mSequence = Best.Sequence;
    mDirty    = FALSE;
    if (ValidateFvHeader ((EFI_FIRMWARE_VOLUME_HEADER *)mRamBuffer) != EFI_SUCCESS) {
      DEBUG ((DEBUG_WARN, "SnfiNand: stored image has no valid FV header, starting anew\n"));
      goto NewImage;
    }

    DEBUG ((DEBUG_INFO, "SnfiNand: image loaded from copy %u, sequence %u\n", (UINT32)mActiveCopy, mSequence));
    return EFI_SUCCESS;
  }

NewImage:
  SetMem (mRamBuffer, mRamSize, ERASED_UINT8);
  InitializeImage (mRamBuffer);
  mActiveCopy = -1;
  mSequence   = 0;
  mDirty      = TRUE;
  DEBUG ((DEBUG_INFO, "SnfiNand: no valid image in the flash, a new one is created\n"));
  return EFI_NOT_FOUND;
}

/**
 * Write the RAM image into a copy: erase its blocks, write the pages, read
 * them back, and only then the header page, which makes the copy valid.
**/
STATIC
EFI_STATUS
NvramWriteCopy (
  IN UINTN  Target
  )
{
  SNFI_NAND_HEADER  *Header;
  UINTN             Page;
  UINTN             Index;
  UINTN             Offset;
  UINTN             Length;
  INTN              Ret;

  for (Index = 0; Index < mBlocksPerCopy; Index++) {
    Ret = mtk_snand_erase_block (mSnf, mCopyBlocks[Target * mBlocksPerCopy + Index]);
    if (Ret != 0) {
      DEBUG ((
        DEBUG_ERROR,
        "SnfiNand: erase failed, copy %u block %u (0x%lx): %d\n",
        (UINT32)Target,
        (UINT32)Index,
        mCopyBlocks[Target * mBlocksPerCopy + Index],
        (INT32)Ret
        ));
      return EFI_DEVICE_ERROR;
    }
  }

  for (Page = 1; Page <= mPayloadPages; Page++) {
    Offset = (Page - 1) * mInfo.pagesize;
    Length = MIN ((UINTN)mInfo.pagesize, mRamSize - Offset);
    if (Length == (UINTN)mInfo.pagesize) {
      Ret = mtk_snand_write_page (mSnf, NvramPageAddress (Target, Page), (UINT8 *)mRamBuffer + Offset, NULL, false);
    } else {
      SetMem (mScratchPage, mInfo.pagesize, ERASED_UINT8);
      CopyMem (mScratchPage, (UINT8 *)mRamBuffer + Offset, Length);
      Ret = mtk_snand_write_page (mSnf, NvramPageAddress (Target, Page), mScratchPage, NULL, false);
    }

    if (Ret != 0) {
      DEBUG ((
        DEBUG_ERROR,
        "SnfiNand: write failed, copy %u page %u (0x%lx): %d\n",
        (UINT32)Target,
        (UINT32)Page,
        NvramPageAddress (Target, Page),
        (INT32)Ret
        ));
      return EFI_DEVICE_ERROR;
    }
  }

  //
  // Read the pages back. The program command only tells that the flash
  // accepted the page; the read proves that the pages decode and carry
  // the image. A copy that fails here never gets its header.
  //
  for (Page = 1; Page <= mPayloadPages; Page++) {
    Ret = mtk_snand_read_page (mSnf, NvramPageAddress (Target, Page), mScratchPage, NULL, false);
    if (Ret == 0) {
      Offset = (Page - 1) * mInfo.pagesize;
      Length = MIN ((UINTN)mInfo.pagesize, mRamSize - Offset);
      if (CompareMem (mScratchPage, (UINT8 *)mRamBuffer + Offset, Length) == 0) {
        continue;
      }
    }

    DEBUG ((
      DEBUG_ERROR,
      "SnfiNand: verify failed, copy %u page %u (0x%lx): %d\n",
      (UINT32)Target,
      (UINT32)Page,
      NvramPageAddress (Target, Page),
      (INT32)Ret
      ));
    if (Ret == 0) {
      Offset = (Page - 1) * mInfo.pagesize;
      SnfiNandReportMismatch (Page, NvramPageAddress (Target, Page), (UINT8 *)mRamBuffer + Offset, mScratchPage);
    }

    return EFI_DEVICE_ERROR;
  }

  SetMem (mScratchPage, mInfo.pagesize, ERASED_UINT8);
  Header                = (SNFI_NAND_HEADER *)mScratchPage;
  Header->Magic         = SNFI_NAND_HDR_MAGIC;
  Header->Version       = SNFI_NAND_HDR_VERSION;
  Header->Sequence      = mSequence + 1;
  Header->PayloadSize   = (UINT32)mRamSize;
  Header->PayloadCrc    = (UINT32)CalculateCrc32 (mRamBuffer, mRamSize);
  Header->HeaderCrc     = (UINT32)CalculateCrc32 (Header, OFFSET_OF (SNFI_NAND_HEADER, HeaderCrc));
  Ret = mtk_snand_write_page (mSnf, NvramPageAddress (Target, 0), mScratchPage, NULL, false);
  if (Ret != 0) {
    DEBUG ((DEBUG_ERROR, "SnfiNand: write failed, copy %u header (0x%lx): %d\n", (UINT32)Target, NvramPageAddress (Target, 0), (INT32)Ret));
    return EFI_DEVICE_ERROR;
  }

  return EFI_SUCCESS;
}

/**
 * Mirror the RAM image into the flash. The inactive copy goes first, so
 * the active one stays complete while the image is being written. A copy
 * that does not take the image (erase, program or read back failed) is
 * left alone until the next boot and the other one is used.
**/
EFI_STATUS
SnfiNandFlush (
  VOID
  )
{
  EFI_STATUS  Status;
  INTN        First;
  INTN        Target;
  UINTN       Index;

  if (!mNandUsable || !mDirty || mFlushing) {
    return EFI_SUCCESS;
  }

  mFlushing = TRUE;
  Status    = EFI_DEVICE_ERROR;

  First = (mActiveCopy < 0) ? 0 : (mActiveCopy ^ 1);
  for (Index = 0; Index < 2; Index++) {
    Target = (Index == 0) ? First : (First ^ 1);
    if ((Target >= (INTN)mCopies) || mCopyBroken[Target]) {
      continue;
    }

    if (EFI_ERROR (NvramWriteCopy ((UINTN)Target))) {
      DEBUG ((DEBUG_ERROR, "SnfiNand: copy %u does not take the image, it is not used until reboot\n", (UINT32)Target));
      mCopyBroken[Target] = TRUE;
      continue;
    }

    mActiveCopy = Target;
    mSequence++;
    mDirty   = FALSE;
    Status   = EFI_SUCCESS;
    DEBUG ((DEBUG_INFO, "SnfiNand: image written to copy %u, sequence %u\n", (UINT32)Target, mSequence));
    break;
  }

  mFlushing = FALSE;
  return Status;
}

/**
  Collect the good blocks of the region: the first mBlocksPerCopy ones form
  copy A, the next ones copy B.
**/
STATIC
VOID
NvramMapBlocks (
  VOID
  )
{
  UINT64  Offset;
  UINTN   PagesPerBlock = mInfo.blocksize / mInfo.pagesize;
  UINTN   Good          = 0;
  INTN    Ret;

  mPayloadPages  = (UINT32)((mRamSize + mInfo.pagesize - 1) / mInfo.pagesize);
  mBlocksPerCopy = (mPayloadPages + PagesPerBlock) / PagesPerBlock;

  for (Offset = SNFI_NAND_NVRAM_BASE;
       Offset < SNFI_NAND_NVRAM_BASE + SNFI_NAND_NVRAM_SPAN * (UINT64)mInfo.blocksize;
       Offset += mInfo.blocksize)
  {
    Ret = mtk_snand_block_isbad (mSnf, Offset);
    if (Ret < 0) {
      DEBUG ((DEBUG_WARN, "SnfiNand: bad block check failed at 0x%lx\n", Offset));
      break;
    }

    if (Ret == 0) {
      mCopyBlocks[Good++] = Offset;
      if (Good == 2 * mBlocksPerCopy) {
        break;
      }
    }
  }

  mCopies = Good / mBlocksPerCopy;
  DEBUG ((
    DEBUG_INFO,
    "SnfiNand: NVRAM at 0x%lx: image %u KiB = %u pages, %u block(s) per copy, %u cop%a\n",
    SNFI_NAND_NVRAM_BASE,
    (UINT32)(mRamSize >> 10),
    mPayloadPages,
    (UINT32)mBlocksPerCopy,
    (UINT32)mCopies,
    (mCopies == 1) ? "y" : "ies"
    ));
}

//
// Diagnostics
//

/** Hex dump of up to 32 bytes into a 65 character line (NUL terminated). **/
STATIC
VOID
SnfiNandHex (
  OUT CHAR8        *Line,
  IN  CONST UINT8  *Data,
  IN  UINTN        Length
  )
{
  UINTN  Index;

  for (Index = 0; (Index < 32) && (Index < Length); Index++) {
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
 * Show the first bytes of a page: an erased page, a vendor loader and a
 * foreign ECC layout are told apart at a glance.
**/
STATIC
VOID
SnfiNandReportPage (
  IN UINT64        Address,
  IN CONST CHAR8  *Label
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
  Ret = mtk_snand_read_page (mSnf, Address, Page, NULL, false);
  if (Ret == 0) {
    SnfiNandHex (Line, Page, 16);
    Blank = SnfiNandAllFF (Page, 16);
    DEBUG ((DEBUG_INFO, "SnfiNand: %a: %a%a\n", Label, Line, Blank ? " (blank)" : ""));
    goto Done;
  }

  // Not decodable with our ECC layout. The raw content shows whether the
  // page carries data written in another layout (on-die ECC, other sector
  // size) or the read itself is broken (nothing readable at all).
  SetMem (Page, mInfo.pagesize, 0xFF);
  SetMem (Oob, mInfo.sparesize, 0xFF);
  Ret = mtk_snand_read_page (mSnf, Address, Page, Oob, true);
  SnfiNandHex (Line, Page, 16);
  SnfiNandHex (Line2, Oob, 16);
  Blank = SnfiNandAllFF (Page, 16) && SnfiNandAllFF (Oob, 16);
  DEBUG ((
    DEBUG_INFO,
    "SnfiNand: %a: ECC decode failed; raw data %a, raw OOB %a%a\n",
    Label,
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

/**
 * Count the bad blocks of the chip and list the first ones. The marker is
 * read from the first page of every block, so the scan costs one page read
 * per block (about half a second for a 128 MiB chip).
**/
STATIC
VOID
SnfiNandBadBlockScan (
  VOID
  )
{
  UINT64   Offset;
  UINT64   BadCount    = 0;
  UINT64   BadOffsets[SNFI_NAND_MAX_REPORTED_BAD];
  INTN     Ret;
  UINTN    Index;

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

  for (Index = 0; Index < BadCount && Index < SNFI_NAND_MAX_REPORTED_BAD; Index++) {
    DEBUG ((DEBUG_INFO, "SnfiNand: bad block %u at 0x%lx\n", (UINT32)(Index + 1), BadOffsets[Index]));
  }

  DEBUG ((
    DEBUG_INFO,
    "SnfiNand: bad blocks: %u of %u%a\n",
    (UINT32)BadCount,
    (UINT32)(mInfo.chipsize / mInfo.blocksize),
    (BadCount > SNFI_NAND_MAX_REPORTED_BAD) ? " (first 8 listed)" : ""
    ));
}

//
// Events
//

STATIC
VOID
EFIAPI
SnfiNandTimer (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  SnfiNandFlush ();
}

STATIC
VOID
EFIAPI
SnfiNandExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  SnfiNandFlush ();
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

  SnfiNandFlush ();
  SnfiNandBadBlockScan ();
}

STATIC
VOID
EFIAPI
SnfiNandVirtualAddressChange (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EfiConvertPointer (0x0, &mRamBuffer);
  EfiConvertPointer (0x0, &mFvb.BufferPtr);
  EfiConvertPointer (0x0, (VOID **)&mScratchPage);
  EfiConvertPointer (0x0, (VOID **)&mSavedResetSystem);
  // The methods were copied into the device at start: they are not in the
  // relocations of the image, so the OS calling the block protocol at
  // runtime needs them converted here
  EfiConvertPointer (0x0, (VOID **)&mFvb.FwVolBlockInstance.GetAttributes);
  EfiConvertPointer (0x0, (VOID **)&mFvb.FwVolBlockInstance.SetAttributes);
  EfiConvertPointer (0x0, (VOID **)&mFvb.FwVolBlockInstance.GetPhysicalAddress);
  EfiConvertPointer (0x0, (VOID **)&mFvb.FwVolBlockInstance.GetBlockSize);
  EfiConvertPointer (0x0, (VOID **)&mFvb.FwVolBlockInstance.Read);
  EfiConvertPointer (0x0, (VOID **)&mFvb.FwVolBlockInstance.Write);
  EfiConvertPointer (0x0, (VOID **)&mFvb.FwVolBlockInstance.EraseBlocks);
  Mt7988SnfiConvertPointers (&mSnf);
}

/**
 * ResetSystem hook: the image is written before every reset, cold or warm,
 * boot time or runtime, so a reset from the shell or the OS never loses the
 * last variable update.
**/
STATIC
VOID
EFIAPI
SnfiNandResetSystem (
  IN EFI_RESET_TYPE  ResetType,
  IN EFI_STATUS      ResetStatus,
  IN UINTN           DataSize,
  IN VOID            *ResetData OPTIONAL
  )
{
  EFI_TPL  Tpl = TPL_APPLICATION;

  // The caller may run at TPL_APPLICATION: while the image is being
  // written, nothing may change it
  if (!EfiAtRuntime ()) {
    Tpl = gBS->RaiseTPL (TPL_CALLBACK);
  }

  SnfiNandFlush ();

  if (!EfiAtRuntime ()) {
    gBS->RestoreTPL (Tpl);
  }

  mSavedResetSystem (ResetType, ResetStatus, DataSize, ResetData);
}

STATIC
EFI_STATUS
EFIAPI
SnfiFlashGetInfo (
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  OUT  MT7988_SNFI_FLASH_INFO      *Info
  )
{
  if ((mSnf == NULL) || (Info == NULL)) {
    return EFI_UNSUPPORTED;
  }

  Info->PageSize   = mInfo.pagesize;
  Info->OobSize    = mInfo.sparesize;
  Info->BlockSize  = mInfo.blocksize;
  Info->ChipSize   = mInfo.chipsize;
  Info->BlockCount = (UINT32)(mInfo.chipsize / mInfo.blocksize);
  AsciiStrCpyS (Info->Model, sizeof (Info->Model), mInfo.model);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SnfiFlashReadPage (
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset,
  OUT  VOID                        *Data,
  OUT  VOID                        *Oob,
  IN   BOOLEAN                     Raw
  )
{
  EFI_STATUS  Status;
  EFI_TPL     OldTpl;
  INTN        Ret;

  if ((mSnf == NULL) || EfiAtRuntime ()) {
    return EFI_UNSUPPORTED;
  }

  if ((Data == NULL) || ((Offset % mInfo.pagesize) != 0)) {
    return EFI_INVALID_PARAMETER;
  }

  OldTpl = gBS->RaiseTPL (TPL_NOTIFY);
  Ret    = mtk_snand_read_page (mSnf, Offset, Data, Oob, Raw);
  gBS->RestoreTPL (OldTpl);

  Status = (Ret < 0) ? EFI_DEVICE_ERROR : EFI_SUCCESS;
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
SnfiFlashWritePage (
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset,
  IN   CONST VOID                  *Data,
  IN   CONST VOID                  *Oob,
  IN   BOOLEAN                     Raw
  )
{
  EFI_STATUS  Status;
  EFI_TPL     OldTpl;
  INTN        Ret;

  if ((mSnf == NULL) || EfiAtRuntime ()) {
    return EFI_UNSUPPORTED;
  }

  if ((Data == NULL) || ((Offset % mInfo.pagesize) != 0)) {
    return EFI_INVALID_PARAMETER;
  }

  OldTpl = gBS->RaiseTPL (TPL_NOTIFY);
  Ret    = mtk_snand_write_page (mSnf, Offset, Data, Oob, Raw);
  gBS->RestoreTPL (OldTpl);

  Status = (Ret < 0) ? EFI_DEVICE_ERROR : EFI_SUCCESS;
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
SnfiFlashEraseBlock (
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset
  )
{
  EFI_STATUS  Status;
  EFI_TPL     OldTpl;
  INTN        Ret;

  if ((mSnf == NULL) || EfiAtRuntime ()) {
    return EFI_UNSUPPORTED;
  }

  if ((Offset % mInfo.blocksize) != 0) {
    return EFI_INVALID_PARAMETER;
  }

  OldTpl = gBS->RaiseTPL (TPL_NOTIFY);
  Ret    = mtk_snand_erase_block (mSnf, Offset);
  gBS->RestoreTPL (OldTpl);

  Status = (Ret < 0) ? EFI_DEVICE_ERROR : EFI_SUCCESS;
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
SnfiFlashIsBlockBad (
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset,
  OUT  BOOLEAN                     *Bad
  )
{
  EFI_STATUS  Status;
  EFI_TPL     OldTpl;
  INTN        Ret;

  if ((mSnf == NULL) || EfiAtRuntime ()) {
    return EFI_UNSUPPORTED;
  }

  if ((Bad == NULL) || ((Offset % mInfo.blocksize) != 0)) {
    return EFI_INVALID_PARAMETER;
  }

  OldTpl = gBS->RaiseTPL (TPL_NOTIFY);
  Ret    = mtk_snand_block_isbad (mSnf, Offset);
  gBS->RestoreTPL (OldTpl);

  if (Ret < 0) {
    return EFI_DEVICE_ERROR;
  }

  *Bad   = (Ret > 0);
  Status = EFI_SUCCESS;
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
SnfiFlashMarkBlockBad (
  IN   MT7988_SNFI_FLASH_PROTOCOL  *This,
  IN   UINT64                      Offset
  )
{
  EFI_STATUS  Status;
  EFI_TPL     OldTpl;
  INTN        Ret;

  if ((mSnf == NULL) || EfiAtRuntime ()) {
    return EFI_UNSUPPORTED;
  }

  if ((Offset % mInfo.blocksize) != 0) {
    return EFI_INVALID_PARAMETER;
  }

  OldTpl = gBS->RaiseTPL (TPL_NOTIFY);
  Ret    = mtk_snand_block_markbad (mSnf, Offset);
  gBS->RestoreTPL (OldTpl);

  Status = (Ret < 0) ? EFI_DEVICE_ERROR : EFI_SUCCESS;
  return Status;
}

STATIC MT7988_SNFI_FLASH_PROTOCOL  mSnfiFlash = {
  SnfiFlashGetInfo,
  SnfiFlashReadPage,
  SnfiFlashWritePage,
  SnfiFlashEraseBlock,
  SnfiFlashIsBlockBad,
  SnfiFlashMarkBlockBad,
};

EFI_STATUS
EFIAPI
SnfiNandDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS     Status;
  EFI_HANDLE     Handle;
  RETURN_STATUS  PcdStatus;

  mRamSize = FixedPcdGet32 (PcdFlashNvStorageVariableSize) +
             FixedPcdGet32 (PcdFlashNvStorageFtwWorkingSize) +
             FixedPcdGet32 (PcdFlashNvStorageFtwSpareSize);
  if ((mRamSize % SNFI_NAND_FVB_BLOCK_SIZE) != 0) {
    DEBUG ((DEBUG_ERROR, "SnfiNand: NV sizes are not a multiple of the block size\n"));
    return EFI_INVALID_PARAMETER;
  }

  Status = Mt7988SnfiInit (&mSnf);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "SnfiNand: no SPI NAND flash behind the SNFI controller (%r), variables stay in RAM\n", Status));
  } else {
    Status = Mt7988SnfiGetChipInfo (mSnf, &mInfo);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_WARN, "SnfiNand: chip info unavailable (%r), variables stay in RAM\n", Status));
      Mt7988SnfiFree (mSnf);
      mSnf = NULL;
    }
  }

  mRamBuffer = AllocateRuntimePages (EFI_SIZE_TO_PAGES (mRamSize));
  ASSERT (mRamBuffer != NULL);

  if (mSnf != NULL) {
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

    SnfiNandReportPage (0, "offset 0");

    mScratchPage = AllocateRuntimePool (mInfo.pagesize);
    ASSERT (mScratchPage != NULL);

    NvramMapBlocks ();
    if (mCopies == 0) {
      DEBUG ((DEBUG_ERROR, "SnfiNand: not enough good blocks for the NVRAM, variables stay in RAM\n"));
      mNandUsable = FALSE;
    } else {
      mNandUsable = TRUE;
      NvramLoad ();
    }
  } else {
    SetMem (mRamBuffer, mRamSize, ERASED_UINT8);
    InitializeImage (mRamBuffer);
  }

  PcdStatus = PcdSet64S (PcdFlashNvStorageVariableBase64, (UINTN)mRamBuffer);
  ASSERT_RETURN_ERROR (PcdStatus);
  PcdStatus = PcdSet64S (
                PcdFlashNvStorageFtwWorkingBase64,
                (UINTN)mRamBuffer + FixedPcdGet32 (PcdFlashNvStorageVariableSize)
                );
  ASSERT_RETURN_ERROR (PcdStatus);
  PcdStatus = PcdSet64S (
                PcdFlashNvStorageFtwSpareBase64,
                (UINTN)mRamBuffer + FixedPcdGet32 (PcdFlashNvStorageVariableSize) +
                FixedPcdGet32 (PcdFlashNvStorageFtwWorkingSize)
                );
  ASSERT_RETURN_ERROR (PcdStatus);

  CopyMem (&mFvb, &mFvbTemplate, sizeof (mFvb));
  mFvb.BufferPtr                         = mRamBuffer;
  mFvb.Size                              = mRamSize;
  mFvb.DevicePath.MemMapDevPath.StartingAddress = (EFI_PHYSICAL_ADDRESS)(UINTN)mRamBuffer;
  mFvb.DevicePath.MemMapDevPath.EndingAddress    = (EFI_PHYSICAL_ADDRESS)(UINTN)mRamBuffer + mRamSize - 1;

  Handle = 0;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gEfiFirmwareVolumeBlock2ProtocolGuid,
                  &mFvb.FwVolBlockInstance,
                  &gEfiDevicePathProtocolGuid,
                  &mFvb.DevicePath,
                  NULL
                  );
  ASSERT_EFI_ERROR (Status);

  if (mSnf != NULL) {
    Status = gBS->InstallMultipleProtocolInterfaces (
                    &Handle,
                    &gMt7988SnfiFlashProtocolGuid,
                    &mSnfiFlash,
                    NULL
                    );
    ASSERT_EFI_ERROR (Status);
  }

  mSavedResetSystem  = gRT->ResetSystem;
  gRT->ResetSystem   = SnfiNandResetSystem;

  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, SnfiNandTimer, NULL, &mTimerEvent);
  if (!EFI_ERROR (Status)) {
    gBS->SetTimer (mTimerEvent, TimerPeriodic, SNFI_NAND_FLUSH_PERIOD);
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  SnfiNandExitBootServices,
                  NULL,
                  &gEfiEventExitBootServicesGuid,
                  &mExitBootServicesEvent
                  );
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  SnfiNandReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &mReadyToBootEvent
                  );
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_NOTIFY,
                  SnfiNandVirtualAddressChange,
                  NULL,
                  &gEfiEventVirtualAddressChangeGuid,
                  &mVirtualAddressEvent
                  );
  return EFI_SUCCESS;
}
