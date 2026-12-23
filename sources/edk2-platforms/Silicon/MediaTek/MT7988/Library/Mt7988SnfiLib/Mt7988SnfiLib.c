/** @file
  Mt7988SnfiLib - SPI NAND flash behind the MT7988 SNFI controller.

  The controller driver is the MTK SPI-NAND core from TF-A, used unmodified
  (Snfi/mtk-snand*.c, BSD-3-Clause). This file is the MT7988 part: the reset,
  clock and pin setup the TF-A BL2 does for a NAND boot
  (plat/mediatek/mt7988/bl2/bl2_dev_snfi.c), and the memory and log glue the
  driver core expects.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
// The header declares gDS only: the types of the DXE services and of the GCD
// come from PiDxe.h (the way PL031RealTimeClockLib does)
#include <PiDxe.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/Mt7988GpioLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeLib.h>

#include <Library/Mt7988SnfiLib.h>

#include "Snfi/mtk-snand-def.h"

//
// Address map (MT7988A)
//
#define MT7988_INFRACFG_BASE           0x10001000UL
#define MT7988_INFRA_RST0_SET          0x080
#define MT7988_INFRA_RST0_CLR          0x084
#define MT7988_INFRA_RST0_NFI          BIT2

#define MT7988_TOPCKGEN_BASE           0x1001B000UL
#define MT7988_CLK_CFG_3_SET           0x034
#define MT7988_CLK_CFG_3_CLR           0x038
#define MT7988_CLK_CFG_UPDATE          0x1C0
#define MT7988_CLK_NFI1X_SEL_MASK      0x00070000
#define MT7988_CLK_NFI1X_SEL_SHIFT     16
#define MT7988_CLK_SPINFI_BCLK_SEL_MASK  0x07000000
#define MT7988_CLK_SPINFI_BCLK_SEL_SHIFT 24
#define MT7988_CLK_NFI1X_52MHZ         7
#define MT7988_NFI1X_CK_UPDATE         BIT14
#define MT7988_SPINFI_CK_UPDATE        BIT15

//
// Pad pull selection and driving of the SNFI pins, in the IOCFG block. The
// register layout follows the TF-A BL2 setup for the MT7988: clear bits, then
// set bits, in one write.
//
#define MT7988_IOCFG_PUPD_BASE         0x11D20000UL
#define MT7988_PUPD_CTRL2              0x070
#define MT7988_PUPD_CTRL4              0x090
#define MT7988_PUPD_CTRL6              0x0B0
#define MT7988_PUPD_CTRL2_CLR          0x00FC0000
#define MT7988_PUPD_CTRL2_SET          0x00640000
#define MT7988_PUPD_CTRL4_CLR          0x00FC0000
#define MT7988_PUPD_CTRL4_SET          0x00980000
#define MT7988_PUPD_CTRL6_CLR          0x00FC0000
#define MT7988_PUPD_CTRL6_SET          0x00640000
#define MT7988_DRV_CTRL0               0x010
#define MT7988_DRV_CTRL1               0x020
#define MT7988_DRV_CTRL0_CLR           0x3F000000
#define MT7988_DRV_CTRL0_SET           0x12000000
#define MT7988_DRV_CTRL1_CLR           0x00000FFF
#define MT7988_DRV_CTRL1_SET           0x00000492

#define MT7988_NFI_BASE                0x11001000UL
#define MT7988_NFI_ECC_BASE            0x11002000UL
//
// The two register blocks of the controller as one range of the GCD
//
#define MT7988_NFI_RUNTIME_BASE        MT7988_NFI_BASE
#define MT7988_NFI_RUNTIME_SIZE        (MT7988_NFI_ECC_BASE + SIZE_4KB - MT7988_NFI_BASE)

//
// SNFI pads: pins 22..27, function 2 ("snfi" group of pinctrl-mt7988.c)
//
#define MT7988_SNFI_PIN_FIRST          22
#define MT7988_SNFI_PIN_LAST           27
#define MT7988_SNFI_PIN_FUNCTION       2

STATIC CONST struct mtk_snand_platdata  mMt7988SnfiPlatdata = {
  .nfi_base  = (VOID *)MT7988_NFI_BASE,
  .ecc_base  = (VOID *)MT7988_NFI_ECC_BASE,
  .soc       = SNAND_SOC_MT7988,
  .quad_spi  = true,
};

STATIC
VOID
ClrSetBits32 (
  IN UINTN  Address,
  IN UINT32  Clear,
  IN UINT32  Set
  )
{
  MmioWrite32 (Address, (MmioRead32 (Address) & ~Clear) | Set);
}

/**
  Make the registers of the controller visible to the runtime services of
  the OS.

  The flash is written at runtime too (the UEFI variables of the OS). The
  OS maps only the memory that carries EFI_MEMORY_RUNTIME in the EFI memory
  map, and by new virtual addresses: the registers must be declared here,
  and the pointers to them are converted in Mt7988SnfiConvertPointers().
  Without it the first erase from the OS takes a paging request in the EFI
  runtime service (seen on the board: pstore at a kernel panic).
**/
STATIC
VOID
SnfiRuntimeMemory (
  VOID
  )
{
  EFI_STATUS  Status;

  Status = gDS->AddMemorySpace (
                  EfiGcdMemoryTypeMemoryMappedIo,
                  MT7988_NFI_RUNTIME_BASE,
                  MT7988_NFI_RUNTIME_SIZE,
                  EFI_MEMORY_UC | EFI_MEMORY_RUNTIME | EFI_MEMORY_XP
                  );
  if (EFI_ERROR (Status)) {
    // Already in the GCD: only the attributes are left to set
    DEBUG ((DEBUG_WARN, "Snfi: NFI memory space not added: %r\n", Status));
  }

  Status = gDS->SetMemorySpaceAttributes (
                  MT7988_NFI_RUNTIME_BASE,
                  MT7988_NFI_RUNTIME_SIZE,
                  EFI_MEMORY_UC | EFI_MEMORY_RUNTIME | EFI_MEMORY_XP
                  );
  ASSERT_EFI_ERROR (Status);
}

/**
  Reset the controller and give it clocks and pads, the way the TF-A BL2 does
  before it reads BL2/FIP from NAND. Nothing of this is set up when the board
  boots from SD, so it is needed on every boot.
**/
STATIC
VOID
SnfiPlatformSetup (
  VOID
  )
{
  UINTN  Pin;

  // Controller reset: assert, then release after 1 ms
  MmioWrite32 (MT7988_INFRACFG_BASE + MT7988_INFRA_RST0_SET, MT7988_INFRA_RST0_NFI);
  gBS->Stall (1000);
  MmioWrite32 (MT7988_INFRACFG_BASE + MT7988_INFRA_RST0_CLR, MT7988_INFRA_RST0_NFI);

  // NFI 1x and SNFI bus clock: 52 MHz. The muxes are glitch free: set/clr only
  // change the shadow, the update bits switch the clock.
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_3_CLR,
    MT7988_CLK_NFI1X_SEL_MASK | MT7988_CLK_SPINFI_BCLK_SEL_MASK);
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_3_SET,
    (MT7988_CLK_NFI1X_52MHZ << MT7988_CLK_NFI1X_SEL_SHIFT) |
    (MT7988_CLK_NFI1X_52MHZ << MT7988_CLK_SPINFI_BCLK_SEL_SHIFT));
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_UPDATE,
    MT7988_NFI1X_CK_UPDATE | MT7988_SPINFI_CK_UPDATE);

  // Route the pads to the controller, then pull selection and driving
  for (Pin = MT7988_SNFI_PIN_FIRST; Pin <= MT7988_SNFI_PIN_LAST; Pin++) {
    Mt7988GpioSetMode (Pin, MT7988_SNFI_PIN_FUNCTION);
  }

  ClrSetBits32 (MT7988_IOCFG_PUPD_BASE + MT7988_PUPD_CTRL2, MT7988_PUPD_CTRL2_CLR, MT7988_PUPD_CTRL2_SET);
  ClrSetBits32 (MT7988_IOCFG_PUPD_BASE + MT7988_PUPD_CTRL4, MT7988_PUPD_CTRL4_CLR, MT7988_PUPD_CTRL4_SET);
  ClrSetBits32 (MT7988_IOCFG_PUPD_BASE + MT7988_PUPD_CTRL6, MT7988_PUPD_CTRL6_CLR, MT7988_PUPD_CTRL6_SET);
  ClrSetBits32 (MT7988_IOCFG_PUPD_BASE + MT7988_DRV_CTRL0, MT7988_DRV_CTRL0_CLR, MT7988_DRV_CTRL0_SET);
  ClrSetBits32 (MT7988_IOCFG_PUPD_BASE + MT7988_DRV_CTRL1, MT7988_DRV_CTRL1_CLR, MT7988_DRV_CTRL1_SET);
}

//
// Glue expected by Snfi/mtk-snand-os.h. Everything lives in runtime memory:
// the NAND is written after ExitBootServices too (UEFI variables of the OS).
//

#define SNFI_DMA_POOL_PAGES             8

STATIC UINTN  mDmaPhysical;
STATIC UINTN  mDmaVirtual;

VOID *
mtk_snand_mem_alloc (
  size_t  size
  )
{
  return AllocateRuntimePool (size);
}

VOID
mtk_snand_mem_free (
  void  *ptr
  )
{
  if (ptr != NULL) {
    FreePool (ptr);
  }
}

VOID *
mtk_snand_dma_alloc (
  size_t  size
  )
{
  VOID  *Ptr;

  // Identity mapped while boot services run: the address is the physical one
  Ptr         = AllocateRuntimePages (SNFI_DMA_POOL_PAGES);
  mDmaVirtual = (UINTN)Ptr;
  mDmaPhysical = mDmaVirtual;
  return Ptr;
}

VOID
mtk_snand_dma_free (
  void  *ptr
  )
{
  if (ptr != NULL) {
    FreePages (ptr, SNFI_DMA_POOL_PAGES);
  }
}

uintptr_t
mtk_snand_dma_phys (
  void  *vaddr
  )
{
  return (uintptr_t)((UINTN)vaddr - mDmaVirtual + mDmaPhysical);
}

int
mtk_snand_log (
  struct mtk_snand_plat_dev     *pdev,
  enum mtk_snand_log_category  cat,
  const char                    *fmt,
  ...
  )
{
  STATIC CONST CHAR8  *const  CatName[] = { "NFI", "SNFI", "ECC", "" };
  CHAR8               Buf[192];
  VA_LIST             Ap;
  UINTN               Len;

  VA_START (Ap, fmt);
  Len = AsciiVSPrint (Buf, sizeof (Buf), fmt, Ap);
  VA_END (Ap);
  if (Len >= sizeof (Buf)) {
    Len = sizeof (Buf) - 1;
  }

  if (cat > SNAND_LOG_CHIP) {
    cat = SNAND_LOG_CHIP;
  }

  DEBUG ((
    DEBUG_INFO,
    "Snfi: %a%a%a\n",
    CatName[cat],
    (cat <= SNAND_LOG_ECC) ? ": " : "",
    Buf
    ));

  return (int)Len;
}

EFI_STATUS
EFIAPI
Mt7988SnfiInit (
  OUT struct mtk_snand  **Snf
  )
{
  INTN  Ret;

  if (Snf == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Snf = NULL;

  SnfiPlatformSetup ();
  SnfiRuntimeMemory ();

  Ret = mtk_snand_init (NULL, &mMt7988SnfiPlatdata, Snf);
  if (Ret != 0) {
    DEBUG ((DEBUG_ERROR, "Snfi: mtk_snand_init failed: %d\n", (INT32)Ret));
    return EFI_DEVICE_ERROR;
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
Mt7988SnfiGetChipInfo (
  IN  struct mtk_snand            *Snf,
  OUT struct mtk_snand_chip_info  *Info
  )
{
  if ((Snf == NULL) || (Info == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  return (mtk_snand_get_chip_info (Snf, Info) == 0) ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

VOID
EFIAPI
Mt7988SnfiFree (
  IN struct mtk_snand  *Snf
  )
{
  mtk_snand_cleanup (Snf);
}

VOID
EFIAPI
Mt7988SnfiConvertPointers (
  IN OUT struct mtk_snand  **Snf
  )
{
  if ((Snf == NULL) || (*Snf == NULL)) {
    return;
  }

  EfiConvertPointer (0x0, (VOID **)Snf);
  // The registers, and the tables and the model name of the image of the
  // driver: at runtime everything is addressed by the new virtual addresses
  EfiConvertPointer (0x0, (VOID **)&(*Snf)->nfi_base);
  EfiConvertPointer (0x0, (VOID **)&(*Snf)->ecc_base);
  EfiConvertPointer (0x0, (VOID **)(VOID *)&(*Snf)->nfi_soc);
  EfiConvertPointer (0x0, (VOID **)(VOID *)&(*Snf)->ecc_soc);
  EfiConvertPointer (0x0, (VOID **)(VOID *)&(*Snf)->model);
  EfiConvertPointer (0x0, (VOID **)&(*Snf)->page_cache);
  EfiConvertPointer (0x0, (VOID **)&(*Snf)->buf_cache);
  EfiConvertPointer (0x0, (VOID **)&(*Snf)->sect_bf);
  EfiConvertPointer (0x0, (VOID **)&(*Snf)->pdev);
  mDmaVirtual = (UINTN)(*Snf)->page_cache;
}
