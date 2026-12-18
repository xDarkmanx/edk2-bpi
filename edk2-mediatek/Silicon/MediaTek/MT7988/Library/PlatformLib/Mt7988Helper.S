/** @file

  Early helpers for the MT7988A platform library.

  Copyright (c) 2026, Netrix Team
  Copyright (c) 2011-2020, ARM Limited and Contributors. All rights reserved.

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <AsmMacroLib.h>

//
// UART0 of MT7988A: registers 32 bit wide, 4 bytes apart, accessed the way
// TF-A's hsuart.S accesses them. BL31 leaves the port running at 115200.
//
#define MT7988_UART0_BASE   0x11000000
#define MT7988_UART_LSR     0x14
#define MT7988_UART_THR     0x00
#define MT7988_LSR_THRE     (1 << 5)
#define MT7988_LSR_TEMT     (1 << 6)

//
// Bounded wait: a silent UART must not stop the firmware here.
//
#define MT7988_UART_TRIES   1000000

/**
  The very first platform code to run after BL31 jumps into the firmware,
  before there is a stack. Put one line on the console, so that a log can
  tell "the firmware was entered" from "the firmware was never reached".
  Registers only.

  @param  MpId          MPIDR of the core (not used)
  @param  EarlyMemBase  not used
  @param  EarlyMemSize  not used
**/
ASM_FUNC (ArmPlatformPeiBootAction)
  movz  x1, #0x1100, lsl #16           // x1 = UART0 base
  movz  x2, #MT7988_UART_LSR
  add   x2, x2, x1                     // x2 = LSR
  adr   x6, Mt7988SecMarker            // x6 = text

Mt7988PutChar:
  ldrb  w7, [x6], #1
  cbz   w7, Mt7988SecDone

  MOV32 (x3, MT7988_UART_TRIES)
Mt7988WaitTx:
  ldr   w5, [x2]
  and   w5, w5, #(MT7988_LSR_THRE | MT7988_LSR_TEMT)
  cmp   w5, #(MT7988_LSR_THRE | MT7988_LSR_TEMT)
  b.eq  Mt7988TxFree
  subs  x3, x3, #1
  b.ne  Mt7988WaitTx
  ret

Mt7988TxFree:
  str   w7, [x1, #MT7988_UART_THR]     // x1 still holds the base
  b     Mt7988PutChar

Mt7988SecDone:
  ret

Mt7988SecMarker:
  .asciz  "\r\nMT7988: SEC (Banana Pi BPI-R4, UEFI 0.1)\r\n"
  .align  2
