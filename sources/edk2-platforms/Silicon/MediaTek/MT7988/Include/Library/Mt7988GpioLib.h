/** @file
  Minimal GPIO / pin-mux access for the "pio" block of the MT7988A.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_GPIO_LIB_H_
#define MT7988_GPIO_LIB_H_

#include <Uefi/UefiBaseType.h>

#define MT7988_GPIO_PIN_COUNT   84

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
  );

/**
  Drive a pin as output. The pin must be in GPIO mode (function 0).

  @param[in]  Value  0 or 1
**/
VOID
Mt7988GpioDirectionOutput (
  IN UINTN  Pin,
  IN UINTN  Value
  );

/**
  Configure a pin as input. The pin must be in GPIO mode (function 0).
**/
VOID
Mt7988GpioDirectionInput (
  IN UINTN  Pin
  );

/**
  Change the level of a pin. When the pin is not an output yet, this only
  presets the output latch (the level appears once the pin becomes an output).

  @param[in]  Value  0 or 1
**/
VOID
Mt7988GpioSet (
  IN UINTN  Pin,
  IN UINTN  Value
  );

/**
  Read the level of a pin.

  @return  0 or 1
**/
UINTN
Mt7988GpioGet (
  IN UINTN  Pin
  );

#endif // MT7988_GPIO_LIB_H_
