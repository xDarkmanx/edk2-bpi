/** @file
  gmac0 of MT7988A and the RJ45 port behind the built-in switch: hardware
  layer of the simple network protocol driver.

  Port of the U-Boot driver of the board (drivers/net/mtk_eth/mtk_eth.c,
  mt7988.c and mt753x.c), with the clock and reset layout taken from the
  Linux drivers clk-mt7988-eth.c, clk-mt7988-topckgen.c and mtk_eth_soc.c:

  - clocks: the PLL dividers net1pll/net2pll, the TOPCKGEN muxes of NETSYS
    (netsys_2x_sel to net2pll and netsys_gsw_sel to net1pll_d4, as the DT
    assigns them, the others at their reset default) and the ETHSYS gates;
  - reset of the frame engine, the MACs, WDMA and the PPE engines through
    ETHSYS_RSTCTRL, with the idle check disabled around it;
  - gmac0: the GDM1 port of the PSE talks to port 6 of the switch through
    the GSW CPU bridge, the USXGMII MAC is bypassed;
  - the switch: port matrix (the served port to the CPU, the CPU to the
    served port), the internal GPHYs on MDIO, autonegotiation;
  - ADMA: one TX and one RX ring of 32 descriptors, polled DDONE bits.

  The CPU caches are not coherent with the DMA: descriptors and buffers are
  cleaned after every CPU write and invalidated before every CPU read.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include "Mt7988EthDxe.h"
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>

//
// The TOPCKGEN muxes of NETSYS, in the order of clk-mt7988-topckgen.c.
// Parent -1 leaves the reset default, as the kernel does: only the two
// parents the DT assigns through assigned-clock-parents are selected here.
//
typedef struct {
  UINT8   Cfg;           // number of CLK_CFG_n
  UINT8   MuxShift;
  UINT8   MuxWidth;
  UINT8   GateShift;
  UINT16  UpdateReg;     // CLKMUX_UPDATEn
  UINT8   UpdateShift;
  INT8    Parent;
} MT7988_ETH_CLK_MUX;

STATIC CONST MT7988_ETH_CLK_MUX  mClockMuxes[] = {
  {  0,  0, 2,  7, MT7988_ETH_CLKMUX_UPDATE0,  0, -1 },   // netsys_sel
  {  0,  8, 2, 15, MT7988_ETH_CLKMUX_UPDATE0,  1, -1 },   // netsys_500m_sel
  {  0, 16, 2, 23, MT7988_ETH_CLKMUX_UPDATE0,  2,  1 },   // netsys_2x_sel: net2pll
  {  0, 24, 2, 31, MT7988_ETH_CLKMUX_UPDATE0,  3,  1 },   // netsys_gsw_sel: net1pll_d4
  {  1,  0, 1,  7, MT7988_ETH_CLKMUX_UPDATE0,  4, -1 },   // eth_gmii_sel
  {  1,  8, 3, 15, MT7988_ETH_CLKMUX_UPDATE0,  5, -1 },   // netsys_mcu_sel
  {  1, 16, 3, 23, MT7988_ETH_CLKMUX_UPDATE0,  6, -1 },   // netsys_pao_2x_sel
  { 11,  8, 1, 15, MT7988_ETH_CLKMUX_UPDATE1, 14, -1 },   // eth_refck_50m_sel
  { 11, 16, 1, 23, MT7988_ETH_CLKMUX_UPDATE1, 15, -1 },   // eth_sys_200m_sel
  { 11, 24, 1, 31, MT7988_ETH_CLKMUX_UPDATE1, 16, -1 },   // eth_sys_sel
  { 16, 24, 1, 31, MT7988_ETH_CLKMUX_UPDATE2,  5, -1 },   // netsys_sync_250m_sel
  { 17, 16, 1, 23, MT7988_ETH_CLKMUX_UPDATE2,  8, -1 },   // netsys_ppefb_250m_sel
  { 17, 24, 2, 31, MT7988_ETH_CLKMUX_UPDATE2,  9, -1 },   // netsys_warp_sel
  { 18,  0, 1,  7, MT7988_ETH_CLKMUX_UPDATE2, 10, -1 },   // eth_mii_sel
};

//
// PMCR of the CPU port once the DMA runs: link forced up, 1 Gb/s full
// duplex with flow control both ways, as the U-Boot driver leaves it.
//
#define MT7988_ETH_CPU_PORT_PMCR_ON                                       \
  (MT7988_ETH_PMCR_FORCE_ALL |                                            \
   (MT7988_ETH_PMCR_IPG_96BIT_SHORT << MT7988_ETH_PMCR_IPG_S) |           \
   MT7988_ETH_PMCR_MAC_MODE | MT7988_ETH_PMCR_TX_EN |                      \
   MT7988_ETH_PMCR_RX_EN | MT7988_ETH_PMCR_BACKOFF_EN |                    \
   MT7988_ETH_PMCR_BACKPR_EN | MT7988_ETH_PMCR_RX_FC |                     \
   MT7988_ETH_PMCR_TX_FC |                                                \
   (MT7988_ETH_PMCR_SPD_1000M << MT7988_ETH_PMCR_SPD_S) |                  \
   MT7988_ETH_PMCR_FDX | MT7988_ETH_PMCR_LINK)

//
// PMCR of a user port with its link down: every field forced to zero.
//
#define MT7988_ETH_PORT_PMCR_OFF   MT7988_ETH_PMCR_FORCE_ALL

//
// Fields of a user port PMCR mt7530_phylink_mac_link_up() replaces.
//
#define MT7988_ETH_PORT_PMCR_MASK  \
  (MT7988_ETH_PMCR_FORCE_ALL | MT7988_ETH_PMCR_TX_EN | MT7988_ETH_PMCR_RX_EN)

STATIC BOOLEAN  mRxLogged;

STATIC
VOID
StallUs (
  IN UINTN  Microseconds
  )
{
  gBS->Stall (Microseconds);
}

STATIC
VOID
EthsysRmw (
  IN UINT32  Reg,
  IN UINT32  Clear,
  IN UINT32  Set
  )
{
  UINT32  Value;

  Value  = MmioRead32 (MT7988_ETH_ETHSYS_BASE + Reg);
  Value  = (Value & ~Clear) | Set;
  MmioWrite32 (MT7988_ETH_ETHSYS_BASE + Reg, Value);
}

STATIC
VOID
FeRmw (
  IN UINT32  Reg,
  IN UINT32  Clear,
  IN UINT32  Set
  )
{
  UINT32  Value;

  Value  = MmioRead32 (MT7988_ETH_FE_BASE + Reg);
  Value  = (Value & ~Clear) | Set;
  MmioWrite32 (MT7988_ETH_FE_BASE + Reg, Value);
}

STATIC
VOID
AdmaWrite (
  IN UINT32  Reg,
  IN UINT32  Value
  )
{
  MmioWrite32 (MT7988_ETH_ADMA_BASE + Reg, Value);
}

STATIC
UINT32
AdmaRead (
  IN UINT32  Reg
  )
{
  return MmioRead32 (MT7988_ETH_ADMA_BASE + Reg);
}

STATIC
VOID
AdmaRmw (
  IN UINT32  Reg,
  IN UINT32  Clear,
  IN UINT32  Set
  )
{
  UINT32  Value;

  Value  = AdmaRead (Reg);
  Value  = (Value & ~Clear) | Set;
  AdmaWrite (Reg, Value);
}

STATIC
VOID
Gdma1Write (
  IN UINT32  Reg,
  IN UINT32  Value
  )
{
  MmioWrite32 (MT7988_ETH_GDMA1_BASE + Reg, Value);
}

STATIC
VOID
GmacRmw (
  IN UINT32  Reg,
  IN UINT32  Clear,
  IN UINT32  Set
  )
{
  UINT32  Value;

  Value  = MmioRead32 (MT7988_ETH_GMAC_BASE + Reg);
  Value  = (Value & ~Clear) | Set;
  MmioWrite32 (MT7988_ETH_GMAC_BASE + Reg, Value);
}

STATIC
UINT32
GswRead (
  IN UINT32  Reg
  )
{
  return MmioRead32 (MT7988_ETH_GSW_BASE + Reg);
}

STATIC
VOID
GswWrite (
  IN UINT32  Reg,
  IN UINT32  Value
  )
{
  MmioWrite32 (MT7988_ETH_GSW_BASE + Reg, Value);
}

STATIC
UINT32
PhysicalAddress (
  IN CONST VOID  *Address
  )
{
  return (UINT32)(UINTN)Address;
}

/**
  Clocks of NETSYS: the PLLs, the TOPCKGEN muxes with their gates, and
  the gates of ETHSYS. Running them again is harmless.
**/
STATIC
VOID
EthClocksEnable (
  VOID
  )
{
  CONST MT7988_ETH_CLK_MUX  *Mux;
  UINTN                     Index;
  UINTN                     Timeout;
  UINT32                    Base;
  UINT32                    Mask;

  MmioWrite32 (
    MT7988_ETH_APMIXED_BASE + MT7988_ETH_APMIXED_NET1PLL_CON0,
    MmioRead32 (MT7988_ETH_APMIXED_BASE + MT7988_ETH_APMIXED_NET1PLL_CON0) | MT7988_ETH_PLL_EN_MASK
    );
  MmioWrite32 (
    MT7988_ETH_APMIXED_BASE + MT7988_ETH_APMIXED_NET2PLL_CON0,
    MmioRead32 (MT7988_ETH_APMIXED_BASE + MT7988_ETH_APMIXED_NET2PLL_CON0) | MT7988_ETH_PLL_EN_MASK
    );

  for (Index = 0; Index < ARRAY_SIZE (mClockMuxes); Index++) {
    Mux  = &mClockMuxes[Index];
    Base = MT7988_ETH_TOPCKGEN_BASE + Mux->Cfg * MT7988_ETH_CLK_CFG_STRIDE;
    // The gate bit is inverted: clearing it lets the clock run.
    MmioWrite32 (Base + MT7988_ETH_CLK_CFG_CLR_OFS, (1u << Mux->GateShift));
    if (Mux->Parent >= 0) {
      Mask = ((1u << Mux->MuxWidth) - 1) << Mux->MuxShift;
      MmioWrite32 (Base + MT7988_ETH_CLK_CFG_CLR_OFS, Mask);
      MmioWrite32 (
        Base + MT7988_ETH_CLK_CFG_SET_OFS,
        ((UINT32)Mux->Parent << Mux->MuxShift) & Mask
        );
      MmioWrite32 (
        MT7988_ETH_TOPCKGEN_BASE + Mux->UpdateReg,
        (1u << Mux->UpdateShift)
        );
      for (Timeout = 0; Timeout < 1000; Timeout++) {
        if ((MmioRead32 (MT7988_ETH_TOPCKGEN_BASE + Mux->UpdateReg) & (1u << Mux->UpdateShift)) == 0) {
          break;
        }

        StallUs (10);
      }

      if (Timeout == 1000) {
        DEBUG ((DEBUG_WARN, "Mt7988Eth: CLK_CFG_%u: parent change did not settle\n", Mux->Cfg));
      }
    }
  }

  // ETHSYS gates: inverted too, a set bit stops the clock.
  MmioWrite32 (
    MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_CLKCFG1,
    MmioRead32 (MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_CLKCFG1) & ~MT7988_ETH_CLK_EN_ALL
    );

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: clocks: CLKCFG1 gated 0x%x, CLK_CFG_0 0x%08x, CLK_CFG_11 0x%08x\n",
    MmioRead32 (MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_CLKCFG1),
    MmioRead32 (MT7988_ETH_TOPCKGEN_BASE + 0x10 * 0),
    MmioRead32 (MT7988_ETH_TOPCKGEN_BASE + 0x10 * 11)
    ));
}

/**
  Reset of the frame engine, the MACs, WDMA and the PPE engines. The idle
  check of the FE reset has to be off while the reset is asserted, the
  kernel puts its default back afterwards (mtk_hw_reset()).
**/
STATIC
VOID
FeReset (
  VOID
  )
{
  CONST UINT32  Mask = MT7988_ETH_RSTCTRL_ETH | MT7988_ETH_RSTCTRL_FE | \
                       MT7988_ETH_RSTCTRL_WDMA0 | MT7988_ETH_RSTCTRL_WDMA1 | \
                       MT7988_ETH_RSTCTRL_WDMA2 | MT7988_ETH_RSTCTRL_PPE0 | \
                       MT7988_ETH_RSTCTRL_PPE1 | MT7988_ETH_RSTCTRL_PPE2;

  MmioWrite32 (MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_FE_RST_CHK_IDLE_EN, 0);
  EthsysRmw (MT7988_ETH_ETHSYS_RSTCTRL, 0, Mask);
  StallUs (1000);
  EthsysRmw (MT7988_ETH_ETHSYS_RSTCTRL, Mask, 0);
  StallUs (10000);
  MmioWrite32 (
    MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_FE_RST_CHK_IDLE_EN,
    MT7988_ETH_FE_RST_CHK_IDLE_DEFAULT
    );
  FeRmw (MT7988_ETH_FE_GLO_MISC, 0, MT7988_ETH_PDMA_VER_V2);
}

/**
  MDIO timing of the GMAC block (mtk_eth_mdc_init()).
**/
STATIC
VOID
MdcInit (
  VOID
  )
{
  UINT32  Divider;

  Divider = (MT7988_ETH_MDC_MAX_FREQ + MT7988_ETH_MDC_FREQ - 1) / MT7988_ETH_MDC_FREQ;
  GmacRmw (MT7988_ETH_GMAC_MAC_MISC, 0, MT7988_ETH_GMAC_MDC_TURBO);
  GmacRmw (
    MT7988_ETH_GMAC_PPSC,
    MT7988_ETH_GMAC_PHY_MDC_CFG_M,
    (Divider << MT7988_ETH_GMAC_PHY_MDC_CFG_S) & MT7988_ETH_GMAC_PHY_MDC_CFG_M
    );
}

/**
  Clause 22 access to an internal GPHY through the MDIO master of the GSW
  block (mt7531_mii_rw()).
**/
STATIC
EFI_STATUS
GswPhyAccess (
  IN UINT32   Phy,
  IN UINT32   Reg,
  IN BOOLEAN  Write,
  IN UINT32   WriteData,
  OUT UINT32  *ReadData OPTIONAL
  )
{
  UINT32  Value;
  UINTN   Timeout;

  Value = MT7988_ETH_PHY_ACS_ST |
          ((Reg << MT7988_ETH_PHY_REG_ADDR_S) & MT7988_ETH_PHY_REG_ADDR_M) |
          ((Phy << MT7988_ETH_PHY_ADDR_S) & MT7988_ETH_PHY_ADDR_M) |
          (((Write ? MT7988_ETH_PHY_CMD_WRITE : MT7988_ETH_PHY_CMD_READ) << MT7988_ETH_PHY_CMD_S) & MT7988_ETH_PHY_CMD_M) |
          ((MT7988_ETH_PHY_ST_C22 << MT7988_ETH_PHY_ST_S) & MT7988_ETH_PHY_ST_M);

  if (Write) {
    Value |= WriteData & MT7988_ETH_PHY_RW_DATA_M;
  }

  GswWrite (MT7988_ETH_GSW_PHY_IAC, Value);

  for (Timeout = 0; Timeout < 10000; Timeout++) {
    if ((GswRead (MT7988_ETH_GSW_PHY_IAC) & MT7988_ETH_PHY_ACS_ST) == 0) {
      break;
    }

    StallUs (10);
  }

  if (Timeout == 10000) {
    DEBUG ((DEBUG_ERROR, "Mt7988Eth: MDIO %a phy %u reg 0x%02x timed out\n", Write ? "write" : "read", Phy, Reg));
    return EFI_TIMEOUT;
  }

  if (!Write && (ReadData != NULL)) {
    *ReadData = GswRead (MT7988_ETH_GSW_PHY_IAC) & MT7988_ETH_PHY_RW_DATA_M;
  }

  return EFI_SUCCESS;
}

STATIC
UINT16
PhyRead (
  IN UINT32  Phy,
  IN UINT32  Reg
  )
{
  UINT32  Value = 0xFFFF;

  GswPhyAccess (Phy, Reg, FALSE, 0, &Value);
  return (UINT16)Value;
}

STATIC
VOID
PhyWrite (
  IN UINT32  Phy,
  IN UINT32  Reg,
  IN UINT16  Value
  )
{
  GswPhyAccess (Phy, Reg, TRUE, Value, NULL);
}

/**
  Tweaks of the internal GPHYs of mt7988_phy_setting(): automatic downshift
  and power saving while the link is down, both in the extended page 1.
**/
STATIC
VOID
PhySettings (
  IN UINT32  Phy
  )
{
  UINT16  Value;

  PhyWrite (Phy, MT7988_ETH_MII_MTK_PAGE, MT7988_ETH_MTK_PAGE_EXTENDED_1);
  Value = PhyRead (Phy, MT7988_ETH_MTK_PHY_CTL14);
  PhyWrite (Phy, MT7988_ETH_MTK_PHY_CTL14, Value | MT7988_ETH_MTK_PHY_CTL14_DOWNSHIFT);
  Value = PhyRead (Phy, MT7988_ETH_MTK_PHY_CTL17);
  PhyWrite (Phy, MT7988_ETH_MTK_PHY_CTL17, Value | MT7988_ETH_MTK_PHY_CTL17_LINKDOWN_PWR_SAVE);
  // Back to page 0: the link is polled there.
  PhyWrite (Phy, MT7988_ETH_MII_MTK_PAGE, 0);
}

/**
  gmac0 and the switch: the GSW CPU bridge path of mt7988_setup().
**/
STATIC
VOID
GswSetup (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  UINT32  Port;
  UINT32  Pmcr;

  // The switch core comes out of its reset on the ETHWARP block.
  MmioWrite32 (
    MT7988_ETH_ETHWARP_BASE + MT7988_ETH_ETHWARP_RSTCTRL,
    MmioRead32 (MT7988_ETH_ETHWARP_BASE + MT7988_ETH_ETHWARP_RSTCTRL) | MT7988_ETH_ETHWARP_RST_SWITCH
    );
  StallUs (1000);
  MmioWrite32 (
    MT7988_ETH_ETHWARP_BASE + MT7988_ETH_ETHWARP_RSTCTRL,
    MmioRead32 (MT7988_ETH_ETHWARP_BASE + MT7988_ETH_ETHWARP_RSTCTRL) & ~MT7988_ETH_ETHWARP_RST_SWITCH
    );
  StallUs (50000);

  // gmac0: GE mode 0 and the MAC itself off, GDM1 talks to the switch.
  EthsysRmw (
    MT7988_ETH_ETHSYS_SYSCFG1,
    MT7988_ETH_SYSCFG1_GE_MODE_M << MT7988_ETH_SYSCFG1_GE_MODE_S (0),
    0
    );
  MmioWrite32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_PORT_MCR (0), MT7988_ETH_GMAC_MCR_FORCE_MODE);
  FeRmw (MT7988_ETH_PSE_NO_DROP_CFG, 0, MT7988_ETH_PSE_NO_DROP_GDM1);
  GmacRmw (MT7988_ETH_GMAC_MAC_MISC, 0, MT7988_ETH_GMAC_GDM1_GSW_BRIDGE);
  GmacRmw (MT7988_ETH_GMAC_XGMAC_STS, 0, MT7988_ETH_GMAC_P1_FORCE_LINK);
  GmacRmw (
    MT7988_ETH_GMAC_GSW_CFG,
    MT7988_ETH_GMAC_GSWTX_IPG_M | MT7988_ETH_GMAC_GSWRX_IPG_M,
    (0xB << MT7988_ETH_GMAC_GSWTX_IPG_S) | (0xB << MT7988_ETH_GMAC_GSWRX_IPG_S)
    );

  // Port matrix (mt753x_port_isolation()): the served port forwards to the
  // CPU port only, the CPU port to the served port only, the other ports
  // nowhere. Every port is an untagged user port.
  for (Port = 0; Port < MT7988_ETH_GSW_NUM_PORTS; Port++) {
    UINT32  Matrix = 0;

    if (Port == MT7988_ETH_GSW_CPU_PORT) {
      Matrix = 1u << Hw->SwitchPort;
    } else if (Port == Hw->SwitchPort) {
      Matrix = 1u << MT7988_ETH_GSW_CPU_PORT;
    }

    GswWrite (MT7988_ETH_GSW_PCR (Port), Matrix << MT7988_ETH_GSW_PCR_PORT_MATRIX_S);
    GswWrite (
      MT7988_ETH_GSW_PVC (Port),
      (0x8100u << MT7988_ETH_GSW_PVC_STAG_VPID_S) |
      (MT7988_ETH_GSW_PVC_VLAN_ATTR_USER << MT7988_ETH_GSW_PVC_VLAN_ATTR_S)
      );
  }

  // The CPU port is kept down until the DMA runs.
  GswWrite (MT7988_ETH_GSW_PMCR (MT7988_ETH_GSW_CPU_PORT), MT7988_ETH_PMCR_FORCE_LNK_EN);

  // The user port follows its PHY, forced down until the link is up.
  Pmcr = GswRead (MT7988_ETH_GSW_PMCR (Hw->SwitchPort));
  Pmcr = (Pmcr & ~MT7988_ETH_PORT_PMCR_MASK) | MT7988_ETH_PORT_PMCR_OFF;
  GswWrite (MT7988_ETH_GSW_PMCR (Hw->SwitchPort), Pmcr);

  // Internal GPHYs: up and tweaked, autonegotiation restarted on the served
  // port (registers 9 and 4 with everything the GPHY can do).
  for (Port = 0; Port < MT7988_ETH_GSW_NUM_PHYS; Port++) {
    UINT32  Phy = MT7988_ETH_GSW_PHY_ADDR_BASE + Port;
    UINT16  Value;

    Value = PhyRead (Phy, MT7988_ETH_MII_BMCR);
    PhyWrite (Phy, MT7988_ETH_MII_BMCR, Value & ~MT7988_ETH_BMCR_POWER_DOWN);
    PhySettings (Phy);
    DEBUG ((
      DEBUG_INFO,
      "Mt7988Eth: gsw phy %u id %04x:%04x bmcr 0x%04x\n",
      Port,
      PhyRead (Phy, 0x02),
      PhyRead (Phy, 0x03),
      PhyRead (Phy, MT7988_ETH_MII_BMCR)
      ));
  }

  {
    UINT32  Phy = MT7988_ETH_GSW_PHY_ADDR_BASE + Hw->SwitchPort;

    PhyWrite (
      Phy,
      MT7988_ETH_MII_CTRL1000,
      MT7988_ETH_CTRL1000_1000FD | MT7988_ETH_CTRL1000_1000HD
      );
    PhyWrite (
      Phy,
      MT7988_ETH_MII_ADVERTISE,
      MT7988_ETH_ADV_10HD | MT7988_ETH_ADV_10FD | MT7988_ETH_ADV_100HD |
      MT7988_ETH_ADV_100FD | MT7988_ETH_ADV_PAUSE | MT7988_ETH_ADV_PAUSE_ASYM
      );
    PhyWrite (
      Phy,
      MT7988_ETH_MII_BMCR,
      MT7988_ETH_BMCR_ANEG_EN | MT7988_ETH_BMCR_ANEG_RESTART | MT7988_ETH_BMCR_SPEED100
      );
  }

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: gsw reset 0x%x, PCR%u 0x%08x, PMCR%u 0x%08x, serving switch port %u\n",
    MmioRead32 (MT7988_ETH_ETHWARP_BASE + MT7988_ETH_ETHWARP_RSTCTRL),
    MT7988_ETH_GSW_CPU_PORT,
    GswRead (MT7988_ETH_GSW_PCR (MT7988_ETH_GSW_CPU_PORT)),
    Hw->SwitchPort,
    GswRead (MT7988_ETH_GSW_PMCR (Hw->SwitchPort)),
    Hw->SwitchPort
    ));
}

/**
  The TX and RX rings of mtk_eth_fifo_init(), plus the buffers behind them.
**/
STATIC
VOID
RingInit (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  UINTN  Index;

  AdmaRmw (MT7988_ETH_ADMA_GLO_CFG, ~MT7988_ETH_ADMA_GLO_HW_MASK, 0);
  StallUs (500);

  ZeroMem (Hw->TxDesc, sizeof (MT7988_ETH_DMA_DESC) * MT7988_ETH_NUM_TX_DESC);
  ZeroMem (Hw->RxDesc, sizeof (MT7988_ETH_DMA_DESC) * MT7988_ETH_NUM_RX_DESC);
  WriteBackInvalidateDataCacheRange (
    Hw->TxDesc,
    sizeof (MT7988_ETH_DMA_DESC) * MT7988_ETH_NUM_TX_DESC
    );
  WriteBackInvalidateDataCacheRange (
    Hw->RxDesc,
    sizeof (MT7988_ETH_DMA_DESC) * MT7988_ETH_NUM_RX_DESC
    );

  for (Index = 0; Index < MT7988_ETH_NUM_TX_DESC; Index++) {
    MT7988_ETH_DMA_DESC  *Desc = &Hw->TxDesc[Index];

    Desc->Tx.Txd1 = PhysicalAddress (Hw->TxBuf + Index * MT7988_ETH_PKT_BUF_SIZE);
    Desc->Tx.Txd2 = MT7988_ETH_TXD2_DDONE | MT7988_ETH_TXD2_LS0;
    Desc->Tx.Txd5 = (MT7988_ETH_TX_FPORT << MT7988_ETH_TXD5_FPORT_S) & MT7988_ETH_TXD5_FPORT_M;
  }

  for (Index = 0; Index < MT7988_ETH_NUM_RX_DESC; Index++) {
    MT7988_ETH_DMA_DESC  *Desc = &Hw->RxDesc[Index];

    Desc->Rx.Rxd1 = PhysicalAddress (Hw->RxBuf + Index * MT7988_ETH_PKT_BUF_SIZE);
    Desc->Rx.Rxd2 = MT7988_ETH_PKT_BUF_SIZE << MT7988_ETH_RXD2_PLEN0_S;
  }

  WriteBackInvalidateDataCacheRange (
    Hw->TxDesc,
    sizeof (MT7988_ETH_DMA_DESC) * MT7988_ETH_NUM_TX_DESC
    );
  WriteBackInvalidateDataCacheRange (
    Hw->RxDesc,
    sizeof (MT7988_ETH_DMA_DESC) * MT7988_ETH_NUM_RX_DESC
    );

  Hw->TxNext = 0;
  Hw->RxNext = 0;

  AdmaWrite (MT7988_ETH_TX_BASE_PTR (0), PhysicalAddress (Hw->TxDesc));
  AdmaWrite (MT7988_ETH_TX_MAX_CNT (0), MT7988_ETH_NUM_TX_DESC);
  AdmaWrite (MT7988_ETH_TX_CTX_IDX (0), 0);
  AdmaWrite (MT7988_ETH_RX_BASE_PTR (0), PhysicalAddress (Hw->RxDesc));
  AdmaWrite (MT7988_ETH_RX_MAX_CNT (0), MT7988_ETH_NUM_RX_DESC);
  AdmaWrite (MT7988_ETH_RX_CRX_IDX (0), MT7988_ETH_NUM_RX_DESC - 1);
  AdmaWrite (MT7988_ETH_ADMA_RST_IDX, MT7988_ETH_ADMA_RST_DTX_IDX0 | MT7988_ETH_ADMA_RST_DRX_IDX0);
}

/**
  Configure the user port MAC for the link the PHY negotiated
  (mt753x_phylink_mac_link_up()).
**/
STATIC
VOID
SwitchPortMacConfig (
  IN OUT MT7988_ETH_HW  *Hw,
  IN UINT32             Speed,
  IN BOOLEAN            FullDuplex
  )
{
  UINT32  Pmcr;

  Pmcr = GswRead (MT7988_ETH_GSW_PMCR (Hw->SwitchPort));
  Pmcr &= ~MT7988_ETH_PORT_PMCR_MASK;
  Pmcr |= MT7988_ETH_PMCR_FORCE_ALL | MT7988_ETH_PMCR_TX_EN | MT7988_ETH_PMCR_RX_EN |
          MT7988_ETH_PMCR_RX_FC | MT7988_ETH_PMCR_TX_FC | MT7988_ETH_PMCR_LINK;
  switch (Speed) {
    case 10:
      Pmcr |= MT7988_ETH_PMCR_SPD_10M << MT7988_ETH_PMCR_SPD_S;
      break;
    case 100:
      Pmcr |= MT7988_ETH_PMCR_SPD_100M << MT7988_ETH_PMCR_SPD_S;
      break;
    default:
      Pmcr |= MT7988_ETH_PMCR_SPD_1000M << MT7988_ETH_PMCR_SPD_S;
      break;
  }

  if (FullDuplex) {
    Pmcr |= MT7988_ETH_PMCR_FDX;
  }

  GswWrite (MT7988_ETH_GSW_PMCR (Hw->SwitchPort), Pmcr);
}

STATIC
VOID
SwitchPortMacDown (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  UINT32  Pmcr;

  Pmcr  = GswRead (MT7988_ETH_GSW_PMCR (Hw->SwitchPort));
  Pmcr  = (Pmcr & ~MT7988_ETH_PORT_PMCR_MASK) | MT7988_ETH_PORT_PMCR_OFF;
  GswWrite (MT7988_ETH_GSW_PMCR (Hw->SwitchPort), Pmcr);
}

EFI_STATUS
Mt7988EthHwPrepare (
  IN OUT MT7988_ETH_HW      *Hw,
  IN UINT32                 SwitchPort,
  IN CONST EFI_MAC_ADDRESS  *MacAddress
  )
{
  EFI_STATUS  Status;
  EFI_PHYSICAL_ADDRESS  Address;
  UINT8       *Memory;
  UINTN       RingSize;
  UINTN       TotalSize;

  ZeroMem (Hw, sizeof (*Hw));
  Hw->SwitchPort = SwitchPort;
  CopyMem (&Hw->MacAddress, MacAddress, sizeof (Hw->MacAddress));
  mRxLogged = FALSE;

  //
  // DMA memory: the ADMA descriptors hold 32-bit addresses, so everything
  // lives below 4 GiB; descriptors and buffers start on cache lines.
  //
  RingSize  = sizeof (MT7988_ETH_DMA_DESC) * (MT7988_ETH_NUM_TX_DESC + MT7988_ETH_NUM_RX_DESC);
  TotalSize = RingSize +
              (UINTN)(MT7988_ETH_NUM_TX_DESC + MT7988_ETH_NUM_RX_DESC) * MT7988_ETH_PKT_BUF_SIZE +
              MT7988_ETH_CACHE_LINE;
  Address = 0xFFFFFFFF;
  Status  = gBS->AllocatePages (AllocateMaxAddress, EfiBootServicesData, EFI_SIZE_TO_PAGES (TotalSize), &Address);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Mt7988Eth: no memory below 4 GiB for the DMA rings: %r\n", Status));
    return Status;
  }

  Memory            = (UINT8 *)ALIGN_VALUE (Address, MT7988_ETH_CACHE_LINE);
  Hw->TxDesc        = (MT7988_ETH_DMA_DESC *)Memory;
  Hw->RxDesc        = (MT7988_ETH_DMA_DESC *)(Memory + sizeof (MT7988_ETH_DMA_DESC) * MT7988_ETH_NUM_TX_DESC);
  Hw->TxBuf         = Memory + ALIGN_VALUE (RingSize, MT7988_ETH_CACHE_LINE);
  Hw->RxBuf         = Hw->TxBuf + (UINTN)MT7988_ETH_NUM_TX_DESC * MT7988_ETH_PKT_BUF_SIZE;
  ZeroMem (Hw->TxBuf, (UINTN)(MT7988_ETH_NUM_TX_DESC + MT7988_ETH_NUM_RX_DESC) * MT7988_ETH_PKT_BUF_SIZE);
  WriteBackInvalidateDataCacheRange (
    Hw->TxBuf,
    (UINTN)(MT7988_ETH_NUM_TX_DESC + MT7988_ETH_NUM_RX_DESC) * MT7988_ETH_PKT_BUF_SIZE
    );

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: rings at 0x%p, buffers at 0x%p, MAC %02x:%02x:%02x:%02x:%02x:%02x\n",
    Hw->TxDesc,
    Hw->TxBuf,
    MacAddress->Addr[0],
    MacAddress->Addr[1],
    MacAddress->Addr[2],
    MacAddress->Addr[3],
    MacAddress->Addr[4],
    MacAddress->Addr[5]
    ));

  EthClocksEnable ();
  FeReset ();
  MdcInit ();
  GswSetup (Hw);
  RingInit (Hw);

  return EFI_SUCCESS;
}

EFI_STATUS
Mt7988EthHwStart (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  CONST EFI_MAC_ADDRESS  *Mac = &Hw->MacAddress;

  // Frames of every class go to the CPU through the GSW bridge (mtk_eth_start()).
  Gdma1Write (MT7988_ETH_GDMA_IG_CTRL, MT7988_ETH_GDMA_BRIDGE_TO_CPU);
  Gdma1Write (MT7988_ETH_GDMA_EG_CTRL, MT7988_ETH_GDMA_CPU_BRIDGE_EN);
  MmioWrite32 (MT7988_ETH_GDMA2_BASE + MT7988_ETH_GDMA_IG_CTRL, MT7988_ETH_GDMA_FWD_DISCARD);
  MmioWrite32 (MT7988_ETH_GDMA3_BASE + MT7988_ETH_GDMA_IG_CTRL, MT7988_ETH_GDMA_FWD_DISCARD);
  StallUs (500);

  RingInit (Hw);

  Gdma1Write (
    MT7988_ETH_GDMA_MAC_MSB,
    ((UINT32)Mac->Addr[0] << 8) | Mac->Addr[1]
    );
  Gdma1Write (
    MT7988_ETH_GDMA_MAC_LSB,
    ((UINT32)Mac->Addr[2] << 24) | ((UINT32)Mac->Addr[3] << 16) |
    ((UINT32)Mac->Addr[4] << 8) | Mac->Addr[5]
    );

  GswWrite (MT7988_ETH_GSW_PMCR (MT7988_ETH_GSW_CPU_PORT), MT7988_ETH_CPU_PORT_PMCR_ON);

  AdmaRmw (
    MT7988_ETH_ADMA_GLO_CFG,
    0,
    MT7988_ETH_ADMA_TX_WB_DDONE | MT7988_ETH_ADMA_RX_DMA_EN | MT7988_ETH_ADMA_TX_DMA_EN
    );
  StallUs (500);

  Hw->Running = TRUE;
  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: DMA on, ADMA_GLO_CFG 0x%08x, GDM1 IG 0x%08x EG 0x%08x\n",
    AdmaRead (MT7988_ETH_ADMA_GLO_CFG),
    MmioRead32 (MT7988_ETH_GDMA1_BASE + MT7988_ETH_GDMA_IG_CTRL),
    MmioRead32 (MT7988_ETH_GDMA1_BASE + MT7988_ETH_GDMA_EG_CTRL)
    ));
  return EFI_SUCCESS;
}

VOID
Mt7988EthHwStop (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  UINTN  Timeout;

  GswWrite (MT7988_ETH_GSW_PMCR (MT7988_ETH_GSW_CPU_PORT), MT7988_ETH_PMCR_FORCE_LNK_EN);
  AdmaRmw (
    MT7988_ETH_ADMA_GLO_CFG,
    MT7988_ETH_ADMA_TX_WB_DDONE | MT7988_ETH_ADMA_RX_DMA_EN | MT7988_ETH_ADMA_TX_DMA_EN,
    0
    );

  for (Timeout = 0; Timeout < 10000; Timeout++) {
    if ((AdmaRead (MT7988_ETH_ADMA_GLO_CFG) & (MT7988_ETH_ADMA_RX_DMA_BUSY | MT7988_ETH_ADMA_TX_DMA_BUSY)) == 0) {
      break;
    }

    StallUs (10);
  }

  Hw->Running = FALSE;
}

EFI_STATUS
Mt7988EthHwRestart (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  if (Hw->Running) {
    Mt7988EthHwStop (Hw);
  }

  FeReset ();
  SwitchPortMacDown (Hw);
  Hw->LinkSpeed       = 0;
  Hw->LinkFullDuplex  = FALSE;
  return Mt7988EthHwStart (Hw);
}

/**
  Speed and duplex of the link of the served port from the PHY.
**/
STATIC
BOOLEAN
PhyLinkResolve (
  IN OUT MT7988_ETH_HW  *Hw,
  OUT UINT32            *Speed,
  OUT BOOLEAN           *FullDuplex
  )
{
  UINT32  Phy       = MT7988_ETH_GSW_PHY_ADDR_BASE + Hw->SwitchPort;
  UINT16  Bmsr      = PhyRead (Phy, MT7988_ETH_MII_BMSR);
  UINT16  Bmcr;
  UINT16  Lpa;
  UINT16  Advertise;
  UINT16  Stat1000;
  UINT16  Ctl1000;

  // The link bit is latched low: the second read is the live value.
  Bmsr = PhyRead (Phy, MT7988_ETH_MII_BMSR);
  if ((Bmsr & MT7988_ETH_BMSR_LINK) == 0) {
    return FALSE;
  }

  if ((Bmsr & MT7988_ETH_BMSR_ANEG_CAPABLE) == 0) {
    Bmcr       = PhyRead (Phy, MT7988_ETH_MII_BMCR);
    *Speed      = (Bmcr & MT7988_ETH_BMCR_SPEED1000) ? 1000 : ((Bmcr & MT7988_ETH_BMCR_SPEED100) ? 100 : 10);
    *FullDuplex = (Bmcr & MT7988_ETH_BMCR_DUPLEX_FULL) != 0;
    return TRUE;
  }

  if ((Bmsr & MT7988_ETH_BMSR_ANEG_DONE) == 0) {
    // Autonegotiation still running: keep whatever was in use.
    return Hw->LinkSpeed != 0;
  }

  Lpa       = PhyRead (Phy, MT7988_ETH_MII_LPA);
  Advertise = PhyRead (Phy, MT7988_ETH_MII_ADVERTISE);
  Stat1000  = PhyRead (Phy, MT7988_ETH_MII_STAT1000);
  Ctl1000   = PhyRead (Phy, MT7988_ETH_MII_CTRL1000);

  *Speed      = 10;
  *FullDuplex = FALSE;
  if ((Stat1000 & MT7988_ETH_STAT1000_LP1000FD) && (Ctl1000 & MT7988_ETH_CTRL1000_1000FD)) {
    *Speed      = 1000;
    *FullDuplex = TRUE;
  } else if ((Lpa & MT7988_ETH_ADV_100FD) && (Advertise & MT7988_ETH_ADV_100FD)) {
    *Speed      = 100;
    *FullDuplex = TRUE;
  } else if ((Lpa & MT7988_ETH_ADV_100HD) && (Advertise & MT7988_ETH_ADV_100HD)) {
    *Speed = 100;
  } else if ((Lpa & MT7988_ETH_ADV_10FD) && (Advertise & MT7988_ETH_ADV_10FD)) {
    *FullDuplex = TRUE;
  }

  return TRUE;
}

BOOLEAN
Mt7988EthHwLinkUpdate (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  UINT32   Speed;
  BOOLEAN  FullDuplex;
  BOOLEAN  Up;

  Up = PhyLinkResolve (Hw, &Speed, &FullDuplex);
  if (!Up) {
    if (Hw->LinkSpeed != 0) {
      DEBUG ((DEBUG_INFO, "Mt7988Eth: port %u link down\n", Hw->SwitchPort));
      Hw->LinkSpeed      = 0;
      Hw->LinkFullDuplex = FALSE;
      SwitchPortMacDown (Hw);
    }

    return FALSE;
  }

  if ((Speed != Hw->LinkSpeed) || (FullDuplex != Hw->LinkFullDuplex)) {
    DEBUG ((
      DEBUG_INFO,
      "Mt7988Eth: port %u link up, %u Mb/s %a duplex\n",
      Hw->SwitchPort,
      Speed,
      FullDuplex ? "full" : "half"
      ));
    Hw->LinkSpeed      = Speed;
    Hw->LinkFullDuplex = FullDuplex;
    SwitchPortMacConfig (Hw, Speed, FullDuplex);
  }

  return TRUE;
}

EFI_STATUS
Mt7988EthHwTransmit (
  IN OUT MT7988_ETH_HW  *Hw,
  IN CONST VOID         *Frame,
  IN UINTN              Length
  )
{
  MT7988_ETH_DMA_DESC  *Desc;
  UINT8                *Buffer;
  UINTN                Timeout;

  if ((Length < 14) || (Length > MT7988_ETH_MAX_FRAME_SIZE)) {
    return EFI_INVALID_PARAMETER;
  }

  if (Hw->LinkSpeed == 0) {
    Mt7988EthHwLinkUpdate (Hw);
    if (Hw->LinkSpeed == 0) {
      return EFI_DEVICE_ERROR;
    }
  }

  Desc   = &Hw->TxDesc[Hw->TxNext];
  Buffer = Hw->TxBuf + (UINTN)Hw->TxNext * MT7988_ETH_PKT_BUF_SIZE;

  // The previous frame of this descriptor must have left the DMA.
  InvalidateDataCacheRange (Desc, sizeof (*Desc));
  if ((Desc->Tx.Txd2 & MT7988_ETH_TXD2_DDONE) == 0) {
    return EFI_NOT_READY;
  }

  CopyMem (Buffer, Frame, Length);
  WriteBackInvalidateDataCacheRange (Buffer, ALIGN_VALUE (Length, MT7988_ETH_CACHE_LINE));

  Desc->Tx.Txd2 = MT7988_ETH_TXD2_LS0 |
               (((UINT32)Length << MT7988_ETH_TXD2_SDL0_S) & MT7988_ETH_TXD2_SDL0_M);
  Desc->Tx.Txd1 = PhysicalAddress (Buffer);
  Desc->Tx.Txd5 = (MT7988_ETH_TX_FPORT << MT7988_ETH_TXD5_FPORT_S) & MT7988_ETH_TXD5_FPORT_M;
  WriteBackInvalidateDataCacheRange (Desc, sizeof (*Desc));

  Hw->TxNext = (Hw->TxNext + 1) % MT7988_ETH_NUM_TX_DESC;
  AdmaWrite (MT7988_ETH_TX_CTX_IDX (0), Hw->TxNext);

  // TX_WB_DDONE: the DMA writes the done bit back when the frame is sent.
  for (Timeout = 0; Timeout < 5000; Timeout++) {
    StallUs (10);
    InvalidateDataCacheRange (Desc, sizeof (*Desc));
    if ((Desc->Tx.Txd2 & MT7988_ETH_TXD2_DDONE) != 0) {
      return EFI_SUCCESS;
    }
  }

  DEBUG ((DEBUG_WARN, "Mt7988Eth: TX of %u bytes timed out, txd2 0x%08x\n", Length, Desc->Tx.Txd2));
  return EFI_TIMEOUT;
}

EFI_STATUS
Mt7988EthHwReceive (
  IN OUT MT7988_ETH_HW  *Hw,
  OUT VOID              *Frame,
  IN OUT UINTN          *Length
  )
{
  MT7988_ETH_DMA_DESC  *Desc;
  UINT8                *Buffer;
  UINTN                FrameLength;

  Desc = &Hw->RxDesc[Hw->RxNext];
  InvalidateDataCacheRange (Desc, sizeof (*Desc));
  if ((Desc->Rx.Rxd2 & MT7988_ETH_RXD2_DDONE) == 0) {
    return EFI_NOT_READY;
  }

  FrameLength = (Desc->Rx.Rxd2 & MT7988_ETH_RXD2_PLEN0_M) >> MT7988_ETH_RXD2_PLEN0_S;
  if (((Desc->Rx.Rxd2 & MT7988_ETH_RXD2_LS0) == 0) ||
      (FrameLength < 14) || (FrameLength > MT7988_ETH_PKT_BUF_SIZE))
  {
    DEBUG ((DEBUG_WARN, "Mt7988Eth: dropping a frame, rxd2 0x%08x\n", Desc->Rx.Rxd2));
    FrameLength = 0;
  } else if (FrameLength > *Length) {
    *Length = FrameLength;
    return EFI_BUFFER_TOO_SMALL;
  } else {
    Buffer = Hw->RxBuf + (UINTN)Hw->RxNext * MT7988_ETH_PKT_BUF_SIZE;
    InvalidateDataCacheRange (Buffer, ALIGN_VALUE (FrameLength, MT7988_ETH_CACHE_LINE));
    CopyMem (Frame, Buffer, FrameLength);
    *Length = FrameLength;

    if (!mRxLogged) {
      CONST UINT8  *Eth = Frame;

      mRxLogged = TRUE;
      DEBUG ((
        DEBUG_INFO,
        "Mt7988Eth: first frame received: %u bytes, %02x:%02x:%02x:%02x:%02x:%02x -> %02x:%02x:%02x:%02x:%02x:%02x type 0x%02x%02x\n",
        FrameLength,
        Eth[6], Eth[7], Eth[8], Eth[9], Eth[10], Eth[11],
        Eth[0], Eth[1], Eth[2], Eth[3], Eth[4], Eth[5],
        Eth[12], Eth[13]
        ));
    }
  }

  // Hand the descriptor back to the DMA.
  Desc->Rx.Rxd2 = MT7988_ETH_PKT_BUF_SIZE << MT7988_ETH_RXD2_PLEN0_S;
  WriteBackInvalidateDataCacheRange (Desc, sizeof (*Desc));
  AdmaWrite (MT7988_ETH_RX_CRX_IDX (0), Hw->RxNext);
  Hw->RxNext = (Hw->RxNext + 1) % MT7988_ETH_NUM_RX_DESC;

  if (FrameLength == 0) {
    return EFI_DEVICE_ERROR;
  }

  return EFI_SUCCESS;
}
