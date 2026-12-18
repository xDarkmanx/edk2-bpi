/** @file
  Platform hook for BaseSerialPortLib16550 on MediaTek MT7988A.

  BL31 hands UART0 over in MediaTek's high speed mode: HIGHSPEED = 3 with a
  divisor of 1 and 347 samples per bit gives 115200 baud at 40 MHz. The
  generic library only knows the 16550 formula clock / (16 * divisor). It
  sees 8n1, finds a divisor of 1 instead of 22, reprograms 22 and leaves the
  high speed registers alone: 40 MHz / (22 * 347) is 5240 baud.

  This hook returns the UART to plain 16550 mode before the library looks
  at it. Divisor 22 then means 113636 baud, which is how BL2 runs the same
  console.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Base.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/PlatformHookLib.h>

//
// Byte offsets from the UART base (MT7988A register manual, UART0 at
// 0x11000000). These are absolute offsets, NOT register indices: do not
// multiply them by PcdSerialRegisterStride.
//
#define MTK_UART_LSR           0x14
#define MTK_UART_HIGHSPEED     0x24
#define MTK_UART_SAMPLE_COUNT  0x28
#define MTK_UART_SAMPLE_POINT  0x2C
#define MTK_UART_FRACDIV_L     0x54
#define MTK_UART_FRACDIV_M     0x58

#define MTK_UART_LSR_THRE      BIT5
#define MTK_UART_LSR_TEMT      BIT6

//
// The transmit line drains in a few milliseconds; the bound only exists so
// that a dead UART cannot hang the firmware.
//
#define MTK_UART_DRAIN_TRIES   1000000

/**
  Read a UART register by its byte offset from the base, with the access
  width the serial library uses.
**/
STATIC
UINT32
UartRead (
  IN UINTN  ByteOffset
  )
{
  UINTN  Address = (UINTN)PcdGet64 (PcdSerialRegisterBase) + ByteOffset;

  if (PcdGet8 (PcdSerialRegisterAccessWidth) == 32) {
    return MmioRead32 (Address);
  }

  return MmioRead8 (Address);
}

STATIC
VOID
UartWrite (
  IN UINTN   ByteOffset,
  IN UINT32  Value
  )
{
  UINTN  Address = (UINTN)PcdGet64 (PcdSerialRegisterBase) + ByteOffset;

  if (PcdGet8 (PcdSerialRegisterAccessWidth) == 32) {
    MmioWrite32 (Address, Value);
  } else {
    MmioWrite8 (Address, (UINT8)Value);
  }
}

/**
  Platform specific initialization of the serial port.

  It is called before every use of the serial library, so it does nothing
  once the UART is in plain 16550 mode.
**/
RETURN_STATUS
EFIAPI
PlatformHookSerialPortInitialize (
  VOID
  )
{
  UINT32  Tries;

  if (!PcdGetBool (PcdSerialUseMmio)) {
    return RETURN_SUCCESS;
  }

  if (UartRead (MTK_UART_HIGHSPEED) == 0) {
    return RETURN_SUCCESS;
  }

  //
  // Let the characters of the previous stage leave the line before the
  // clocking of the transmitter is changed under them.
  //
  for (Tries = 0; Tries < MTK_UART_DRAIN_TRIES; Tries++) {
    if ((UartRead (MTK_UART_LSR) & (MTK_UART_LSR_TEMT | MTK_UART_LSR_THRE)) ==
        (MTK_UART_LSR_TEMT | MTK_UART_LSR_THRE))
    {
      break;
    }
  }

  //
  // Plain 16550 mode, as TF-A's console_hsuart_init() sets it up when it is
  // not asked for high speed mode.
  //
  UartWrite (MTK_UART_HIGHSPEED, 0);
  UartWrite (MTK_UART_SAMPLE_COUNT, 0);
  UartWrite (MTK_UART_SAMPLE_POINT, 0xFF);
  UartWrite (MTK_UART_FRACDIV_L, 0);
  UartWrite (MTK_UART_FRACDIV_M, 0);

  return RETURN_SUCCESS;
}
