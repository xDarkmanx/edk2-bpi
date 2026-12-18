/** @file
  MT7988A memory map helpers.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_MEM_H_
#define MT7988_MEM_H_

#include <Uefi/UefiBaseType.h>

//
// DRAM starts here; the board has up to 8 GiB of DDR4.
// The real size is detected at runtime (see Mt7988GetDramSize).
//
#define MT7988_DRAM_BASE       0x40000000UL
#define MT7988_DRAM_MAX_SIZE   (8ULL << 30)

//
// End of the area used by ATF at the bottom of DRAM. Must never be given
// to UEFI or to the OS:
//   0x40000000-0x40DFFFFF  BL2 scratch buffers (QSPI, NMBM, FIP decompression)
//   0x41000000-0x41DFFFFF  BL2 block I/O buffer
//   0x41E00000-0x42DFFFFF  BL33 (this firmware) and FIP decompression area
//   0x42FF0000-0x42FFFFFF  ramoops (pstore)
//   0x43000000-0x4304FFFF  TZRAM: BL31 and the OP-TEE area
//
#define MT7988_SECURE_TOP      0x43050000UL

typedef enum {
  MT7988_MEM_UNMAPPED_REGION,
  MT7988_MEM_BASIC_REGION,
  MT7988_MEM_RUNTIME_REGION,
  MT7988_MEM_RESERVED_REGION,
  MT7988_MEM_MAX_REGION_TYPE
} MT7988_MEMORY_REGION_TYPE;

typedef struct {
  MT7988_MEMORY_REGION_TYPE  Type;
  CONST CHAR16               *Name;
} MT7988_MEMORY_REGION_INFO;

/**
  Detect the DRAM size by probing (port of U-Boot get_ram_size()).

  Must be called from SEC, while the MMU and the data cache are off.
  The result is cached, later callers get it without probing again.

  @return  DRAM size in bytes, or 0 if RAM is not usable at all
**/
UINT64
Mt7988GetDramSize (
  VOID
  );

/**
  Return additional memory info collected by ArmPlatformGetVirtualMemoryMap().
  Must be called after ArmPlatformGetVirtualMemoryMap().

  @param[out]  MemoryInfo  Array of region types/names, parallel to the memory map
**/
VOID
Mt7988PlatformGetVirtualMemoryInfo (
  IN MT7988_MEMORY_REGION_INFO  **MemoryInfo
  );

#endif // MT7988_MEM_H_
