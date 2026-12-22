/** @file
  gmac0 of MT7988A and the RJ45 port behind the built-in switch: hardware
  layer of the simple network protocol driver.

  Port of the U-Boot driver of the board (drivers/net/mtk_eth/mtk_eth.c,
  mt7988.c and mt753x.c), with the clock and reset layout taken from the
  Linux drivers clk-mt7988-eth.c, clk-mt7988-topckgen.c and mtk_eth_soc.c:

  - clocks: the PLL dividers net1pll/net2pll, the TOPCKGEN muxes of NETSYS
    (netsys_2x_sel to net2pll and netsys_gsw_sel to net1pll_d4, as the DT
    assigns them, the others at their reset default) and the ETHSYS gates;
  - reset of the frame engine, the MACs and the PPE engines through
    ETHSYS_RSTCTRL, with the idle check disabled around it (mtk_hw_reset()).
    As in U-Boot, the frame engine alone is reset a second time when the
    DMA starts (mtk_eth_start()), after the bridge and the switch are set
    up and before the rings exist;
  - gmac0 is a 10G MAC in front of a USXGMII PCS: U-Boot brings that path
    up before anything else (mtk_xmac_init: the XFI PLL and the PHY-A of
    the XFI T-PHY), even though the frames then take the GSW CPU bridge;
  - gmac0: the GDM1 port of the PSE talks to port 6 of the switch through
    the GSW CPU bridge, the USXGMII MAC is bypassed (mt7988_setup());
  - the switch: port matrix (every RJ45 to the CPU port, the CPU port to
    every RJ45, mt753x_port_isolation()) and the PMCR of the CPU port; the
    PMCRs of the user ports keep their reset value (they follow their PHYs),
    the internal GPHYs are left at their reset settings;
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
// parents the DT assigns through assigned-clock-parents and touch this
// port are selected here.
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
  {  8, 24, 1, 31, MT7988_ETH_CLKMUX_UPDATE1,  4,  1 },   // usxgmii_sbus_0_sel: net1pll_d8_d4
  { 10,  8, 1, 15, MT7988_ETH_CLKMUX_UPDATE1, 10, -1 },   // xfi_phy_0_xtal_sel
  { 11,  8, 1, 15, MT7988_ETH_CLKMUX_UPDATE1, 14, -1 },   // eth_refck_50m_sel
  { 11, 16, 1, 23, MT7988_ETH_CLKMUX_UPDATE1, 15, -1 },   // eth_sys_200m_sel
  { 11, 24, 1, 31, MT7988_ETH_CLKMUX_UPDATE1, 16, -1 },   // eth_sys_sel
  { 12,  0, 2,  7, MT7988_ETH_CLKMUX_UPDATE1, 17, -1 },   // eth_xgmii_sel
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
// The PMCRs of the user ports are never written: with their reset value the
// port MACs follow their PHYs over the side-band status, as in U-Boot.
//
STATIC BOOLEAN  mRxLogged;
STATIC BOOLEAN  mTxLogged;
STATIC BOOLEAN  mTxLoggedLate;
STATIC UINTN    mRxIpLogged;
STATIC BOOLEAN  mPhysDumped;
STATIC BOOLEAN  mIacLogged;
STATIC BOOLEAN  mMdioOk;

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

  // ETHSYS gates: a set bit RUNS the clock here, unlike INFRACFG and the
  // gates of the TOPCKGEN muxes above (mtk_clk_gate_ops_no_setclr_inv).
  MmioWrite32 (
    MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_CLKCFG1,
    MmioRead32 (MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_CLKCFG1) | MT7988_ETH_CLK_EN_ALL
    );

  // The same kind of gates in ETHWARP: the kernel enables the WOCPU clocks
  // together with the clocks of the frame engine.
  MmioWrite32 (
    MT7988_ETH_ETHWARP_BASE + MT7988_ETH_ETHWARP_CLKCFG,
    MmioRead32 (MT7988_ETH_ETHWARP_BASE + MT7988_ETH_ETHWARP_CLKCFG) | MT7988_ETH_ETHWARP_CLK_WOCPU
    );

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: clocks: CLKCFG1 0x%08x (stopped 0x%x), CLK_CFG_0 0x%08x, CLK_CFG_8 0x%08x, CLK_CFG_11 0x%08x\n",
    MmioRead32 (MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_CLKCFG1),
    ~MmioRead32 (MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_CLKCFG1) & MT7988_ETH_CLK_EN_ALL,
    MmioRead32 (MT7988_ETH_TOPCKGEN_BASE + 0x10 * 0),
    MmioRead32 (MT7988_ETH_TOPCKGEN_BASE + 0x10 * 8),
    MmioRead32 (MT7988_ETH_TOPCKGEN_BASE + 0x10 * 11)
    ));
}

/**
  Reset through ETHSYS_RSTCTRL. The idle check of the FE reset has to be
  off while the reset is asserted, the kernel puts its default back
  afterwards (mtk_hw_reset()).

  Everything selects the frame engine together with the MACs and the PPE
  engines: before anything is configured. Otherwise only the frame engine
  is reset, the way mtk_eth_start() does it once the CPU bridge is already
  selected: the registers of the GMAC block keep their values then.
**/
STATIC
VOID
FeReset (
  IN BOOLEAN  Everything
  )
{
  CONST UINT32  Mask = Everything ? MT7988_ETH_RSTCTRL_MASK : MT7988_ETH_RSTCTRL_FE;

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
  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: FE reset: RSTCTRL 0x%08x, FE_GLO_MISC 0x%08x\n",
    MmioRead32 (MT7988_ETH_ETHSYS_BASE + MT7988_ETH_ETHSYS_RSTCTRL),
    MmioRead32 (MT7988_ETH_FE_BASE + MT7988_ETH_FE_GLO_MISC)
    ));
}

//
// No mtk_eth_mdc_init() here: it programs the MDIO master of the GMAC block,
// which the switch path never uses, and U-Boot skips it on this board (no
// mediatek,mdc in the DT). The master of the GSW brings its own divider
// (PMDC_CFG).
//
//
// PHY-A of the XFI T-PHY and the USXGMII PCS in the USXGMII mode with
// autonegotiation (mtk_usxgmii_setup_phya_an_10000() of U-Boot, the same
// values as mtk_xfi_tphy_setup() for USXGMII in the kernel): the untimed
// writes as a table, the delays of the release sequence ride on the
// entries after which they run (the 1020 ns of U-Boot become 2 us).
//
typedef struct {
  UINT16  Offset;
  UINT32  Value;
  UINT16  DelayUs;   // wait after the write, 0 = none
} MT7988_ETH_REG_WRITE;

STATIC CONST MT7988_ETH_REG_WRITE  mUsxgmiiAn10000[] = {
  { 0x810, 0x000FFE6D,    0 },
  { 0x818, 0x07B1EC7B,    0 },
  { 0x80C, 0x30000000,    2 },
  { 0x80C, 0x10000000,    2 },
  { 0x80C, 0x00000000,    0 },
};

STATIC CONST MT7988_ETH_REG_WRITE  mXfiPhyaAn10000[] = {
  { 0x9024, 0x00C9071C,    0 },
  { 0x2020, 0xAA8585AA,    0 },
  { 0x2030, 0x0C020707,    0 },
  { 0x2034, 0x0E050F0F,    0 },
  { 0x2040, 0x00140032,    0 },
  { 0x50F0, 0x00C014AA,    0 },
  { 0x50E0, 0x3777C12B,    0 },
  { 0x506C, 0x005F9CFF,    0 },
  { 0x5070, 0x9D9DFAFA,    0 },
  { 0x5074, 0x27273F3F,    0 },
  { 0x5078, 0xA7883C68,    0 },
  { 0x507C, 0x11661166,    0 },
  { 0x5080, 0x0E000AAF,    0 },
  { 0x5084, 0x08080D0D,    0 },
  { 0x5088, 0x02030909,    0 },
  { 0x50E4, 0x0C0C0000,    0 },
  { 0x50E8, 0x04040000,    0 },
  { 0x50EC, 0x0F0F0C06,    0 },
  { 0x50A8, 0x506E8C8C,    0 },
  { 0x6004, 0x18190000,    0 },
  { 0x00F8, 0x01423342,    0 },
  { 0x00F4, 0x80201F20,    0 },
  { 0x0030, 0x00050C00,    0 },
  { 0x0070, 0x02002800,    2 },
  { 0x30B0, 0x00000020,    0 },
  { 0x3028, 0x00008A01,    0 },
  { 0x302C, 0x0000A884,    0 },
  { 0x3024, 0x00083002,    0 },
  { 0x3010, 0x00022220,    0 },
  { 0x5064, 0x0F020A01,    0 },
  { 0x50B4, 0x06100600,    0 },
  { 0x3048, 0x40704000,    0 },
  { 0x3050, 0xA8000000,    0 },
  { 0x3054, 0x000000AA,    0 },
  { 0x306C, 0x00000F00,    0 },
  { 0xA060, 0x00040000,    0 },
  { 0x90D0, 0x00000001,    0 },
  { 0x0070, 0x0200E800,  150 },
  { 0x0070, 0x0200C111,    2 },
  { 0x0070, 0x0200C101,   15 },
  { 0x0070, 0x0202C111,    2 },
  { 0x0070, 0x0202C101,  100 },
  { 0x30B0, 0x00000030,    0 },
  { 0x00F4, 0x80201F00,    0 },
  { 0x3040, 0x30000000,  400 },
};

STATIC
VOID
RegTableWrite (
  IN UINT32                      Base,
  IN CONST MT7988_ETH_REG_WRITE  *Table,
  IN UINTN                       Count
  )
{
  UINTN  Index;

  for (Index = 0; Index < Count; Index++) {
    MmioWrite32 (Base + Table[Index].Offset, Table[Index].Value);
    if (Table[Index].DelayUs != 0) {
      StallUs (Table[Index].DelayUs);
    }
  }
}

/**
  The 10G path of gmac0 (mtk_xmac_init() of U-Boot for phy-mode usxgmii,
  which the DT of the board gives gmac0): the XFI PLL, the USXGMII PCS and
  the PHY-A of the XFI T-PHY, then the MAC mode. gmac0 has no TOPRGU reset
  of its own, the USXGMII reset of U-Boot is the 10 ms wait after the PLL
  for it. No frame goes through the SerDes afterwards, the switch bridge
  below replaces that path; the kernel leaves this part to the bootloader.
**/
STATIC
VOID
XmacInit (
  VOID
  )
{
  // The workaround for the TCL issue of the PLL first, then the PLL itself.
  MmioWrite32 (
    MT7988_ETH_XFI_PLL_BASE + MT7988_ETH_XFI_PLL_ANA_GLB8,
    MT7988_ETH_RG_XFI_PLL_ANA_SWWA
    );
  MmioWrite32 (
    MT7988_ETH_XFI_PLL_BASE + MT7988_ETH_XFI_PLL_DIG_GLB8,
    MmioRead32 (MT7988_ETH_XFI_PLL_BASE + MT7988_ETH_XFI_PLL_DIG_GLB8) | MT7988_ETH_RG_XFI_PLL_EN
    );
  StallUs (10000);

  RegTableWrite (MT7988_ETH_USXGMII0_BASE, mUsxgmiiAn10000, ARRAY_SIZE (mUsxgmiiAn10000));
  RegTableWrite (MT7988_ETH_XFI_PEXTP0_BASE, mXfiPhyaAn10000, ARRAY_SIZE (mXfiPhyaAn10000));

  // The MAC mode: GE mode 0, the XGMAC link not forced, the MAC itself off.
  EthsysRmw (
    MT7988_ETH_ETHSYS_SYSCFG1,
    MT7988_ETH_SYSCFG1_GE_MODE_M << MT7988_ETH_SYSCFG1_GE_MODE_S (0),
    0
    );
  GmacRmw (MT7988_ETH_GMAC_XGMAC_STS, MT7988_ETH_GMAC_P1_FORCE_LINK, 0);
  MmioWrite32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_PORT_MCR (0), MT7988_ETH_GMAC_MCR_FORCE_MODE);

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: xmac: XFI_PLL DIG 0x%08x, USXGMII 0x80C 0x%08x, XFI_TPHY 0x70 0x%08x, XGMAC_STS 0x%08x\n",
    MmioRead32 (MT7988_ETH_XFI_PLL_BASE + MT7988_ETH_XFI_PLL_DIG_GLB8),
    MmioRead32 (MT7988_ETH_USXGMII0_BASE + 0x80C),
    MmioRead32 (MT7988_ETH_XFI_PEXTP0_BASE + 0x0070),
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_XGMAC_STS)
    ));
}

/**
  One command of a PHY indirect access control register of the clause 22
  kind (mt7531_mii_rw()): the master of the GSW block for the internal
  GPHYs, the one of the GMAC block for the PHYs behind the frame engine.
**/
STATIC
EFI_STATUS
IacAccess (
  IN UINTN    Iac,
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

  // The master has to be idle before it takes the next command.
  for (Timeout = 0; Timeout < 10000; Timeout++) {
    if ((MmioRead32 (Iac) & MT7988_ETH_PHY_ACS_ST) == 0) {
      break;
    }

    StallUs (10);
  }

  if (Timeout == 10000) {
    DEBUG ((DEBUG_ERROR, "Mt7988Eth: MDIO master busy, phy %u reg 0x%02x not %sa\n", Phy, Reg, Write ? "written" : "read"));
    return EFI_TIMEOUT;
  }

  MmioWrite32 (Iac, Value);

  //
  // The register lives in the clock domain of the switch: let the master
  // pick the command up before the busy bit is polled, as the kernel does
  // with its 20 us intervals.
  //
  StallUs (MT7988_ETH_MDIO_START_US);
  // The first odd register: does the master hold the address bit 0?
  if (!mIacLogged && ((Reg & 1) != 0)) {
    mIacLogged = TRUE;
    DEBUG ((
      DEBUG_INFO,
      "Mt7988Eth: MDIO 0x%08x phy %u reg 0x%02x: command 0x%08x, reads back 0x%08x\n",
      Iac,
      Phy,
      Reg,
      Value,
      MmioRead32 (Iac)
      ));
  }

  for (Timeout = 0; Timeout < 10000; Timeout++) {
    if ((MmioRead32 (Iac) & MT7988_ETH_PHY_ACS_ST) == 0) {
      break;
    }

    StallUs (10);
  }

  if (Timeout == 10000) {
    DEBUG ((DEBUG_ERROR, "Mt7988Eth: MDIO %a phy %u reg 0x%02x timed out\n", Write ? "write" : "read", Phy, Reg));
    return EFI_TIMEOUT;
  }

  if (!Write && (ReadData != NULL)) {
    *ReadData = MmioRead32 (Iac) & MT7988_ETH_PHY_RW_DATA_M;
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

  IacAccess (MT7988_ETH_GSW_BASE + MT7988_ETH_GSW_PHY_IAC, Phy, Reg, FALSE, 0, &Value);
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
  IacAccess (MT7988_ETH_GSW_BASE + MT7988_ETH_GSW_PHY_IAC, Phy, Reg, TRUE, Value, NULL);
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
  Reset of the four internal GPHYs through SYS_CTRL of the switch: the
  kernel does it right after the reset of the switch core (mt7988_setup()).
  The bit clears itself; the same register tells when the tables of the
  switch are ready.
**/
STATIC
VOID
SwitchPhyReset (
  VOID
  )
{
  UINTN   Timeout;
  UINT32  Ctrl;

  // mt7988_setup() of the kernel: the reset of the switch core is followed
  // by the reset of its internal PHYs; the bit clears itself.
  GswWrite (MT7988_ETH_GSW_SYS_CTRL, MT7988_ETH_GSW_SYS_CTRL_PHY_RST);
  for (Timeout = 0; Timeout < 200; Timeout++) {
    Ctrl = GswRead (MT7988_ETH_GSW_SYS_CTRL);
    if ((Ctrl & MT7988_ETH_GSW_SYS_CTRL_PHY_RST) == 0) {
      break;
    }

    StallUs (1000);
  }

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: PHY reset done after %u ms, SYS_CTRL 0x%08x (tables 0x%x), PMDC_CFG 0x%x, PHY_POLL 0x%08x\n",
    Timeout,
    Ctrl,
    Ctrl & MT7988_ETH_GSW_SYS_CTRL_INIT_DONE,
    GswRead (MT7988_ETH_GSW_PMDC_CFG),
    GswRead (MT7988_ETH_GSW_PHY_POLL)
    ));
}

/**
  One look at all four PHYs the first time the served port reports no link:
  tells the cable from the port assignment in the UART log.
**/
STATIC
VOID
DumpPhys (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  UINT32  Port;

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: gsw: PSR 0x%08x, PMSR%u 0x%08x\n",
    GswRead (MT7988_ETH_GSW_PSR_P3_P0),
    Hw->SwitchPort,
    GswRead (MT7988_ETH_GSW_PMSR (Hw->SwitchPort))
    ));


  for (Port = 0; Port < MT7988_ETH_GSW_NUM_PHYS; Port++) {
    UINT32  Phy = MT7988_ETH_GSW_PHY_ADDR_BASE + Port;

    // BMSR is latched: the first read gives the old value, keep the second.
    PhyRead (Phy, MT7988_ETH_MII_BMSR);
    DEBUG ((
      DEBUG_INFO,
      "Mt7988Eth: phy %u%a: bmcr 0x%04x bmsr 0x%04x aneg 0x%04x lpa 0x%04x stat1000 0x%04x\n",
      Port,
      (Port == Hw->SwitchPort) ? " (preferred)" : "",
      PhyRead (Phy, MT7988_ETH_MII_BMCR),
      PhyRead (Phy, MT7988_ETH_MII_BMSR),
      PhyRead (Phy, MT7988_ETH_MII_ADVERTISE),
      PhyRead (Phy, MT7988_ETH_MII_LPA),
      PhyRead (Phy, MT7988_ETH_MII_STAT1000)
      ));
  }
}

/**
  The MDIO master of the switch with its settings after reset: one look at
  the registers of PHY 0. Board runs four to seven showed every odd
  register (ID2, BMSR, LPA, CTRL1000) returning the value of the even
  register below it while the even ones were right, with the EEE polling
  off, without the preamble and with MDC from 2.5 MHz down to 625 kHz
  alike, and both reads of a pair always equal: not timing, not a data
  lag. mMdioOk tells whether the PHYs answer with their own ID; without
  it the PHYs are left at their settings after reset and the link comes
  from PSR, the status the switch gets from the side-band signals.
**/
STATIC
VOID
PhyProbe (
  VOID
  )
{
  CONST UINT32  Phy = MT7988_ETH_GSW_PHY_ADDR_BASE;
  UINT32        Reg;

  mMdioOk = (PhyRead (Phy, 0x02) == MT7988_ETH_PHY_ID1) &&
            (PhyRead (Phy, 0x03) == MT7988_ETH_PHY_ID2);

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: MDIO %a, phy %u:",
    mMdioOk ? "ok" : "unreliable: odd registers read as the even one below",
    Phy
    ));
  for (Reg = 0; Reg < 8; Reg++) {
    DEBUG ((DEBUG_INFO, " %u:%04x", Reg, PhyRead (Phy, Reg)));
  }

  for (Reg = 9; Reg <= 10; Reg++) {
    DEBUG ((DEBUG_INFO, " %u:%04x", Reg, PhyRead (Phy, Reg)));
  }

  DEBUG ((DEBUG_INFO, ", PSR 0x%08x\n", GswRead (MT7988_ETH_GSW_PSR_P3_P0)));
}

/**
  Global reset of the switch core (mtk_switch_init() with mediatek,mcm):
  the reset sits in ETHWARP, U-Boot waits 1 ms and then 50 ms.
**/
STATIC
VOID
SwitchReset (
  VOID
  )
{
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
  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: switch reset done, ETHWARP_RSTCTRL 0x%08x\n",
    MmioRead32 (MT7988_ETH_ETHWARP_BASE + MT7988_ETH_ETHWARP_RSTCTRL)
    ));
}

/**
  gmac0 and the switch: the GSW CPU bridge path of mt7988_setup() of U-Boot
  (the bridge, the CPU port kept down, the port matrix, the PHYs), with the
  difference that the PHYs are not powered down over BMCR: on this board
  (runs four to seven) they came out of that power cycle with every odd
  register unreadable, so the reset of the switch core and SYS_CTRL.PHY_RST
  are all they get, as in the kernel.
**/
STATIC
VOID
GswSetup (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  UINT32  Port;

  // gmac0: GDM1 talks to the switch over the CPU bridge (the USXGMII PCS
  // is bypassed), the XGMAC link is forced, the bridge IPG is 0xB.
  FeRmw (MT7988_ETH_PSE_NO_DROP_CFG, 0, MT7988_ETH_PSE_NO_DROP_GDM1);
  GmacRmw (MT7988_ETH_GMAC_MAC_MISC, 0, MT7988_ETH_GMAC_GDM1_GSW_BRIDGE);
  GmacRmw (MT7988_ETH_GMAC_XGMAC_STS, 0, MT7988_ETH_GMAC_P1_FORCE_LINK);
  GmacRmw (
    MT7988_ETH_GMAC_GSW_CFG,
    MT7988_ETH_GMAC_GSWTX_IPG_M | MT7988_ETH_GMAC_GSWRX_IPG_M,
    (0xB << MT7988_ETH_GMAC_GSWTX_IPG_S) | (0xB << MT7988_ETH_GMAC_GSWRX_IPG_S)
    );

  // The CPU port is kept down until the DMA runs.
  GswWrite (MT7988_ETH_GSW_PMCR (MT7988_ETH_GSW_CPU_PORT), MT7988_ETH_PMCR_FORCE_LNK_EN);

  // Port matrix (mt753x_port_isolation()): every user port forwards to the
  // CPU port only, the CPU port to every user port, so the cable works in
  // any RJ45 and the link picks the port. Every port is an untagged user
  // port.
  for (Port = 0; Port < MT7988_ETH_GSW_NUM_PORTS; Port++) {
    UINT32  Matrix = 0;

    if (Port == MT7988_ETH_GSW_CPU_PORT) {
      Matrix = MT7988_ETH_GSW_USER_PORTS;
    } else if (Port < MT7988_ETH_GSW_NUM_PHYS) {
      Matrix = 1u << MT7988_ETH_GSW_CPU_PORT;
    }

    GswWrite (MT7988_ETH_GSW_PCR (Port), Matrix << MT7988_ETH_GSW_PCR_PORT_MATRIX_S);
    GswWrite (
      MT7988_ETH_GSW_PVC (Port),
      (0x8100u << MT7988_ETH_GSW_PVC_STAG_VPID_S) |
      (MT7988_ETH_GSW_PVC_VLAN_ATTR_USER << MT7988_ETH_GSW_PVC_VLAN_ATTR_S)
      );
  }

  PhyProbe ();

  if (mMdioOk) {
    // Internal GPHYs: the tweaks of mt7988_phy_setting(), then on every
    // port autonegotiation with everything the GPHY can do.
    for (Port = 0; Port < MT7988_ETH_GSW_NUM_PHYS; Port++) {
      UINT32  Phy = MT7988_ETH_GSW_PHY_ADDR_BASE + Port;

      PhySettings (Phy);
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
  }

  for (Port = 0; Port < MT7988_ETH_GSW_NUM_PHYS; Port++) {
    UINT32  Phy = MT7988_ETH_GSW_PHY_ADDR_BASE + Port;

    DEBUG ((
      DEBUG_INFO,
      "Mt7988Eth: gsw phy %u id %04x:%04x bmcr 0x%04x\n",
      Port,
      PhyRead (Phy, 0x02),
      PhyRead (Phy, 0x03),
      PhyRead (Phy, MT7988_ETH_MII_BMCR)
      ));
  }

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: gsw: MAC_MISC 0x%08x, XGMAC_STS 0x%08x, GSW_CFG 0x%08x, PCR%u 0x%08x, PMCR0 0x%08x, %a, preferring switch port %u\n",
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_MAC_MISC),
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_XGMAC_STS),
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_GSW_CFG),
    MT7988_ETH_GSW_CPU_PORT,
    GswRead (MT7988_ETH_GSW_PCR (MT7988_ETH_GSW_CPU_PORT)),
    GswRead (MT7988_ETH_GSW_PMCR (0)),
    mMdioOk ? "PHYs configured" : "PHYs left at their reset settings",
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
  Hw->ActivePort = MT7988_ETH_NO_PORT;
  CopyMem (&Hw->MacAddress, MacAddress, sizeof (Hw->MacAddress));
  mRxLogged       = FALSE;
  mTxLogged       = FALSE;
  mTxLoggedLate   = FALSE;
  mRxIpLogged     = 0;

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

  // The order of U-Boot: mtk_xmac_init() and mt7988_setup() at probe, with
  // everything still reset before them; the frame engine is reset again
  // by Start, when the bridge is already selected, as mtk_eth_start() does.
  EthClocksEnable ();
  FeReset (TRUE);
  XmacInit ();
  SwitchReset ();
  SwitchPhyReset ();
  GswSetup (Hw);

  return EFI_SUCCESS;
}

EFI_STATUS
Mt7988EthHwStart (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  CONST EFI_MAC_ADDRESS  *Mac = &Hw->MacAddress;

  // mtk_eth_start(): the frame engine comes out of its reset with the CPU
  // bridge selected, then the DMA ports, the rings, the CPU port and the
  // DMA itself.
  FeReset (FALSE);

  // The reset cleared this one as well; the kernel programs it after its
  // own reset too (the PSE must not drop the packets of GDM1).
  FeRmw (MT7988_ETH_PSE_NO_DROP_CFG, 0, MT7988_ETH_PSE_NO_DROP_GDM1);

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

  Hw->ActivePort     = MT7988_ETH_NO_PORT;
  Hw->LinkSpeed       = 0;
  Hw->LinkFullDuplex  = FALSE;
  return Mt7988EthHwStart (Hw);
}

/**
  Link of one user port: from its PHY over MDIO when the PHYs answer with
  their own ID, otherwise from PSR, the status the switch gets from the
  PHYs over their side-band signals (PHY_POLL.PHY_AP_EN is 0 after reset).
**/
STATIC
BOOLEAN
PortLinkResolve (
  IN OUT MT7988_ETH_HW  *Hw,
  IN UINT32             Port,
  OUT UINT32            *Speed,
  OUT BOOLEAN           *FullDuplex
  )
{
  STATIC CONST UINT32  mSpeeds[] = { 10, 100, 1000 };
  UINT32  Index;
  UINT32  Phy       = MT7988_ETH_GSW_PHY_ADDR_BASE + Port;
  UINT32  Status;
  UINT16  Bmsr;
  UINT16  Bmcr;
  UINT16  Lpa;
  UINT16  Advertise;
  UINT16  Stat1000;
  UINT16  Ctl1000;

  if (!mMdioOk) {
    // A byte per port, port 0 in bits 7:0: link, speed, duplex.
    Status = (GswRead (MT7988_ETH_GSW_PSR_P3_P0) >> (Port * 8)) & 0xFF;
    if ((Status & MT7988_ETH_PSR_LINK) == 0) {
      return FALSE;
    }

    Index       = (Status >> MT7988_ETH_PSR_SPEED_S) & 3;
    *Speed      = mSpeeds[Index < 3 ? Index : 2];
    *FullDuplex = (Status & MT7988_ETH_PSR_DUPLEX) != 0;
    return TRUE;
  }

  // The link bit is latched low: the second read is the live value.
  Bmsr = PhyRead (Phy, MT7988_ETH_MII_BMSR);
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
    // Autonegotiation still running: the port in use keeps its settings.
    *Speed      = Hw->LinkSpeed;
    *FullDuplex = Hw->LinkFullDuplex;
    return (Port == Hw->ActivePort) && (Hw->LinkSpeed != 0);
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

/**
  The Internet checksum of a big-endian byte range (a zero pad behind an
  odd length): the folded sum of the 16-bit words.
**/
STATIC
UINT16
IpChecksum (
  IN CONST VOID  *Data,
  IN UINTN        Length
  )
{
  CONST UINT8  *Byte = Data;
  UINT32       Sum  = 0;
  UINTN        Index;

  for (Index = 0; (Index + 1) < Length; Index += 2) {
    Sum += (UINT32)((Byte[Index] << 8) | Byte[Index + 1]);
  }

  if (Index < Length) {
    Sum += (UINT32)(Byte[Index] << 8);
  }

  while ((Sum >> 16) != 0) {
    Sum = (Sum & 0xFFFF) + (Sum >> 16);
  }

  return (UINT16)Sum;
}

/**
  One line about an IPv4 frame: the addresses, the UDP ports and the DHCP
  message type when it is DHCP, and whether the checksums of the IP header
  and of UDP are right (the checksum 0 of UDP is "none"). Returns FALSE for
  a frame that is not IPv4 or too short to look at.
**/
STATIC
BOOLEAN
LogIp4Frame (
  IN CONST CHAR8  *What,
  IN CONST VOID   *Frame,
  IN UINTN        Length
  )
{
  CONST UINT8   *Eth = Frame;
  CONST UINT8   *Ip;
  CONST UINT8   *Udp;
  UINTN         IpLength;
  UINTN         UdpLength;
  UINT16        UdpChecksum;
  UINT32        Sum;
  CONST UINT8   *Options;
  CONST UINT8   *End;
  UINT8         DhcpType = 0;
  UINT32        Xid       = 0;
  BOOLEAN       IsDhcp    = FALSE;

  if ((Length < (14 + 20)) || (Eth[12] != 0x08) || (Eth[13] != 0x00) || (Eth[0] != 0x45)) {
    return FALSE;
  }

  Ip       = Eth + 14;
  IpLength = (UINTN)((Ip[2] << 8) | Ip[3]);

  if ((Ip[9] != 17) || (IpLength < 28) || (Length < (14 + IpLength))) {
    DEBUG ((
      DEBUG_INFO,
      "Mt7988Eth: %a IPv4 %u.%u.%u.%u > %u.%u.%u.%u proto %u, ip csum %a, frame %u ip %u\n",
      What,
      Ip[12], Ip[13], Ip[14], Ip[15],
      Ip[16], Ip[17], Ip[18], Ip[19],
      Ip[9],
      (IpChecksum (Ip, 20) == 0xFFFF) ? "ok" : "BAD",
      Length,
      IpLength
      ));
    return TRUE;
  }

  Udp         = Ip + 20;
  UdpLength   = (UINTN)((Udp[4] << 8) | Udp[5]);
  UdpChecksum = (UINT16)((Udp[6] << 8) | Udp[7]);
  Sum         = (UINT32)IpChecksum (Ip + 12, 8) + 17 + UdpLength +
                IpChecksum (Udp, 6) + IpChecksum (Udp + 8, UdpLength - 8);
  while ((Sum >> 16) != 0) {
    Sum = (Sum & 0xFFFF) + (Sum >> 16);
  }

  IsDhcp = ((Udp[2] == 0) && (Udp[3] == 68)) || ((Udp[0] == 0) && (Udp[1] == 68));
  if (IsDhcp) {
    Options = Udp + 8 + 236;
    End     = Udp + UdpLength;
    if ((Options + 4 <= End) && (Options[0] == 0x63) && (Options[1] == 0x82) &&
        (Options[2] == 0x53) && (Options[3] == 0x63))
    {
      Xid = ((UINT32)Udp[8 + 4] << 24) | ((UINT32)Udp[8 + 5] << 16) |
            ((UINT32)Udp[8 + 6] << 8) | Udp[8 + 7];
      for (Options += 4; (Options + 2) <= End; ) {
        if (Options[0] == 0) {
          Options++;
          continue;
        }

        if ((Options[0] == 255) || (Options[1] == 0)) {
          break;
        }

        if ((Options[0] == 53) && (Options[1] == 1)) {
          DhcpType = Options[2];
        }

        Options += 2 + Options[1];
      }
    }
  }

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: %a IPv4 %u.%u.%u.%u > %u.%u.%u.%u udp %u > %u len %u, ip csum %a, udp csum %a, frame %u ip %u\n",
    What,
    Ip[12], Ip[13], Ip[14], Ip[15],
    Ip[16], Ip[17], Ip[18], Ip[19],
    (Udp[0] << 8) | Udp[1],
    (Udp[2] << 8) | Udp[3],
    UdpLength,
    (IpChecksum (Ip, 20) == 0xFFFF) ? "ok" : "BAD",
    (UdpChecksum == 0) ? "none" : (((Sum + UdpChecksum) & 0xFFFF) == 0xFFFF ? "ok" : "BAD"),
    Length,
    IpLength
    ));

  if (IsDhcp) {
    DEBUG ((
      DEBUG_INFO,
      "Mt7988Eth:   dhcp: xid 0x%08x, message type %u (1 discover, 2 offer, 3 request, 5 ack), options %a\n",
      Xid,
      DhcpType,
      (Xid != 0) ? "parsed" : "not found"
      ));
  }

  return TRUE;
}

/**
  Where the frames are: the indexes of the DMA, the counters of port 6 of the switch (what the bridge delivers to it) and of
  the served port (what leaves the RJ45), the registers of the path. The
  counters are cleared when read, so every look covers the time since the
  previous one.
**/
STATIC
VOID
LogTraffic (
  IN OUT MT7988_ETH_HW  *Hw,
  IN CONST CHAR8        *What
  )
{
  CONST UINT32  Port = (Hw->ActivePort != MT7988_ETH_NO_PORT) ? Hw->ActivePort : 0;
  CONST UINT32  Cpu  = MT7988_ETH_GSW_MIB (MT7988_ETH_GSW_CPU_PORT);
  CONST UINT32  Rj45 = MT7988_ETH_GSW_MIB (Port);

  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: traffic (%a): ADMA ctx %u dtx %u crx %u drx %u, switch p6 rx drop %u filter %u uc %u mc %u bc %u, "
    "p%u rx drop %u uc %u mc %u bc %u, tx drop %u uc %u mc %u bc %u\n",
    What,
    AdmaRead (MT7988_ETH_TX_CTX_IDX (0)),
    AdmaRead (MT7988_ETH_TX_DTX_IDX (0)),
    AdmaRead (MT7988_ETH_RX_CRX_IDX (0)),
    AdmaRead (MT7988_ETH_RX_DRX_IDX (0)),
    GswRead (Cpu + MT7988_ETH_MIB_RX_DROP),
    GswRead (Cpu + MT7988_ETH_MIB_RX_FILTER),
    GswRead (Cpu + MT7988_ETH_MIB_RX_UC),
    GswRead (Cpu + MT7988_ETH_MIB_RX_MC),
    GswRead (Cpu + MT7988_ETH_MIB_RX_BC),
    Port,
    GswRead (Rj45 + MT7988_ETH_MIB_RX_DROP),
    GswRead (Rj45 + MT7988_ETH_MIB_RX_UC),
    GswRead (Rj45 + MT7988_ETH_MIB_RX_MC),
    GswRead (Rj45 + MT7988_ETH_MIB_RX_BC),
    GswRead (Rj45 + MT7988_ETH_MIB_TX_DROP),
    GswRead (Rj45 + MT7988_ETH_MIB_TX_UC),
    GswRead (Rj45 + MT7988_ETH_MIB_TX_MC),
    GswRead (Rj45 + MT7988_ETH_MIB_TX_BC)
    ));
  DEBUG ((
    DEBUG_INFO,
    "Mt7988Eth: traffic (%a): PMCR6 0x%08x PMCR%u 0x%08x, MAC_MISC 0x%08x XGMAC_STS 0x%08x MCR 0x%08x GSW_CFG 0x%08x GSW_STS 0x%08x PSR 0x%08x\n",
    What,
    GswRead (MT7988_ETH_GSW_PMCR (MT7988_ETH_GSW_CPU_PORT)),
    Port,
    GswRead (MT7988_ETH_GSW_PMCR (Port)),
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_MAC_MISC),
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_XGMAC_STS),
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_PORT_MCR (0)),
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_GSW_CFG),
    MmioRead32 (MT7988_ETH_GMAC_BASE + MT7988_ETH_GMAC_GSW_STS),
    GswRead (MT7988_ETH_GSW_PSR_P3_P0)
    ));
}

/**
  The link of the RJ45 ports: the preferred port first, then the others,
  the first one with a link is served.
**/
BOOLEAN
Mt7988EthHwLinkUpdate (
  IN OUT MT7988_ETH_HW  *Hw
  )
{
  UINT32   Index;
  UINT32   Port;
  UINT32   Speed      = 0;
  BOOLEAN  FullDuplex = FALSE;

  for (Index = 0; Index < MT7988_ETH_GSW_NUM_PHYS; Index++) {
    Port = (Index == 0) ? Hw->SwitchPort : ((Index <= Hw->SwitchPort) ? Index - 1 : Index);
    if (PortLinkResolve (Hw, Port, &Speed, &FullDuplex)) {
      break;
    }
  }

  if (Index == MT7988_ETH_GSW_NUM_PHYS) {
    if (!mPhysDumped) {
      mPhysDumped = TRUE;
      DumpPhys (Hw);
    }

    if (Hw->ActivePort != MT7988_ETH_NO_PORT) {
      DEBUG ((DEBUG_INFO, "Mt7988Eth: port %u link down\n", Hw->ActivePort));
      Hw->ActivePort     = MT7988_ETH_NO_PORT;
      Hw->LinkSpeed      = 0;
      Hw->LinkFullDuplex = FALSE;
    }

    return FALSE;
  }

  if ((Port != Hw->ActivePort) || (Speed != Hw->LinkSpeed) || (FullDuplex != Hw->LinkFullDuplex)) {
    DEBUG ((
      DEBUG_INFO,
      "Mt7988Eth: port %u link up, %u Mb/s %a duplex%a\n",
      Port,
      Speed,
      FullDuplex ? "full" : "half",
      mMdioOk ? "" : " (PSR)"
      ));
    Hw->ActivePort     = Port;
    Hw->LinkSpeed      = Speed;
    Hw->LinkFullDuplex = FullDuplex;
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

  // The second frame: what became of the first one after the whole
  // retransmit interval of DHCP. The counters are cleared when read, so
  // this look covers only that first frame.
  if (mTxLogged && !mTxLoggedLate) {
    mTxLoggedLate = TRUE;
    LogTraffic (Hw, "first frame, at the second one");
  }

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
      break;
    }
  }

  // The first frame and every stuck one: where did it stop? The frame is
  // looked at 2 ms later, when it has long left the DMA.
  if (!mTxLogged || (Timeout == 5000)) {
    mTxLogged = TRUE;
    StallUs (2000);
    DEBUG ((
      (Timeout == 5000) ? DEBUG_WARN : DEBUG_INFO,
      "Mt7988Eth: TX %u bytes to %02x:%02x:%02x:%02x:%02x:%02x type 0x%02x%02x %a after %u us: txd2 0x%08x\n",
      Length,
      ((CONST UINT8 *)Frame)[0], ((CONST UINT8 *)Frame)[1], ((CONST UINT8 *)Frame)[2],
      ((CONST UINT8 *)Frame)[3], ((CONST UINT8 *)Frame)[4], ((CONST UINT8 *)Frame)[5],
      ((CONST UINT8 *)Frame)[12], ((CONST UINT8 *)Frame)[13],
      (Timeout == 5000) ? "timed out" : "done",
      Timeout * 10,
      Desc->Tx.Txd2
      ));
    LogTraffic (Hw, (Timeout == 5000) ? "stuck frame, 2 ms later" : "first frame, 2 ms later");
    LogIp4Frame ("tx", Frame, Length);
  }

  return (Timeout == 5000) ? EFI_TIMEOUT : EFI_SUCCESS;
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

  // The CRC of the frame when the frame engine delivers it: four bytes
  // past the length the payload declares (IPv4, IPv6, ARP). A frame with
  // the CRC would not fit the buffer of MnpDxe at full size.
  if ((FrameLength >= 34) && (FrameLength <= MT7988_ETH_PKT_BUF_SIZE)) {
    UINT8  *Eth     = Hw->RxBuf + (UINTN)Hw->RxNext * MT7988_ETH_PKT_BUF_SIZE;
    UINT16  Type    = (UINT16)((Eth[12] << 8) | Eth[13]);
    UINTN   Payload = 0;

    InvalidateDataCacheRange (Eth, MT7988_ETH_CACHE_LINE);
    if (Type == 0x0800) {
      Payload = (UINTN)((Eth[16] << 8) | Eth[17]);
    } else if (Type == 0x86DD) {
      Payload = (UINTN)((Eth[18] << 8) | Eth[19]) + 40;
    } else if (Type == 0x0806) {
      Payload = 28;
    }

    if ((Payload != 0) && (FrameLength == 14 + Payload + 4)) {
      FrameLength -= 4;
    }
  }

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

    if (mRxIpLogged < MT7988_ETH_LOG_RX_IP_FRAMES) {
      if (LogIp4Frame ("rx", Frame, FrameLength)) {
        mRxIpLogged++;
      }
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
