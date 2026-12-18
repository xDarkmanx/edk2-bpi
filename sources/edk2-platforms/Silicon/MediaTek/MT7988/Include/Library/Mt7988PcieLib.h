/** @file
  PCIe Gen3 root complex of the MT7988A: pcie3, the controller behind the
  M.2 key-M socket of the BPI-R4 (NVMe).

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_PCIE_LIB_H_
#define MT7988_PCIE_LIB_H_

#include <Uefi/UefiBaseType.h>

//
// "pcie@11290000" of the DT: MAC registers, 0x2000 bytes. The configuration
// space of the devices is reached through the CFGNUM window of the MAC,
// there is no ECAM aperture.
//
#define MT7988_PCIE3_BASE  0x11290000UL

//
// CPU aperture of pcie3 ("ranges" of the DT): 0x28000000..0x2FFFFFFF.
// The kernel splits it into a 2 MiB I/O window and a 126 MiB memory window;
// Mt7988PcieInit() maps it as a single memory window (see the .c file).
//
#define MT7988_PCIE3_MEM_BASE   0x28000000UL
#define MT7988_PCIE3_MEM_LIMIT  0x2FFFFFFFUL

/**
  Bring up pcie3: clocks, PERST# pin, MAC, link and the translation window.
  Must be called before the first access to the configuration space.

  @retval EFI_SUCCESS          the link is up
  @retval EFI_TIMEOUT          the link did not come up (LTSSM state in UART)
  @retval EFI_DEVICE_ERROR     a clock gate did not open
**/
EFI_STATUS
Mt7988PcieInit (
  VOID
  );

/**
  Tell whether the link of pcie3 is up.
**/
BOOLEAN
Mt7988PcieLinkUp (
  VOID
  );

//
// Configuration space of the devices behind pcie3. Address is encoded as in
// PCI_SEGMENT_LIB_ADDRESS(): bits 27:20 bus, 19:15 device, 14:12 function,
// 11:0 register (the segment is always 0).
//
UINT8
Mt7988PcieConfigRead8 (
  IN UINTN  Address
  );

UINT16
Mt7988PcieConfigRead16 (
  IN UINTN  Address
  );

UINT32
Mt7988PcieConfigRead32 (
  IN UINTN  Address
  );

UINT8
Mt7988PcieConfigWrite8 (
  IN UINTN  Address,
  IN UINT8  Value
  );

UINT16
Mt7988PcieConfigWrite16 (
  IN UINTN   Address,
  IN UINT16  Value
  );

UINT32
Mt7988PcieConfigWrite32 (
  IN UINTN   Address,
  IN UINT32  Value
  );

#endif
