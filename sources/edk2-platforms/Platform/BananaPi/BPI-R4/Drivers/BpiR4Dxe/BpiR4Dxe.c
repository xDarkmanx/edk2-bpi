/** @file
  Banana Pi BPI-R4 platform driver.

  Reads the ID EEPROM (ONIE TlvInfo, see BpiR4BoardId.c) when the driver is
  dispatched, publishes the identity as SMBIOS tables (BpiR4Smbios.c) and
  prints what is known about the board when a boot option is about to start:
  the amount of RAM and the identity from the EEPROM. The front page of the
  boot manager takes its banner from the same SMBIOS tables.

  Board specific bring-up (device tree overlays, EEPROM MAC addresses for
  the network stack) will live here as well.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiLib.h>
#include <Pi/PiHob.h>
#include <Protocol/Smbios.h>

#include "BpiR4BoardId.h"
#include "BpiR4Smbios.h"

#define MT7988_DRAM_BASE  0x40000000UL

/**
  Total system memory published by the memory HOBs, starting from DRAM.
**/
STATIC
UINT64
GetRamSizeFromHobs (
  VOID
  )
{
  EFI_PEI_HOB_POINTERS  Hob;
  UINT64                Size = 0;

  Hob.Raw = GetHobList ();
  while ((Hob.Raw = GetNextHob (EFI_HOB_TYPE_RESOURCE_DESCRIPTOR, Hob.Raw)) != NULL) {
    if ((Hob.ResourceDescriptor->ResourceType == EFI_RESOURCE_SYSTEM_MEMORY) &&
        (Hob.ResourceDescriptor->PhysicalStart >= MT7988_DRAM_BASE))
    {
      Size += Hob.ResourceDescriptor->ResourceLength;
    }

    Hob.Raw = GET_NEXT_HOB (Hob);
  }

  return Size;
}

/**
  Called once, when BDS is about to launch a boot option: the consoles are
  up by that time, so this is the first place where a message is guaranteed
  to reach the serial terminal as regular console output.

  Prints what is known about the board: RAM from the memory HOBs, identity
  from the ID EEPROM (read when the driver was dispatched).
**/
STATIC
VOID
EFIAPI
OnReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  BPI_R4_BOARD_ID  BoardId;

  gBS->CloseEvent (Event);

  if (gST->ConOut == NULL) {
    return;
  }

  CopyMem (&BoardId, BpiR4BoardIdGet (), sizeof (BoardId));

  Print (
    L"Banana Pi BPI-R4 (MediaTek MT7988A), UEFI ready\n"
    L"  ID EEPROM: %s\n",
    BoardId.Status
    );

  if (BoardId.Valid) {
    Print (
      L"    0x21 Product Name      %s\n"
      L"    0x23 Serial Number     %s\n"
      L"    0x2B Manufacturer      %s\n"
      L"    0x2D Vendor            %s\n",
      BoardId.ProductName,
      BoardId.SerialNumber,
      BoardId.Manufacturer,
      BoardId.Vendor
      );

    if (BoardId.MacBase[0] != L'\0') {
      STATIC CONST CHAR16  * const GmacName[BPI_R4_GMAC_COUNT] = { L"switch", L"SFP1  ", L"SFP2  " };
      UINTN                Gmac;

      Print (L"    0x24 MAC Base          %s (%d allocated)\n", BoardId.MacBase, BoardId.MacCount);
      for (Gmac = 0; Gmac < BPI_R4_GMAC_COUNT; Gmac++) {
        Print (L"        GMAC%d (%s)        %s\n", Gmac, GmacName[Gmac], BoardId.Mac[Gmac]);
      }
    }
  }

  Print (
    L"    Memory installed      %d MiB\n\n",
    (UINTN)DivU64x32 (GetRamSizeFromHobs (), 1024 * 1024)
    );
}

/**
  The tables need the SMBIOS protocol, which is dispatched later than this
  driver (it runs from the DXE apriori file, so that the identity of the
  board exists before the drivers that take their MAC addresses from it).
**/
STATIC
VOID
EFIAPI
PublishSmbios (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS  Status;
  VOID        *Smbios;

  //
  // The notify fires for every protocol installed before SMBIOS shows up.
  //
  Status = gBS->LocateProtocol (&gEfiSmbiosProtocolGuid, NULL, &Smbios);
  if (EFI_ERROR (Status)) {
    return;
  }

  if (Event != NULL) {
    gBS->CloseEvent (Event);
  }

  Status = BpiR4SmbiosPublish (BpiR4BoardIdGet (), BpiR4BoardIdGetTable (), GetRamSizeFromHobs ());
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "%a: SMBIOS not published: %r\n", __func__, Status));
  }
}

EFI_STATUS
EFIAPI
BpiR4DxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT       Event;
  EFI_STATUS      Status;
  EFI_STATUS      BoardIdStatus;
  BPI_R4_BOARD_ID BoardId;
  VOID            *Registration;
  UINT64          RamSize;

  RamSize = GetRamSizeFromHobs ();
  DEBUG ((
    DEBUG_INFO,
    "%a: RAM seen by HOBs: %d MiB\n",
    __func__,
    (UINTN)DivU64x32 (RamSize, 1024 * 1024)
    ));

  //
  // The EEPROM is read once, here, right after Pcd: the identity of the board
  // has to exist before the SoC drivers that take their MAC addresses from
  // it are dispatched.
  //
  BoardIdStatus = BpiR4BoardIdLoad (&BoardId);
  if (EFI_ERROR (BoardIdStatus)) {
    DEBUG ((DEBUG_WARN, "%a: ID EEPROM not available: %r\n", __func__, BoardIdStatus));
  }

  //
  // SMBIOS has to be complete before the boot manager shows its front page,
  // and that happens before any boot: publishing as soon as the protocol
  // shows up is early enough.
  //
  Status = gBS->LocateProtocol (&gEfiSmbiosProtocolGuid, NULL, &Registration);
  if (!EFI_ERROR (Status)) {
    PublishSmbios (NULL, NULL);
    Status = EFI_SUCCESS;
  } else {
    Status = gBS->CreateEvent (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, PublishSmbios, NULL, &Event);
    if (!EFI_ERROR (Status)) {
      Status = gBS->RegisterProtocolNotify (&gEfiSmbiosProtocolGuid, Event, &Registration);
    }
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  OnReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &Event
                  );

  return Status;
}
