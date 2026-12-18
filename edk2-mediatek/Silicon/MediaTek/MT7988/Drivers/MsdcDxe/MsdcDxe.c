/** @file
  MSDC (MediaTek SD/MMC controller) host driver for MT7988A.

  Exposes the SD card slot as EFI_SD_MMC_PASS_THRU_PROTOCOL. The card is
  identified by MsdcCard.c before the protocol is installed, so that SdDxe
  (MdeModulePkg/Bus/Sd/SdDxe) only has to read the card registers and do
  block I/O.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include "MsdcDxe.h"

#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/DevicePathLib.h>
#include <Protocol/DevicePath.h>

//
// There is one controller and one slot on the board.
//
#define MSDC_SLOT_COUNT  1

typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} MSDC_DEVICE_PATH;

typedef struct {
  MSDC_DEVICE_PATH             DevicePath;
  EFI_HANDLE                   Handle;
  MSDC_HOST                    Host;
  MSDC_CARD                    Card;
  UINT8                        PreviousSlot;
  BOOLEAN                      CardReady;
} MSDC_CONTEXT;

STATIC MSDC_CONTEXT  *mMsdc = NULL;

STATIC EFI_SD_MMC_PASS_THRU_PROTOCOL  mMsdcPassThru;

//
// Identifies the controller in the device path of the card
//
STATIC EFI_GUID  mMsdcDevicePathGuid = {
  0x4b1c0f2a, 0x7d3e, 0x4c58, { 0x9a, 0x21, 0x5e, 0x38, 0xb4, 0x6d, 0x02, 0x73 }
};

/**
  Send a command packet to the card.

  The transfer is completed synchronously; an Event, if given, is signalled
  before returning.
**/
STATIC
EFI_STATUS
EFIAPI
MsdcPassThru (
  IN     EFI_SD_MMC_PASS_THRU_PROTOCOL       *This,
  IN     UINT8                                Slot,
  IN OUT EFI_SD_MMC_PASS_THRU_COMMAND_PACKET  *Packet,
  IN     EFI_EVENT                            Event   OPTIONAL
  )
{
  MSDC_CONTEXT  *Private = mMsdc;
  EFI_STATUS    Status;
  VOID          *Buffer = NULL;
  UINT32        Length = 0;
  BOOLEAN       Write  = FALSE;

  if ((This == NULL) || (Packet == NULL) || (Packet->SdMmcCmdBlk == NULL) ||
      (Packet->SdMmcStatusBlk == NULL))
  {
    return EFI_INVALID_PARAMETER;
  }

  if ((This != &mMsdcPassThru) || (Slot >= MSDC_SLOT_COUNT)) {
    return EFI_INVALID_PARAMETER;
  }

  if (!Private->CardReady) {
    return EFI_NO_MEDIA;
  }

  if (Packet->InTransferLength > 0) {
    Buffer = Packet->InDataBuffer;
    Length = Packet->InTransferLength;
    Write  = FALSE;
  } else if (Packet->OutTransferLength > 0) {
    Buffer = Packet->OutDataBuffer;
    Length = Packet->OutTransferLength;
    Write  = TRUE;
  }

  if ((Length > 0) && (Buffer == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  Status                     = MsdcStartCommand (&Private->Host, Packet->SdMmcCmdBlk, Packet->SdMmcStatusBlk, Buffer, Length, Write, Packet->Timeout);
  Packet->TransactionStatus  = Status;

  if (Event != NULL) {
    gBS->SignalEvent (Event);
  }

  return Status;
}

/**
  Enumerate the slots: 0xFF on input yields slot 0; slot 0 on input yields
  EFI_NOT_FOUND, as it is the only one.
**/
STATIC
EFI_STATUS
EFIAPI
MsdcGetNextSlot (
  IN     EFI_SD_MMC_PASS_THRU_PROTOCOL  *This,
  IN OUT UINT8                          *Slot
  )
{
  MSDC_CONTEXT  *Private = mMsdc;

  if ((This == NULL) || (Slot == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if (*Slot == 0xFF) {
    if (!Private->CardReady) {
      return EFI_NOT_FOUND;
    }

    *Slot                 = 0;
    Private->PreviousSlot = 0;
    return EFI_SUCCESS;
  }

  if (*Slot == Private->PreviousSlot) {
    return EFI_NOT_FOUND;
  }

  return EFI_INVALID_PARAMETER;
}

/**
  Build the SD device path node for the slot.
**/
STATIC
EFI_STATUS
EFIAPI
MsdcBuildDevicePath (
  IN     EFI_SD_MMC_PASS_THRU_PROTOCOL  *This,
  IN     UINT8                          Slot,
  IN OUT EFI_DEVICE_PATH_PROTOCOL       **DevicePath
  )
{
  SD_DEVICE_PATH  *SdNode;

  if ((This == NULL) || (DevicePath == NULL) || (Slot >= MSDC_SLOT_COUNT)) {
    return EFI_INVALID_PARAMETER;
  }

  SdNode = AllocateZeroPool (sizeof (SD_DEVICE_PATH));
  if (SdNode == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  SdNode->Header.Type     = MESSAGING_DEVICE_PATH;
  SdNode->Header.SubType  = MSG_SD_DP;
  SetDevicePathNodeLength (&SdNode->Header, sizeof (SD_DEVICE_PATH));
  SdNode->SlotNumber      = Slot;

  *DevicePath = (EFI_DEVICE_PATH_PROTOCOL *)SdNode;

  return EFI_SUCCESS;
}

/**
  Map an SD device path node back onto the slot number.
**/
STATIC
EFI_STATUS
EFIAPI
MsdcGetSlotNumber (
  IN     EFI_SD_MMC_PASS_THRU_PROTOCOL  *This,
  IN     EFI_DEVICE_PATH_PROTOCOL       *DevicePath,
  OUT UINT8                            *Slot
  )
{
  if ((This == NULL) || (DevicePath == NULL) || (Slot == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if ((DevicePath->Type != MESSAGING_DEVICE_PATH) ||
      (DevicePath->SubType != MSG_SD_DP)         ||
      (DevicePathNodeLength (DevicePath) != sizeof (SD_DEVICE_PATH)))
  {
    return EFI_UNSUPPORTED;
  }

  *Slot = ((SD_DEVICE_PATH *)DevicePath)->SlotNumber;
  if (*Slot >= MSDC_SLOT_COUNT) {
    return EFI_NOT_FOUND;
  }

  return EFI_SUCCESS;
}

/**
  Reset the controller and bring the card back into transfer state.
**/
STATIC
EFI_STATUS
EFIAPI
MsdcResetDevice (
  IN EFI_SD_MMC_PASS_THRU_PROTOCOL  *This,
  IN UINT8                          Slot
  )
{
  MSDC_CONTEXT  *Private = mMsdc;
  EFI_STATUS    Status;

  if ((This == NULL) || (Slot >= MSDC_SLOT_COUNT)) {
    return EFI_INVALID_PARAMETER;
  }

  Status             = MsdcCardInit (&Private->Host, &Private->Card);
  Private->CardReady = !EFI_ERROR (Status);

  return Status;
}

STATIC EFI_SD_MMC_PASS_THRU_PROTOCOL  mMsdcPassThru = {
  1,                     // IoAlign: the FIFO code copes with any alignment
  MsdcPassThru,
  MsdcGetNextSlot,
  MsdcBuildDevicePath,
  MsdcGetSlotNumber,
  MsdcResetDevice
};

EFI_STATUS
EFIAPI
MsdcDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  mMsdc = AllocateZeroPool (sizeof (MSDC_CONTEXT));
  if (mMsdc == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  mMsdc->DevicePath.Vendor.Header.Type     = HARDWARE_DEVICE_PATH;
  mMsdc->DevicePath.Vendor.Header.SubType  = HW_VENDOR_DP;
  SetDevicePathNodeLength (&mMsdc->DevicePath.Vendor.Header, sizeof (VENDOR_DEVICE_PATH));
  CopyGuid (&mMsdc->DevicePath.Vendor.Guid, &mMsdcDevicePathGuid);
  SetDevicePathEndNode (&mMsdc->DevicePath.End);

  mMsdc->Host.Base       = (MSDC_REGS *)(UINTN)FixedPcdGet64 (PcdMsdcBaseAddress);
  mMsdc->Host.TopBase    = (MSDC_TOP_REGS *)(UINTN)FixedPcdGet64 (PcdMsdcTopBaseAddress);
  mMsdc->Host.SrcClkFreq = FixedPcdGet32 (PcdMsdcSourceClockHz);

  DEBUG ((
    DEBUG_INFO,
    "%a: MSDC at 0x%x, top 0x%x, source clock %u Hz\n",
    __func__,
    (UINTN)mMsdc->Host.Base,
    (UINTN)mMsdc->Host.TopBase,
    mMsdc->Host.SrcClkFreq
    ));

  //
  // Identify the card now. No card is not an error: the protocol is simply
  // not installed and SdDxe stays away. There is no hot-plug support yet.
  //
  Status           = MsdcCardInit (&mMsdc->Host, &mMsdc->Card);
  mMsdc->CardReady = !EFI_ERROR (Status);
  if (!mMsdc->CardReady) {
    DEBUG ((DEBUG_INFO, "%a: no usable SD card (%r)\n", __func__, Status));
    FreePool (mMsdc);
    mMsdc = NULL;
    return EFI_SUCCESS;
  }

  return gBS->InstallMultipleProtocolInterfaces (
                &mMsdc->Handle,
                &gEfiDevicePathProtocolGuid,
                &mMsdc->DevicePath,
                &gEfiSdMmcPassThruProtocolGuid,
                &mMsdcPassThru,
                NULL
                );
}
