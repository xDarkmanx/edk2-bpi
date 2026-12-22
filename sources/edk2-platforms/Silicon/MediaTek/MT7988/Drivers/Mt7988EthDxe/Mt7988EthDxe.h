/** @file
  Ethernet of MT7988A: gmac0 and the RJ45 port behind the built-in switch.

  The frame engine of the SoC moves packets between the CPU and the PSE
  switch fabric through ADMA (index rings, one TX and one RX ring are used
  here, no interrupts: the DDONE bits are polled). gmac0 is wired to port 6
  of the MT7531-compatible switch on the GSW block; its CPU port is driven
  through the "GSW CPU bridge" instead of the USXGMII MAC, as the U-Boot
  driver of the board does. The RJ45 jacks hang off the internal GPHYs of
  switch ports 0-3, reached through the MDIO master of the GSW block.

  Register map, the hardware context of the driver and its interface.
  Everything here is a port of drivers/net/mtk_eth/ of the vendor U-Boot
  (mtk_eth.c, mt7988.c, mt753x.c) and of the clock and reset layout of
  clk-mt7988-eth.c / clk-mt7988-topckgen.c of the Linux kernel.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_ETH_DXE_H_
#define MT7988_ETH_DXE_H_

#include <Uefi/UefiBaseType.h>

//
// Base addresses. The second "reg" of the DT node (0x15400000) is the
// SGMII/USXGMII PCS of gmac1/gmac2, which gmac0 does not use.
//
#define MT7988_ETH_FE_BASE        0x15100000
#define MT7988_ETH_GMAC_BASE      (MT7988_ETH_FE_BASE + 0x10000)
#define MT7988_ETH_ADMA_BASE      (MT7988_ETH_FE_BASE + 0x6800)
#define MT7988_ETH_GDMA1_BASE     (MT7988_ETH_FE_BASE + 0x0500)
#define MT7988_ETH_GDMA2_BASE     (MT7988_ETH_FE_BASE + 0x1500)
#define MT7988_ETH_GDMA3_BASE     (MT7988_ETH_FE_BASE + 0x0540)
#define MT7988_ETH_ETHSYS_BASE    0x15000000
#define MT7988_ETH_ETHWARP_BASE   0x15031000
#define MT7988_ETH_GSW_BASE       0x15020000
// gmac0 in front of the switch: USXGMII PCS, XFI T-PHY and XFI PLL of port 0
#define MT7988_ETH_USXGMII0_BASE    0x10080000
#define MT7988_ETH_XFI_PEXTP0_BASE  0x11F20000
#define MT7988_ETH_XFI_PLL_BASE     0x11F40000
#define MT7988_ETH_TOPCKGEN_BASE  0x1001B000
#define MT7988_ETH_APMIXED_BASE   0x1001E000

//
// ETHSYS (0x15000000): clock gates and resets of NETSYS. The gates are a
// plain register where a SET bit runs the clock (clk-mt7988-eth.c:
// mtk_clk_gate_ops_no_setclr_inv, U-Boot: CLK_GATE_NO_SETCLR_INV). The
// first board run cleared them "like INFRACFG" and the first access to the
// frame engine stalled the bus for good. The ETHWARP gates at 0x14 (the
// WOCPU cores, bits 13..15) behave the same way.
//
#define MT7988_ETH_ETHSYS_FE_RST_CHK_IDLE_EN  0x28
#define MT7988_ETH_ETHSYS_CLKCFG1             0x30
#define MT7988_ETH_ETHSYS_RSTCTRL             0x34
#define MT7988_ETH_ETHSYS_SYSCFG1             0x14
#define MT7988_ETH_SYSCFG1_GE_MODE_S(n)       (12 + ((n) * 2))
#define MT7988_ETH_SYSCFG1_GE_MODE_M          0x3
#define MT7988_ETH_ETHWARP_CLKCFG             0x14
#define MT7988_ETH_ETHWARP_CLK_WOCPU          (BIT13 | BIT14 | BIT15)

#define MT7988_ETH_CLK_EN_XGP1       BIT0
#define MT7988_ETH_CLK_EN_XGP2       BIT1
#define MT7988_ETH_CLK_EN_XGP3       BIT2
#define MT7988_ETH_CLK_EN_FE         BIT6    // parent netsys_2x_sel
#define MT7988_ETH_CLK_EN_GP2        BIT7    // parent top_xtal
#define MT7988_ETH_CLK_EN_GP1        BIT8    // parent top_xtal
#define MT7988_ETH_CLK_EN_GP3        BIT10   // parent top_xtal
#define MT7988_ETH_CLK_EN_ESW        BIT16   // parent netsys_gsw_sel
#define MT7988_ETH_CLK_EN_CRYPT0     BIT29
#define MT7988_ETH_CLK_EN_ALL        \
  (MT7988_ETH_CLK_EN_XGP1 | MT7988_ETH_CLK_EN_XGP2 | MT7988_ETH_CLK_EN_XGP3 | \
   MT7988_ETH_CLK_EN_FE | MT7988_ETH_CLK_EN_GP2 | MT7988_ETH_CLK_EN_GP1 |    \
   MT7988_ETH_CLK_EN_GP3 | MT7988_ETH_CLK_EN_ESW | MT7988_ETH_CLK_EN_CRYPT0)

// The engines mtk_hw_reset() of the kernel resets: the frame engine, the
// MACs and the two upper PPE engines
#define MT7988_ETH_RSTCTRL_FE         BIT6
#define MT7988_ETH_RSTCTRL_ETH        BIT23
#define MT7988_ETH_RSTCTRL_PPE0       BIT30
#define MT7988_ETH_RSTCTRL_PPE1       BIT31
#define MT7988_ETH_RSTCTRL_MASK       \
  (MT7988_ETH_RSTCTRL_FE | MT7988_ETH_RSTCTRL_ETH | \
   MT7988_ETH_RSTCTRL_PPE0 | MT7988_ETH_RSTCTRL_PPE1)
#define MT7988_ETH_FE_RST_CHK_IDLE_DEFAULT  0x3FFFFFF

//
// ETHWARP (0x15031000): the switch core sits behind this reset
//
#define MT7988_ETH_ETHWARP_RSTCTRL     0x08
#define MT7988_ETH_ETHWARP_RST_SWITCH  BIT9

//
// XFI PLL (0x11F40000): clk-mt7988-xfipll.c, the gate is bit 31 of the
// digital block, set = running
//
#define MT7988_ETH_XFI_PLL_DIG_GLB8      0x008
#define MT7988_ETH_RG_XFI_PLL_EN         BIT31
// Software workaround for the TCL issue of the USXGMII PLL
#define MT7988_ETH_XFI_PLL_ANA_GLB8      0x108
#define MT7988_ETH_RG_XFI_PLL_ANA_SWWA   0x02283248

//
// TOPCKGEN (0x1001B000): CLK_CFG_n at n * 0x10, each with set (+4), clr (+8)
// and status (+0xC) words; the gate bit of a mux sits right above its
// selector, 1 = gated. The parent change is latched by the update bit.
//
#define MT7988_ETH_CLK_CFG_STRIDE       0x10
#define MT7988_ETH_CLK_CFG_SET_OFS      0x04
#define MT7988_ETH_CLK_CFG_CLR_OFS      0x08
#define MT7988_ETH_CLKMUX_UPDATE0       0x1C0
#define MT7988_ETH_CLKMUX_UPDATE1       0x1C4
#define MT7988_ETH_CLKMUX_UPDATE2       0x1C8
#define MT7988_ETH_CLKMUX_UPDATE3       0x1CC

#define MT7988_ETH_APMIXED_NET1PLL_CON0  0x144
#define MT7988_ETH_APMIXED_NET2PLL_CON0  0x154
#define MT7988_ETH_PLL_EN_MASK           0xFF000001

//
// Frame engine (0x15100000): global, GDM1, ADMA (PDMA v3)
//
#define MT7988_ETH_PSE_NO_DROP_CFG      0x108
#define MT7988_ETH_PSE_NO_DROP_GDM1     BIT1
#define MT7988_ETH_FE_GLO_MISC          0x124
#define MT7988_ETH_PDMA_VER_V2          BIT4
// How many received IPv4 frames are described in the log
#define MT7988_ETH_LOG_RX_IP_FRAMES  16

// Counters of GDM1 (netsys v3 layout, mtk_stats_update_mac()): cleared on read
#define MT7988_ETH_GDM1_CNT             0x2400
#define MT7988_ETH_GDM_RX_PKTS          0x08
#define MT7988_ETH_GDM_RX_OVERFLOW      0x10
#define MT7988_ETH_GDM_RX_FCS_ERR       0x14
#define MT7988_ETH_GDM_TX_SKIP          0x28
#define MT7988_ETH_GDM_TX_PKTS          0x38

#define MT7988_ETH_GDMA_IG_CTRL         0x000
#define MT7988_ETH_GDMA_EG_CTRL         0x004
#define MT7988_ETH_GDMA_CPU_BRIDGE_EN   BIT31
#define MT7988_ETH_GDMA_MAC_LSB         0x008
#define MT7988_ETH_GDMA_MAC_MSB         0x00C
#define MT7988_ETH_GDM_ICS_EN           BIT22
#define MT7988_ETH_GDM_TCS_EN           BIT21
#define MT7988_ETH_GDM_UCS_EN           BIT20
#define MT7988_ETH_GDM_STRP_CRC         BIT16
#define MT7988_ETH_GDM_MYMAC_DP_S       12
#define MT7988_ETH_GDM_BC_DP_S          8
#define MT7988_ETH_GDM_MC_DP_S          4
#define MT7988_ETH_GDM_UN_DP_S          0
#define MT7988_ETH_DP_PDMA              0
#define MT7988_ETH_DP_DISCARD           7
// GDM1 -> the GSW CPU bridge instead of the USXGMII MAC (U-Boot mt7988.c)
#define MT7988_ETH_GDMA_BRIDGE_TO_CPU                                       \
  (0xC0000000 | MT7988_ETH_GDM_ICS_EN | MT7988_ETH_GDM_TCS_EN |             \
   MT7988_ETH_GDM_UCS_EN |                                                \
   (MT7988_ETH_DP_PDMA << MT7988_ETH_GDM_MYMAC_DP_S) |                     \
   (MT7988_ETH_DP_PDMA << MT7988_ETH_GDM_BC_DP_S) |                        \
   (MT7988_ETH_DP_PDMA << MT7988_ETH_GDM_MC_DP_S) |                        \
   (MT7988_ETH_DP_PDMA << MT7988_ETH_GDM_UN_DP_S))
#define MT7988_ETH_GDMA_FWD_DISCARD                                        \
  (0x20000000 | MT7988_ETH_GDM_ICS_EN | MT7988_ETH_GDM_TCS_EN |             \
   MT7988_ETH_GDM_UCS_EN | MT7988_ETH_GDM_STRP_CRC |                       \
   (MT7988_ETH_DP_DISCARD << MT7988_ETH_GDM_MYMAC_DP_S) |                  \
   (MT7988_ETH_DP_DISCARD << MT7988_ETH_GDM_BC_DP_S) |                     \
   (MT7988_ETH_DP_DISCARD << MT7988_ETH_GDM_MC_DP_S) |                     \
   (MT7988_ETH_DP_DISCARD << MT7988_ETH_GDM_UN_DP_S))

#define MT7988_ETH_TX_BASE_PTR(n)     (0x000 + (n) * 0x10)
#define MT7988_ETH_TX_MAX_CNT(n)      (0x004 + (n) * 0x10)
#define MT7988_ETH_TX_CTX_IDX(n)      (0x008 + (n) * 0x10)
#define MT7988_ETH_TX_DTX_IDX(n)      (0x00C + (n) * 0x10)
#define MT7988_ETH_RX_BASE_PTR(n)     (0x100 + (n) * 0x10)
#define MT7988_ETH_RX_MAX_CNT(n)      (0x104 + (n) * 0x10)
#define MT7988_ETH_RX_CRX_IDX(n)      (0x108 + (n) * 0x10)
#define MT7988_ETH_RX_DRX_IDX(n)      (0x10C + (n) * 0x10)
#define MT7988_ETH_ADMA_GLO_CFG       0x204
#define MT7988_ETH_ADMA_TX_WB_DDONE   BIT6
#define MT7988_ETH_ADMA_RX_DMA_BUSY   BIT3
#define MT7988_ETH_ADMA_RX_DMA_EN     BIT2
#define MT7988_ETH_ADMA_TX_DMA_BUSY   BIT1
#define MT7988_ETH_ADMA_TX_DMA_EN     BIT0
#define MT7988_ETH_ADMA_GLO_HW_MASK   0x0000FFFF
#define MT7988_ETH_ADMA_RST_IDX       0x208
#define MT7988_ETH_ADMA_RST_DRX_IDX0  BIT16
#define MT7988_ETH_ADMA_RST_DTX_IDX0  BIT0

//
// GMAC block (0x15110000)
//
#define MT7988_ETH_GMAC_PPSC          0x0000
// The MDIO master of the frame engine (the same layout as PHY_IAC of the GSW)
#define MT7988_ETH_GMAC_PIAC          0x0004
#define MT7988_ETH_GMAC_XGMAC_STS     0x000C
#define MT7988_ETH_GMAC_P1_FORCE_LINK BIT15
#define MT7988_ETH_GMAC_MAC_MISC      0x0010
#define MT7988_ETH_GMAC_GDM1_GSW_BRIDGE  BIT0
#define MT7988_ETH_GMAC_GSW_CFG       0x0080
#define MT7988_ETH_GMAC_GSW_STS       0x0088
#define MT7988_ETH_GMAC_GSWTX_IPG_S   16
#define MT7988_ETH_GMAC_GSWTX_IPG_M   0xF0000
#define MT7988_ETH_GMAC_GSWRX_IPG_S   0
#define MT7988_ETH_GMAC_GSWRX_IPG_M   0xF
#define MT7988_ETH_GMAC_PORT_MCR(p)   (0x0100 + (p) * 0x100)
#define MT7988_ETH_GMAC_MCR_FORCE_MODE  BIT15

//
// GSW block (0x15020000): the built-in MT7531-compatible switch
//
#define MT7988_ETH_GSW_NUM_PORTS        7
#define MT7988_ETH_GSW_NUM_PHYS         4
#define MT7988_ETH_GSW_USER_PORTS       0x0F   // the RJ45 ports 0..3
#define MT7988_ETH_GSW_CPU_PORT         6
#define MT7988_ETH_GSW_PHY_ADDR_BASE    0
#define MT7988_ETH_GSW_PCR(p)           (0x2004 + (p) * 0x100)
#define MT7988_ETH_GSW_PCR_PORT_MATRIX_S  16
#define MT7988_ETH_GSW_PVC(p)           (0x2010 + (p) * 0x100)
#define MT7988_ETH_GSW_PVC_STAG_VPID_S  16
#define MT7988_ETH_GSW_PVC_VLAN_ATTR_S  6
#define MT7988_ETH_GSW_PVC_VLAN_ATTR_USER  0
#define MT7988_ETH_GSW_PMCR(p)          (0x3000 + (p) * 0x100)
#define MT7988_ETH_GSW_PMSR(p)          (0x3008 + (p) * 0x100)
#define MT7988_ETH_GSW_PMSR_LINK        BIT0
#define MT7988_ETH_GSW_SYS_CTRL         0x7000
#define MT7988_ETH_GSW_SYS_CTRL_PHY_RST BIT2
#define MT7988_ETH_GSW_SYS_CTRL_INIT_DONE  \
  (BIT16 | BIT20 | BIT21 | BIT22)
// PMDC_CFG: MDC of the master = 125 MHz / N (0x32 = 2.5 MHz after reset)
#define MT7988_ETH_GSW_PMDC_CFG         0x7014
// PHY_POLL: bit 15 preamble, bits 14 RX_TA1 check off, bits 22:16 EEE polling
#define MT7988_ETH_GSW_PHY_POLL         0x7018
#define MT7988_ETH_GSW_PHY_POLL_PRE_EN  BIT15
#define MT7988_ETH_GSW_PHY_POLL_TA1_OFF BIT14
#define MT7988_ETH_GSW_PHY_POLL_EEE     0x007F0000
// PHY status of ports 3..0 as the switch sees them: a byte per port, port 0
// in bits 7:0 (bit 0 link, bits 2:1 speed, bit 3 duplex)
#define MT7988_ETH_GSW_PSR_P3_P0        0x7020
#define MT7988_ETH_PSR_LINK             BIT0
#define MT7988_ETH_PSR_SPEED_S          1
#define MT7988_ETH_PSR_DUPLEX           BIT3
// Traffic counters of a port, cleared when read (MIBCCR 0x70FE0 counts after reset)
#define MT7988_ETH_GSW_MIB(p)           (0x4000 + (p) * 0x100)
#define MT7988_ETH_MIB_TX_DROP          0x00
#define MT7988_ETH_MIB_TX_UC            0x08
#define MT7988_ETH_MIB_TX_MC            0x0C
#define MT7988_ETH_MIB_TX_BC            0x10
#define MT7988_ETH_MIB_RX_DROP          0x60
#define MT7988_ETH_MIB_RX_FILTER        0x64
#define MT7988_ETH_MIB_RX_UC            0x68
#define MT7988_ETH_MIB_RX_MC            0x6C
#define MT7988_ETH_MIB_RX_BC            0x70

// PMCR of MT7531 and MT7988: bits 31:25 enable the forcing of the field
// below them, the value fields are the ones of MT7530
#define MT7988_ETH_PMCR_FORCE_LNK_EN    BIT31
#define MT7988_ETH_PMCR_FORCE_SPD_EN    BIT30
#define MT7988_ETH_PMCR_FORCE_DPX_EN    BIT29
#define MT7988_ETH_PMCR_FORCE_RX_FC_EN  BIT28
#define MT7988_ETH_PMCR_FORCE_TX_FC_EN  BIT27
#define MT7988_ETH_PMCR_FORCE_EEE100_EN BIT26
#define MT7988_ETH_PMCR_FORCE_EEE1G_EN  BIT25
#define MT7988_ETH_PMCR_FORCE_ALL        \
  (MT7988_ETH_PMCR_FORCE_LNK_EN | MT7988_ETH_PMCR_FORCE_SPD_EN |         \
   MT7988_ETH_PMCR_FORCE_DPX_EN | MT7988_ETH_PMCR_FORCE_RX_FC_EN |      \
   MT7988_ETH_PMCR_FORCE_TX_FC_EN | MT7988_ETH_PMCR_FORCE_EEE100_EN |   \
   MT7988_ETH_PMCR_FORCE_EEE1G_EN)
#define MT7988_ETH_PMCR_IPG_S           18
#define MT7988_ETH_PMCR_IPG_96BIT_SHORT 1
#define MT7988_ETH_PMCR_MAC_MODE        BIT16
#define MT7988_ETH_PMCR_TX_EN           BIT14
#define MT7988_ETH_PMCR_RX_EN           BIT13
#define MT7988_ETH_PMCR_BACKOFF_EN      BIT9
#define MT7988_ETH_PMCR_BACKPR_EN       BIT8
#define MT7988_ETH_PMCR_RX_FC           BIT5
#define MT7988_ETH_PMCR_TX_FC           BIT4
#define MT7988_ETH_PMCR_SPD_1000        BIT3
#define MT7988_ETH_PMCR_SPD_100         BIT2
#define MT7988_ETH_PMCR_SPD_S           2
#define MT7988_ETH_PMCR_SPD_10M         0
#define MT7988_ETH_PMCR_SPD_100M        1
#define MT7988_ETH_PMCR_SPD_1000M       2
#define MT7988_ETH_PMCR_FDX             BIT1
#define MT7988_ETH_PMCR_LINK            BIT0

// MDIO master of the switch: one command register for all internal PHYs
#define MT7988_ETH_GSW_PHY_IAC        0x701C
#define MT7988_ETH_PHY_ACS_ST         BIT31
#define MT7988_ETH_PHY_REG_ADDR_S     25
#define MT7988_ETH_PHY_REG_ADDR_M     0x7C000000
#define MT7988_ETH_PHY_ADDR_S         20
#define MT7988_ETH_PHY_ADDR_M         0x01F00000
#define MT7988_ETH_PHY_CMD_S          18
#define MT7988_ETH_PHY_CMD_M          0x000C0000
#define MT7988_ETH_PHY_ST_S           16
#define MT7988_ETH_PHY_ST_M           0x00030000
#define MT7988_ETH_PHY_RW_DATA_M      0x0000FFFF
#define MT7988_ETH_PHY_CMD_WRITE      1
#define MT7988_ETH_PHY_CMD_READ       2
#define MT7988_ETH_PHY_ST_C22         1
// The ID of the internal GPHYs (mediatek-ge-soc.c, PHY_ID_MT7988)
#define MT7988_ETH_PHY_ID1            0x03A2
#define MT7988_ETH_PHY_ID2            0x9481
// The command runs in the clock domain of the switch: let it start before
// the busy bit is polled (a 64-bit frame at 2.5 MHz takes 26 us)
#define MT7988_ETH_MDIO_START_US      5

//
// MII registers and bits (IEEE 802.3 clause 22) plus the page select of
// the MediaTek GPHY
//
#define MT7988_ETH_MII_BMCR           0x00
#define MT7988_ETH_MII_BMSR           0x01
#define MT7988_ETH_MII_ADVERTISE      0x04
#define MT7988_ETH_MII_LPA            0x05
#define MT7988_ETH_MII_CTRL1000       0x09
#define MT7988_ETH_MII_STAT1000       0x0A
#define MT7988_ETH_MII_MTK_PAGE       0x1F
#define MT7988_ETH_BMCR_RESET         BIT15
#define MT7988_ETH_BMCR_SPEED100      BIT13
#define MT7988_ETH_BMCR_ANEG_EN       BIT12
#define MT7988_ETH_BMCR_POWER_DOWN    BIT11
#define MT7988_ETH_BMCR_ANEG_RESTART  BIT9
#define MT7988_ETH_BMCR_DUPLEX_FULL   BIT8
#define MT7988_ETH_BMCR_SPEED1000     BIT6
#define MT7988_ETH_BMSR_ANEG_CAPABLE  BIT3
#define MT7988_ETH_BMSR_LINK          BIT2
#define MT7988_ETH_BMSR_ANEG_DONE     BIT5
#define MT7988_ETH_ADV_10HD           BIT5
#define MT7988_ETH_ADV_10FD           BIT6
#define MT7988_ETH_ADV_100HD          BIT7
#define MT7988_ETH_ADV_100FD          BIT8
#define MT7988_ETH_ADV_PAUSE          BIT10
#define MT7988_ETH_ADV_PAUSE_ASYM     BIT11
#define MT7988_ETH_CTRL1000_1000HD    BIT8
#define MT7988_ETH_CTRL1000_1000FD    BIT9
#define MT7988_ETH_STAT1000_LP1000HD  BIT10
#define MT7988_ETH_STAT1000_LP1000FD  BIT11
#define MT7988_ETH_MTK_PAGE_EXTENDED_1  1
#define MT7988_ETH_MTK_PHY_CTL14        0x14
#define MT7988_ETH_MTK_PHY_CTL14_DOWNSHIFT  BIT4
#define MT7988_ETH_MTK_PHY_CTL17        0x17
#define MT7988_ETH_MTK_PHY_CTL17_LINKDOWN_PWR_SAVE  BIT4

//
// ADMA descriptors of NETSYS v2/v3: eight words, one buffer per descriptor
//
typedef union {
  struct {
    UINT32    Txd1;   // buffer address
    UINT32    Txd2;   // DDONE (31), LS0 (30), SDL0 (23:8)
    UINT32    Txd3;
    UINT32    Txd4;
    UINT32    Txd5;   // FPORT (19:16)
    UINT32    Txd6;
    UINT32    Txd7;
    UINT32    Txd8;
  } Tx;

  struct {
    UINT32    Rxd1;   // buffer address
    UINT32    Rxd2;   // DDONE (31), LS0 (30), PLEN0 (23:8)
    UINT32    Rxd3;
    UINT32    Rxd4;
    UINT32    Rxd5;
    UINT32    Rxd6;
    UINT32    Rxd7;
    UINT32    Rxd8;
  } Rx;
} MT7988_ETH_DMA_DESC;

#define MT7988_ETH_TXD2_DDONE        BIT31
#define MT7988_ETH_TXD2_LS0          BIT30
#define MT7988_ETH_TXD2_SDL0_S       8
#define MT7988_ETH_TXD2_SDL0_M       0x00FFFF00
#define MT7988_ETH_TXD5_FPORT_S      16
#define MT7988_ETH_TXD5_FPORT_M      0x000F0000
#define MT7988_ETH_RXD2_DDONE        BIT31
#define MT7988_ETH_RXD2_LS0          BIT30
#define MT7988_ETH_RXD2_PLEN0_S      8
#define MT7988_ETH_RXD2_PLEN0_M      0x00FFFF00
#define MT7988_ETH_FPORT_GDM1        1

//
// Rings: sizes and the hardware context
//
#define MT7988_ETH_NUM_TX_DESC        32
#define MT7988_ETH_NUM_RX_DESC        32
#define MT7988_ETH_PKT_BUF_SIZE       2048
#define MT7988_ETH_MAX_FRAME_SIZE     1518
// IfType of the mode data: Ethernet, what MnpDxe checks for (NET_IFTYPE_ETHERNET)
#define MT7988_ETH_IF_TYPE_ETHERNET   0x01
#define MT7988_ETH_CACHE_LINE         64
// PSE port of the frames sent by the CPU: GDM1 = gmac0
#define MT7988_ETH_TX_FPORT           1

typedef struct {
  MT7988_ETH_DMA_DESC    *TxDesc;         // below 4 GiB, cache line aligned
  MT7988_ETH_DMA_DESC    *RxDesc;
  UINT8                  *TxBuf;          // MT7988_ETH_NUM_TX_DESC x MT7988_ETH_PKT_BUF_SIZE
  UINT8                  *RxBuf;
  UINT32                 TxNext;          // the descriptor the next frame goes to
  UINT32                 RxNext;          // the descriptor the next frame is expected in
  UINT32                 LinkSpeed;       // 10, 100 or 1000; 0 while the link is down
  BOOLEAN                LinkFullDuplex;
  BOOLEAN                Running;         // DMA enabled
  UINT32                 SwitchPort;      // the preferred RJ45 port, a port of the GSW block
  UINT32                 ActivePort;      // the RJ45 port with the link, MT7988_ETH_NO_PORT while it is down
  EFI_MAC_ADDRESS        MacAddress;
} MT7988_ETH_HW;

#define MT7988_ETH_NO_PORT  0xFF

/**
  Bring the controller up once: clocks, the resets, the 10G PCS, the
  switch with the CPU bridge. The DMA rings belong to Mt7988EthHwStart().
**/
EFI_STATUS
Mt7988EthHwPrepare (
  IN OUT MT7988_ETH_HW  *Hw,
  IN UINT32             SwitchPort,
  IN CONST EFI_MAC_ADDRESS  *MacAddress
  );

/**
  Reset the frame engine, set up its ports and the DMA rings, enable the
  CPU port of the switch and the packet DMA (mtk_eth_start()).
**/
EFI_STATUS
Mt7988EthHwStart (
  IN OUT MT7988_ETH_HW  *Hw
  );

/**
  Disable the packet DMA and the CPU port of the switch.
**/
VOID
Mt7988EthHwStop (
  IN OUT MT7988_ETH_HW  *Hw
  );

/**
  Stop, reset the frame engine and its rings, start again.
**/
EFI_STATUS
Mt7988EthHwRestart (
  IN OUT MT7988_ETH_HW  *Hw
  );

/**
  Poll the link of the RJ45 ports and pick the port to serve. The port
  MACs are not touched: with their reset PMCR they follow their PHYs, as
  in U-Boot. Returns TRUE while a link is up.
**/
BOOLEAN
Mt7988EthHwLinkUpdate (
  IN OUT MT7988_ETH_HW  *Hw
  );

/**
  Send one Ethernet frame. The call returns when the frame has left the
  DMA (the DDONE bit came back) or after the timeout.
**/
EFI_STATUS
Mt7988EthHwTransmit (
  IN OUT MT7988_ETH_HW  *Hw,
  IN CONST VOID         *Frame,
  IN UINTN              Length
  );

/**
  Fetch the next received frame. EFI_NOT_READY when there is none,
  EFI_BUFFER_TOO_SMALL (with the size needed) when the frame does not fit;
  the frame then stays in the ring.
**/
EFI_STATUS
Mt7988EthHwReceive (
  IN OUT MT7988_ETH_HW  *Hw,
  OUT VOID              *Frame,
  IN OUT UINTN          *Length
  );

#endif // MT7988_ETH_DXE_H_
