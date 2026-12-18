/** @file
  USB host of MT7988A (ssusb1): xHCI, its IP port control block (IPPC),
  the clocks and the T-PHY ports that feed it.

  The controller is not on PCI, so it is registered as a non-discoverable
  MMIO device; NonDiscoverablePciDeviceDxe turns it into a PCI I/O device
  for the generic XhciDxe.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_USB_DXE_H_
#define MT7988_USB_DXE_H_

#include <Uefi.h>

//
// Size of the two register blocks of ssusb1 ("mac" and "ippc" in the DT).
//
#define MT7988_USB_XHCI_SIZE  0x2E00
#define MT7988_USB_IPPC_SIZE  0x100

//
// Clocks. The gates of ssusb1 live in INFRACFG (bank INFRA3), the parent
// muxes in TOPCKGEN. Both use the inverted gate polarity of MT7988A:
// writing a bit to the SET register stops the clock, to the CLR register
// starts it, and a set status bit means "gated" (see Mt7988I2cLib).
//
#define MT7988_INFRACFG_BASE  0x10001000UL
#define MT7988_INFRA3_CLK_STA 0x68
#define MT7988_INFRA3_CLK_CLR 0x64

//
// CLK_INFRA3_*_P1 of clk-mt7988-infracfg.c
//
#define MT7988_CLK_INFRA_133M_USB_HCK_CK_P1  BIT1    // mcu_ck,  bus clock
#define MT7988_CLK_INFRA_66M_USB_HCK_CK_P1   BIT3    // dma_ck, AHB bus clock
#define MT7988_CLK_INFRA_USB_SYS_CK_P1       BIT5    // sys_ck,  free-running system clock
#define MT7988_CLK_INFRA_USB_CK_P1           BIT7    // ref_ck,  26 MHz reference (top_xtal)
#define MT7988_CLK_INFRA_USB_FRMCNT_CK_P1    BIT9    // frame counter, CLK_IS_CRITICAL in Linux
#define MT7988_CLK_INFRA_USB_PIPE_CK_P1      BIT11   // reference of the U3 PHY port
#define MT7988_CLK_INFRA_USB_UTMI_CK_P1      BIT13   // reference of the U2 PHY port
#define MT7988_CLK_INFRA_USB_XHCI_CK_P1      BIT15   // xhci_ck, core clock
#define MT7988_CLK_INFRA3_USB_MASK           \
  (                                         \
    MT7988_CLK_INFRA_133M_USB_HCK_CK_P1 |    \
    MT7988_CLK_INFRA_66M_USB_HCK_CK_P1 |     \
    MT7988_CLK_INFRA_USB_SYS_CK_P1 |         \
    MT7988_CLK_INFRA_USB_CK_P1 |             \
    MT7988_CLK_INFRA_USB_FRMCNT_CK_P1 |      \
    MT7988_CLK_INFRA_USB_PIPE_CK_P1 |        \
    MT7988_CLK_INFRA_USB_UTMI_CK_P1 |        \
    MT7988_CLK_INFRA_USB_XHCI_CK_P1          \
  )

//
// TOPCKGEN: the gate bit of each mux that feeds an INFRA3 gate above. The
// muxes themselves are selected by BL2 (net1pll for the sys and xhci clocks,
// mmpll for the frame counter, mpll for the PHY) and are left alone.
//
#define MT7988_TOPCKGEN_BASE  0x1001B000UL
#define MT7988_CLK_CFG_6_STA  0x60
#define MT7988_CLK_CFG_6_CLR  0x68
#define MT7988_CLK_CFG_7_STA  0x70
#define MT7988_CLK_CFG_7_CLR  0x78
#define MT7988_CLK_CFG_8_STA  0x80
#define MT7988_CLK_CFG_8_CLR  0x88
#define MT7988_CLK_CFG_7_SET  0x74
#define MT7988_CLK_CFG_UPDATE0  0x1C0
#define MT7988_CLK_UPDATE_POLL  100   // microseconds per poll
#define MT7988_CLK_UPDATE_TRIES  100  // 10 ms

#define MT7988_CLK_TOP_USB_SYS_P1_SEL     BIT7    // CLK_CFG_6, mux bit 0
#define MT7988_CLK_TOP_USB_XHCI_P1_SEL    BIT23   // CLK_CFG_6, mux bit 16
#define MT7988_CLK_TOP_USB_FRMCNT_P1_SEL  BIT7    // CLK_CFG_7, mux bit 0
#define MT7988_CLK_TOP_USB_PHY_SEL        BIT23   // CLK_CFG_8, mux bit 16

//
// Glitch-free muxes: a write to SET/CLR changes the shadow only, the update
// bit applies it and clears itself when the switch is done.
//
#define MT7988_CLK_TOP_USB_FRMCNT_P1_UPD  BIT28   // CLK_CFG_UPDATE0
#define MT7988_CLK_FRMCNT_PARENT_XTAL     0
#define MT7988_CLK_FRMCNT_PARENT_MMPLL    1

#define MT7988_CLK_TOP_USB_SYS_P1_MUX     BIT0
#define MT7988_CLK_TOP_USB_XHCI_P1_MUX    BIT16
#define MT7988_CLK_TOP_USB_FRMCNT_P1_MUX  BIT0
#define MT7988_CLK_TOP_USB_PHY_SEL_MUX    BIT16

//
// APMIXED: the PLLs behind the muxes above (BL2 selects them, the kernel
// runs them the same way): mpll for the U3 PHY reference (mpll_d8_d2), mmpll
// for the frame counter (mmpll_d3_d5), net1pll for the system and core clocks
// (net1pll_d5_d4). The kernel prepares a PLL by writing its en_mask to CON0:
// the PLL itself (bit 0) and every output divider (bits 31..24). BL2 leaves
// most of the divider enables off, and an output whose enable is off is a
// dead clock — same trap as with I2C (see Mt7988I2cLib).
//
#define MT7988_APMIXED_BASE     0x1001E000UL
#define MT7988_MPLL_CON0        0x114
#define MT7988_MMPLL_CON0       0x124
#define MT7988_NET1PLL_CON0     0x144
#define MT7988_PLL_EN_MASK      0xFF000001UL
#define MT7988_PLL_DIV_RSTB     BIT23

//
// IPPC (IP Port Control) registers of ssusb1, 0x11203E00 in the DT.
//
#define MT7988_IPPC_IP_PW_CTRL0        0x00
#define MT7988_IPPC_CTRL0_IP_SW_RST    BIT0  // reset the whole IP
#define MT7988_IPPC_IP_PW_CTRL1        0x04
#define MT7988_IPPC_CTRL1_IP_HOST_PDN  BIT0  // power down the host IP
#define MT7988_IPPC_IP_PW_CTRL2        0x08
#define MT7988_IPPC_CTRL2_IP_DEV_PDN   BIT0  // power down the device IP
#define MT7988_IPPC_IP_PW_STS1         0x10
#define MT7988_IPPC_STS1_IP_SLEEP_STS  BIT30
#define MT7988_IPPC_STS1_U3_MAC_RST    BIT16
#define MT7988_IPPC_STS1_XHCI_RST      BIT11
#define MT7988_IPPC_STS1_SYS125_RST    BIT10
#define MT7988_IPPC_STS1_REF_RST       BIT8
#define MT7988_IPPC_STS1_SYSPLL_STABLE  BIT0
#define MT7988_IPPC_IP_XHCI_CAP         0x24
#define MT7988_IPPC_U3_CTRL(Port)      (0x30 + (Port) * 0x08)
#define MT7988_IPPC_U2_CTRL(Port)      (0x50 + (Port) * 0x08)
#define MT7988_IPPC_CTRL_PORT_HOST_SEL BIT2
#define MT7988_IPPC_CTRL_PORT_PDN      BIT1
#define MT7988_IPPC_CTRL_PORT_DIS      BIT0

#define MT7988_USB_MAX_PORTS_PER_SPEED  2

//
// xHCI capability and operational registers of the "mac" block.
//
#define MT7988_XHCI_CAPLENGTH(Val)  ((Val) & 0xFF)
#define MT7988_XHCI_HCIVERSION(Val)  (((Val) >> 16) & 0xFFFF)
#define MT7988_XHCI_CAP_HCSPARAMS1  0x04    // MaxPorts [31:24], MaxSlots [7:0]
#define MT7988_XHCI_CAP_HCCPARAMS1  0x10    // PPC (port power control) = bit 3
#define MT7988_XHCI_OP_PORTSC(Port)  (0x400 + (Port) * 0x10)   // from the operational base

//
// xHCI runtime registers (base = MAC + RTSOFF from the capability registers).
// MFINDEX is the first register of the runtime block, the interrupter
// register sets follow at +0x20 (IMAN0 at +0x20, ERDP0 at +0x38).
//
#define MT7988_XHCI_CAP_RTSOFF       0x18    // RTSOFF: byte offset in bits [31:14]
#define MT7988_XHCI_RTSOFF(Val)       ((Val) & ~0x3FFFUL)
#define MT7988_XHCI_RT_MFINDEX       0x00    // microframe index, free running every 125 us
#define MT7988_XHCI_RT_IMAN          0x20    // interrupter 0

//
// USB class requests used to look at the ports of a hub (chapter 11 of the
// USB 2.0 specification; the SuperSpeed hub descriptor is 0x2A).
//
#define MT7988_USB_CLASS_HUB          0x09
#define MT7988_USB_REQ_DEVICE_TO_HOST 0x80
#define MT7988_USB_REQ_TYPE_CLASS      0x20
#define MT7988_USB_REQ_TARGET_DEVICE   0x00
#define MT7988_USB_REQ_TARGET_OTHER    0x01
#define MT7988_USB_REQ_GET_STATUS      0x00
#define MT7988_USB_REQ_GET_DESCRIPTOR  0x06
#define MT7988_USB_DESC_TYPE_HUB       0x29
#define MT7988_USB_DESC_TYPE_HUB_SS    0x2A
#define MT7988_USB_PORT_STAT_CONNECTION  BIT0
#define MT7988_USB_PORT_STAT_POWER       BIT8

#define MT7988_XHCI_PORTSC_CCS     BIT0   // current connect status (RO)
#define MT7988_XHCI_PORTSC_PP      BIT9   // port power
#define MT7988_XHCI_PORTSC_CSC     BIT17  // connect status change (write 1 to clear)
//
// Bits that change state when written as 1: PED and all the change bits.
//
#define MT7988_XHCI_PORTSC_W1_MASK  (BIT1 | BIT17 | BIT18 | BIT19 | BIT20 | BIT21 | BIT22 | BIT23)

/**
  Switch the power on for every root hub port of the xHCI. Must run after the
  host controller reset (XhciDxe resets the controller after the Initialize
  callback, which returns PORTSC to its default PP = 0).

  @param[in]  Mac  Base of the xHCI ("mac") block
**/
VOID
Mt7988UsbPortPowerOn (
  IN UINTN  Mac
  );

/**
  Bring the USB2 port of the T-PHY (u2port0) into USB function mode and
  enable its PLL. Port of u2_phy_instance_init() of phy-mtk-tphy.c.

  @param[in]  PortBase  Base address of the port (0x11C50000 on BPI-R4)
**/
VOID
Mt7988TPhyU2Init (
  IN UINTN  PortBase
  );

/**
  Tell the USB2 PHY port that VBUS is valid and a session is established,
  then calibrate the HS slew rate. Port of u2_phy_instance_power_on() and
  hs_slew_rate_calibrate() of phy-mtk-tphy.c.

  @param[in]  PortBase  Base address of the port
**/
VOID
Mt7988TPhyU2PowerOn (
  IN UINTN  PortBase
  );

/**
  Force the USB2 PHY port into host mode (IDDIG = 0).

  @param[in]  PortBase  Base address of the port
**/
VOID
Mt7988TPhyU2SetHostMode (
  IN UINTN  PortBase
  );

/**
  Configure the USB3 port of the T-PHY (u3port0). Port of
  u3_phy_instance_init() of phy-mtk-tphy.c.

  @param[in]  PortBase  Base address of the port (0x11C50700 on BPI-R4)
**/
VOID
Mt7988TPhyU3Init (
  IN UINTN  PortBase
  );

#endif // MT7988_USB_DXE_H_
