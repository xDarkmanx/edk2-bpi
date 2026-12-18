/** @file
  Minimal GPIO / pin-mux access for the "pio" block of the MT7988A.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/Mt7988GpioLib.h>

//
// "gpio" register bank of pinctrl@1001f000 (the first "reg" of the DT node).
// Layout follows the pin field tables of pinctrl-mt7988.c:
//
//   MODE  0x300 + 0x10 * (pin / 8)    4 bits per pin, 0 = GPIO
//   DIR   0x000 + 0x10 * (pin / 32)   1 bit per pin, 1 = output
//   DOUT  0x100 + 0x10 * (pin / 32)
//   DIN   0x200 + 0x10 * (pin / 32)
//
// Every register is followed by three more copies at +4, +8 and +0xC for
// narrower accesses; only the 32-bit view at the step of 0x10 is used here.
//
#define MT7988_GPIO_BASE   0x1001F000UL
#define MT7988_GPIO_DIR    0x000
#define MT7988_GPIO_DOUT   0x100
#define MT7988_GPIO_DIN    0x200
#define MT7988_GPIO_MODE   0x300

STATIC
UINTN
ModeRegister (
  IN UINTN  Pin
  )
{
  return MT7988_GPIO_BASE + MT7988_GPIO_MODE + 0x10 * (Pin / 8);
}

STATIC
UINTN
BankRegister (
  IN UINTN  Pin,
  IN UINTN  Bank
  )
{
  return MT7988_GPIO_BASE + Bank + 0x10 * (Pin / 32);
}

STATIC
UINT32
PinMask (
  IN UINTN  Pin
  )
{
  return (UINT32)(1UL << (Pin % 32));
}

/**
  Route a pin to one of its functions.

  @param[in]  Pin       pin number (0..83), as in the "pinctrl" DT node
  @param[in]  Function  0 = plain GPIO, 1..15 = alternate functions in the
                        order of the SoC pin table (pinctrl-mt7988.c)
**/
VOID
Mt7988GpioSetMode (
  IN UINTN  Pin,
  IN UINTN  Function
  )
{
  UINTN   Reg;
  UINTN   Shift;
  UINT32  Value;

  ASSERT (Pin < MT7988_GPIO_PIN_COUNT);
  ASSERT (Function < 16);
  if ((Pin >= MT7988_GPIO_PIN_COUNT) || (Function >= 16)) {
    return;
  }

  Reg   = ModeRegister (Pin);
  Shift = (Pin % 8) * 4;
  Value = MmioRead32 (Reg) & ~(0xFU << Shift);

  MmioWrite32 (Reg, Value | ((UINT32)Function << Shift));
}

/**
  Drive a pin as output. The pin must be in GPIO mode (function 0).

  @param[in]  Value  0 or 1
**/
VOID
Mt7988GpioDirectionOutput (
  IN UINTN  Pin,
  IN UINTN  Value
  )
{
  UINTN   Reg;
  UINT32  Mask;

  ASSERT (Pin < MT7988_GPIO_PIN_COUNT);
  if (Pin >= MT7988_GPIO_PIN_COUNT) {
    return;
  }

  Mask = PinMask (Pin);

  //
  // The level is latched first, so the pin does not glitch low on the way
  // to becoming an output.
  //
  Reg = BankRegister (Pin, MT7988_GPIO_DOUT);
  if (Value != 0) {
    MmioWrite32 (Reg, MmioRead32 (Reg) | Mask);
  } else {
    MmioWrite32 (Reg, MmioRead32 (Reg) & ~Mask);
  }

  Reg = BankRegister (Pin, MT7988_GPIO_DIR);
  MmioWrite32 (Reg, MmioRead32 (Reg) | Mask);
}

/**
  Configure a pin as input. The pin must be in GPIO mode (function 0).
**/
VOID
Mt7988GpioDirectionInput (
  IN UINTN  Pin
  )
{
  UINTN  Reg;

  ASSERT (Pin < MT7988_GPIO_PIN_COUNT);
  if (Pin >= MT7988_GPIO_PIN_COUNT) {
    return;
  }

  Reg = BankRegister (Pin, MT7988_GPIO_DIR);
  MmioWrite32 (Reg, MmioRead32 (Reg) & ~PinMask (Pin));
}

/**
  Change the level of a pin. When the pin is not an output yet, this only
  presets the output latch (the level appears once the pin becomes an output).

  @param[in]  Value  0 or 1
**/
VOID
Mt7988GpioSet (
  IN UINTN  Pin,
  IN UINTN  Value
  )
{
  UINTN  Reg;

  ASSERT (Pin < MT7988_GPIO_PIN_COUNT);
  if (Pin >= MT7988_GPIO_PIN_COUNT) {
    return;
  }

  Reg = BankRegister (Pin, MT7988_GPIO_DOUT);
  if (Value != 0) {
    MmioWrite32 (Reg, MmioRead32 (Reg) | PinMask (Pin));
  } else {
    MmioWrite32 (Reg, MmioRead32 (Reg) & ~PinMask (Pin));
  }
}

/**
  Read the level of a pin.

  @return  0 or 1
**/
UINTN
Mt7988GpioGet (
  IN UINTN  Pin
  )
{
  ASSERT (Pin < MT7988_GPIO_PIN_COUNT);
  if (Pin >= MT7988_GPIO_PIN_COUNT) {
    return 0;
  }

  return ((MmioRead32 (BankRegister (Pin, MT7988_GPIO_DIN)) & PinMask (Pin)) != 0) ? 1 : 0;
}
