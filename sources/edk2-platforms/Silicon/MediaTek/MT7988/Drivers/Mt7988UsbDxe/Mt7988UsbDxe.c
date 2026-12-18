/** @file
  USB host of MT7988A (ssusb1): clocks, T-PHY, IP port control and the
  registration of the xHCI as a non-discoverable device.

  BPI-R4 has one USB controller in use, ssusb1 ("usb@11200000"): one USB2
  and one USB3 port behind a T-PHY. The xHCI itself is driven by the generic
  XhciDxe of MdeModulePkg, which expects a PCI I/O device: this driver only
  brings the hardware up and registers it, NonDiscoverablePciDeviceDxe
  provides the EFI_PCI_IO_PROTOCOL in between.

  The register sequences follow the kernel's xhci-mtk.c (IPPC) and the
  order of its probe(): clocks, PHY init, IPPC reset and host enable, PHY
  power on, then the xHCI reset that XhciDxe does on its own.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include "Mt7988UsbDxe.h"

#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/NonDiscoverableDeviceRegistrationLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>

#include <Protocol/BlockIo.h>
#include <Protocol/PciIo.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/Usb2HostController.h>
#include <Protocol/UsbIo.h>

#define USB_STS_POLL_US     100
#define USB_STS_TIMEOUT_US  20000

STATIC EFI_HANDLE  mXhciHandle = NULL;

/**
  Count the handles carrying ProtocolGuid.
**/
STATIC
UINTN
CountHandles (
  IN EFI_GUID  *ProtocolGuid
  )
{
  EFI_HANDLE  *Handles;
  UINTN       Count;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, ProtocolGuid, NULL, &Count, &Handles))) {
    return 0;
  }

  FreePool (Handles);
  return Count;
}

/**
  Print how far the USB stack got: USB devices, disks and file systems.
**/
STATIC
VOID
UsbDiagReport (
  IN CONST CHAR8  *Stage
  )
{
  DEBUG ((
    DEBUG_INFO,
    "Mt7988Usb: diag: %a: USB I/O devices %u, block devices %u, file systems %u\n",
    Stage,
    CountHandles (&gEfiUsbIoProtocolGuid),
    CountHandles (&gEfiBlockIoProtocolGuid),
    CountHandles (&gEfiSimpleFileSystemProtocolGuid)
    ));
}

/**
  Enable a PLL together with all of its output dividers.

  @param[in]  Offset  CON0 offset of the PLL inside APMIXED
  @param[in]  Name    Name for the log
**/
STATIC
VOID
UsbPllEnable (
  IN UINT32       Offset,
  IN CONST CHAR8  *Name
  )
{
  UINT32  Before;
  UINT32  After;

  Before = MmioRead32 (MT7988_APMIXED_BASE + Offset);
  MmioWrite32 (MT7988_APMIXED_BASE + Offset, Before | MT7988_PLL_EN_MASK | MT7988_PLL_DIV_RSTB);
  After = MmioRead32 (MT7988_APMIXED_BASE + Offset);
  DEBUG ((DEBUG_INFO, "Mt7988Usb: PLL %a CON0 0x%08x -> 0x%08x\n", Name, Before, After));
}

/**
  Enable the clocks of ssusb1: the TOPCKGEN gates of the parent muxes first,
  then the INFRACFG gates of the controller and of the two PHY ports.
**/
STATIC
VOID
UsbEnableClocks (
  VOID
)
{
  UINT32  Sta;
  UINT32  Cfg6;
  UINT32  Cfg7;
  UINT32  Cfg8;

  //
  // The PLLs and all their output dividers first, as mtk_pll_prepare does.
  //
  UsbPllEnable (MT7988_MPLL_CON0, "mpll");
  UsbPllEnable (MT7988_MMPLL_CON0, "mmpll");
  UsbPllEnable (MT7988_NET1PLL_CON0, "net1pll");
  MicroSecondDelay (20);

  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_6_CLR, MT7988_CLK_TOP_USB_SYS_P1_SEL | MT7988_CLK_TOP_USB_XHCI_P1_SEL);
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_7_CLR, MT7988_CLK_TOP_USB_FRMCNT_P1_SEL);
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_8_CLR, MT7988_CLK_TOP_USB_PHY_SEL);

  MmioWrite32 (MT7988_INFRACFG_BASE + MT7988_INFRA3_CLK_CLR, MT7988_CLK_INFRA3_USB_MASK);

  //
  // A set bit in the status registers still means "gated".
  //
  Sta = MmioRead32 (MT7988_INFRACFG_BASE + MT7988_INFRA3_CLK_STA) & MT7988_CLK_INFRA3_USB_MASK;
  Cfg6 = MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_6_STA);
  Cfg7 = MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_7_STA);
  Cfg8 = MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_8_STA);

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Usb: clocks: INFRA3 gated 0x%x, mux parents sys %u xhci %u frmcnt %u phy %u, TOPCKGEN gated 0x%x 0x%x 0x%x\n",
    Sta,
    (Cfg6 & MT7988_CLK_TOP_USB_SYS_P1_MUX) ? 1 : 0,
    (Cfg6 & MT7988_CLK_TOP_USB_XHCI_P1_MUX) ? 1 : 0,
    (Cfg7 & MT7988_CLK_TOP_USB_FRMCNT_P1_MUX) ? 1 : 0,
    (Cfg8 & MT7988_CLK_TOP_USB_PHY_SEL_MUX) ? 1 : 0,
    Cfg6 & (MT7988_CLK_TOP_USB_SYS_P1_SEL | MT7988_CLK_TOP_USB_XHCI_P1_SEL),
    Cfg7 & MT7988_CLK_TOP_USB_FRMCNT_P1_SEL,
    Cfg8 & MT7988_CLK_TOP_USB_PHY_SEL
    ));

  if ((Sta != 0) || (Cfg6 & (MT7988_CLK_TOP_USB_SYS_P1_SEL | MT7988_CLK_TOP_USB_XHCI_P1_SEL)) ||
      (Cfg7 & MT7988_CLK_TOP_USB_FRMCNT_P1_SEL) || (Cfg8 & MT7988_CLK_TOP_USB_PHY_SEL))
  {
    DEBUG ((DEBUG_ERROR, "Mt7988Usb: some USB clocks are still gated\n"));
  }
}

/**
  Reset the controller IP and power on the host with all its ports.
  Port of xhci_mtk_ssusb_config() and xhci_mtk_host_enable() of xhci-mtk.c.

  @param[in]   Ippc  Base of the IP port control block
  @param[out]  Cap   Contents of IPPC_IP_XHCI_CAP (number of U3/U2 ports)

  @retval EFI_SUCCESS      All clock domains are stable
  @retval EFI_TIMEOUT      They did not become stable within 20 ms
**/
STATIC
EFI_STATUS
UsbHostEnable (
  IN   UINTN   Ippc,
  OUT  UINT32  *Cap
  )
{
  UINT32  Reg;
  UINT32  Check;
  UINT32  NumU3;
  UINT32  NumU2;
  UINT32  Port;
  UINTN   Try;

  //
  // Reset the whole IP.
  //
  MmioOr32 (Ippc + MT7988_IPPC_IP_PW_CTRL0, MT7988_IPPC_CTRL0_IP_SW_RST);
  MicroSecondDelay (1);
  MmioAnd32 (Ippc + MT7988_IPPC_IP_PW_CTRL0, ~MT7988_IPPC_CTRL0_IP_SW_RST);

  //
  // The device IP is powered on by default; power it down, otherwise the
  // host IP can't go to sleep later (Linux does the same).
  //
  MmioOr32 (Ippc + MT7988_IPPC_IP_PW_CTRL2, MT7988_IPPC_CTRL2_IP_DEV_PDN);

  *Cap = MmioRead32 (Ippc + MT7988_IPPC_IP_XHCI_CAP);
  NumU3 = *Cap & 0xFF;
  NumU2 = (*Cap >> 8) & 0xFF;
  DEBUG ((DEBUG_INFO, "Mt7988Usb: IPPC cap 0x%x: %u USB2 port(s), %u USB3 port(s)\n", *Cap, NumU2, NumU3));

  if (NumU3 > MT7988_USB_MAX_PORTS_PER_SPEED) {
    NumU3 = MT7988_USB_MAX_PORTS_PER_SPEED;
  }

  if (NumU2 > MT7988_USB_MAX_PORTS_PER_SPEED) {
    NumU2 = MT7988_USB_MAX_PORTS_PER_SPEED;
  }

  //
  // Power on the host IP and all its ports, selected for host mode.
  //
  MmioAnd32 (Ippc + MT7988_IPPC_IP_PW_CTRL1, ~MT7988_IPPC_CTRL1_IP_HOST_PDN);

  for (Port = 0; Port < NumU3; Port++) {
    MmioAndThenOr32 (
      Ippc + MT7988_IPPC_U3_CTRL (Port),
      ~(MT7988_IPPC_CTRL_PORT_PDN | MT7988_IPPC_CTRL_PORT_DIS),
      MT7988_IPPC_CTRL_PORT_HOST_SEL
      );
  }

  for (Port = 0; Port < NumU2; Port++) {
    MmioAndThenOr32 (
      Ippc + MT7988_IPPC_U2_CTRL (Port),
      ~(MT7988_IPPC_CTRL_PORT_PDN | MT7988_IPPC_CTRL_PORT_DIS),
      MT7988_IPPC_CTRL_PORT_HOST_SEL
      );
  }

  //
  // Wait until the clocks are stable and the clock domain resets are
  // inactive: all the status bits must read 1 (the names of the U3 MAC and
  // xHCI bits are misleading, the kernel waits for them to be set too).
  //
  Check = MT7988_IPPC_STS1_SYSPLL_STABLE | MT7988_IPPC_STS1_REF_RST |
          MT7988_IPPC_STS1_SYS125_RST | MT7988_IPPC_STS1_XHCI_RST;
  if (NumU3 > 0) {
    Check |= MT7988_IPPC_STS1_U3_MAC_RST;
  }

  for (Try = 0; Try < USB_STS_TIMEOUT_US / USB_STS_POLL_US; Try++) {
    Reg = MmioRead32 (Ippc + MT7988_IPPC_IP_PW_STS1);
    if ((Reg & Check) == Check) {
      DEBUG ((DEBUG_INFO, "Mt7988Usb: host enabled, IPPC status 0x%x\n", Reg));
      return EFI_SUCCESS;
    }

    MicroSecondDelay (USB_STS_POLL_US);
  }

  DEBUG ((DEBUG_ERROR, "Mt7988Usb: clocks are not stable, IPPC status 0x%x\n", Reg));
  return EFI_TIMEOUT;
}

/**
  Initialization callback of the non-discoverable device: run by
  NonDiscoverablePciDeviceDxe when XhciDxe enables the controller, right
  before the first access to the xHCI registers.
**/
STATIC
EFI_STATUS
EFIAPI
Mt7988XhciInitialize (
  IN NON_DISCOVERABLE_DEVICE  *This
  )
{
  EFI_STATUS  Status;
  UINTN       Mac;
  UINTN       Ippc;
  UINT32      Cap;
  UINT32      Reg;

  if ((This->Resources[0].Desc != ACPI_ADDRESS_SPACE_DESCRIPTOR) ||
      (This->Resources[1].Desc != ACPI_ADDRESS_SPACE_DESCRIPTOR))
  {
    return EFI_INVALID_PARAMETER;
  }

  Mac  = (UINTN)This->Resources[0].AddrRangeMin;
  Ippc = (UINTN)This->Resources[1].AddrRangeMin;
  DEBUG ((DEBUG_INFO, "Mt7988Usb: xHCI at 0x%lx, IPPC at 0x%lx\n", Mac, Ippc));

  UsbEnableClocks ();

  Mt7988TPhyU2Init ((UINTN)FixedPcdGet64 (PcdUsbTPhyU2PortBase));
  Mt7988TPhyU3Init ((UINTN)FixedPcdGet64 (PcdUsbTPhyU3PortBase));

  Status = UsbHostEnable (Ippc, &Cap);

  //
  // VBUS valid, slew rate calibration and host mode: needs the port to be
  // powered on by IPPC above.
  //
  Mt7988TPhyU2PowerOn ((UINTN)FixedPcdGet64 (PcdUsbTPhyU2PortBase));
  Mt7988TPhyU2SetHostMode ((UINTN)FixedPcdGet64 (PcdUsbTPhyU2PortBase));

  Reg = MmioRead32 (Mac);
  DEBUG ((
    DEBUG_INFO,
    "Mt7988Usb: xHCI CAPLENGTH 0x%x, HCI version 0x%x, IPPC cap 0x%x (%r)\n",
    MT7988_XHCI_CAPLENGTH (Reg),
    MT7988_XHCI_HCIVERSION (Reg),
    Cap,
    Status
    ));

  return Status;
}

STATIC BOOLEAN  mXhciRegistered = FALSE;

/**
  Switch the power on for every root hub port of the xHCI.

  The MediaTek xHCI reports HCCPARAMS1.PPC = 1: after a host controller reset
  PORTSC.PP is 0 and the ports stay off, i.e. they never report a connection.
  XhciDxe ignores EfiUsbPortPower and UsbBusDxe never asks for it, so it is
  done here, the way the kernel (hub_power_on) and U-Boot (usb_hub_power_on)
  do with SetPortFeature(POWER). Must run after the host controller reset,
  which XhciDxe performs after the Initialize callback.

  @param[in]  Mac  Base of the xHCI ("mac") block
**/
VOID
Mt7988UsbPortPowerOn (
  IN UINTN  Mac
  )
{
  UINT32  CapLength;
  UINT32  MaxPorts;
  UINT32  Port;
  UINT32  Offset;
  UINT32  State;

  CapLength = MT7988_XHCI_CAPLENGTH (MmioRead32 (Mac));
  MaxPorts  = MmioRead32 (Mac + MT7988_XHCI_CAP_HCSPARAMS1) >> 24;

  for (Port = 0; Port < MaxPorts; Port++) {
    Offset = CapLength + MT7988_XHCI_OP_PORTSC (Port);
    State  = MmioRead32 (Mac + Offset);
    DEBUG ((
      DEBUG_INFO,
      "Mt7988Usb: port %u PORTSC 0x%08x%s\n",
      Port + 1,
      State,
      ((State & MT7988_XHCI_PORTSC_PP) != 0) ? "" : ", switching power on"
      ));

    if ((State & MT7988_XHCI_PORTSC_PP) != 0) {
      continue;
    }

    //
    // Keep the port state bits, drop the write-1-to-change ones.
    //
    State &= ~MT7988_XHCI_PORTSC_W1_MASK;
    State |= MT7988_XHCI_PORTSC_PP;
    MmioWrite32 (Mac + Offset, State);
  }
}

/**
  EFI_USB2_HC_PROTOCOL has just been installed: XhciDxe has reset the
  controller and brought up its scheduler, the USB bus driver binds next.
**/
STATIC
VOID
EFIAPI
UsbHcInstalledCallback (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINTN  Mac;

  Mac = (UINTN)FixedPcdGet64 (PcdUsbXhciBaseAddress);
  DEBUG ((DEBUG_INFO, "Mt7988Usb: host controller protocol installed, powering the ports\n"));

  Mt7988UsbPortPowerOn (Mac);

  //
  // Give the ports time to detect a device and report what they see.
  //
  MicroSecondDelay (20000);
  Mt7988UsbPortPowerOn (Mac);
}

/**
  Report the ports of every hub: whether a port is powered and whether
  something is connected to it. Everything goes through the control
  endpoint of the hub, so the report does not depend on the host
  controller servicing the status change interrupt endpoint.
**/
STATIC
VOID
UsbHubPortsReport (
  VOID
  )
{
  EFI_HANDLE                    *Handles;
  UINTN                         Count;
  UINTN                         Index;
  EFI_USB_IO_PROTOCOL           *UsbIo;
  EFI_USB_DEVICE_DESCRIPTOR     DevDesc;
  EFI_USB_INTERFACE_DESCRIPTOR  IfDesc;
  EFI_USB_DEVICE_REQUEST        Request;
  UINT8                         Desc[2];
  UINT8                         HubDesc[16];
  UINT16                        PortStatus[2];
  UINT32                        UsbStatus;
  UINT8                         NumPorts;
  UINT8                         Port;
  EFI_STATUS                    Status;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiUsbIoProtocolGuid, NULL, &Count, &Handles))) {
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gEfiUsbIoProtocolGuid, (VOID **)&UsbIo);
    if (!EFI_ERROR (Status)) {
      Status = UsbIo->UsbGetDeviceDescriptor (UsbIo, &DevDesc);
    }

    if (!EFI_ERROR (Status)) {
      Status = UsbIo->UsbGetInterfaceDescriptor (UsbIo, &IfDesc);
    }

    if (EFI_ERROR (Status) || (IfDesc.InterfaceClass != MT7988_USB_CLASS_HUB)) {
      continue;
    }

    //
    // The hub descriptor is read in two steps, as UsbHubReadDesc does: the
    // first two bytes carry the length (9 bytes for a high-speed hub, 12
    // for a SuperSpeed one), then the whole descriptor. Hubs reject other
    // lengths with a STALL or a zero-length packet.
    //
    ZeroMem (&Request, sizeof (Request));
    Request.RequestType = MT7988_USB_REQ_DEVICE_TO_HOST | MT7988_USB_REQ_TYPE_CLASS | MT7988_USB_REQ_TARGET_DEVICE;
    Request.Request      = MT7988_USB_REQ_GET_DESCRIPTOR;
    Request.Value        = (UINT16)(((DevDesc.BcdUSB >= 0x0300) ? MT7988_USB_DESC_TYPE_HUB_SS : MT7988_USB_DESC_TYPE_HUB) << 8);
    Status               = UsbIo->UsbControlTransfer (UsbIo, &Request, EfiUsbDataIn, 1000, Desc, sizeof (Desc), &UsbStatus);
    if (!EFI_ERROR (Status) && ((Desc[0] < 3) || (Desc[0] > sizeof (HubDesc)))) {
      Status = EFI_DEVICE_ERROR;
    }

    if (!EFI_ERROR (Status)) {
      Request.Length = Desc[0];
      Status         = UsbIo->UsbControlTransfer (UsbIo, &Request, EfiUsbDataIn, 1000, HubDesc, Desc[0], &UsbStatus);
    }

    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_WARN, "Mt7988Usb: hub %04x:%04x: hub descriptor unavailable, %r\n", DevDesc.IdVendor, DevDesc.IdProduct, Status));
      continue;
    }

    NumPorts = HubDesc[2];
    for (Port = 1; Port <= NumPorts; Port++) {
      ZeroMem (&Request, sizeof (Request));
      Request.RequestType = MT7988_USB_REQ_DEVICE_TO_HOST | MT7988_USB_REQ_TYPE_CLASS | MT7988_USB_REQ_TARGET_OTHER;
      Request.Request      = MT7988_USB_REQ_GET_STATUS;
      Request.Index        = Port;
      Status               = UsbIo->UsbControlTransfer (UsbIo, &Request, EfiUsbDataIn, 1000, PortStatus, sizeof (PortStatus), &UsbStatus);
      if (EFI_ERROR (Status)) {
        DEBUG ((DEBUG_WARN, "Mt7988Usb: hub %04x:%04x port %u: status unavailable, %r\n", DevDesc.IdVendor, DevDesc.IdProduct, Port, Status));
        continue;
      }

      DEBUG ((
        DEBUG_INFO,
        "Mt7988Usb: hub %04x:%04x port %u: status 0x%04x change 0x%04x%s%s%s\n",
        DevDesc.IdVendor,
        DevDesc.IdProduct,
        Port,
        PortStatus[0],
        PortStatus[1],
        ((PortStatus[0] & MT7988_USB_PORT_STAT_CONNECTION) != 0) ? ", connected" : "",
        ((PortStatus[0] & MT7988_USB_PORT_STAT_POWER) != 0) ? ", powered" : "",
        ((PortStatus[1] & MT7988_USB_PORT_STAT_CONNECTION) != 0) ? ", connect changed" : ""
        ));
    }
  }

  FreePool (Handles);
}

/**
  Diagnostics at ReadyToBoot: what the USB stack has found.
**/
STATIC
VOID
EFIAPI
UsbDiagCallback (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);

  DEBUG ((DEBUG_INFO, "Mt7988Usb: diag at ReadyToBoot: handle %p, registered %d\n", mXhciHandle, mXhciRegistered));
  UsbHubPortsReport ();
  UsbDiagReport ("at ReadyToBoot");
}

/**
  Register the xHCI as a non-discoverable device.

  Two MMIO regions: the xHCI ("mac") becomes BAR0, IPPC becomes BAR1. The
  controller is not DMA coherent, so the drivers keep the caches in sync
  themselves. The device is connected later by PlatformBootManagerLib
  (BeforeConsole), together with XhciDxe and the USB class drivers.
**/
STATIC
EFI_STATUS
UsbRegisterController (
  VOID
  )
{
  EFI_STATUS  Status;

  if (mXhciRegistered) {
    return EFI_SUCCESS;
  }

  Status = RegisterNonDiscoverableMmioDevice (
             NonDiscoverableDeviceTypeXhci,
             NonDiscoverableDeviceDmaTypeNonCoherent,
             Mt7988XhciInitialize,
             &mXhciHandle,
             2,
             (UINTN)FixedPcdGet64 (PcdUsbXhciBaseAddress), (UINTN)MT7988_USB_XHCI_SIZE,
             (UINTN)FixedPcdGet64 (PcdUsbIppcBaseAddress), (UINTN)MT7988_USB_IPPC_SIZE
             );

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Mt7988Usb: failed to register the xHCI device: %r\n", Status));
  } else {
    mXhciRegistered = TRUE;
    DEBUG ((DEBUG_INFO, "Mt7988Usb: xHCI device registered\n"));
  }

  return Status;
}

/**
  EndOfDxe: only reports that the event has arrived and registers the
  controller if the entry point could not (the first board run on
  16.12.2026 never received this event, so the registration was moved to
  the entry point).
**/
STATIC
VOID
EFIAPI
UsbEndOfDxeCallback (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);

  DEBUG ((DEBUG_INFO, "Mt7988Usb: EndOfDxe received\n"));

  if (!mXhciRegistered) {
    UsbRegisterController ();
  }
}

/**
  The entry point of Mt7988UsbDxe.

  @param[in]  ImageHandle   The firmware allocated handle for the EFI image.
  @param[in]  SystemTable   A pointer to the EFI System Table.

  @retval EFI_SUCCESS       The entry point is executed successfully.
  @retval other             Some error occurs when executing this entry point.
**/
EFI_STATUS
EFIAPI
Mt7988UsbDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_STATUS  EventStatus;
  EFI_EVENT   Event;
  EFI_EVENT   DiagEvent;
  VOID        *Registration;

  //
  // Port power has to be switched on once XhciDxe has reset the controller:
  // hook the installation of the host controller protocol.
  //
  EventStatus = gBS->CreateEvent (
                      EVT_NOTIFY_SIGNAL,
                      TPL_CALLBACK,
                      UsbHcInstalledCallback,
                      NULL,
                      &Event
                      );
  if (EFI_ERROR (EventStatus)) {
    DEBUG ((DEBUG_WARN, "Mt7988Usb: port power hook not installed: %r\n", EventStatus));
  } else {
    gBS->RegisterProtocolNotify (&gEfiUsb2HcProtocolGuid, Event, &Registration);
  }

  Status = UsbRegisterController ();

  //
  // Diagnostics and a second chance for the registration at EndOfDxe.
  //
  DEBUG ((DEBUG_INIT, "Mt7988Usb: driver entry, xHCI registration %r\n", Status));

  EventStatus = gBS->CreateEventEx (
                   EVT_NOTIFY_SIGNAL,
                   TPL_CALLBACK,
                   UsbEndOfDxeCallback,
                   NULL,
                   &gEfiEndOfDxeEventGroupGuid,
                   &Event
                   );
  if (EFI_ERROR (EventStatus)) {
    DEBUG ((DEBUG_WARN, "Mt7988Usb: EndOfDxe listener not installed: %r\n", EventStatus));
  }

  EventStatus = gBS->CreateEventEx (
                      EVT_NOTIFY_SIGNAL,
                      TPL_CALLBACK,
                      UsbDiagCallback,
                      NULL,
                      &gEfiEventReadyToBootGuid,
                      &DiagEvent
                      );
  if (EFI_ERROR (EventStatus)) {
    DEBUG ((DEBUG_WARN, "Mt7988Usb: ReadyToBoot listener not installed: %r\n", EventStatus));
  }

  return EFI_SUCCESS;
}
