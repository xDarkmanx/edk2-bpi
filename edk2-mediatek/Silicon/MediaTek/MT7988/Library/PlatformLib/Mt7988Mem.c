/** @file
  MT7988A memory map and DRAM size detection.

  Copyright (c) 2026, Netrix Team
  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
  Copyright (c) 2014, Linaro Limited. All rights reserved.
  Copyright (c) 2013-2018, ARM Limited. All rights reserved.

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Library/ArmPlatformLib.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/Mt7988Mem.h>

// The total number of descriptors, including the final "end-of-table" descriptor.
#define MAX_VIRTUAL_MEMORY_MAP_DESCRIPTORS  8

// Number of save slots needed by Mt7988GetDramSize(): log2(MAX_SIZE / 8)
#define DRAM_PROBE_SAVE_SLOTS  64

STATIC BOOLEAN                    VirtualMemoryInfoInitialized = FALSE;
STATIC MT7988_MEMORY_REGION_INFO  VirtualMemoryInfo[MAX_VIRTUAL_MEMORY_MAP_DESCRIPTORS];

STATIC UINT64   mDramSize       = 0;
STATIC BOOLEAN  mDramSizeProbed = FALSE;

STATIC
volatile
UINT64
*DramWord (
  IN UINT64  ByteOffset
  )
{
  return (volatile UINT64 *)(UINTN)(MT7988_DRAM_BASE + ByteOffset);
}

/**
  Detect the DRAM size by probing.

  Port of U-Boot get_ram_size() (common/memsize.c). Addresses beyond the real
  RAM alias the lower memory on this SoC, which is what makes the test work.
  The pattern is written at base + size/2, base + size/4, ... and then base
  itself is cleared: if base + size/2 mirrors base, the clear shows up there.

  U-Boot runs exactly this test on every boot of this board.

  @return  DRAM size in bytes, or 0 if RAM is not usable at all
**/
UINT64
Mt7988GetDramSize (
  VOID
  )
{
  volatile UINT64  *Addr;
  UINT64           Save[DRAM_PROBE_SAVE_SLOTS];
  UINT64           SaveBase;
  UINT64           Cnt;
  UINT64           Val;
  UINT64           Words;
  UINTN            Index;

  if (mDramSizeProbed) {
    return mDramSize;
  }

  mDramSizeProbed = TRUE;

  Words = MT7988_DRAM_MAX_SIZE / sizeof (UINT64);

  Index = 0;
  for (Cnt = Words >> 1; Cnt > 0; Cnt >>= 1) {
    Addr = DramWord (Cnt * sizeof (UINT64));
    MemoryFence ();
    Save[Index++] = *Addr;
    MemoryFence ();
    *Addr = ~Cnt;
    MemoryFence ();
  }

  Addr = DramWord (0);
  MemoryFence ();
  SaveBase = *Addr;
  MemoryFence ();
  *Addr     = 0;
  MemoryFence ();

  if (*Addr != 0) {
    //
    // Writing to base + size/2 clobbered base: RAM is not usable.
    // Restore the original data before leaving.
    //
    *Addr = SaveBase;
    for (Cnt = 1; Cnt < Words; Cnt <<= 1) {
      Addr  = DramWord (Cnt * sizeof (UINT64));
      *Addr = Save[--Index];
    }

    DEBUG ((DEBUG_ERROR, "MT7988: DRAM probe failed at 0x%lx\n", MT7988_DRAM_BASE));
    return 0;
  }

  for (Cnt = 1; Cnt < Words; Cnt <<= 1) {
    Addr = DramWord (Cnt * sizeof (UINT64));
    Val  = *Addr;
    *Addr = Save[--Index];
    if (Val != ~Cnt) {
      mDramSize = Cnt * sizeof (UINT64);
      //
      // Restore the original data at the remaining probe locations.
      // save_base is not restored here: base and base + size are the same
      // physical memory, and it was already restored by the loop above.
      //
      for (Cnt <<= 1; Cnt < Words; Cnt <<= 1) {
        Addr  = DramWord (Cnt * sizeof (UINT64));
        *Addr = Save[--Index];
      }

      return mDramSize;
    }
  }

  //
  // Every probe location was mirrored by a smaller one: the whole range is
  // RAM. The probe locations are already restored by the loop; put the
  // original content back at the base as well.
  //
  Addr       = DramWord (0);
  *Addr      = SaveBase;
  mDramSize  = MT7988_DRAM_MAX_SIZE;

  return mDramSize;
}

/**
  Return the Virtual Memory Map of the platform.

  This Virtual Memory Map is used by MemoryInitPei Module to initialize the MMU
  on the platform.

  @param[out]   VirtualMemoryMap    Array of ARM_MEMORY_REGION_DESCRIPTOR
                                    describing a Physical-to-Virtual memory
                                    mapping. This array must be ended by a
                                    zero-filled entry
**/
VOID
ArmPlatformGetVirtualMemoryMap (
  IN ARM_MEMORY_REGION_DESCRIPTOR  **VirtualMemoryMap
  )
{
  UINTN                         Index = 0;
  UINT64                        DramSize;
  UINT64                        LowRamSize;
  ARM_MEMORY_REGION_DESCRIPTOR  *VirtualMemoryTable;

  DramSize = Mt7988GetDramSize ();
  if ((DramSize == 0) || (DramSize > MT7988_DRAM_MAX_SIZE)) {
    DEBUG ((DEBUG_ERROR, "MT7988: DRAM size 0x%lx is not valid, assuming 1 GiB\n", DramSize));
    DramSize = FixedPcdGet64 (PcdSystemMemorySize);
  }

  LowRamSize = MIN (DramSize, 0x100000000ULL - MT7988_DRAM_BASE);

  DEBUG ((
    DEBUG_INFO,
    "MT7988: DRAM 0x%lx, size 0x%lx (%lu MiB)\n",
    MT7988_DRAM_BASE,
    DramSize,
    DivU64x32 (DramSize, 1024 * 1024)
    ));

  VirtualMemoryTable = (ARM_MEMORY_REGION_DESCRIPTOR *)AllocatePages (
                                                         EFI_SIZE_TO_PAGES (
                                                           sizeof (ARM_MEMORY_REGION_DESCRIPTOR) *
                                                           MAX_VIRTUAL_MEMORY_MAP_DESCRIPTORS
                                                           )
                                                         );
  if (VirtualMemoryTable == NULL) {
    return;
  }

  //
  // Peripherals: GIC, clock/pinmux/UART/MSDC/USB/SPI registers, PCIe windows.
  // Mapped as device memory so that drivers can use MmioRead/MmioWrite.
  //
  VirtualMemoryTable[Index].PhysicalBase = 0x00000000;
  VirtualMemoryTable[Index].VirtualBase  = VirtualMemoryTable[Index].PhysicalBase;
  VirtualMemoryTable[Index].Length       = MT7988_DRAM_BASE;
  VirtualMemoryTable[Index].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_DEVICE;
  VirtualMemoryInfo[Index].Type          = MT7988_MEM_UNMAPPED_REGION;
  VirtualMemoryInfo[Index++].Name        = L"Peripherals (MMIO)";

  //
  // ATF area: BL2 scratch buffers, this firmware image (runs from here in SEC),
  // ramoops, TZRAM with BL31 and OP-TEE. Reserved for the OS and for UEFI.
  //
  VirtualMemoryTable[Index].PhysicalBase = MT7988_DRAM_BASE;
  VirtualMemoryTable[Index].VirtualBase  = VirtualMemoryTable[Index].PhysicalBase;
  VirtualMemoryTable[Index].Length       = MT7988_SECURE_TOP - MT7988_DRAM_BASE;
  VirtualMemoryTable[Index].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK;
  VirtualMemoryInfo[Index].Type          = MT7988_MEM_RESERVED_REGION;
  VirtualMemoryInfo[Index++].Name        = L"ATF reserved";

  //
  // System RAM below 4 GiB. Peripherals on this SoC do 32-bit DMA, so this
  // is where DMA buffers must come from.
  //
  VirtualMemoryTable[Index].PhysicalBase = MT7988_SECURE_TOP;
  VirtualMemoryTable[Index].VirtualBase  = VirtualMemoryTable[Index].PhysicalBase;
  VirtualMemoryTable[Index].Length       = LowRamSize - (MT7988_SECURE_TOP - MT7988_DRAM_BASE);
  VirtualMemoryTable[Index].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK;
  VirtualMemoryInfo[Index].Type          = MT7988_MEM_BASIC_REGION;
  VirtualMemoryInfo[Index++].Name        = L"System RAM (< 4GB)";

  if (DramSize > 0x100000000ULL - MT7988_DRAM_BASE) {
    //
    // System RAM above 4 GiB
    //
    VirtualMemoryTable[Index].PhysicalBase = 0x100000000;
    VirtualMemoryTable[Index].VirtualBase  = VirtualMemoryTable[Index].PhysicalBase;
    VirtualMemoryTable[Index].Length       = DramSize - (0x100000000ULL - MT7988_DRAM_BASE);
    VirtualMemoryTable[Index].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK;
    VirtualMemoryInfo[Index].Type          = MT7988_MEM_BASIC_REGION;
    VirtualMemoryInfo[Index++].Name        = L"System RAM (>= 4GB)";
  }

  // End of Table
  VirtualMemoryTable[Index].PhysicalBase = 0;
  VirtualMemoryTable[Index].VirtualBase  = 0;
  VirtualMemoryTable[Index].Length       = 0;
  VirtualMemoryTable[Index++].Attributes = (ARM_MEMORY_REGION_ATTRIBUTES)0;

  ASSERT (Index <= MAX_VIRTUAL_MEMORY_MAP_DESCRIPTORS);

  *VirtualMemoryMap            = VirtualMemoryTable;
  VirtualMemoryInfoInitialized = TRUE;
}

/**
  Return additional memory info not populated by the above call.

  This call should follow the one to ArmPlatformGetVirtualMemoryMap ().
**/
VOID
Mt7988PlatformGetVirtualMemoryInfo (
  IN MT7988_MEMORY_REGION_INFO  **MemoryInfo
  )
{
  ASSERT (VirtualMemoryInfo != NULL);

  if (!VirtualMemoryInfoInitialized) {
    DEBUG ((
      DEBUG_ERROR,
      "ArmPlatformGetVirtualMemoryMap must be called before Mt7988PlatformGetVirtualMemoryInfo.\n"
      ));
    return;
  }

  *MemoryInfo = VirtualMemoryInfo;
}
