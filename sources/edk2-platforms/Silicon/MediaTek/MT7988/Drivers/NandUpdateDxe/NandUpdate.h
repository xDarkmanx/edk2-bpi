/** @file
  The nandupdate shell command: the firmware from the SD card into the SPI NAND.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef _NAND_UPDATE_H_
#define _NAND_UPDATE_H_

#include <Uefi.h>
#include <Protocol/Shell.h>
#include <Protocol/ShellParameters.h>

//
// Layout of the SPI NAND (DeviceTree/bpi-r4.dts and scripts/build-atf.sh):
// BL2 in the first blocks, the FIP of the BL2 that boots from the NAND, then
// the UEFI variables.
//
#define NAND_FIP_BASE     0x580000
#define NAND_FIP_SIZE     0x400000
#define NAND_NVRAM_BASE   0x980000
#define NAND_BL2_LIMIT    0x200000

#define NAND_CMD_NAME     L"nandupdate"

EFI_STATUS
RunNandUpdate (
  IN EFI_SYSTEM_TABLE               *SystemTable,
  IN EFI_SHELL_PROTOCOL             *Shell,
  IN EFI_SHELL_PARAMETERS_PROTOCOL  *ShellParameters
  );

#endif // _NAND_UPDATE_H_
