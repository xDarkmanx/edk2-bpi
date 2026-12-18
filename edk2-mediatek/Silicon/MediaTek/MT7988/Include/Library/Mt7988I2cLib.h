/** @file
  Polled bus master for the I2C controllers of the MT7988A.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_I2C_LIB_H_
#define MT7988_I2C_LIB_H_

#include <Uefi/UefiBaseType.h>

//
// Controllers: the register block and the private APDMA block, i.e. the two
// "reg" entries of the DT nodes i2c@11003000, i2c@11004000, i2c@11005000.
//
#define MT7988_I2C0_BASE       0x11003000UL
#define MT7988_I2C0_DMA_BASE   0x10217080UL
#define MT7988_I2C1_BASE       0x11004000UL
#define MT7988_I2C1_DMA_BASE   0x10217100UL
#define MT7988_I2C2_BASE       0x11005000UL
#define MT7988_I2C2_DMA_BASE   0x10217180UL

///  Largest transfer in one direction: a limit of the controller
#define MT7988_I2C_MAX_TRANSFER   255

typedef struct {
  //
  // Filled in by the caller.
  //
  UINTN   Base;
  UINTN   DmaBase;
  //
  // Filled in by Mt7988I2cInit().
  //
  UINTN                 SpeedHz;
  UINTN                 ClockHz;
  UINT8                 *TxBuf;
  UINT8                 *RxBuf;
  EFI_PHYSICAL_ADDRESS  TxPhys;
  EFI_PHYSICAL_ADDRESS  RxPhys;
} MT7988_I2C_CONTROLLER;

/**
  Prepare a controller: clocks, timing, reset, DMA buffers.

  @param[in,out]  I2c       controller, Base and DmaBase must be set
  @param[in]      SpeedHz   bus speed, 1..400000 (standard and fast modes)

  @retval EFI_SUCCESS            the controller is ready
  @retval EFI_INVALID_PARAMETER  bad arguments
  @retval EFI_OUT_OF_RESOURCES   could not allocate the DMA buffers
**/
EFI_STATUS
Mt7988I2cInit (
  IN OUT MT7988_I2C_CONTROLLER  *I2c,
  IN     UINTN                  SpeedHz
  );

/**
  One polled transaction with a 7-bit slave address.

  WriteSize > 0, ReadSize == 0   write
  WriteSize == 0, ReadSize > 0   read from the current word address
  both > 0                       write, repeated START, read (no STOP between)
  both == 0                      address only: checks whether the slave is there

  @param[in]  I2c        prepared controller
  @param[in]  Address7   7-bit slave address
  @param[in]  WriteData  bytes to write, optional
  @param[in]  WriteSize  number of bytes to write, at most MT7988_I2C_MAX_TRANSFER
  @param[out] ReadData   where to put the bytes read, optional
  @param[in]  ReadSize   number of bytes to read, at most MT7988_I2C_MAX_TRANSFER

  @retval EFI_SUCCESS            done
  @retval EFI_INVALID_PARAMETER  bad arguments
  @retval EFI_NO_RESPONSE        the slave did not acknowledge
  @retval EFI_TIMEOUT            the controller did not finish (bus stuck)
**/
EFI_STATUS
Mt7988I2cXfer (
  IN OUT MT7988_I2C_CONTROLLER  *I2c,
  IN     UINTN                  Address7,
  IN CONST UINT8                *WriteData   OPTIONAL,
  IN     UINTN                  WriteSize,
  OUT UINT8                     *ReadData    OPTIONAL,
  IN     UINTN                  ReadSize
  );

/**
  Ask whether a slave acknowledges its address: an address-only transfer.
  For a caller that polls an EEPROM this is the quiet form of the last case
  of Mt7988I2cXfer(): a missing acknowledge is not logged and does not reset
  the controller.

  @retval EFI_SUCCESS            the slave acknowledged
  @retval EFI_NO_RESPONSE        the slave did not acknowledge
  @retval EFI_INVALID_PARAMETER  bad arguments
  @retval EFI_TIMEOUT            the controller did not finish (bus stuck)
**/
EFI_STATUS
Mt7988I2cProbe (
  IN OUT MT7988_I2C_CONTROLLER  *I2c,
  IN     UINTN                  Address7
  );

#endif // MT7988_I2C_LIB_H_
