/** @file
  gmac0 of MT7988A and the RJ45 port behind the built-in switch: the simple
  network protocol over Mt7988EthHw.

  One network interface, no interrupts: Transmit() returns once the frame
  has left the DMA, Receive() polls the RX ring, GetStatus() polls the PHY
  for the link (the managed network driver calls it from its media timer).
  The switch forwards every frame of the served port to the CPU, so the
  receive filters are kept in the mode data only.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include "Mt7988EthDxe.h"
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/Mt7988EthPlatformLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Guid/EventGroup.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleNetwork.h>

typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  MAC_ADDR_DEVICE_PATH        Mac;
  EFI_DEVICE_PATH_PROTOCOL    End;
} MT7988_ETH_DEVICE_PATH;

STATIC EFI_SIMPLE_NETWORK_PROTOCOL   mSnp;
STATIC EFI_SIMPLE_NETWORK_MODE       mMode;
STATIC MT7988_ETH_HW                 mHw;
STATIC MT7988_ETH_DEVICE_PATH        mDevicePath;
STATIC EFI_HANDLE                    mHandle;
STATIC UINT8                         mTxBounce[MT7988_ETH_MAX_FRAME_SIZE];
STATIC UINT8                         mRxBounce[MT7988_ETH_PKT_BUF_SIZE];
STATIC UINTN                         mPendingRx;   // a frame in mRxBounce not delivered yet

/**
  Frames of this class reach the CPU whatever the filters say; the mode
  data keeps track of what the caller asked for.
**/
STATIC
EFI_STATUS
EFIAPI
SnpReceiveFilters (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  IN UINT32                       Enable,
  IN UINT32                       Disable,
  IN BOOLEAN                      ResetMCastFilter,
  IN UINTN                        MCastFilterCnt   OPTIONAL,
  IN EFI_MAC_ADDRESS              *MCastFilter     OPTIONAL
  )
{
  EFI_SIMPLE_NETWORK_MODE  *Mode = This->Mode;
  UINTN                    Index;

  if (Mode->State == EfiSimpleNetworkStopped) {
    return EFI_NOT_STARTED;
  }

  if (((Enable | Disable) & ~Mode->ReceiveFilterMask) != 0) {
    return EFI_INVALID_PARAMETER;
  }

  if (MCastFilterCnt > Mode->MaxMCastFilterCount) {
    return EFI_INVALID_PARAMETER;
  }

  if (((Enable & EFI_SIMPLE_NETWORK_RECEIVE_MULTICAST) != 0) &&
      ((MCastFilterCnt == 0) || (MCastFilter == NULL)))
  {
    return EFI_INVALID_PARAMETER;
  }

  if (ResetMCastFilter) {
    Mode->MCastFilterCount = 0;
  }

  for (Index = 0; (Index < MCastFilterCnt) && (Index < Mode->MaxMCastFilterCount); Index++) {
    CopyMem (&Mode->MCastFilter[Index], &MCastFilter[Index], sizeof (EFI_MAC_ADDRESS));
  }

  Mode->MCastFilterCount   = (UINT32)Index;
  Mode->ReceiveFilterSetting = (Mode->ReceiveFilterSetting | Enable) & ~Disable;
  return EFI_SUCCESS;
}

STATIC
VOID
SetMacRegisters (
  VOID
  )
{
  CONST EFI_MAC_ADDRESS  *Mac = &mHw.MacAddress;

  MmioWrite32 (
    MT7988_ETH_GDMA1_BASE + MT7988_ETH_GDMA_MAC_MSB,
    ((UINT32)Mac->Addr[0] << 8) | Mac->Addr[1]
    );
  MmioWrite32 (
    MT7988_ETH_GDMA1_BASE + MT7988_ETH_GDMA_MAC_LSB,
    ((UINT32)Mac->Addr[2] << 24) | ((UINT32)Mac->Addr[3] << 16) |
    ((UINT32)Mac->Addr[4] << 8) | Mac->Addr[5]
    );
}

STATIC
EFI_STATUS
EFIAPI
SnpStationAddress (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  IN BOOLEAN                      Reset,
  IN EFI_MAC_ADDRESS              *New    OPTIONAL
  )
{
  EFI_SIMPLE_NETWORK_MODE  *Mode = This->Mode;

  if (Mode->State == EfiSimpleNetworkStopped) {
    return EFI_NOT_STARTED;
  }

  if (Reset) {
    CopyMem (&Mode->CurrentAddress, &Mode->PermanentAddress, sizeof (EFI_MAC_ADDRESS));
  } else {
    if (New == NULL) {
      return EFI_INVALID_PARAMETER;
    }

    if (!Mode->MacAddressChangeable) {
      return EFI_UNSUPPORTED;
    }

    if ((New->Addr[0] & 0x01) != 0) {
      return EFI_INVALID_PARAMETER;
    }

    CopyMem (&Mode->CurrentAddress, New, sizeof (EFI_MAC_ADDRESS));
  }

  CopyMem (&mHw.MacAddress, &Mode->CurrentAddress, sizeof (EFI_MAC_ADDRESS));
  SetMacRegisters ();
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SnpStart (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This
  )
{
  switch (This->Mode->State) {
    case EfiSimpleNetworkStopped:
      This->Mode->State = EfiSimpleNetworkStarted;
      return EFI_SUCCESS;
    case EfiSimpleNetworkStarted:
      return EFI_ALREADY_STARTED;
    case EfiSimpleNetworkInitialized:
      return EFI_SUCCESS;
    default:
      return EFI_DEVICE_ERROR;
  }
}

STATIC
EFI_STATUS
EFIAPI
SnpStop (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This
  )
{
  EFI_STATUS  Status;

  switch (This->Mode->State) {
    case EfiSimpleNetworkStopped:
      return EFI_NOT_STARTED;
    case EfiSimpleNetworkInitialized:
      Status = mSnp.Shutdown (This);
      if (EFI_ERROR (Status)) {
        return Status;
      }
      break;
    default:
      break;
  }

  This->Mode->State = EfiSimpleNetworkStopped;
  return EFI_SUCCESS;
}

/**
  The frame engine and the rings are reset and restarted, the first link
  sample goes into the mode data.
**/
STATIC
EFI_STATUS
SnpRestart (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This
  )
{
  EFI_STATUS  Status;

  Status = Mt7988EthHwRestart (&mHw);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  SetMacRegisters ();
  This->Mode->MediaPresent = Mt7988EthHwLinkUpdate (&mHw);
  This->Mode->State        = EfiSimpleNetworkInitialized;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SnpInitialize (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  IN UINTN                        ExtraRxBufferSize  OPTIONAL,
  IN UINTN                        ExtraTxBufferSize  OPTIONAL
  )
{
  if (This->Mode->State == EfiSimpleNetworkStopped) {
    return EFI_NOT_STARTED;
  }

  return SnpRestart (This);
}

STATIC
EFI_STATUS
EFIAPI
SnpReset (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  IN BOOLEAN                      ExtendedVerification
  )
{
  if (This->Mode->State == EfiSimpleNetworkStopped) {
    return EFI_NOT_STARTED;
  }

  return SnpRestart (This);
}

STATIC
EFI_STATUS
EFIAPI
SnpShutdown (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This
  )
{
  switch (This->Mode->State) {
    case EfiSimpleNetworkStopped:
      return EFI_NOT_STARTED;
    case EfiSimpleNetworkStarted:
      return EFI_SUCCESS;
    case EfiSimpleNetworkInitialized:
      break;
    default:
      return EFI_DEVICE_ERROR;
  }

  Mt7988EthHwStop (&mHw);
  mPendingRx         = 0;
  This->Mode->State  = EfiSimpleNetworkStarted;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SnpStatistics (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  IN BOOLEAN                      Reset,
  IN OUT UINTN                    *StatisticsSize   OPTIONAL,
  OUT EFI_NETWORK_STATISTICS      *StatisticsTable  OPTIONAL
  )
{
  return EFI_UNSUPPORTED;
}

STATIC
EFI_STATUS
EFIAPI
SnpMCastIpToMac (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  IN BOOLEAN                      IPv6,
  IN EFI_IP_ADDRESS               *IP,
  OUT EFI_MAC_ADDRESS             *MAC
  )
{
  if ((IP == NULL) || (MAC == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if (IPv6) {
    return EFI_UNSUPPORTED;
  }

  ZeroMem (MAC, sizeof (*MAC));
  MAC->Addr[0] = 0x01;
  MAC->Addr[1] = 0x00;
  MAC->Addr[2] = 0x5E;
  MAC->Addr[3] = IP->v4.Addr[1] & 0x7F;
  MAC->Addr[4] = IP->v4.Addr[2];
  MAC->Addr[5] = IP->v4.Addr[3];
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SnpNvData (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  IN BOOLEAN                      ReadWrite,
  IN UINTN                        Offset,
  IN UINTN                        BufferSize,
  IN OUT VOID                     *Buffer
  )
{
  return EFI_UNSUPPORTED;
}

/**
  The link state lives in the mode data; the caller's media timer calls
  this periodically. Transmit is synchronous, so there is never a buffer
  to hand back.
**/
STATIC
EFI_STATUS
EFIAPI
SnpGetStatus (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  OUT UINT32                      *InterruptStatus OPTIONAL,
  OUT VOID                        **TxBuf           OPTIONAL
  )
{
  if (This->Mode->State != EfiSimpleNetworkInitialized) {
    return EFI_NOT_STARTED;
  }

  if (InterruptStatus != NULL) {
    *InterruptStatus = 0;
  }

  if (TxBuf != NULL) {
    *TxBuf = NULL;
  }

  This->Mode->MediaPresent = Mt7988EthHwLinkUpdate (&mHw);
  return EFI_SUCCESS;
}

/**
  With HeaderSize zero the buffer holds the complete frame and the three
  optional parameters override single header fields; otherwise the buffer
  holds the payload and the header is built here from DestAddr, SrcAddr
  and Protocol.
**/
STATIC
EFI_STATUS
EFIAPI
SnpTransmit (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  IN UINTN                        HeaderSize,
  IN UINTN                        BufferSize,
  IN VOID                         *Buffer,
  IN EFI_MAC_ADDRESS              *SrcAddr   OPTIONAL,
  IN EFI_MAC_ADDRESS              *DestAddr  OPTIONAL,
  IN UINT16                       *Protocol  OPTIONAL
  )
{
  EFI_SIMPLE_NETWORK_MODE  *Mode = This->Mode;
  EFI_STATUS               Status;
  UINTN                    Total;

  if (Mode->State != EfiSimpleNetworkInitialized) {
    return EFI_NOT_STARTED;
  }

  if ((BufferSize > 0) && (Buffer == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if (HeaderSize == 1) {
    return EFI_INVALID_PARAMETER;
  }

  if (HeaderSize != 0) {
    if (HeaderSize != Mode->MediaHeaderSize) {
      return EFI_INVALID_PARAMETER;
    }

    if ((DestAddr == NULL) || (Protocol == NULL)) {
      return EFI_INVALID_PARAMETER;
    }

    Total = Mode->MediaHeaderSize + BufferSize;
    if (Total > MT7988_ETH_MAX_FRAME_SIZE) {
      return EFI_INVALID_PARAMETER;
    }

    CopyMem (&mTxBounce[0], DestAddr, 6);
    CopyMem (&mTxBounce[6], (SrcAddr != NULL) ? SrcAddr : &Mode->CurrentAddress, 6);
    mTxBounce[12] = (UINT8)(*Protocol >> 8);
    mTxBounce[13] = (UINT8)*Protocol;
    if (BufferSize > 0) {
      CopyMem (&mTxBounce[Mode->MediaHeaderSize], Buffer, BufferSize);
    }
  } else {
    if (BufferSize < Mode->MediaHeaderSize) {
      return EFI_INVALID_PARAMETER;
    }

    if (BufferSize > MT7988_ETH_MAX_FRAME_SIZE) {
      return EFI_INVALID_PARAMETER;
    }

    Total = BufferSize;
    CopyMem (mTxBounce, Buffer, BufferSize);
    if (DestAddr != NULL) {
      CopyMem (&mTxBounce[0], DestAddr, 6);
    }

    if (SrcAddr != NULL) {
      CopyMem (&mTxBounce[6], SrcAddr, 6);
    }

    if (Protocol != NULL) {
      mTxBounce[12] = (UINT8)(*Protocol >> 8);
      mTxBounce[13] = (UINT8)*Protocol;
    }
  }

  Status = Mt7988EthHwTransmit (&mHw, mTxBounce, Total);
  //
  // The frame is gone once the DMA took it: EFI_NOT_READY and EFI_TIMEOUT
  // of the hardware layer mean the transmitter did not take it.
  //
  return (Status == EFI_NOT_READY) ? EFI_DEVICE_ERROR : Status;
}

/**
  A frame that does not fit the caller's buffer stays in the bounce buffer
  until the caller comes back with a larger one.
**/
STATIC
EFI_STATUS
EFIAPI
SnpReceive (
  IN EFI_SIMPLE_NETWORK_PROTOCOL  *This,
  OUT UINTN                       *HeaderSize  OPTIONAL,
  IN OUT UINTN                    *BufferSize,
  OUT VOID                        *Buffer      OPTIONAL,
  OUT EFI_MAC_ADDRESS             *SrcAddr     OPTIONAL,
  OUT EFI_MAC_ADDRESS             *DestAddr    OPTIONAL,
  OUT UINT16                      *Protocol    OPTIONAL
  )
{
  EFI_SIMPLE_NETWORK_MODE  *Mode = This->Mode;
  EFI_STATUS               Status;
  UINTN                    Length;

  if (Mode->State != EfiSimpleNetworkInitialized) {
    return EFI_NOT_STARTED;
  }

  if ((BufferSize == NULL) || ((*BufferSize > 0) && (Buffer == NULL))) {
    return EFI_INVALID_PARAMETER;
  }

  if (mPendingRx == 0) {
    Length = sizeof (mRxBounce);
    Status = Mt7988EthHwReceive (&mHw, mRxBounce, &Length);
    if (Status != EFI_SUCCESS) {
      return Status;
    }

    mPendingRx = Length;
  }

  if (*BufferSize < mPendingRx) {
    *BufferSize = mPendingRx;
    return EFI_BUFFER_TOO_SMALL;
  }

  if (Buffer != NULL) {
    CopyMem (Buffer, mRxBounce, mPendingRx);
  }

  if (HeaderSize != NULL) {
    *HeaderSize = Mode->MediaHeaderSize;
  }

  if (DestAddr != NULL) {
    CopyMem (DestAddr, &mRxBounce[0], 6);
  }

  if (SrcAddr != NULL) {
    CopyMem (SrcAddr, &mRxBounce[6], 6);
  }

  if (Protocol != NULL) {
    *Protocol = (UINT16)((mRxBounce[12] << 8) | mRxBounce[13]);
  }

  *BufferSize = mPendingRx;
  mPendingRx  = 0;
  return EFI_SUCCESS;
}

/**
  The interface: hardware up, the protocols installed.
**/
STATIC
EFI_STATUS
Mt7988EthRegister (
  VOID
  )
{
  EFI_STATUS      Status;
  EFI_MAC_ADDRESS Mac;
  UINT32          SwitchPort;

  SwitchPort = FixedPcdGet8 (PcdMt7988EthSwitchPort);
  if (SwitchPort >= MT7988_ETH_GSW_NUM_PHYS) {
    DEBUG ((DEBUG_WARN, "Mt7988Eth: switch port %u does not exist, using port 0\n", SwitchPort));
    SwitchPort = 0;
  }

  Status = Mt7988EthPlatformGetMacAddress (MT7988_ETH_GMAC_SWITCH, &Mac);
  if (EFI_ERROR (Status)) {
    // Nothing to inherit from the board: a locally administered address.
    ZeroMem (&Mac, sizeof (Mac));
    Mac.Addr[0] = 0x02;
    Mac.Addr[5] = 0x01;
    DEBUG ((DEBUG_WARN, "Mt7988Eth: the board has no MAC for gmac0, using a local one\n"));
  }

  Status = Mt7988EthHwPrepare (&mHw, SwitchPort, &Mac);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  CopyMem (&mMode.PermanentAddress, &Mac, sizeof (Mac));
  CopyMem (&mMode.CurrentAddress, &Mac, sizeof (Mac));
  SetMem (&mMode.BroadcastAddress, sizeof (EFI_MAC_ADDRESS), 0xFF);
  mMode.State                = EfiSimpleNetworkStopped;
  mMode.HwAddressSize        = 6;
  mMode.MediaHeaderSize      = 14;
  mMode.MaxPacketSize        = 1500;
  mMode.NvRamSize            = 0;
  mMode.NvRamAccessSize      = 0;
  mMode.ReceiveFilterMask    = EFI_SIMPLE_NETWORK_RECEIVE_UNICAST |
                               EFI_SIMPLE_NETWORK_RECEIVE_MULTICAST |
                               EFI_SIMPLE_NETWORK_RECEIVE_BROADCAST |
                               EFI_SIMPLE_NETWORK_RECEIVE_PROMISCUOUS |
                               EFI_SIMPLE_NETWORK_RECEIVE_PROMISCUOUS_MULTICAST;
  mMode.ReceiveFilterSetting = EFI_SIMPLE_NETWORK_RECEIVE_UNICAST | EFI_SIMPLE_NETWORK_RECEIVE_BROADCAST;
  mMode.MaxMCastFilterCount  = MAX_MCAST_FILTER_CNT;
  mMode.IfType               = MT7988_ETH_IF_TYPE_ETHERNET;
  mMode.MacAddressChangeable = TRUE;
  mMode.MultipleTxSupported  = FALSE;
  mMode.MediaPresentSupported = TRUE;
  mMode.MediaPresent         = FALSE;

  mSnp.Revision      = EFI_SIMPLE_NETWORK_PROTOCOL_REVISION;
  mSnp.Start         = SnpStart;
  mSnp.Stop          = SnpStop;
  mSnp.Initialize    = SnpInitialize;
  mSnp.Reset         = SnpReset;
  mSnp.Shutdown      = SnpShutdown;
  mSnp.ReceiveFilters = SnpReceiveFilters;
  mSnp.StationAddress = SnpStationAddress;
  mSnp.Statistics    = SnpStatistics;
  mSnp.MCastIpToMac  = SnpMCastIpToMac;
  mSnp.NvData        = SnpNvData;
  mSnp.GetStatus     = SnpGetStatus;
  mSnp.Transmit      = SnpTransmit;
  mSnp.Receive       = SnpReceive;
  mSnp.Mode          = &mMode;

  mDevicePath.Vendor.Header.Type    = HARDWARE_DEVICE_PATH;
  mDevicePath.Vendor.Header.SubType = HW_VENDOR_DP;
  SetDevicePathNodeLength (&mDevicePath.Vendor, sizeof (mDevicePath.Vendor));
  CopyGuid (&mDevicePath.Vendor.Guid, &gMt7988EthDeviceGuid);
  mDevicePath.Mac.Header.Type     = MESSAGING_DEVICE_PATH;
  mDevicePath.Mac.Header.SubType  = MSG_MAC_ADDR_DP;
  SetDevicePathNodeLength (&mDevicePath.Mac, sizeof (mDevicePath.Mac));
  CopyMem (&mDevicePath.Mac.MacAddress, &Mac, sizeof (Mac));
  mDevicePath.Mac.IfType          = mMode.IfType;
  SetDevicePathEndNode (&mDevicePath.End);

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &mHandle,
                  &gEfiSimpleNetworkProtocolGuid,
                  &mSnp,
                  &gEfiDevicePathProtocolGuid,
                  &mDevicePath,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Mt7988Eth: protocols not installed: %r\n", Status));
    return Status;
  }

  DEBUG ((DEBUG_INFO, "Mt7988Eth: gmac0 ready, RJ45 port %u of the switch\n", SwitchPort));
  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
OnEndOfDxe (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);
  Mt7988EthRegister ();
}

EFI_STATUS
EFIAPI
Mt7988EthDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS      Status;
  EFI_MAC_ADDRESS Mac;
  EFI_EVENT       Event;

  //
  // The board may publish the identity later than this driver runs (the
  // board driver of the BPI-R4 waits for the SMBIOS protocol): then the
  // whole bring-up waits for EndOfDxe, which the boot manager signals
  // before it connects the network stack.
  //
  Status = Mt7988EthPlatformGetMacAddress (MT7988_ETH_GMAC_SWITCH, &Mac);
  if (Status == EFI_NOT_READY) {
    Status = gBS->CreateEventEx (
                    EVT_NOTIFY_SIGNAL,
                    TPL_CALLBACK,
                    OnEndOfDxe,
                    NULL,
                    &gEfiEndOfDxeEventGroupGuid,
                    &Event
                    );
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Mt7988Eth: no EndOfDxe event: %r\n", Status));
      return Status;
    }

    return EFI_SUCCESS;
  }

  return Mt7988EthRegister ();
}
