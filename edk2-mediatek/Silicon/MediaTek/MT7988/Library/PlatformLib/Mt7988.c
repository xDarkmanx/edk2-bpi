/** @file
  ArmPlatformLib for MediaTek MT7988A.

  Copyright (c) 2026, Netrix Team
  Copyright (c) 2023-2024, Mario Bălănică <mariobalanica02@gmail.com>
  Copyright (c) 2014-2016, Linaro Limited. All rights reserved.
  Copyright (c) 2011-2013, ARM Limited. All rights reserved.

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Library/ArmPlatformLib.h>
#include <Library/DebugLib.h>
#include <Pi/PiBootMode.h>

#include <Ppi/ArmMpCoreInfo.h>

/**
  Return the current Boot Mode.

  @return   Return the current Boot Mode of the platform
**/
EFI_BOOT_MODE
ArmPlatformGetBootMode (
  VOID
  )
{
  return BOOT_WITH_FULL_CONFIGURATION;
}

/**
  Initialize controllers that must be set up in the normal world.

  BL2 has already brought DRAM up, the watchdog is off and BL31 has entered
  BL33 in EL2 with the MMU off. There is nothing to do here yet; clock gates
  and pinmux for UART0/MSDC are owned by the corresponding drivers.

  @param[in]  MpId  MPIDR of the running core
**/
RETURN_STATUS
ArmPlatformInitialize (
  IN  UINTN  MpId
  )
{
  return RETURN_SUCCESS;
}

//
// MT7988A: one cluster of four Cortex-A73 cores. ARM_CORE_INFO starts with
// the MPIDR (its affinity fields are what MP services compare and pass to
// PSCI CPU_ON); the mailbox fields stay zero, the cores are started through
// PSCI and not through a mailbox. The table lists only MPIDR affinity bits:
// core N has Aff0 = N, as in the kernel's device tree (cpu@N { reg = <N>; }).
// Only the boot core runs UEFI; the others are parked by BL31 and started by
// the OS through PSCI.
//
STATIC ARM_CORE_INFO  mMt7988CoreInfoTable[] = {
  { 0x0 },                    // Core 0
  { 0x1 },                    // Core 1
  { 0x2 },                    // Core 2
  { 0x3 },                    // Core 3
};

STATIC
EFI_STATUS
PrePeiCoreGetMpCoreInfo (
  OUT UINTN          *CoreCount,
  OUT ARM_CORE_INFO  **ArmCoreTable
  )
{
  *CoreCount    = sizeof (mMt7988CoreInfoTable) / sizeof (ARM_CORE_INFO);
  *ArmCoreTable = mMt7988CoreInfoTable;

  return EFI_SUCCESS;
}

STATIC ARM_MP_CORE_INFO_PPI    mMpCoreInfoPpi = {
  PrePeiCoreGetMpCoreInfo
};

STATIC EFI_PEI_PPI_DESCRIPTOR  mPlatformPpiTable[] = {
  {
    EFI_PEI_PPI_DESCRIPTOR_PPI,
    &gArmMpCoreInfoPpiGuid,
    &mMpCoreInfoPpi
  }
};

VOID
ArmPlatformGetPlatformPpiList (
  OUT UINTN                   *PpiListSize,
  OUT EFI_PEI_PPI_DESCRIPTOR  **PpiList
  )
{
  *PpiListSize = sizeof (mPlatformPpiTable);
  *PpiList     = mPlatformPpiTable;
}
