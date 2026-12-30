/** @file
  The nandupdate shell command: the firmware from the SD card into the SPI NAND.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/ShellLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/Mt7988SnfiFlash.h>

#include "NandUpdate.h"

#define GPT_SIGNATURE            SIGNATURE_64 ('E', 'F', 'I', ' ', 'P', 'A', 'R', 'T')
#define GPT_HEADER_ON_DISK_SIZE  92
#define FIP_SIGNATURE            0xAA640001
#define GFH_FILE_INFO            0x014D4D4D
#define GFH_FLASH_TYPE_NAND      2
#define NAND_HEADER_ID           "NANDCFG!"
#define NAND_HEADER_PAGE_SIZE    32
#define GFH_NAME_OFFSET          8
#define GFH_FLASH_TYPE_OFFSET    26
#define GFH_TOTAL_SIZE_OFFSET    32
#define NAND_ERASED_BYTE         0xFF
#define MAX_SOURCE_DISKS         8
#define GPT_ENTRIES_MAX_BYTES    (128 * 1024)
#define DISK_CHUNK_BYTES         (256 * 1024)
#define HEAD_BYTES               (64 * 1024)
#define MAX_FAILED_BLOCKS        4

typedef struct {
  UINT64    Signature;
  UINT32    Revision;
  UINT32    HeaderSize;
  UINT32    HeaderCrc32;
  UINT32    Reserved;
  EFI_LBA   MyLBA;
  EFI_LBA   AlternateLBA;
  EFI_LBA   FirstUsableLBA;
  EFI_LBA   LastUsableLBA;
  EFI_GUID  DiskGuid;
  EFI_LBA   PartitionEntryLBA;
  UINT32    NumberOfPartitionEntries;
  UINT32    SizeOfPartitionEntries;
  UINT32    PartitionEntryArrayCrc32;
} GPT_HEADER;

typedef struct {
  EFI_GUID  PartitionTypeGuid;
  EFI_GUID  UniquePartitionGuid;
  EFI_LBA   StartingLBA;
  EFI_LBA   EndingLBA;
  UINT64    Attributes;
  CHAR16    PartitionName[36];
} GPT_ENTRY;

typedef struct {
  UINT32    Name;
  UINT32    SerialNumber;
  UINT64    Flags;
} FIP_TOC_HEADER;

typedef struct {
  UINT8     Uuid[16];
  UINT64    Offset;
  UINT64    Size;
  UINT64    Flags;
} FIP_TOC_ENTRY;

typedef struct {
  EFI_HANDLE             Handle;
  EFI_BLOCK_IO_PROTOCOL  *Bl2BlockIo;
  EFI_BLOCK_IO_PROTOCOL  *FipBlockIo;
  UINT64                 DiskBytes;
  UINT64                 Bl2Lba;
  UINT64                 Bl2Bytes;
  UINT64                 FipLba;
  UINT64                 FipBytes;
} SOURCE_DISK;

typedef struct {
  MT7988_SNFI_FLASH_PROTOCOL  *Flash;
  MT7988_SNFI_FLASH_INFO      Info;
  UINT8                       *Page;
  UINT8                       *Verify;
  BOOLEAN                     Bad;
} NAND_CONTEXT;

typedef
EFI_STATUS
(*IMAGE_CHECK) (
  IN  CONST VOID  *Head,
  IN  UINTN       HeadBytes,
  OUT UINTN       *ImageBytes
  );

STATIC CONST UINT8  mBl31Uuid[16] = {
  0x47, 0xd4, 0x08, 0x6d, 0x4c, 0xfe, 0x98, 0x46, 0x9b, 0x95, 0x29, 0x50, 0xcb, 0xbd, 0x5a, 0x00
};

STATIC CONST UINT8  mBl33Uuid[16] = {
  0xd6, 0xd0, 0xee, 0xa7, 0xfc, 0xea, 0xd5, 0x4b, 0x97, 0x82, 0x99, 0x34, 0xf2, 0x34, 0xb6, 0xe4
};

STATIC SOURCE_DISK  mDisks[MAX_SOURCE_DISKS];
STATIC UINTN        mDiskCount;
STATIC BOOLEAN      mVerbose;

STATIC
UINT32
ReadLe32 (
  IN CONST UINT8  *Data
  )
{
  return (UINT32)Data[0] | ((UINT32)Data[1] << 8) | ((UINT32)Data[2] << 16) |
         ((UINT32)Data[3] << 24);
}

STATIC
EFI_STATUS
DiskRead (
  IN EFI_BLOCK_IO_PROTOCOL  *BlockIo,
  IN UINT64                 Lba,
  OUT VOID                  *Buffer,
  IN UINTN                  Bytes
  )
{
  EFI_STATUS  Status;
  UINT8       *Next;
  UINTN       BlockSize;
  UINTN       Chunk;

  BlockSize = BlockIo->Media->BlockSize;
  Next      = Buffer;

  while (Bytes > 0) {
    Chunk = MIN (Bytes, DISK_CHUNK_BYTES);
    Status = BlockIo->ReadBlocks (BlockIo, BlockIo->Media->MediaId, Lba, Chunk, Next);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Next  += Chunk;
    Lba   += Chunk / BlockSize;
    Bytes -= Chunk;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
GptLookup (
  IN OUT SOURCE_DISK  *Disk
  )
{
  GPT_HEADER  *Header;
  GPT_ENTRY   *Entry;
  VOID        *Entries;
  VOID        *Page;
  EFI_STATUS  Status;
  UINTN       BlockSize;
  UINTN       EntryBytes;
  UINTN       ReadBytes;
  UINTN       Index;

  BlockSize = Disk->Bl2BlockIo->Media->BlockSize;
  Page      = AllocateZeroPool (BlockSize);
  if (Page == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = DiskRead (Disk->Bl2BlockIo, 1, Page, BlockSize);
  if (EFI_ERROR (Status)) {
    if (mVerbose) {
      Print (L"  sector 1 cannot be read (%r)\r\n", Status);
    }

    FreePool (Page);
    return Status;
  }

  Header = Page;
  if ((Header->Signature != GPT_SIGNATURE) || (Header->HeaderSize < GPT_HEADER_ON_DISK_SIZE) ||
      (Header->HeaderSize > BlockSize))
  {
    if (mVerbose) {
      Print (L"  no GPT (signature 0x%lx, header size %d)\r\n", Header->Signature, Header->HeaderSize);
    }

    FreePool (Page);
    return EFI_NOT_FOUND;
  }

  EntryBytes = (UINTN)Header->NumberOfPartitionEntries * Header->SizeOfPartitionEntries;
  if ((Header->SizeOfPartitionEntries < sizeof (GPT_ENTRY)) || (EntryBytes == 0) ||
      (EntryBytes > GPT_ENTRIES_MAX_BYTES))
  {
    if (mVerbose) {
      Print (L"  GPT with %d entries of %d bytes: not supported\r\n", Header->NumberOfPartitionEntries, Header->SizeOfPartitionEntries);
    }

    FreePool (Page);
    return EFI_NOT_FOUND;
  }

  ReadBytes = ALIGN_VALUE (EntryBytes, BlockSize);
  Entries   = AllocateZeroPool (ReadBytes);
  if (Entries == NULL) {
    FreePool (Page);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = DiskRead (Disk->Bl2BlockIo, Header->PartitionEntryLBA, Entries, ReadBytes);
  if (EFI_ERROR (Status)) {
    if (mVerbose) {
      Print (L"  the partition table cannot be read (%r)\r\n", Status);
    }

    FreePool (Entries);
    FreePool (Page);
    return Status;
  }

  for (Index = 0; Index < Header->NumberOfPartitionEntries; Index++) {
    Entry = (GPT_ENTRY *)((UINT8 *)Entries + Index * Header->SizeOfPartitionEntries);
    if (IsZeroGuid (&Entry->PartitionTypeGuid)) {
      continue;
    }

    if (mVerbose) {
      Print (L"  %s: sectors %d..%d\r\n", Entry->PartitionName, (UINTN)Entry->StartingLBA, (UINTN)Entry->EndingLBA);
    }

    if (StrnCmp (Entry->PartitionName, L"bl2-snand", 36) == 0) {
      Disk->Bl2Lba   = Entry->StartingLBA;
      Disk->Bl2Bytes = (Entry->EndingLBA - Entry->StartingLBA + 1) * BlockSize;
    } else if (StrnCmp (Entry->PartitionName, L"fip", 36) == 0) {
      Disk->FipLba   = Entry->StartingLBA;
      Disk->FipBytes = (Entry->EndingLBA - Entry->StartingLBA + 1) * BlockSize;
    }
  }

  FreePool (Entries);
  FreePool (Page);

  return EFI_SUCCESS;
}


STATIC
EFI_STATUS
Bl2Check (
  IN  CONST VOID  *Head,
  IN  UINTN       HeadBytes,
  OUT UINTN       *ImageBytes
  )
{
  CONST UINT8  *Bytes;
  UINT32       PageSize;
  UINT32       TotalSize;
  UINTN  Gfh;

  Bytes = Head;
  if ((HeadBytes < HEAD_BYTES) ||
      (CompareMem (Bytes, NAND_HEADER_ID, sizeof (NAND_HEADER_ID) - 1) != 0))
  {
    return EFI_COMPROMISED_DATA;
  }

  PageSize = ReadLe32 (Bytes + NAND_HEADER_PAGE_SIZE);
  if ((PageSize < 512) || (PageSize > 4096) || ((PageSize & (PageSize - 1)) != 0)) {
    return EFI_COMPROMISED_DATA;
  }

  Gfh = PageSize;
  if ((ReadLe32 (Bytes + Gfh) != GFH_FILE_INFO) ||
      (CompareMem (Bytes + Gfh + GFH_NAME_OFFSET, "FILE_INFO", sizeof ("FILE_INFO") - 1) != 0) ||
      (Bytes[Gfh + GFH_FLASH_TYPE_OFFSET] != GFH_FLASH_TYPE_NAND))
  {
    return EFI_COMPROMISED_DATA;
  }

  TotalSize   = ReadLe32 (Bytes + Gfh + GFH_TOTAL_SIZE_OFFSET);
  *ImageBytes = PageSize + TotalSize;
  if (TotalSize == 0) {
    return EFI_COMPROMISED_DATA;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
FipCheck (
  IN  CONST VOID  *Head,
  IN  UINTN       HeadBytes,
  OUT UINTN       *ImageBytes
  )
{
  CONST FIP_TOC_HEADER  *Header;
  CONST FIP_TOC_ENTRY   *Entry;
  CONST FIP_TOC_ENTRY   *Last;
  UINT64                End;
  UINTN                 Offset;
  BOOLEAN               HasBl31;
  BOOLEAN               HasBl33;

  Header = Head;
  if (HeadBytes < sizeof (FIP_TOC_HEADER) + sizeof (FIP_TOC_ENTRY)) {
    return EFI_COMPROMISED_DATA;
  }

  if (Header->Name != FIP_SIGNATURE) {
    return EFI_COMPROMISED_DATA;
  }

  Offset  = sizeof (FIP_TOC_HEADER);
  End     = 0;
  Last    = NULL;
  HasBl31 = FALSE;
  HasBl33 = FALSE;

  for ( ; ; ) {
    if (Offset + sizeof (FIP_TOC_ENTRY) > HeadBytes) {
      return EFI_COMPROMISED_DATA;
    }

    Entry   = (CONST FIP_TOC_ENTRY *)((CONST UINT8 *)Head + Offset);
    Offset += sizeof (FIP_TOC_ENTRY);
    if (IsZeroGuid ((CONST GUID *)(VOID *)&Entry->Uuid)) {
      Last = Entry;
      break;
    }

    if ((Entry->Offset < Offset) || (Entry->Size == 0)) {
      return EFI_COMPROMISED_DATA;
    }

    End = MAX (End, Entry->Offset + Entry->Size);
    if (CompareMem (&Entry->Uuid, mBl31Uuid, sizeof (mBl31Uuid)) == 0) {
      HasBl31 = TRUE;
    }

    if (CompareMem (&Entry->Uuid, mBl33Uuid, sizeof (mBl33Uuid)) == 0) {
      HasBl33 = TRUE;
    }
  }

  if (!HasBl31 || !HasBl33 || (End > Last->Offset) || (Last->Offset < Offset)) {
    return EFI_COMPROMISED_DATA;
  }

  *ImageBytes = (UINTN)Last->Offset;

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
FindDisks (
  IN BOOLEAN  Verbose
  )
{
  EFI_BLOCK_IO_PROTOCOL  *BlockIo;
  EFI_BLOCK_IO_PROTOCOL  *Bl2BlockIo;
  EFI_BLOCK_IO_PROTOCOL  *FipBlockIo;
  EFI_HANDLE             *Handles;
  VOID                   *Head;
  EFI_STATUS             Status;
  EFI_STATUS             ProbeStatus;
  UINTN                  Count;
  UINTN                  Index;
  UINTN                  BlockSize;
  UINTN                  HeadBytes;
  UINTN                  ImageBytes;
  UINTN                  Bl2Count;
  UINTN                  FipCount;
  UINT64                 Bl2Bytes;
  UINT64                 FipBytes;
  UINT64                 Bytes;
  BOOLEAN                IsBl2;
  BOOLEAN                IsFip;

  mDiskCount = 0;
  Handles    = NULL;
  mVerbose   = Verbose;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (Index = 0; (Index < Count) && (mDiskCount < MAX_SOURCE_DISKS); Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&BlockIo);
    if (EFI_ERROR (Status)) {
      continue;
    }

    BlockSize = BlockIo->Media->BlockSize;
    if (BlockIo->Media->LogicalPartition || (BlockSize == 0) || (BlockIo->Media->LastBlock == 0)) {
      continue;
    }

    Bytes = (UINT64)(BlockIo->Media->LastBlock + 1) * BlockSize;
    if (Verbose) {
      Print (L"BlockIo %p: disk, %d MiB, block %d\r\n", Handles[Index], (UINTN)(Bytes >> 20), BlockSize);
    }

    if (!BlockIo->Media->MediaPresent) {
      if (Verbose) {
        Print (L"  no media\r\n");
      }

      continue;
    }

    ZeroMem (&mDisks[mDiskCount], sizeof (mDisks[mDiskCount]));
    mDisks[mDiskCount].Handle     = Handles[Index];
    mDisks[mDiskCount].Bl2BlockIo = BlockIo;
    mDisks[mDiskCount].FipBlockIo = BlockIo;
    mDisks[mDiskCount].DiskBytes  = Bytes;

    ProbeStatus = GptLookup (&mDisks[mDiskCount]);
    if (EFI_ERROR (ProbeStatus) || (mDisks[mDiskCount].Bl2Bytes == 0) || (mDisks[mDiskCount].FipBytes == 0)) {
      continue;
    }

    mDiskCount++;
  }

  if (mDiskCount > 0) {
    FreePool (Handles);
    return EFI_SUCCESS;
  }

  Bl2BlockIo = NULL;
  FipBlockIo = NULL;
  Bl2Count   = 0;
  FipCount   = 0;
  Bl2Bytes   = 0;
  FipBytes   = 0;

  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&BlockIo);
    if (EFI_ERROR (Status)) {
      continue;
    }

    BlockSize = BlockIo->Media->BlockSize;
    if (!BlockIo->Media->LogicalPartition || !BlockIo->Media->MediaPresent || (BlockSize == 0) ||
        (BlockIo->Media->LastBlock == 0))
    {
      continue;
    }

    Bytes     = (UINT64)(BlockIo->Media->LastBlock + 1) * BlockSize;
    HeadBytes = MIN ((UINTN)Bytes, HEAD_BYTES);
    HeadBytes -= HeadBytes % BlockSize;
    if (HeadBytes == 0) {
      continue;
    }

    Head = AllocatePool (HeadBytes);
    if (Head == NULL) {
      continue;
    }

    Status = DiskRead (BlockIo, 0, Head, HeadBytes);
    IsBl2  = FALSE;
    IsFip  = FALSE;
    if (!EFI_ERROR (Status)) {
      IsBl2 = !EFI_ERROR (Bl2Check (Head, HeadBytes, &ImageBytes)) && (ImageBytes != 0);
      IsFip = !EFI_ERROR (FipCheck (Head, HeadBytes, &ImageBytes)) && (ImageBytes != 0);
    }

    FreePool (Head);

    if (Verbose) {
      Print (
        L"BlockIo %p: partition, %d MiB: %r, %a\r\n",
        Handles[Index],
        (UINTN)(Bytes >> 20),
        Status,
        IsBl2 ? "BL2 for the SPI NAND" : (IsFip ? "FIP" : "neither")
        );
    }

    if (IsBl2) {
      Bl2Count++;
      Bl2BlockIo = BlockIo;
      Bl2Bytes   = Bytes;
    }

    if (IsFip) {
      FipCount++;
      FipBlockIo = BlockIo;
      FipBytes   = Bytes;
    }
  }

  FreePool (Handles);

  if ((Bl2Count == 1) && (FipCount == 1)) {
    ZeroMem (&mDisks[0], sizeof (mDisks[0]));
    mDisks[0].Bl2BlockIo = Bl2BlockIo;
    mDisks[0].FipBlockIo = FipBlockIo;
    mDisks[0].Bl2Bytes   = Bl2Bytes;
    mDisks[0].FipBytes   = FipBytes;
    mDiskCount = 1;
    Print (L"nandupdate: the GPT of the disk was not usable, the partitions were found by their content\r\n");
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
LoadFromDisk (
  IN  EFI_BLOCK_IO_PROTOCOL  *BlockIo,
  IN  UINT64                 Lba,
  IN  UINT64                 PartitionBytes,
  IN  UINTN                  LimitBytes,
  IN  IMAGE_CHECK            Check,
  OUT VOID                   **Image,
  OUT UINTN                  *ImageBytes
  )
{
  EFI_STATUS  Status;
  UINTN       BlockSize;
  UINTN       HeadBytes;
  UINTN       ReadBytes;
  VOID        *Head;
  VOID        *Buffer;

  BlockSize = BlockIo->Media->BlockSize;
  HeadBytes = MIN ((UINTN)PartitionBytes, HEAD_BYTES);
  HeadBytes -= HeadBytes % BlockSize;
  if (HeadBytes == 0) {
    return EFI_BAD_BUFFER_SIZE;
  }

  Head = AllocatePool (HeadBytes);
  if (Head == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = DiskRead (BlockIo, Lba, Head, HeadBytes);
  if (EFI_ERROR (Status)) {
    FreePool (Head);
    return Status;
  }

  Status = Check (Head, HeadBytes, ImageBytes);
  if (EFI_ERROR (Status)) {
    FreePool (Head);
    return Status;
  }

  ReadBytes = ALIGN_VALUE (*ImageBytes, BlockSize);
  if ((*ImageBytes > PartitionBytes) || (*ImageBytes > LimitBytes) || (ReadBytes > PartitionBytes)) {
    FreePool (Head);
    return EFI_BAD_BUFFER_SIZE;
  }

  Buffer = AllocatePool (ReadBytes);
  if (Buffer == NULL) {
    FreePool (Head);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = DiskRead (BlockIo, Lba, Buffer, ReadBytes);
  FreePool (Head);
  if (EFI_ERROR (Status)) {
    FreePool (Buffer);
    return Status;
  }

  *Image = Buffer;

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
LoadFromFile (
  IN  EFI_SHELL_PROTOCOL  *Shell,
  IN  CONST CHAR16        *Path,
  IN  UINTN               LimitBytes,
  IN  IMAGE_CHECK         Check,
  OUT VOID                **Image,
  OUT UINTN               *ImageBytes
  )
{
  SHELL_FILE_HANDLE  File;
  EFI_STATUS         Status;
  UINT64             Size;
  UINTN              ReadSize;
  VOID               *Buffer;

  File   = NULL;
  Buffer = NULL;
  Status = Shell->OpenFileByName (Path, &File, EFI_FILE_MODE_READ);
  if (EFI_ERROR (Status)) {
    goto Error;
  }

  Size   = 0;
  Status = Shell->GetFileSize (File, &Size);
  if (EFI_ERROR (Status)) {
    goto Error;
  }

  if ((Size == 0) || (Size > LimitBytes)) {
    Status = EFI_BAD_BUFFER_SIZE;
    goto Error;
  }

  Buffer   = AllocatePool ((UINTN)Size);
  ReadSize = (UINTN)Size;
  Status   = Shell->ReadFile (File, &ReadSize, Buffer);
  if (EFI_ERROR (Status) || (ReadSize != (UINTN)Size)) {
    Status = EFI_DEVICE_ERROR;
    goto Error;
  }

  Status = Check (Buffer, (UINTN)Size, ImageBytes);
  if (EFI_ERROR (Status)) {
    goto Error;
  }

  if (*ImageBytes > (UINTN)Size) {
    Status = EFI_COMPROMISED_DATA;
    goto Error;
  }

  *Image = Buffer;
  Buffer = NULL;

Error:
  if (File != NULL) {
    Shell->CloseFile (File);
  }

  if (Buffer != NULL) {
    FreePool (Buffer);
  }

  if (EFI_ERROR (Status)) {
    Print (L"nandupdate: %s is not a usable firmware image (%r)\r\n", Path, Status);
  }

  return Status;
}

STATIC
EFI_STATUS
CountGoodBlocks (
  IN  MT7988_SNFI_FLASH_PROTOCOL  *Flash,
  IN  UINT32                      BlockSize,
  IN  UINT64                      Base,
  IN  UINT64                      Size,
  OUT UINTN                       *GoodBlocks
  )
{
  EFI_STATUS  Status;
  UINT64      Offset;
  BOOLEAN     Bad;

  *GoodBlocks = 0;

  for (Offset = Base; Offset < Base + Size; Offset += BlockSize) {
    Status = Flash->IsBlockBad (Flash, Offset, &Bad);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    if (!Bad) {
      (*GoodBlocks)++;
    }
  }

  return EFI_SUCCESS;
}

STATIC
CONST UINT8 *
PageData (
  IN OUT NAND_CONTEXT  *Nand,
  IN CONST UINT8       *Data,
  IN UINTN             DataBytes,
  IN UINTN             Index
  )
{
  UINTN  Offset;

  Offset = Index * Nand->Info.PageSize;
  if (Offset + Nand->Info.PageSize <= DataBytes) {
    return Data + Offset;
  }

  SetMem (Nand->Page, Nand->Info.PageSize, NAND_ERASED_BYTE);
  CopyMem (Nand->Page, Data + Offset, DataBytes - Offset);

  return Nand->Page;
}

STATIC
EFI_STATUS
WriteBlock (
  IN OUT NAND_CONTEXT  *Nand,
  IN UINT64            Offset,
  IN CONST UINT8       *Data,
  IN UINTN             DataBytes,
  IN BOOLEAN           MarkBadOnFailure
  )
{
  EFI_STATUS  Status;
  UINTN       Index;
  UINTN       Pages;

  Status = Nand->Flash->IsBlockBad (Nand->Flash, Offset, &Nand->Bad);
  if (EFI_ERROR (Status) || Nand->Bad) {
    return EFI_DEVICE_ERROR;
  }

  Status = Nand->Flash->EraseBlock (Nand->Flash, Offset);
  if (EFI_ERROR (Status)) {
    goto Failed;
  }

  Pages = (DataBytes + Nand->Info.PageSize - 1) / Nand->Info.PageSize;
  for (Index = 0; Index < Pages; Index++) {
    Status = Nand->Flash->WritePage (
                          Nand->Flash,
                          Offset + Index * Nand->Info.PageSize,
                          PageData (Nand, Data, DataBytes, Index),
                          NULL,
                          FALSE
                          );
    if (EFI_ERROR (Status)) {
      goto Failed;
    }
  }

  for (Index = 0; Index < Pages; Index++) {
    Status = Nand->Flash->ReadPage (Nand->Flash, Offset + Index * Nand->Info.PageSize, Nand->Verify, NULL, FALSE);
    if (EFI_ERROR (Status)) {
      goto Failed;
    }

    if (CompareMem (Nand->Verify, PageData (Nand, Data, DataBytes, Index), Nand->Info.PageSize) != 0) {
      Status = EFI_DEVICE_ERROR;
      goto Failed;
    }
  }

  return EFI_SUCCESS;

Failed:
  if (MarkBadOnFailure) {
    Nand->Flash->MarkBlockBad (Nand->Flash, Offset);
  } else {
    Nand->Flash->EraseBlock (Nand->Flash, Offset);
  }

  return Status;
}

STATIC
EFI_STATUS
WriteFip (
  IN OUT NAND_CONTEXT  *Nand,
  IN CONST UINT8       *Fip,
  IN UINTN             FipBytes,
  IN UINTN             BlocksNeeded
  )
{
  EFI_STATUS  Status;
  UINT64      Offset;
  UINTN       Index;
  UINTN       Failed;

  Failed = 0;
  Offset = NAND_FIP_BASE;

  for (Index = 0; Index < BlocksNeeded; ) {
    if (Offset + Nand->Info.BlockSize > NAND_FIP_BASE + NAND_FIP_SIZE) {
      return EFI_VOLUME_FULL;
    }

    Status = Nand->Flash->IsBlockBad (Nand->Flash, Offset, &Nand->Bad);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    if (Nand->Bad) {
      Offset += Nand->Info.BlockSize;
      continue;
    }

    if (ShellGetExecutionBreakFlag ()) {
      Print (L"\r\nnandupdate: stopped, the FIP in the SPI NAND is incomplete\r\n");
      return EFI_ABORTED;
    }

    Status = WriteBlock (
               Nand,
               Offset,
               Fip + Index * Nand->Info.BlockSize,
               MIN ((UINTN)Nand->Info.BlockSize, FipBytes - Index * Nand->Info.BlockSize),
               TRUE
               );
    Offset += Nand->Info.BlockSize;
    if (EFI_ERROR (Status)) {
      Failed++;
      if (Failed > MAX_FAILED_BLOCKS) {
        return Status;
      }
    } else {
      Index++;
    }
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
WriteBl2 (
  IN OUT NAND_CONTEXT  *Nand,
  IN CONST UINT8       *Bl2,
  IN UINTN             Bl2Bytes,
  IN UINTN             BlocksNeeded
  )
{
  EFI_STATUS  Status;
  UINTN       Index;

  for (Index = 0; Index < BlocksNeeded; Index++) {
    Status = Nand->Flash->IsBlockBad (Nand->Flash, Index * Nand->Info.BlockSize, &Nand->Bad);
    if (EFI_ERROR (Status) || Nand->Bad) {
      Print (L"nandupdate: block %d of the SPI NAND is bad: the BootROM reads BL2 from the first blocks only\r\n", Index);
      return EFI_DEVICE_ERROR;
    }
  }

  for (Index = 0; Index < BlocksNeeded; Index++) {
    Status = WriteBlock (
               Nand,
               Index * Nand->Info.BlockSize,
               Bl2 + Index * Nand->Info.BlockSize,
               MIN ((UINTN)Nand->Info.BlockSize, Bl2Bytes - Index * Nand->Info.BlockSize),
               FALSE
               );
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  return EFI_SUCCESS;
}

STATIC
BOOLEAN
Confirm (
  IN EFI_SYSTEM_TABLE  *SystemTable,
  IN CONST CHAR16      *Question
  )
{
  EFI_INPUT_KEY  Key;
  EFI_STATUS     Status;
  UINTN          Index;

  Print (L"%s [y/N] ", Question);
  if (SystemTable->ConIn == NULL) {
    Print (L"\r\n");
    return FALSE;
  }

  SystemTable->ConIn->Reset (SystemTable->ConIn, FALSE);
  Status = gBS->WaitForEvent (1, &SystemTable->ConIn->WaitForKey, &Index);
  if (!EFI_ERROR (Status)) {
    Status = SystemTable->ConIn->ReadKeyStroke (SystemTable->ConIn, &Key);
  }

  Print (L"\r\n");

  return !EFI_ERROR (Status) && ((Key.UnicodeChar == L'y') || (Key.UnicodeChar == L'Y'));
}

STATIC
VOID
PrintUsage (
  VOID
  )
{
  Print (L"nandupdate [-d <n>] [-t] [-y] [-e] [-v] [-b <bl2>] [-f <fip>]\r\n");
  Print (L"  Writes the firmware into the SPI NAND: the FIP at 0x%lx first, then BL2 in the\r\n", (UINT64)NAND_FIP_BASE);
  Print (L"  first blocks. The UEFI variables are kept.\r\n");
  Print (L"  -d <n>     use disk n of the list\r\n");
  Print (L"  -t         check only: show what would be written, write nothing\r\n");
  Print (L"  -y         do not ask\r\n");
  Print (L"  -v         show every disk and partition the command looks at\r\n");
  Print (L"  -e         erase the first block of the SPI NAND: the BootROM then boots\r\n");
  Print (L"             from the SD card again\r\n");
  Print (L"  -b <bl2>   BL2 for the SPI NAND from a file instead of the bl2-snand partition\r\n");
  Print (L"  -f <fip>   FIP from a file instead of the fip partition\r\n");
}

EFI_STATUS
RunNandUpdate (
  IN EFI_SYSTEM_TABLE               *SystemTable,
  IN EFI_SHELL_PROTOCOL             *Shell,
  IN EFI_SHELL_PARAMETERS_PROTOCOL  *ShellParameters
  )
{
  NAND_CONTEXT                Nand;
  SOURCE_DISK                 *Disk;
  VOID                        *Bl2;
  VOID                        *Fip;
  CONST CHAR16                *Arg;
  CONST CHAR16                *Bl2Path;
  CONST CHAR16                *FipPath;
  EFI_STATUS                  Status;
  UINTN                       Bl2Bytes;
  UINTN                       Bl2Blocks;
  UINTN                       FipBytes;
  UINTN                       FipBlocks;
  UINTN                       GoodBlocks;
  UINTN                       Index;
  UINTN                       Selected;
  BOOLEAN                     TestOnly;
  BOOLEAN                     AssumeYes;
  BOOLEAN                     EraseBl2;
  BOOLEAN                     Verbose;

  Bl2        = NULL;
  Fip        = NULL;
  Disk       = NULL;
  Bl2Path    = NULL;
  FipPath    = NULL;
  Bl2Bytes   = 0;
  FipBytes   = 0;
  Selected   = 0;
  TestOnly   = FALSE;
  AssumeYes  = FALSE;
  EraseBl2   = FALSE;
  Verbose    = FALSE;
  ZeroMem (&Nand, sizeof (Nand));

  for (Index = 1; Index < ShellParameters->Argc; Index++) {
    Arg = ShellParameters->Argv[Index];
    if (StrCmp (Arg, L"-t") == 0) {
      TestOnly = TRUE;
    } else if (StrCmp (Arg, L"-y") == 0) {
      AssumeYes = TRUE;
    } else if (StrCmp (Arg, L"-e") == 0) {
      EraseBl2 = TRUE;
    } else if (StrCmp (Arg, L"-v") == 0) {
      Verbose = TRUE;
    } else if ((StrCmp (Arg, L"-h") == 0) || (StrCmp (Arg, L"--help") == 0) || (StrCmp (Arg, L"-?") == 0)) {
      PrintUsage ();
      return EFI_SUCCESS;
    } else if ((StrCmp (Arg, L"-d") == 0) || (StrCmp (Arg, L"-b") == 0) || (StrCmp (Arg, L"-f") == 0)) {
      if ((Index + 1 >= ShellParameters->Argc) || (ShellParameters->Argv[Index + 1][0] == L'-')) {
        Print (L"nandupdate: %s needs a value\r\n", Arg);
        PrintUsage ();
        return EFI_INVALID_PARAMETER;
      }

      Index++;
      if (StrCmp (Arg, L"-d") == 0) {
        Selected = StrDecimalToUintn (ShellParameters->Argv[Index]);
      } else if (StrCmp (Arg, L"-b") == 0) {
        Bl2Path = ShellParameters->Argv[Index];
      } else {
        FipPath = ShellParameters->Argv[Index];
      }
    } else {
      Print (L"nandupdate: unknown option %s\r\n", Arg);
      PrintUsage ();
      return EFI_INVALID_PARAMETER;
    }
  }

  Status = gBS->LocateProtocol (&gMt7988SnfiFlashProtocolGuid, NULL, (VOID **)&Nand.Flash);
  if (EFI_ERROR (Status)) {
    Print (L"nandupdate: the SPI NAND is not available (%r)\r\n", Status);
    return Status;
  }

  Status = Nand.Flash->GetInfo (Nand.Flash, &Nand.Info);
  if (EFI_ERROR (Status)) {
    Print (L"nandupdate: cannot read the SPI NAND information (%r)\r\n", Status);
    return Status;
  }

  Print (
    L"SPI NAND: %a, %d MiB, page %d + %d bytes, block %d KiB, %d blocks\r\n",
    Nand.Info.Model,
    (UINTN)(Nand.Info.ChipSize >> 20),
    (UINTN)Nand.Info.PageSize,
    (UINTN)Nand.Info.OobSize,
    (UINTN)(Nand.Info.BlockSize >> 10),
    (UINTN)Nand.Info.BlockCount
    );

  if (EraseBl2) {
    Status = Nand.Flash->IsBlockBad (Nand.Flash, 0, &Nand.Bad);
    if (EFI_ERROR (Status)) {
      Print (L"nandupdate: the first block of the SPI NAND cannot be read (%r)\r\n", Status);
      return Status;
    }

    if (Nand.Bad) {
      Print (L"nandupdate: the first block of the SPI NAND is marked bad\r\n");
      return EFI_DEVICE_ERROR;
    }

    if (!AssumeYes && !Confirm (SystemTable, L"Erase the first block of the SPI NAND? The BootROM then boots from the SD card again.")) {
      Print (L"nandupdate: nothing done\r\n");
      return EFI_SUCCESS;
    }

    Status = Nand.Flash->EraseBlock (Nand.Flash, 0);
    if (EFI_ERROR (Status)) {
      Print (L"nandupdate: erasing failed (%r)\r\n", Status);
    } else {
      Print (L"nandupdate: done. Type: reset\r\n");
    }

    return Status;
  }

  if ((Bl2Path != NULL) || (FipPath != NULL)) {
    if ((Bl2Path == NULL) || (FipPath == NULL)) {
      Print (L"nandupdate: give both -b and -f\r\n");
      return EFI_INVALID_PARAMETER;
    }

    Status = LoadFromFile (Shell, Bl2Path, NAND_BL2_LIMIT, Bl2Check, &Bl2, &Bl2Bytes);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = LoadFromFile (Shell, FipPath, NAND_FIP_SIZE, FipCheck, &Fip, &FipBytes);
    if (EFI_ERROR (Status)) {
      goto Free;
    }
  } else {
    Status = FindDisks (Verbose);
    if (EFI_ERROR (Status)) {
      Print (L"nandupdate: cannot look for the firmware on the disks (%r)\r\n", Status);
      return Status;
    }

    if (mDiskCount == 0) {
      if (!Verbose) {
        FindDisks (TRUE);
      }

      Print (L"nandupdate: no disk with the partitions bl2-snand and fip found.\r\n");
      Print (L"nandupdate: boot from the SD card with the firmware image, or put that card into the USB reader\r\n");
      return EFI_NOT_FOUND;
    }

    for (Index = 0; Index < mDiskCount; Index++) {
      Print (L"Disk %d: %d MiB\r\n", Index + 1, (UINTN)(mDisks[Index].DiskBytes >> 20));
    }

    if (mDiskCount > 1) {
      if ((Selected == 0) || (Selected > mDiskCount)) {
        Print (L"nandupdate: more than one disk carries the firmware, choose one with -d <n>\r\n");
        return EFI_INVALID_PARAMETER;
      }
    } else {
      Selected = 1;
    }

    Disk = &mDisks[Selected - 1];
    if (Disk->DiskBytes != 0) {
      Print (L"Source: disk %d, %d MiB\r\n", Selected, (UINTN)(Disk->DiskBytes >> 20));
    }

    Status = LoadFromDisk (
               Disk->Bl2BlockIo,
               Disk->Bl2Lba,
               Disk->Bl2Bytes,
               NAND_BL2_LIMIT,
               Bl2Check,
               &Bl2,
               &Bl2Bytes
               );
    if (EFI_ERROR (Status)) {
      Print (L"nandupdate: the partition bl2-snand of disk %d holds no BL2 for the SPI NAND (%r)\r\n", Selected, Status);
      return Status;
    }

    Status = LoadFromDisk (
               Disk->FipBlockIo,
               Disk->FipLba,
               Disk->FipBytes,
               NAND_FIP_SIZE,
               FipCheck,
               &Fip,
               &FipBytes
               );
    if (EFI_ERROR (Status)) {
      Print (L"nandupdate: the partition fip of disk %d holds no usable FIP (%r)\r\n", Selected, Status);
      goto Free;
    }
  }

  Nand.Page   = AllocatePool (Nand.Info.PageSize);
  Nand.Verify = AllocatePool (Nand.Info.PageSize);
  if ((Nand.Page == NULL) || (Nand.Verify == NULL)) {
    Status = EFI_OUT_OF_RESOURCES;
    goto Free;
  }

  FipBlocks = (FipBytes + Nand.Info.BlockSize - 1) / Nand.Info.BlockSize;
  Bl2Blocks = (Bl2Bytes + Nand.Info.BlockSize - 1) / Nand.Info.BlockSize;

  Status = CountGoodBlocks (Nand.Flash, Nand.Info.BlockSize, NAND_FIP_BASE, NAND_FIP_SIZE, &GoodBlocks);
  if (EFI_ERROR (Status)) {
    Print (L"nandupdate: cannot read the bad block markers (%r)\r\n", Status);
    goto Free;
  }

  Print (
    L"FIP: %d bytes -> %d blocks at 0x%lx (%d of %d blocks of that window are good)\r\n",
    FipBytes,
    FipBlocks,
    (UINT64)NAND_FIP_BASE,
    GoodBlocks,
    (UINTN)(NAND_FIP_SIZE / Nand.Info.BlockSize)
    );
  Print (L"BL2: %d bytes -> blocks 0..%d\r\n", Bl2Bytes, Bl2Blocks - 1);

  if (GoodBlocks < FipBlocks) {
    Print (L"nandupdate: not enough good blocks for the FIP\r\n");
    Status = EFI_VOLUME_FULL;
    goto Free;
  }

  if (TestOnly) {
    Print (L"nandupdate: check only, nothing written\r\n");
    Status = EFI_SUCCESS;
    goto Free;
  }

  if (!AssumeYes && !Confirm (SystemTable, L"Write the firmware into the SPI NAND? The UEFI variables are kept.")) {
    Print (L"nandupdate: nothing done\r\n");
    Status = EFI_SUCCESS;
    goto Free;
  }

  Status = WriteFip (&Nand, Fip, FipBytes, FipBlocks);
  if (EFI_ERROR (Status)) {
    Print (L"nandupdate: the FIP is not complete in the SPI NAND (%r). BL2 was not written, the board boots as before\r\n", Status);
    goto Free;
  }

  Status = WriteBl2 (&Nand, Bl2, Bl2Bytes, Bl2Blocks);
  if (EFI_ERROR (Status)) {
    Print (L"nandupdate: BL2 was not written (%r). Its block was erased, so the board boots from the SD card\r\n", Status);
    goto Free;
  }

  Print (L"nandupdate: done. The board boots from the SPI NAND from the next reset on.\r\n");

Free:
  if (Nand.Page != NULL) {
    FreePool (Nand.Page);
  }

  if (Nand.Verify != NULL) {
    FreePool (Nand.Verify);
  }

  if (Bl2 != NULL) {
    FreePool (Bl2);
  }

  if (Fip != NULL) {
    FreePool (Fip);
  }

  return Status;
}
