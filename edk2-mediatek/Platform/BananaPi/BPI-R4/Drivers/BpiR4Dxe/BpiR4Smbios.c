/** @file
  SMBIOS tables of the Banana Pi BPI-R4, built from the ID EEPROM.

  The records are added through the EFI_SMBIOS_PROTOCOL of SmbiosDxe: the
  driver owns the table, the entry point structure and the configuration
  table. Only the fields that are known on this board are filled in, the
  rest stays zero ("not specified").

  The front page of the boot manager (UiApp FrontPage.c) takes its banner
  from these tables: system product name (type 1), processor version and
  speed (type 4), firmware version (type 0) and memory size (type 19).

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <IndustryStandard/SmBios.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/Smbios.h>

#include "BpiR4Smbios.h"

#define MT7988_DRAM_BASE   0x40000000UL
#define BPI_R4_STRING_MAX  96

#define BPI_R4_CPU_MHZ     1800
#define BPI_R4_CPU_COUNT   4

//
// Values without a name in IndustryStandard/SmBios.h.
//
#define SMBIOS_PROCESSOR_TYPE_CENTRAL  0x03
#define SMBIOS_MEMORY_ARRAY_ON_BOARD   0x03   // Memory Array Location: Motherboard
#define SMBIOS_CPU_STATUS_ENABLED      0x01
#define SMBIOS_CPU_SOCKET_POPULATED    0x40

/**
  Identity strings, ASCII, as SMBIOS wants them.
**/
typedef struct {
  CHAR8  ProductName[BPI_R4_STRING_MAX];
  CHAR8  PartNumber[BPI_R4_STRING_MAX];
  CHAR8  SerialNumber[BPI_R4_STRING_MAX];
  CHAR8  DeviceVersion[16];
  CHAR8  Manufacturer[BPI_R4_STRING_MAX];
  CHAR8  Vendor[BPI_R4_STRING_MAX];
} BPI_R4_IDENTITY;

/**
  Fetch one ASCII entry or fall back to "Unknown".
**/
STATIC
VOID
GetAscii (
  IN  CONST TLV_INFO_TABLE  *Table,
  IN  UINT8                 Type,
  OUT CHAR8                 *Destination,
  IN  UINTN                 DestMax
  )
{
  if ((Table == NULL) ||
      !TlvInfoFindAscii (Table, Type, Destination, DestMax) ||
      (Destination[0] == '\0'))
  {
    AsciiStrCpyS (Destination, DestMax, "Unknown");
  }
}

/**
  Collect the identity strings from the TlvInfo table.
**/
STATIC
VOID
CollectIdentity (
  IN  CONST TLV_INFO_TABLE  *Table,
  OUT BPI_R4_IDENTITY       *Id
  )
{
  CONST UINT8  *Value;
  UINTN        Length;

  GetAscii (Table, TLV_CODE_PRODUCT_NAME, Id->ProductName, sizeof (Id->ProductName));
  GetAscii (Table, TLV_CODE_PART_NUMBER, Id->PartNumber, sizeof (Id->PartNumber));
  GetAscii (Table, TLV_CODE_SERIAL_NUMBER, Id->SerialNumber, sizeof (Id->SerialNumber));
  GetAscii (Table, TLV_CODE_MANUF_NAME, Id->Manufacturer, sizeof (Id->Manufacturer));
  GetAscii (Table, TLV_CODE_VENDOR_NAME, Id->Vendor, sizeof (Id->Vendor));

  Id->DeviceVersion[0] = '\0';
  if (Table != NULL) {
    Value = TlvInfoFind (Table, TLV_CODE_DEVICE_VERSION, &Length);
    if ((Value != NULL) && (Length == 1)) {
      AsciiSPrint (Id->DeviceVersion, sizeof (Id->DeviceVersion), "%d", Value[0]);
    }
  }

  if (Table == NULL) {
    //
    // Nothing to show from the EEPROM: name the board anyway.
    //
    AsciiStrCpyS (Id->ProductName, sizeof (Id->ProductName), "Banana Pi BPI-R4 (ID EEPROM unavailable)");
  }
}

/**
  Build date in the SMBIOS form MM/DD/YYYY from the compiler's __DATE__
  ("Mmm dd yyyy", the day padded with a space).
**/
STATIC
VOID
GetBuildDate (
  OUT CHAR8  *Destination,
  IN  UINTN  DestMax
  )
{
  STATIC CONST CHAR8  *Months[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
  };
  CONST CHAR8         *Date = __DATE__;
  UINTN               Index;
  UINTN               Month;

  Month = 0;
  for (Index = 0; Index < 12; Index++) {
    if (CompareMem (Date, Months[Index], 3) == 0) {
      Month = Index + 1;
      break;
    }
  }

  AsciiSPrint (
    Destination,
    DestMax,
    "%02d/%02d/%d",
    Month,
    AsciiStrDecimalToUintn (Date + 4),
    AsciiStrDecimalToUintn (Date + 7)
    );
}

/**
  Add one record: the formatted area, then the string set (numbered from
  one, the list terminated by NULL), then the two NUL bytes that close
  the set. The record header is taken as is; the handle is assigned by
  SmbiosDxe, which copies the record.

  @param[out]  Handle  assigned handle, optional
**/
STATIC
EFI_STATUS
SmbiosAddRecord (
  IN  EFI_SMBIOS_PROTOCOL  *Smbios,
  IN  VOID                 *Record,
  IN  UINTN                RecordSize,
  IN  CONST CHAR8          *Strings[],
  OUT EFI_SMBIOS_HANDLE    *Handle  OPTIONAL
  )
{
  UINTN             Size;
  UINTN             Count;
  UINTN             Index;
  UINT8             *Buffer;
  UINT8             *Pos;
  EFI_SMBIOS_HANDLE LocalHandle;
  EFI_STATUS        Status;

  Size = RecordSize + 2;
  for (Count = 0; Strings[Count] != NULL; Count++) {
    Size += AsciiStrSize (Strings[Count]);
  }

  Buffer = AllocateZeroPool (Size);
  if (Buffer == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  CopyMem (Buffer, Record, RecordSize);
  Pos = Buffer + RecordSize;
  for (Index = 0; Index < Count; Index++) {
    CopyMem (Pos, Strings[Index], AsciiStrSize (Strings[Index]));
    Pos += AsciiStrSize (Strings[Index]);
  }

  //
  // With strings the loop already wrote the NUL of the last one; one more
  // NUL closes the set. Without strings two NULs are written here.
  //
  *Pos++ = '\0';
  *Pos   = '\0';

  LocalHandle = SMBIOS_HANDLE_PI_RESERVED;
  Status      = Smbios->Add (Smbios, NULL, &LocalHandle, (EFI_SMBIOS_TABLE_HEADER *)Buffer);
  FreePool (Buffer);

  if (!EFI_ERROR (Status) && (Handle != NULL)) {
    *Handle = LocalHandle;
  }

  return Status;
}

/**
  Publish the SMBIOS tables.
**/
EFI_STATUS
BpiR4SmbiosPublish (
  IN CONST BPI_R4_BOARD_ID  *BoardId  OPTIONAL,
  IN CONST TLV_INFO_TABLE   *Table    OPTIONAL,
  IN UINT64                 RamSize
  )
{
  EFI_STATUS           Status;
  EFI_SMBIOS_PROTOCOL  *Smbios;
  BPI_R4_IDENTITY      Id;
  CHAR8                BiosVersion[BPI_R4_STRING_MAX];
  CHAR8                BiosDate[16];
  CHAR8                CpuVersion[64];
  EFI_SMBIOS_HANDLE    ArrayHandle;
  UINT64               MemoryMiB;
  UINT64               MemoryKbEnd;

  SMBIOS_TABLE_TYPE0   Type0;
  SMBIOS_TABLE_TYPE1   Type1;
  SMBIOS_TABLE_TYPE2   Type2;
  SMBIOS_TABLE_TYPE4   Type4;
  SMBIOS_TABLE_TYPE16  Type16;
  SMBIOS_TABLE_TYPE17  Type17;
  SMBIOS_TABLE_TYPE19  Type19;
  SMBIOS_TABLE_TYPE127 Type127;

  CONST CHAR8  *Type0Strings[4];
  CONST CHAR8  *Type1Strings[7];
  CONST CHAR8  *Type2Strings[5];
  CONST CHAR8  *Type4Strings[4];
  CONST CHAR8  *Type17Strings[3];
  CONST CHAR8  *NoStrings[1];

  Status = gBS->LocateProtocol (&gEfiSmbiosProtocolGuid, NULL, (VOID **)&Smbios);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "BpiR4Smbios: no SMBIOS protocol: %r\n", Status));
    return Status;
  }

  SetMem (&Id, sizeof (Id), 0);
  CollectIdentity (Table, &Id);
  UnicodeStrToAsciiStrS ((CONST CHAR16 *)PcdGetPtr (PcdFirmwareVersionString), BiosVersion, sizeof (BiosVersion));
  GetBuildDate (BiosDate, sizeof (BiosDate));
  AsciiSPrint (CpuVersion, sizeof (CpuVersion), "%dx ARM Cortex-A73 (MT7988A)", BPI_R4_CPU_COUNT);
  MemoryMiB   = DivU64x32 (RamSize, 1024 * 1024);
  MemoryKbEnd = (RamSize > 0) ? RShiftU64 (MT7988_DRAM_BASE + RamSize - 1, 10) : 0;

  //
  // Type 0: BIOS Information.
  //
  SetMem (&Type0, sizeof (Type0), 0);
  Type0.Hdr.Type         = SMBIOS_TYPE_BIOS_INFORMATION;
  Type0.Hdr.Length       = (UINT8)sizeof (Type0);
  Type0.Vendor           = 1;
  Type0.BiosVersion      = 2;
  Type0.BiosReleaseDate  = 3;
  Type0.BiosSize         = 0x02;   // the firmware volume of BL33, in MiB
  Type0Strings[0] = "Netrix";
  Type0Strings[1] = BiosVersion;
  Type0Strings[2] = BiosDate;
  Type0Strings[3] = NULL;
  Status = SmbiosAddRecord (Smbios, &Type0, sizeof (Type0), Type0Strings, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Type 1: System Information. The product name is the first line of the
  // front page banner (BpiR4FrontPageLib builds the rest of the layout).
  //
  SetMem (&Type1, sizeof (Type1), 0);
  Type1.Hdr.Type      = SMBIOS_TYPE_SYSTEM_INFORMATION;
  Type1.Hdr.Length    = (UINT8)sizeof (Type1);
  Type1.Manufacturer  = 1;
  Type1.ProductName   = 2;
  Type1.Version       = 3;
  Type1.SerialNumber  = 4;
  Type1.WakeUpType    = SystemWakeupTypePowerSwitch;
  Type1.SKUNumber     = 5;
  Type1.Family        = 6;
  Type1Strings[0] = Id.Manufacturer;
  Type1Strings[1] = Id.ProductName;
  Type1Strings[2] = Id.DeviceVersion;
  Type1Strings[3] = Id.SerialNumber;
  Type1Strings[4] = Id.PartNumber;
  Type1Strings[5] = "Banana Pi";
  Type1Strings[6] = NULL;
  Status = SmbiosAddRecord (Smbios, &Type1, sizeof (Type1), Type1Strings, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Type 2: Baseboard Information. The vendor of the EEPROM built the board.
  //
  SetMem (&Type2, sizeof (Type2), 0);
  Type2.Hdr.Type                          = SMBIOS_TYPE_BASEBOARD_INFORMATION;
  Type2.Hdr.Length                        = (UINT8)sizeof (Type2);
  Type2.Manufacturer                      = 1;
  Type2.ProductName                       = 2;
  Type2.Version                           = 3;
  Type2.SerialNumber                      = 4;
  Type2.FeatureFlag.Motherboard           = 1;
  Type2.FeatureFlag.Replaceable           = 1;
  Type2.BoardType                         = BaseBoardTypeMotherBoard;
  Type2.NumberOfContainedObjectHandles    = 0;
  Type2Strings[0] = Id.Vendor;
  Type2Strings[1] = Id.PartNumber;
  Type2Strings[2] = Id.DeviceVersion;
  Type2Strings[3] = Id.SerialNumber;
  Type2Strings[4] = NULL;
  Status = SmbiosAddRecord (Smbios, &Type2, sizeof (Type2), Type2Strings, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Type 4: Processor Information. One socket: the SoC.
  //
  SetMem (&Type4, sizeof (Type4), 0);
  Type4.Hdr.Type                    = SMBIOS_TYPE_PROCESSOR_INFORMATION;
  Type4.Hdr.Length                  = (UINT8)sizeof (Type4);
  Type4.Socket                      = 1;
  Type4.ProcessorType               = SMBIOS_PROCESSOR_TYPE_CENTRAL;
  Type4.ProcessorFamily             = ProcessorFamilyIndicatorFamily2;
  Type4.ProcessorManufacturer       = 2;
  Type4.ProcessorVersion            = 3;
  Type4.MaxSpeed                    = BPI_R4_CPU_MHZ;
  Type4.CurrentSpeed                = BPI_R4_CPU_MHZ;
  Type4.Status                      = SMBIOS_CPU_SOCKET_POPULATED | SMBIOS_CPU_STATUS_ENABLED;
  Type4.ProcessorUpgrade            = ProcessorUpgradeOther;
  Type4.L1CacheHandle               = 0xFFFF;
  Type4.L2CacheHandle               = 0xFFFF;
  Type4.L3CacheHandle               = 0xFFFF;
  Type4.CoreCount                   = BPI_R4_CPU_COUNT;
  Type4.EnabledCoreCount            = BPI_R4_CPU_COUNT;
  Type4.ThreadCount                 = BPI_R4_CPU_COUNT;
  Type4.ProcessorCharacteristics     = 0x0004;   // 64-bit capable
  Type4.ProcessorFamily2            = ProcessorFamilyARMv8;
  Type4Strings[0] = "SoC";
  Type4Strings[1] = "MediaTek";
  Type4Strings[2] = CpuVersion;
  Type4Strings[3] = NULL;
  Status = SmbiosAddRecord (Smbios, &Type4, sizeof (Type4), Type4Strings, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Type 16: Physical Memory Array. One array of soldered memory.
  //
  SetMem (&Type16, sizeof (Type16), 0);
  Type16.Hdr.Type                     = SMBIOS_TYPE_PHYSICAL_MEMORY_ARRAY;
  Type16.Hdr.Length                   = (UINT8)sizeof (Type16);
  Type16.Location                     = SMBIOS_MEMORY_ARRAY_ON_BOARD;
  Type16.Use                          = MemoryArrayUseSystemMemory;
  Type16.MemoryErrorCorrection        = MemoryErrorCorrectionNone;
  Type16.MaximumCapacity              = (MemoryMiB < 0x80000000ULL) ? (UINT32)MemoryMiB : (UINT32)0x80000000UL;
  Type16.ExtendedMaximumCapacity      = (MemoryMiB < 0x80000000ULL) ? 0 : MemoryMiB;
  Type16.MemoryErrorInformationHandle = 0xFFFF;
  Type16.NumberOfMemoryDevices        = 1;
  NoStrings[0] = NULL;
  Status = SmbiosAddRecord (Smbios, &Type16, sizeof (Type16), NoStrings, &ArrayHandle);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Type 17: Memory Device. DDR4, 32-bit data (2 x 16-bit devices), soldered.
  //
  SetMem (&Type17, sizeof (Type17), 0);
  Type17.Hdr.Type                     = SMBIOS_TYPE_MEMORY_DEVICE;
  Type17.Hdr.Length                   = (UINT8)sizeof (Type17);
  Type17.MemoryArrayHandle            = ArrayHandle;
  Type17.MemoryErrorInformationHandle = 0xFFFF;
  Type17.TotalWidth                   = 32;
  Type17.DataWidth                    = 32;
  Type17.Size                         = (MemoryMiB <= 0x7FFF) ? (UINT16)MemoryMiB : 0x7FFF;
  Type17.ExtendedSize                 = (MemoryMiB <= 0x7FFF) ? 0 : (UINT32)MemoryMiB;
  Type17.FormFactor                   = MemoryFormFactorRowOfChips;
  Type17.DeviceLocator                = 1;
  Type17.BankLocator                  = 2;
  Type17.MemoryType                   = MemoryTypeDdr4;
  Type17.TypeDetail.Synchronous       = 1;
  Type17Strings[0] = "Onboard";
  Type17Strings[1] = "Bank 0";
  Type17Strings[2] = NULL;
  Status = SmbiosAddRecord (Smbios, &Type17, sizeof (Type17), Type17Strings, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Type 19: Memory Array Mapped Address. The whole DRAM in kilobytes.
  //
  SetMem (&Type19, sizeof (Type19), 0);
  Type19.Hdr.Type           = SMBIOS_TYPE_MEMORY_ARRAY_MAPPED_ADDRESS;
  Type19.Hdr.Length         = (UINT8)sizeof (Type19);
  Type19.StartingAddress    = (UINT32)(MT7988_DRAM_BASE >> 10);
  Type19.EndingAddress      = (UINT32)MemoryKbEnd;
  Type19.MemoryArrayHandle  = ArrayHandle;
  Type19.PartitionWidth     = 1;
  Status = SmbiosAddRecord (Smbios, &Type19, sizeof (Type19), NoStrings, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Type 127: End of Table.
  //
  SetMem (&Type127, sizeof (Type127), 0);
  Type127.Hdr.Type   = SMBIOS_TYPE_END_OF_TABLE;
  Type127.Hdr.Length = (UINT8)sizeof (Type127);
  Status = SmbiosAddRecord (Smbios, &Type127, sizeof (Type127), NoStrings, NULL);

  DEBUG ((
    DEBUG_INFO,
    "BpiR4Smbios: %r, \"%a\" (\"%a\"/\"%a\"), %d MiB, array handle 0x%x\n",
    Status,
    Id.ProductName,
    Id.Manufacturer,
    Id.Vendor,
    (UINTN)MemoryMiB,
    (UINTN)ArrayHandle
    ));

  return Status;
}
