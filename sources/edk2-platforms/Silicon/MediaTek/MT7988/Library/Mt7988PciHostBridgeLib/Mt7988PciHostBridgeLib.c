/** @file
  PciHostBridgeLib of the BPI-R4: one root bridge, segment 0 is pcie3 of the
  MT7988A (PCIe Gen3, the M.2 key-M socket for NVMe).

  The controller is brought up here, when PciHostBridgeDxe asks for the root
  bridges: every later access to the configuration space finds the link
  already trained. The memory aperture is the CPU aperture of pcie3,
  0x28000000..0x2FFFFFFF, mapped by Mt7988PcieInit() as a single window. There
  is no I/O aperture: the socket carries NVMe devices, which have no I/O BARs.
  DMA is not coherent with the CPU (no "dma-coherent" in the DT): the cache
  maintenance is done by NonCoherentIoMmuDxe, which PciHostBridgeDxe uses.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PciHostBridgeLib.h>
#include <Library/Mt7988PcieLib.h>
#include <IndustryStandard/Pci22.h>
#include <Protocol/DevicePath.h>
#include <Protocol/PciHostBridgeResourceAllocation.h>
#include <Protocol/PciIo.h>
#include <Protocol/PciRootBridgeIo.h>

//
// Base > Limit marks an aperture as not available (PciHostBridgeLib.h).
//
STATIC PCI_ROOT_BRIDGE_APERTURE  mNoAperture = { MAX_UINT64, 0, 0 };

STATIC ACPI_HID_DEVICE_PATH  mAcpiDevicePath = {
  { ACPI_DEVICE_PATH, ACPI_DP, { sizeof (ACPI_HID_DEVICE_PATH), 0 } },
  EISA_PNP_ID (0x0A03),   // PNP0A03, PCI root bridge
  0
};

STATIC EFI_DEVICE_PATH_PROTOCOL  mEndDevicePath = {
  END_DEVICE_PATH_TYPE,
  END_ENTIRE_DEVICE_PATH_SUBTYPE,
  { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 }
};

/**
  Bring up pcie3 and describe its root bridge.
**/
PCI_ROOT_BRIDGE *
EFIAPI
PciHostBridgeGetRootBridges (
  UINTN  *Count
  )
{
  PCI_ROOT_BRIDGE  *RootBridge;
  EFI_STATUS       Status;

  *Count = 0;

  Status = Mt7988PcieInit ();
  if (Status == EFI_TIMEOUT) {
    //
    // No device in the socket: still describe the bridge, an empty bus is
    // not an error for PciBusDxe.
    //
    DEBUG ((DEBUG_INFO, "Mt7988Pcie: pcie3 stays up without a device\n"));
  } else if (EFI_ERROR (Status)) {
    return NULL;
  }

  RootBridge = AllocateZeroPool (sizeof (*RootBridge));
  if (RootBridge == NULL) {
    return NULL;
  }

  RootBridge->Segment     = 0;
  RootBridge->Supports    = EFI_PCI_IO_ATTRIBUTE_IO |
                            EFI_PCI_IO_ATTRIBUTE_MEMORY |
                            EFI_PCI_IO_ATTRIBUTE_BUS_MASTER |
                            EFI_PCI_ATTRIBUTE_DUAL_ADDRESS_CYCLE;
  RootBridge->Attributes  = EFI_PCI_IO_ATTRIBUTE_MEMORY | EFI_PCI_IO_ATTRIBUTE_BUS_MASTER;
  RootBridge->DmaAbove4G  = TRUE;
  //
  // The CFGNUM window of the controller covers 4 KiB per function, but the
  // extended space of the devices is not needed and was never exercised.
  //
  RootBridge->NoExtendedConfigSpace  = TRUE;
  RootBridge->ResourceAssigned       = FALSE;
  RootBridge->AllocationAttributes   = EFI_PCI_HOST_BRIDGE_COMBINE_MEM_PMEM;

  RootBridge->Bus.Base    = 0;
  RootBridge->Bus.Limit   = PCI_MAX_BUS;
  CopyMem (&RootBridge->Io, &mNoAperture, sizeof (RootBridge->Io));
  RootBridge->Mem.Base    = MT7988_PCIE3_MEM_BASE;
  RootBridge->Mem.Limit   = MT7988_PCIE3_MEM_LIMIT;
  CopyMem (&RootBridge->MemAbove4G, &mNoAperture, sizeof (RootBridge->MemAbove4G));
  CopyMem (&RootBridge->PMem, &mNoAperture, sizeof (RootBridge->PMem));
  CopyMem (&RootBridge->PMemAbove4G, &mNoAperture, sizeof (RootBridge->PMemAbove4G));

  RootBridge->DevicePath = AllocateCopyPool (
                             sizeof (mAcpiDevicePath) + sizeof (mEndDevicePath),
                             &mAcpiDevicePath
                             );
  if (RootBridge->DevicePath == NULL) {
    FreePool (RootBridge);
    return NULL;
  }

  CopyMem (
    (UINT8 *)RootBridge->DevicePath + sizeof (mAcpiDevicePath),
    &mEndDevicePath,
    sizeof (mEndDevicePath)
    );

  *Count = 1;
  return RootBridge;
}

/**
  Free the array of PciHostBridgeGetRootBridges().
**/
VOID
EFIAPI
PciHostBridgeFreeRootBridges (
  PCI_ROOT_BRIDGE  *Bridges,
  UINTN            Count
  )
{
  UINTN  Index;

  for (Index = 0; Index < Count; Index++) {
    if (Bridges[Index].DevicePath != NULL) {
      FreePool (Bridges[Index].DevicePath);
    }
  }

  FreePool (Bridges);
}

/**
  Report a resource conflict on the UART.
**/
VOID
EFIAPI
PciHostBridgeResourceConflict (
  EFI_HANDLE  HostBridgeHandle,
  VOID        *Configuration
  )
{
  DEBUG ((DEBUG_ERROR, "Mt7988Pcie: resource conflict, handle %p\n", HostBridgeHandle));
}
