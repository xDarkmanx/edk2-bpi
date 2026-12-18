/** @file
  T-PHY (generic-tphy-v2) of MT7988A: the USB2 and USB3 ports of ssusb1.

  Port of the register sequences of drivers/phy/mediatek/phy-mtk-tphy.c
  (u2_phy_instance_init, u2_phy_instance_power_on, hs_slew_rate_calibrate,
  u2_phy_instance_set_mode, u3_phy_instance_init). The kernel source is
  GPL-2.0; only the register values are reproduced here, the code is new.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include "Mt7988UsbDxe.h"

#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>

//
// Sub-bank offsets of a version V2 port (SSUSB_SIFSLV_V2_*).
//
#define TPHY_V2_U2FREQ     0x100
#define TPHY_V2_U2PHY_COM  0x300
#define TPHY_V2_SPLLC      0x000
#define TPHY_V2_U3PHYD     0x200
#define TPHY_V2_U3PHYA     0x400

//
// USB2 PHY common registers (offset from U2PHY_COM)
//
#define U3P_USBPHYACR0  0x000
#define PA0_RG_USB20_INTR_EN  BIT5

#define U3P_USBPHYACR5  0x014
#define PA5_RG_U2_HSTX_SRCAL_EN  BIT15
#define PA5_RG_U2_HSTX_SRCTRL    (BIT14 | BIT13 | BIT12)   // [14:12]
#define PA5_RG_U2_HS_100U_U3_EN  BIT11

#define U3P_USBPHYACR6  0x018
#define PA6_RG_U2_BC11_SW_EN     BIT23
#define PA6_RG_U2_OTG_VBUSCMP_EN BIT20
#define PA6_RG_U2_SQTH           (BIT3 | BIT2 | BIT1 | BIT0)   // [3:0]

#define U3P_U2PHYACR4  0x020
#define P2C_U2_GPIO_CTR_MSK  (BIT9 | BIT8)

#define U3P_U2PHYDTM0  0x068
#define P2C_FORCE_UART_EN      BIT26
#define P2C_FORCE_DATAIN       BIT23
#define P2C_FORCE_DM_PULLDOWN  BIT21
#define P2C_FORCE_DP_PULLDOWN  BIT20
#define P2C_FORCE_XCVRSEL      BIT19
#define P2C_FORCE_SUSPENDM     BIT18
#define P2C_FORCE_TERMSEL      BIT17
#define P2C_RG_DATAIN          (BIT13 | BIT12 | BIT11 | BIT10)   // [13:10]
#define P2C_RG_DMPULLDOWN      BIT7
#define P2C_RG_DPPULLDOWN      BIT6
#define P2C_RG_XCVRSEL         (BIT5 | BIT4)                      // [5:4]
#define P2C_RG_SUSPENDM        BIT3
#define P2C_RG_TERMSEL         BIT2
#define P2C_DTM0_PART_MASK     \
  (                             \
    P2C_FORCE_DATAIN |          \
    P2C_FORCE_DM_PULLDOWN |     \
    P2C_FORCE_DP_PULLDOWN |     \
    P2C_FORCE_XCVRSEL |         \
    P2C_FORCE_TERMSEL |         \
    P2C_RG_DMPULLDOWN |         \
    P2C_RG_DPPULLDOWN |         \
    P2C_RG_TERMSEL              \
  )

#define U3P_U2PHYDTM1  0x06C
#define P2C_RG_UART_EN    BIT16
#define P2C_FORCE_IDDIG   BIT9
#define P2C_RG_VBUSVALID  BIT5
#define P2C_RG_SESSEND    BIT4
#define P2C_RG_AVALID     BIT2
#define P2C_RG_IDDIG      BIT1

//
// USB2 frequency meter (offset from U2FREQ)
//
#define U3P_U2FREQ_FMCR0  0x00
#define P2F_RG_MONCLK_SEL  (BIT27 | BIT26)   // [27:26]
#define P2F_RG_FREQDET_EN  BIT24
#define P2F_RG_CYCLECNT    (                                        \
    BIT23 | BIT22 | BIT21 | BIT20 | BIT19 | BIT18 | BIT17 | BIT16 | \
    BIT15 | BIT14 | BIT13 | BIT12 | BIT11 | BIT10 | BIT9  | BIT8  | \
    BIT7  | BIT6  | BIT5  | BIT4  | BIT3  | BIT2  | BIT1  | BIT0)   // [23:0]
#define U3P_U2FREQ_VALUE   0x0C
#define U3P_U2FREQ_FMMONR1 0x10
#define P2F_RG_FRCK_EN    BIT8
#define P2F_USB_FM_VALID  BIT0

#define TPHY_FM_DET_CYCLE_CNT   1024
#define TPHY_SR_COEF_DIVISOR    1000
#define TPHY_SLEW_REF_CLK_MHZ   26  // tphy_v2_pdata.slew_ref_clock_mhz
#define TPHY_SLEW_COEF          28  // tphy_v2_pdata.slew_rate_coefficient
#define TPHY_SLEW_DEFAULT       4   // used when the frequency meter reads 0
#define TPHY_FM_POLL_US         10
#define TPHY_FM_POLL_TRIES      200 // 2 ms

//
// USB3 PHY registers (offset from SPLLC, U3PHYD and U3PHYA)
//
#define U3P_SPLLC_XTALCTL3  0x018
#define XC3_RG_U3_XTAL_RX_PWD      BIT9
#define XC3_RG_U3_FRC_XTAL_RX_PWD  BIT8

#define U3P_U3_PHYA_DA_REG0  0x100
#define P3A_RG_XTAL_EXT_EN_U3  (BIT11 | BIT10)   // [11:10]

#define U3P_U3_PHYA_REG6  0x018
#define P3A_RG_TX_EIDLE_CM  (BIT31 | BIT30 | BIT29 | BIT28)   // [31:28]

#define U3P_U3_PHYA_REG9  0x024
#define P3A_RG_RX_DAC_MUX  (BIT5 | BIT4 | BIT3 | BIT2 | BIT1)  // [5:1]

#define U3P_U3_PHYD_LFPS1  0x00C
#define P3D_RG_FWAKE_TH  (BIT21 | BIT20 | BIT19 | BIT18 | BIT17 | BIT16)   // [21:16]

#define U3P_U3_PHYD_CDR1  0x05C
#define P3D_RG_CDR_BIR_LTD1  (BIT28 | BIT27 | BIT26 | BIT25 | BIT24)   // [28:24]
#define P3D_RG_CDR_BIR_LTD0  (BIT12 | BIT11 | BIT10 | BIT9 | BIT8)     // [12:8]

#define U3P_U3_PHYD_RXDET1  0x128
#define P3D_RG_RXDET_STB2_SET  (                                         \
    BIT17 | BIT16 | BIT15 | BIT14 | BIT13 | BIT12 | BIT11 | BIT10 | BIT9)  // [17:9]

#define U3P_U3_PHYD_RXDET2  0x12C
#define P3D_RG_RXDET_STB2_SET_P3  (BIT8 | BIT7 | BIT6 | BIT5 | BIT4 | BIT3 | BIT2 | BIT1 | BIT0)  // [8:0]

#define P3D_RG_CDR_BIR_LTD0_VAL  (0xCu << 8)
#define P3D_RG_CDR_BIR_LTD1_VAL  (0x3u << 24)
#define P3D_RG_FWAKE_TH_VAL      (0x34u << 16)
#define P3D_RG_RXDET_STB2_VAL    (0x10u << 9)

/**
  HS slew rate calibration: measure the ring oscillator of the USB2 PHY with
  the frequency meter and program the transmitter slew rate from it.

  @param[in]  Com    Base of the U2PHY_COM sub-bank
  @param[in]  FmReg  Base of the U2FREQ sub-bank
**/
STATIC
VOID
TPhyHsSlewRateCalibrate (
  IN UINTN  Com,
  IN UINTN  FmReg
  )
{
  UINT32  Reg;
  UINT32  FmOut;
  UINT32  Calib;
  UINTN   Try;

  //
  // Enable the USB ring oscillator and the free run clock of the meter,
  // count 1024 cycles. MONCLK_SEL only exists on version V1 and is left at 0.
  //
  MmioOr32 (Com + U3P_USBPHYACR5, PA5_RG_U2_HSTX_SRCAL_EN);
  MicroSecondDelay (1);

  MmioOr32 (FmReg + U3P_U2FREQ_FMMONR1, P2F_RG_FRCK_EN);

  Reg = MmioRead32 (FmReg + U3P_U2FREQ_FMCR0);
  Reg &= ~(P2F_RG_CYCLECNT | P2F_RG_MONCLK_SEL);
  Reg |= TPHY_FM_DET_CYCLE_CNT;
  MmioWrite32 (FmReg + U3P_U2FREQ_FMCR0, Reg);

  MmioOr32 (FmReg + U3P_U2FREQ_FMCR0, P2F_RG_FREQDET_EN);

  for (Try = 0; Try < TPHY_FM_POLL_TRIES; Try++) {
    if ((MmioRead32 (FmReg + U3P_U2FREQ_FMMONR1) & P2F_USB_FM_VALID) != 0) {
      break;
    }

    MicroSecondDelay (TPHY_FM_POLL_US);
  }

  FmOut = MmioRead32 (FmReg + U3P_U2FREQ_VALUE);

  MmioAnd32 (FmReg + U3P_U2FREQ_FMCR0, ~P2F_RG_FREQDET_EN);
  MmioAnd32 (FmReg + U3P_U2FREQ_FMMONR1, ~P2F_RG_FRCK_EN);

  if (FmOut != 0) {
    //
    // (1024 / FM_OUT) * reference clock in MHz * coefficient, rounded to
    // the nearest integer, then divided by the coefficient divisor.
    //
    Calib = TPHY_SLEW_REF_CLK_MHZ * TPHY_SLEW_COEF * TPHY_FM_DET_CYCLE_CNT;
    Calib = Calib / FmOut;
    Calib = (Calib + TPHY_SR_COEF_DIVISOR / 2) / TPHY_SR_COEF_DIVISOR;
  } else {
    Calib = TPHY_SLEW_DEFAULT;
  }

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Usb: U2 PHY slew calibration: fm_out %u, value %u\n",
    FmOut,
    Calib
    ));

  MmioAndThenOr32 (Com + U3P_USBPHYACR5, ~PA5_RG_U2_HSTX_SRCTRL, (Calib << 12) & PA5_RG_U2_HSTX_SRCTRL);
  MmioAnd32 (Com + U3P_USBPHYACR5, ~PA5_RG_U2_HSTX_SRCAL_EN);
}

/**
  Bring the USB2 PHY port into USB function mode and enable its PLL.
**/
VOID
Mt7988TPhyU2Init (
  IN UINTN  PortBase
  )
{
  UINTN  Com;

  Com = PortBase + TPHY_V2_U2PHY_COM;

  //
  // Switch to the USB function and enable the USB PLL.
  //
  MmioAnd32 (Com + U3P_U2PHYDTM0, ~(P2C_FORCE_UART_EN | P2C_FORCE_SUSPENDM));
  MmioAnd32 (Com + U3P_U2PHYDTM0, ~(P2C_RG_XCVRSEL | P2C_RG_DATAIN | P2C_DTM0_PART_MASK));
  MmioAnd32 (Com + U3P_U2PHYDTM1, ~P2C_RG_UART_EN);

  MmioOr32 (Com + U3P_USBPHYACR0, PA0_RG_USB20_INTR_EN);

  //
  // Do not switch the 100 uA current to SSUSB.
  //
  MmioAnd32 (Com + U3P_USBPHYACR5, ~PA5_RG_U2_HS_100U_U3_EN);

  MmioAnd32 (Com + U3P_U2PHYACR4, ~P2C_U2_GPIO_CTR_MSK);

  //
  // DP/DM BC1.1 path disable, squelch threshold 2.
  //
  MmioAnd32 (Com + U3P_USBPHYACR6, ~PA6_RG_U2_BC11_SW_EN);
  MmioAndThenOr32 (Com + U3P_USBPHYACR6, ~PA6_RG_U2_SQTH, 2);
}

/**
  Tell the USB2 PHY port that VBUS is valid and a session is established,
  then calibrate the HS slew rate.
**/
VOID
Mt7988TPhyU2PowerOn (
  IN UINTN  PortBase
  )
{
  UINTN  Com;

  Com = PortBase + TPHY_V2_U2PHY_COM;

  //
  // OTG enable: VBUS valid, A-device, session valid.
  //
  MmioOr32 (Com + U3P_USBPHYACR6, PA6_RG_U2_OTG_VBUSCMP_EN);
  MmioOr32 (Com + U3P_U2PHYDTM1, P2C_RG_VBUSVALID | P2C_RG_AVALID);
  MmioAnd32 (Com + U3P_U2PHYDTM1, ~P2C_RG_SESSEND);

  TPhyHsSlewRateCalibrate (Com, PortBase + TPHY_V2_U2FREQ);
}

/**
  Force the USB2 PHY port into host mode.
**/
VOID
Mt7988TPhyU2SetHostMode (
  IN UINTN  PortBase
  )
{
  UINTN  Com;

  Com = PortBase + TPHY_V2_U2PHY_COM;

  MmioOr32 (Com + U3P_U2PHYDTM1, P2C_FORCE_IDDIG);
  MmioAnd32 (Com + U3P_U2PHYDTM1, ~P2C_RG_IDDIG);
}

/**
  Configure the USB3 PHY port. The port stays in its default mode: the
  "mediatek,force-mode" property, which would switch it from PCIe RC mode,
  is not used on MT7988A.
**/
VOID
Mt7988TPhyU3Init (
  IN UINTN  PortBase
  )
{
  UINTN  Spllc;
  UINTN  Phyd;
  UINTN  Phya;

  Spllc = PortBase + TPHY_V2_SPLLC;
  Phyd  = PortBase + TPHY_V2_U3PHYD;
  Phya  = PortBase + TPHY_V2_U3PHYA;

  //
  // Gate the PCIe analog XTAL clock and the XSQ buffer.
  //
  MmioOr32 (Spllc + U3P_SPLLC_XTALCTL3, XC3_RG_U3_XTAL_RX_PWD | XC3_RG_U3_FRC_XTAL_RX_PWD);
  MmioAndThenOr32 (Phya + U3P_U3_PHYA_DA_REG0, ~P3A_RG_XTAL_EXT_EN_U3, 2u << 10);

  MmioAndThenOr32 (Phya + U3P_U3_PHYA_REG9, ~P3A_RG_RX_DAC_MUX, 4u << 1);
  MmioAndThenOr32 (Phya + U3P_U3_PHYA_REG6, ~P3A_RG_TX_EIDLE_CM, 0xEu << 28);

  MmioAndThenOr32 (
    Phyd + U3P_U3_PHYD_CDR1,
    ~(P3D_RG_CDR_BIR_LTD0 | P3D_RG_CDR_BIR_LTD1),
    P3D_RG_CDR_BIR_LTD0_VAL | P3D_RG_CDR_BIR_LTD1_VAL
    );

  MmioAndThenOr32 (Phyd + U3P_U3_PHYD_LFPS1, ~P3D_RG_FWAKE_TH, P3D_RG_FWAKE_TH_VAL);
  MmioAndThenOr32 (Phyd + U3P_U3_PHYD_RXDET1, ~P3D_RG_RXDET_STB2_SET, P3D_RG_RXDET_STB2_VAL);
  MmioAndThenOr32 (Phyd + U3P_U3_PHYD_RXDET2, ~P3D_RG_RXDET_STB2_SET_P3, 0x10u);
}
