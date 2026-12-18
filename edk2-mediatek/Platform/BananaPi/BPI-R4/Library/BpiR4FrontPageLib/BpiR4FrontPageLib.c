/** @file
  Front page banner of the Banana Pi BPI-R4.

  UiApp builds the banner of its front page from SMBIOS in a fixed layout
  (line: left | right):

    1: product name          |
    2: CPU model             | CPU speed
    3: firmware version      | memory size
    4:                       |
    5:                       |

  and then asks the platform (FrontPageCustomizeLib, EDK2 patch 0001) for
  every slot. This library rearranges the lines into

    1: BananaPI BPI-R4
    2: Mediatek/Sinovoip
    3: 4x ARM Cortex-A73 (MT7988A)   | 1.80 GHz
    4: UEFI v0.0.1                   | 8192 MB RAM

  The order in which UiApp asks for the slots follows the SMBIOS table, not
  the line numbers, so the strings are not shuffled from slot to slot: they
  are built here from the same tables (and the firmware version PCD), in
  the format UiApp uses for speed and memory.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <IndustryStandard/SmBios.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/FrontPageCustomizeLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/Smbios.h>

#define BPI_R4_BANNER_STRING_MAX  128   // CHAR16, one banner line

typedef struct {
  EFI_STRING  Vendor;
  EFI_STRING  Cpu;
  EFI_STRING  Speed;
  EFI_STRING  Version;
  EFI_STRING  Memory;
} BPI_R4_BANNER;

STATIC BPI_R4_BANNER  mBanner;
STATIC BOOLEAN        mRead;

/**
  A fresh empty string in the pool.
**/
STATIC
EFI_STRING
EmptyString (
  VOID
  )
{
  return AllocateZeroPool (sizeof (CHAR16));
}

/**
  A fresh pool copy of a string (an empty string when Source is NULL).
**/
STATIC
EFI_STRING
CopyString (
  IN CONST CHAR16  *Source  OPTIONAL
  )
{
  if (Source == NULL) {
    return EmptyString ();
  }

  return AllocateCopyPool (StrSize (Source), Source);
}

/**
  The Index-th string of a record, or NULL when it is not present.
**/
STATIC
CONST CHAR8 *
OptionalString (
  IN CONST EFI_SMBIOS_TABLE_HEADER  *Record,
  IN UINT8                          Index
  )
{
  CONST CHAR8  *Text;

  if (Index == 0) {
    return NULL;
  }

  Text = (CONST CHAR8 *)Record + Record->Length;
  while (Index > 1) {
    if (*Text == '\0') {
      return NULL;   // end of the string set
    }

    Text += AsciiStrSize (Text);
    Index--;
  }

  return (*Text != '\0') ? Text : NULL;
}

/**
  Free a cached line.
**/
STATIC
VOID
FreeLine (
  IN OUT EFI_STRING  *Line
  )
{
  if (*Line != NULL) {
    FreePool (*Line);
  }

  *Line = NULL;
}

/**
  Free the cached banner lines.
**/
STATIC
VOID
FreeBanner (
  VOID
  )
{
  FreeLine (&mBanner.Vendor);
  FreeLine (&mBanner.Cpu);
  FreeLine (&mBanner.Speed);
  FreeLine (&mBanner.Version);
  FreeLine (&mBanner.Memory);
}

/**
  Build the banner lines from SMBIOS: system and baseboard manufacturer
  (type 1, 2), processor version and speed (type 4), memory (type 19), and
  the firmware version PCD (fallback: type 0 BIOS version, as in UiApp).
**/
STATIC
VOID
ReadBanner (
  VOID
  )
{
  EFI_STATUS               Status;
  EFI_SMBIOS_PROTOCOL      *Smbios;
  EFI_SMBIOS_HANDLE        Handle;
  EFI_SMBIOS_TABLE_HEADER  *Record;
  SMBIOS_TABLE_TYPE4       *Type4;
  SMBIOS_TABLE_TYPE19      *Type19;
  CONST CHAR8              *System;
  CONST CHAR8              *Board;
  CONST CHAR8              *Cpu;
  CONST CHAR8              *BiosVersion;
  CONST CHAR16             *FirmwareVersion;
  EFI_STRING               Text;
  UINTN                    Used;
  UINTN                    CpuMHz;
  UINT64                   MemoryKb;

  FreeBanner ();
  mRead = TRUE;

  System       = NULL;
  Board        = NULL;
  Cpu          = NULL;
  BiosVersion  = NULL;
  CpuMHz       = 0;
  MemoryKb     = 0;

  Status = gBS->LocateProtocol (&gEfiSmbiosProtocolGuid, NULL, (VOID **)&Smbios);
  if (!EFI_ERROR (Status)) {
    Handle = SMBIOS_HANDLE_PI_RESERVED;
    while (!EFI_ERROR (Smbios->GetNext (Smbios, &Handle, NULL, &Record, NULL))) {
      switch (Record->Type) {
        case SMBIOS_TYPE_BIOS_INFORMATION:
          BiosVersion = OptionalString (Record, ((SMBIOS_TABLE_TYPE0 *)Record)->BiosVersion);
          break;

        case SMBIOS_TYPE_SYSTEM_INFORMATION:
          System = OptionalString (Record, ((SMBIOS_TABLE_TYPE1 *)Record)->Manufacturer);
          break;

        case SMBIOS_TYPE_BASEBOARD_INFORMATION:
          Board = OptionalString (Record, ((SMBIOS_TABLE_TYPE2 *)Record)->Manufacturer);
          break;

        case SMBIOS_TYPE_PROCESSOR_INFORMATION:
          Type4 = (SMBIOS_TABLE_TYPE4 *)Record;
          //
          // The first processor whose socket is populated (status bit 6).
          //
          if ((Cpu == NULL) && ((Type4->Status & 0x40) != 0)) {
            Cpu    = OptionalString (Record, Type4->ProcessorVersion);
            CpuMHz = Type4->CurrentSpeed;
          }

          break;

        case SMBIOS_TYPE_MEMORY_ARRAY_MAPPED_ADDRESS:
          Type19 = (SMBIOS_TABLE_TYPE19 *)Record;
          if (Type19->StartingAddress != 0xFFFFFFFF) {
            MemoryKb += (UINT64)(Type19->EndingAddress - Type19->StartingAddress + 1);
          } else {
            MemoryKb += RShiftU64 (Type19->ExtendedEndingAddress - Type19->ExtendedStartingAddress + 1, 10);
          }

          break;

        default:
          break;
      }
    }
  }

  //
  // Vendor: "system manufacturer/baseboard manufacturer".
  //
  Text = AllocateZeroPool (BPI_R4_BANNER_STRING_MAX * sizeof (CHAR16));
  if (Text == NULL) {
    return;
  }

  mBanner.Vendor = Text;

  if (System != NULL) {
    AsciiStrToUnicodeStrS (System, Text, BPI_R4_BANNER_STRING_MAX);
  }

  if ((System != NULL) && (Board != NULL)) {
    StrCatS (Text, BPI_R4_BANNER_STRING_MAX, L"/");
  }

  if (Board != NULL) {
    Used = StrLen (Text);
    AsciiStrToUnicodeStrS (Board, Text + Used, BPI_R4_BANNER_STRING_MAX - Used);
  }

  //
  // CPU: the processor version string.
  //
  if (Cpu != NULL) {
    Text = AllocateZeroPool (BPI_R4_BANNER_STRING_MAX * sizeof (CHAR16));
    if (Text != NULL) {
      AsciiStrToUnicodeStrS (Cpu, Text, BPI_R4_BANNER_STRING_MAX);
    }

    mBanner.Cpu = Text;
  }

  //
  // Speed: "1.80 GHz", as UiApp formats it.
  //
  Text = AllocateZeroPool (32 * sizeof (CHAR16));
  if (Text != NULL) {
    if (CpuMHz >= 1000) {
      UnicodeSPrint (Text, 32 * sizeof (CHAR16), L"%d.%02d GHz", CpuMHz / 1000, (CpuMHz % 1000) / 10);
    } else {
      UnicodeSPrint (Text, 32 * sizeof (CHAR16), L"%d MHz", CpuMHz);
    }
  }

  mBanner.Speed = Text;

  //
  // Memory: "8192 MB RAM", as UiApp formats it (GB only from 1 TB on).
  //
  Text = AllocateZeroPool (32 * sizeof (CHAR16));
  if (Text != NULL) {
    if (MemoryKb < (1024ULL * 1024ULL * 1024ULL)) {
      UnicodeSPrint (Text, 32 * sizeof (CHAR16), L"%d MB RAM", (UINTN)RShiftU64 (MemoryKb, 10));
    } else {
      UnicodeSPrint (Text, 32 * sizeof (CHAR16), L"%d GB RAM", (UINTN)RShiftU64 (MemoryKb, 20));
    }
  }

  mBanner.Memory = Text;

  //
  // Firmware version: the PCD when set, else the BIOS version of type 0.
  //
  FirmwareVersion = (CONST CHAR16 *)PcdGetPtr (PcdFirmwareVersionString);
  if ((FirmwareVersion != NULL) && (FirmwareVersion[0] != L'\0')) {
    mBanner.Version = CopyString (FirmwareVersion);
  } else if (BiosVersion != NULL) {
    Text = AllocateZeroPool (BPI_R4_BANNER_STRING_MAX * sizeof (CHAR16));
    if (Text != NULL) {
      AsciiStrToUnicodeStrS (BiosVersion, Text, BPI_R4_BANNER_STRING_MAX);
    }

    mBanner.Version = Text;
  }
}

/**
  Rearrange the front page banner, see the file description.
**/
VOID
FrontPageCustomizeBanner (
  IN     UINTN       LineIndex,
  IN     BOOLEAN     LeftOrRight,
  IN OUT EFI_STRING  *BannerStr
  )
{
  CONST CHAR16  *Replacement;

  if ((BannerStr == NULL) || (*BannerStr == NULL)) {
    return;
  }

  //
  // UiApp asks for lines 4 and 5 before it walks the SMBIOS table: line 4
  // left opens every pass over the banner, so the lines are rebuilt there
  // (and on demand, should the order ever change).
  //
  if (!mRead || ((LineIndex == 4) && LeftOrRight)) {
    ReadBanner ();
  }

  Replacement = NULL;
  switch (LineIndex) {
    case 2:
      Replacement = LeftOrRight ? mBanner.Vendor : L"";
      break;

    case 3:
      Replacement = LeftOrRight ? mBanner.Cpu : mBanner.Speed;
      break;

    case 4:
      Replacement = LeftOrRight ? mBanner.Version : mBanner.Memory;
      break;

    default:
      break;
  }

  if (Replacement == NULL) {
    return;
  }

  //
  // UiApp frees only the string it gets back: the default line goes away here.
  //
  FreePool (*BannerStr);
  *BannerStr = CopyString (Replacement);
}
