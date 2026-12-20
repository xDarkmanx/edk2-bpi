/** @file
  Mt7988PcieLib: bring-up of pcie3 (PCIe Gen3, one lane, the M.2 key-M socket
  of the BPI-R4) and access to the configuration space of its devices.

  The sequence is the one of the Linux driver pcie-mediatek-gen3.c for the
  mt8192/mt7986/mt7988 family (mtk_pcie_power_up() + mtk_pcie_startup_port()):
  - the four INFRACFG gates peri_26m, tl_26m, pipe and 133m, behind the
    TOPCKGEN muxes csw_infra_f26m_sel (mpll), sysaxi_sel (net1pll) and
    pextp_tl_p3_sel (net2pll_d6, 133 MHz) and the INFRACFG mux
    infra_pcie_gfmux_tl_o_p3_sel, which the board runs on pextp, not f26m,
  - PERST# of the socket on GPIO 20 in its pcie function,
  - MAC: RC mode, class code, INTx masked, no DVFSRC voltage request, every
    MAC reset asserted for 100 ms (TPVPERL) and released together,
  - link-up poll, then the address translation window.

  The kernel maps the 126 MiB memory window of the DT with 7 tables of
  128 KiB only: a table must be aligned to its size and the window starts at
  0x28200000. EDK2 needs no I/O BARs, so the whole CPU aperture of pcie3 is
  mapped by one 128 MiB memory table instead.

  Configuration space is not ECAM: PCIE_CFGNUM_REG selects bus, device,
  function and byte enables, and the 4 KiB window at PCIE_CFG_OFFSET_ADDR is
  the selected function's space (mtk_pcie_config_tlp_header()).

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/Mt7988GpioLib.h>
#include <Library/Mt7988PcieLib.h>
#include <IndustryStandard/Pci22.h>

//
// MAC registers (pcie-mediatek-gen3.c).
//
#define PCIE_SETTING_REG         0x80
#define PCIE_RC_MODE             BIT0
#define PCIE_PCI_IDS_1           0x9C
#define PCIE_CLASS_BRIDGE_PCI    0x060400
#define PCIE_CFGNUM_REG          0x140
#define PCIE_CFG_FORCE_BYTE_EN   BIT20
#define PCIE_CFG_OFFSET_ADDR     0x1000
#define PCIE_RST_CTRL_REG        0x148
#define PCIE_MAC_RSTB            BIT0
#define PCIE_PHY_RSTB            BIT1
#define PCIE_BRG_RSTB            BIT2
#define PCIE_PE_RSTB             BIT3
#define PCIE_LTSSM_STATUS_REG    0x150
#define PCIE_LTSSM_STATE_SHIFT   24
#define PCIE_LTSSM_STATE_MASK    0x1F
#define PCIE_LINK_STATUS_REG     0x154
#define PCIE_PORT_LINKUP         BIT8
#define PCIE_INT_ENABLE_REG      0x180
#define PCIE_INTX_ENABLE         (BIT24 | BIT25 | BIT26 | BIT27)
#define PCIE_MISC_CTRL_REG       0x348
#define PCIE_DISABLE_DVFSRC_VLT_REQ  BIT1

#define PCIE_TRANS_TABLE_BASE_REG  0x800
#define PCIE_ATR_SRC_ADDR_MSB      0x4
#define PCIE_ATR_TRSL_ADDR_LSB     0x8
#define PCIE_ATR_TRSL_ADDR_MSB     0xC
#define PCIE_ATR_TRSL_PARAM        0x10
#define PCIE_ATR_TLB_SET_OFFSET    0x20
#define PCIE_ATR_EN                BIT0
#define PCIE_MAX_TRANS_TABLES      8

#define PCIE_RESET_DELAY_US  100000            // TPVPERL, PCIe CEM 2.2.1
#define PCIE_LINK_TIMEOUT_US 200000
#define PCIE_LINK_POLL_US    20

//
// PERST# of the M.2 key-M socket: GPIO 20, pcie function (pinctrl group
// pcie_1l_1_pereset, function 1 of pinctrl-mt7988.c).
//
#define MT7988_PCIE3_PERST_PIN   20
#define MT7988_PCIE3_PERST_FUNC  1

//
// INFRACFG: gates with inverted polarity (SET stops, CLR starts, a set status
// bit means "gated"). CLK_INFRA0_* and CLK_INFRA3_* of clk-mt7988-infracfg.c.
//
#define MT7988_INFRACFG_BASE  0x10001000UL
#define MT7988_INFRA0_CLK_CLR  0x14
#define MT7988_INFRA0_CLK_STA  0x18
#define MT7988_INFRA3_CLK_CLR  0x64
#define MT7988_INFRA3_CLK_STA  0x68

#define MT7988_CLK_INFRA_PCIE_PERI_26M_P3  BIT10
#define MT7988_CLK_INFRA_PCIE_GFMUX_TL_P3  BIT23
#define MT7988_CLK_INFRA_PCIE_PIPE_P3      BIT27
#define MT7988_CLK_INFRA_133M_PCIE_P3      BIT31

//
// MODULE_CLK_SEL_1: infra_pcie_gfmux_tl_o_p3_sel, 2 bits, parents
// { rtc_32k, f26m, f26m, pextp_tl_p3_sel }. SET/CLR only, no update bit.
// The DT calls this clock "tl_26m", but the vendor bootloader and the kernel
// leave it on pextp_tl_p3_sel (133 MHz, measured on the board 20.12.2026:
// LTSSM in L0, NVMe enumerated); with f26m the link never left detect.quiet.
//
#define MT7988_INFRA_TL_SEL_SET  0x20
#define MT7988_INFRA_TL_SEL_CLR  0x24
#define MT7988_INFRA_TL_SEL_STA  0x28
#define MT7988_INFRA_TL_P3_MASK  (BIT6 | BIT7)
#define MT7988_INFRA_TL_P3_PEXTP (BIT6 | BIT7)
//
// pextp_tl_p3_sel: TOPCKGEN CLK_CFG_5, parents { xtal, net2pll_d6, mmpll_d8,
// mpll_d8_d2, rtc_32k }; net2pll_d6 = 800 MHz / 6. Update bit in UPDATE0.
//
#define MT7988_CLK_CFG_5       0x050
#define MT7988_CLK_CFG_5_STA   0x05C
#define MT7988_CLK_PEXTP_P3_MUX_MASK  (BIT16 | BIT17 | BIT18)
#define MT7988_CLK_PEXTP_P3_GATE      BIT23
#define MT7988_CLK_PEXTP_P3_PARENT    BIT16   // net2pll_d6
#define MT7988_CLK_CFG_UPDATE0 0x1C0
#define MT7988_CLK_PEXTP_P3_UPD BIT22

//
// TOPCKGEN: parents of the gates above, inverted polarity too. The muxes are
// glitch-free: SET/CLR change the shadow, the update bit in CLK_CFG_UPDATE1
// applies it and clears itself (see Mt7988I2cLib).
//   CLK_CFG_10  sysaxi_sel:        mux bit 24 { xtal, net1pll_d8_d2 }, gate bit 31
//   CLK_CFG_13  csw_infra_f26m_sel: mux bit 8  { xtal_d2, mpll_d8_d2 }, gate bit 15
//
#define MT7988_TOPCKGEN_BASE  0x1001B000UL
#define MT7988_CLK_CFG_10     0x0A0
#define MT7988_CLK_CFG_10_CLR  0x0A8
#define MT7988_CLK_CFG_10_STA  0x0AC
#define MT7988_CLK_SYSAXI_MUX  BIT24
#define MT7988_CLK_SYSAXI_GATE BIT31
#define MT7988_CLK_SYSAXI_UPD  BIT12
#define MT7988_CLK_CFG_13     0x0D0
#define MT7988_CLK_CFG_13_CLR  0x0D8
#define MT7988_CLK_CFG_13_STA  0x0DC
#define MT7988_CLK_F26M_MUX    BIT8
#define MT7988_CLK_F26M_GATE   BIT15
#define MT7988_CLK_F26M_UPD    BIT22
#define MT7988_CLK_CFG_UPDATE1  0x1C4
#define MT7988_CLK_UPDATE_POLL  100   // microseconds
#define MT7988_CLK_UPDATE_TRIES 100   // 10 ms

//
// APMIXED: net1pll (133 MHz = net1pll_d8_d2). Prepared as mtk_pll_prepare()
// does: the PLL and every output divider enabled (same as Mt7988UsbDxe).
//
#define MT7988_APMIXED_BASE  0x1001E000UL
#define MT7988_NET1PLL_CON0  0x144
#define MT7988_NET2PLL_CON0  0x154
#define MT7988_PLL_EN_MASK   0xFF000001UL
#define MT7988_PLL_DIV_RSTB  BIT23

//
// PHY of pcie3: lane registers programmed by BL2 (EQ presets) and the CKM
// calibration; dumped on a link failure for a comparison with Linux.
//
#define MT7988_PCIE3_PHY_BASE  0x11E78000UL
#define MT7988_PCIE3_PHY_DUMP  0xD4

STATIC_ASSERT (
  ((MT7988_PCIE3_MEM_LIMIT - MT7988_PCIE3_MEM_BASE + 1) & (MT7988_PCIE3_MEM_LIMIT - MT7988_PCIE3_MEM_BASE)) == 0,
  "the aperture of pcie3 must be a power of two"
  );

STATIC CONST CHAR8 * const  mLtssmStates[] = {
  "detect.quiet",              // 0x00
  "detect.active",
  "polling.active",
  "polling.compliance",
  "polling.configuration",
  "config.linkwidthstart",
  "config.linkwidthaccept",
  "config.lanenumwait",
  "config.lanenumaccept",
  "config.complete",
  "config.idle",
  "recovery.receiverlock",
  "recovery.equalization",
  "recovery.speed",
  "recovery.receiverconfig",
  "recovery.idle",
  "L0",                        // 0x10
  "L0s",
  "L1.entry",
  "L1.idle",
  "L2.idle",
  "L2.transmitwake",
};

/**
  Select a parent of a glitch-free TOPCKGEN mux: shadows first, then the
  update bit, which clears itself when the switch is done.
**/
STATIC
BOOLEAN
PcieMuxSelect (
  IN UINT32  Cfg,
  IN UINT32  Mask,
  IN UINT32  Value,
  IN UINT32  UpdateReg,
  IN UINT32  Update
  )
{
  UINTN  Tries;

  if ((MmioRead32 (MT7988_TOPCKGEN_BASE + Cfg) & Mask) == Value) {
    return TRUE;
  }

  MmioWrite32 (MT7988_TOPCKGEN_BASE + Cfg + 8, (~Value) & Mask);
  MmioWrite32 (MT7988_TOPCKGEN_BASE + Cfg + 4, Value);
  MmioWrite32 (MT7988_TOPCKGEN_BASE + UpdateReg, Update);
  for (Tries = 0; Tries < MT7988_CLK_UPDATE_TRIES; Tries++) {
    if ((MmioRead32 (MT7988_TOPCKGEN_BASE + UpdateReg) & Update) == 0) {
      break;
    }

    MicroSecondDelay (MT7988_CLK_UPDATE_POLL);
  }

  return ((MmioRead32 (MT7988_TOPCKGEN_BASE + Cfg) & Mask) == Value) &&
         ((MmioRead32 (MT7988_TOPCKGEN_BASE + UpdateReg) & Update) == 0);
}

/**
  Prepare a PLL as mtk_pll_prepare() does: the PLL and every output divider.
**/
STATIC
VOID
PciePllEnable (
  IN UINT32      Offset,
  IN CONST CHAR8 *Name
  )
{
  UINT32  Before;

  Before = MmioRead32 (MT7988_APMIXED_BASE + Offset);
  MmioWrite32 (MT7988_APMIXED_BASE + Offset, Before | MT7988_PLL_EN_MASK | MT7988_PLL_DIV_RSTB);
  DEBUG ((
    DEBUG_INFO,
    "Mt7988Pcie: %a CON0 0x%08x -> 0x%08x\n",
    Name,
    Before,
    MmioRead32 (MT7988_APMIXED_BASE + Offset)
    ));
}

STATIC
VOID
PcieDumpPhy (
  VOID
  );

/**
  Enable the clocks of pcie3: the PLL and the parent muxes first, then the
  INFRACFG gates of the controller.
**/
STATIC
EFI_STATUS
PcieEnableClocks (
  VOID
  )
{
  UINT32  Infra0;
  UINT32  Infra3;
  UINT32  TlSel;
  BOOLEAN  Updated;
  BOOLEAN  F26M;
  BOOLEAN  Sysaxi;
  BOOLEAN  Pextp;

  PciePllEnable (MT7988_NET1PLL_CON0, "net1pll");
  PciePllEnable (MT7988_NET2PLL_CON0, "net2pll");
  MicroSecondDelay (20);

  //
  // Gate bits of the muxes: CLR starts the clock.
  //
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_10_CLR, MT7988_CLK_SYSAXI_GATE);
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_13_CLR, MT7988_CLK_F26M_GATE);
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_5 + 8, MT7988_CLK_PEXTP_P3_GATE);

  Sysaxi = PcieMuxSelect (
             MT7988_CLK_CFG_10,
             MT7988_CLK_SYSAXI_MUX,
             MT7988_CLK_SYSAXI_MUX,
             MT7988_CLK_CFG_UPDATE1,
             MT7988_CLK_SYSAXI_UPD
             );
  F26M = PcieMuxSelect (
           MT7988_CLK_CFG_13,
           MT7988_CLK_F26M_MUX,
           MT7988_CLK_F26M_MUX,
           MT7988_CLK_CFG_UPDATE1,
           MT7988_CLK_F26M_UPD
           );
  Pextp = PcieMuxSelect (
            MT7988_CLK_CFG_5,
            MT7988_CLK_PEXTP_P3_MUX_MASK,
            MT7988_CLK_PEXTP_P3_PARENT,
            MT7988_CLK_CFG_UPDATE0,
            MT7988_CLK_PEXTP_P3_UPD
            );

  //
  // The transaction layer clock of pcie3: pextp_tl_p3_sel (133 MHz), as the
  // kernel runs it on this board.
  //
  MmioWrite32 (
    MT7988_INFRACFG_BASE + MT7988_INFRA_TL_SEL_CLR,
    MT7988_INFRA_TL_P3_MASK & ~MT7988_INFRA_TL_P3_PEXTP
    );
  MmioWrite32 (MT7988_INFRACFG_BASE + MT7988_INFRA_TL_SEL_SET, MT7988_INFRA_TL_P3_PEXTP);

  MmioWrite32 (MT7988_INFRACFG_BASE + MT7988_INFRA0_CLK_CLR, MT7988_CLK_INFRA_PCIE_PERI_26M_P3);
  MmioWrite32 (
    MT7988_INFRACFG_BASE + MT7988_INFRA3_CLK_CLR,
    MT7988_CLK_INFRA_PCIE_GFMUX_TL_P3 | MT7988_CLK_INFRA_PCIE_PIPE_P3 | MT7988_CLK_INFRA_133M_PCIE_P3
    );

  Infra0 = MmioRead32 (MT7988_INFRACFG_BASE + MT7988_INFRA0_CLK_STA) & MT7988_CLK_INFRA_PCIE_PERI_26M_P3;
  Infra3 = MmioRead32 (MT7988_INFRACFG_BASE + MT7988_INFRA3_CLK_STA) &
           (MT7988_CLK_INFRA_PCIE_GFMUX_TL_P3 | MT7988_CLK_INFRA_PCIE_PIPE_P3 | MT7988_CLK_INFRA_133M_PCIE_P3);
  TlSel  = MmioRead32 (MT7988_INFRACFG_BASE + MT7988_INFRA_TL_SEL_STA) & MT7988_INFRA_TL_P3_MASK;

  Updated = Sysaxi && F26M && Pextp;
  DEBUG ((
    DEBUG_INFO,
    "Mt7988Pcie: pcie3 clocks: sysaxi mux %u gated %u, f26m mux %u gated %u, pextp tl mux %u gated %u, tl mux %u%a, INFRA0 gated 0x%x, INFRA3 gated 0x%x\n",
    (MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_10) & MT7988_CLK_SYSAXI_MUX) ? 1 : 0,
    (MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_10_STA) & MT7988_CLK_SYSAXI_GATE) ? 1 : 0,
    (MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_13) & MT7988_CLK_F26M_MUX) ? 1 : 0,
    (MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_13_STA) & MT7988_CLK_F26M_GATE) ? 1 : 0,
    (MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_5) >> 16) & 0x7,
    (MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_5_STA) & MT7988_CLK_PEXTP_P3_GATE) ? 1 : 0,
    (TlSel >> 6) & 0x3,
    Updated ? "" : " (mux update timed out)",
    Infra0,
    Infra3
    ));

  if (!Updated || (Infra0 != 0) || (Infra3 != 0)) {
    return EFI_DEVICE_ERROR;
  }

  return EFI_SUCCESS;
}

/**
  Map the CPU aperture of pcie3 onto the same PCIe addresses: one memory
  translation table (mtk_pcie_set_trans_table()).
**/
STATIC
VOID
PcieSetWindow (
  VOID
  )
{
  UINT32  Table;
  UINT32  Index;
  UINT32  SizeLog2;

  for (Index = 0; Index < PCIE_MAX_TRANS_TABLES; Index++) {
    Table = PCIE_TRANS_TABLE_BASE_REG + Index * PCIE_ATR_TLB_SET_OFFSET;
    MmioWrite32 (MT7988_PCIE3_BASE + Table, 0);
  }

  SizeLog2 = HighBitSet32 (MT7988_PCIE3_MEM_LIMIT - MT7988_PCIE3_MEM_BASE + 1);
  Table    = PCIE_TRANS_TABLE_BASE_REG;
  MmioWrite32 (
    MT7988_PCIE3_BASE + Table,
    (UINT32)MT7988_PCIE3_MEM_BASE | ((((SizeLog2 - 1) << 1) & 0x7E) | PCIE_ATR_EN)
    );
  MmioWrite32 (MT7988_PCIE3_BASE + Table + PCIE_ATR_SRC_ADDR_MSB, 0);
  MmioWrite32 (MT7988_PCIE3_BASE + Table + PCIE_ATR_TRSL_ADDR_LSB, (UINT32)MT7988_PCIE3_MEM_BASE);
  MmioWrite32 (MT7988_PCIE3_BASE + Table + PCIE_ATR_TRSL_ADDR_MSB, 0);
  MmioWrite32 (MT7988_PCIE3_BASE + Table + PCIE_ATR_TRSL_PARAM, 0);
}

/**
  Bring up pcie3: clocks, PERST# pin, MAC, link and the translation window.
**/
EFI_STATUS
Mt7988PcieInit (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT32      Val;
  UINT32      Previous;
  UINT32      Waited;
  UINT8       States[8];
  UINTN       Index;

  Status = PcieEnableClocks ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Mt7988Pcie: pcie3 clocks did not settle\n"));
    return Status;
  }

  Mt7988GpioSetMode (MT7988_PCIE3_PERST_PIN, MT7988_PCIE3_PERST_FUNC);

  //
  // RC mode, class code, INTx masked, no DVFSRC voltage request.
  //
  Val = MmioRead32 (MT7988_PCIE3_BASE + PCIE_SETTING_REG) | PCIE_RC_MODE;
  MmioWrite32 (MT7988_PCIE3_BASE + PCIE_SETTING_REG, Val);

  Val = (MmioRead32 (MT7988_PCIE3_BASE + PCIE_PCI_IDS_1) & 0xFF) | PCIE_CLASS_BRIDGE_PCI;
  MmioWrite32 (MT7988_PCIE3_BASE + PCIE_PCI_IDS_1, Val);

  Val = MmioRead32 (MT7988_PCIE3_BASE + PCIE_INT_ENABLE_REG) & ~PCIE_INTX_ENABLE;
  MmioWrite32 (MT7988_PCIE3_BASE + PCIE_INT_ENABLE_REG, Val);

  Val = MmioRead32 (MT7988_PCIE3_BASE + PCIE_MISC_CTRL_REG) | PCIE_DISABLE_DVFSRC_VLT_REQ;
  MmioWrite32 (MT7988_PCIE3_BASE + PCIE_MISC_CTRL_REG, Val);

  //
  // Every reset asserted, then released together: PERST# is delayed 100 ms
  // after the socket is powered (TPVPERL).
  //
  Val = MmioRead32 (MT7988_PCIE3_BASE + PCIE_RST_CTRL_REG) |
        (PCIE_MAC_RSTB | PCIE_PHY_RSTB | PCIE_BRG_RSTB | PCIE_PE_RSTB);
  MmioWrite32 (MT7988_PCIE3_BASE + PCIE_RST_CTRL_REG, Val);
  MicroSecondDelay (PCIE_RESET_DELAY_US);
  Val &= ~(PCIE_MAC_RSTB | PCIE_PHY_RSTB | PCIE_BRG_RSTB | PCIE_PE_RSTB);
  MmioWrite32 (MT7988_PCIE3_BASE + PCIE_RST_CTRL_REG, Val);

  PcieSetWindow ();

  for (Waited = 0; Waited < PCIE_LINK_TIMEOUT_US; Waited += PCIE_LINK_POLL_US) {
    if (Mt7988PcieLinkUp ()) {
      DEBUG ((DEBUG_INFO, "Mt7988Pcie: pcie3 link up after %u us, window 0x%x-0x%x\n", Waited, MT7988_PCIE3_MEM_BASE, MT7988_PCIE3_MEM_LIMIT));
      return EFI_SUCCESS;
    }

    MicroSecondDelay (PCIE_LINK_POLL_US);
  }

  //
  // An idle LTSSM alternates between detect.quiet and detect.active every
  // few milliseconds; a stuck one points to a clock, not to an empty socket.
  //
  Previous = MmioRead32 (MT7988_PCIE3_BASE + PCIE_LTSSM_STATUS_REG);
  for (Index = 0; Index < ARRAY_SIZE (States); Index++) {
    MicroSecondDelay (15000);
    States[Index] = (UINT8)(MmioRead32 (MT7988_PCIE3_BASE + PCIE_LTSSM_STATUS_REG) >> PCIE_LTSSM_STATE_SHIFT);
  }

  Val = Previous;
  DEBUG ((
    DEBUG_WARN,
    "Mt7988Pcie: pcie3 link down, LTSSM %a (0x%x), states over %u ms %u %u %u %u %u %u %u %u, LINK_STATUS 0x%x, RST_CTRL 0x%x, RC %04x:%04x\n",
    (Val >> PCIE_LTSSM_STATE_SHIFT) <= 0x15 ? mLtssmStates[Val >> PCIE_LTSSM_STATE_SHIFT] : "unknown",
    Val,
    (UINT32)(ARRAY_SIZE (States) * 15),
    States[0],
    States[1],
    States[2],
    States[3],
    States[4],
    States[5],
    States[6],
    States[7],
    MmioRead32 (MT7988_PCIE3_BASE + PCIE_LINK_STATUS_REG),
    MmioRead32 (MT7988_PCIE3_BASE + PCIE_RST_CTRL_REG),
    Mt7988PcieConfigRead16 (PCI_VENDOR_ID_OFFSET),
    Mt7988PcieConfigRead16 (PCI_DEVICE_ID_OFFSET)
    ));
  PcieDumpPhy ();
  return EFI_TIMEOUT;
}

/**
  Print the non-zero lane registers of the PHY of pcie3, to compare them
  with what Linux runs on the same board.
**/
STATIC
VOID
PcieDumpPhy (
  VOID
  )
{
  UINT32  Offset;
  UINT32  Value;

  for (Offset = 0; Offset < MT7988_PCIE3_PHY_DUMP; Offset += 4) {
    Value = MmioRead32 (MT7988_PCIE3_PHY_BASE + Offset);
    if (Value != 0) {
      DEBUG ((DEBUG_INFO, "Mt7988Pcie: phy +%03x = 0x%08x\n", Offset, Value));
    }
  }
}

/**
  Tell whether the link of pcie3 is up.
**/
BOOLEAN
Mt7988PcieLinkUp (
  VOID
  )
{
  return (MmioRead32 (MT7988_PCIE3_BASE + PCIE_LINK_STATUS_REG) & PCIE_PORT_LINKUP) != 0;
}

/**
  Point the CFGNUM window at a function and set the byte enables of an access.
**/
STATIC
VOID
PcieConfigSelect (
  IN UINTN   Address,
  IN UINT32  Size
  )
{
  UINT32  Reg;
  UINT32  ByteEn;

  Reg    = Address & 0xFFF;
  ByteEn = ((1u << Size) - 1) << (Reg & 0x3);
  MmioWrite32 (
    MT7988_PCIE3_BASE + PCIE_CFGNUM_REG,
    PCIE_CFG_FORCE_BYTE_EN | (ByteEn << 16) | (UINT32)((Address >> 12) & 0xFFFF)
    );
}

/**
  Read an 8-bit register of the configuration space.
**/
UINT8
Mt7988PcieConfigRead8 (
  IN UINTN  Address
  )
{
  PcieConfigSelect (Address, 4);
  return (UINT8)(MmioRead32 (MT7988_PCIE3_BASE + PCIE_CFG_OFFSET_ADDR + (Address & 0xFFC)) >> ((Address & 0x3) * 8));
}

/**
  Read a 16-bit register of the configuration space.
**/
UINT16
Mt7988PcieConfigRead16 (
  IN UINTN  Address
  )
{
  PcieConfigSelect (Address, 4);
  return (UINT16)(MmioRead32 (MT7988_PCIE3_BASE + PCIE_CFG_OFFSET_ADDR + (Address & 0xFFC)) >> ((Address & 0x2) * 8));
}

/**
  Read a 32-bit register of the configuration space.
**/
UINT32
Mt7988PcieConfigRead32 (
  IN UINTN  Address
  )
{
  PcieConfigSelect (Address, 4);
  return MmioRead32 (MT7988_PCIE3_BASE + PCIE_CFG_OFFSET_ADDR + (Address & 0xFFC));
}

/**
  Write an 8-bit register of the configuration space.
**/
UINT8
Mt7988PcieConfigWrite8 (
  IN UINTN  Address,
  IN UINT8  Value
  )
{
  PcieConfigSelect (Address, 1);
  MmioWrite32 (
    MT7988_PCIE3_BASE + PCIE_CFG_OFFSET_ADDR + (Address & 0xFFC),
    (UINT32)Value << ((Address & 0x3) * 8)
    );
  return Value;
}

/**
  Write a 16-bit register of the configuration space.
**/
UINT16
Mt7988PcieConfigWrite16 (
  IN UINTN   Address,
  IN UINT16  Value
  )
{
  PcieConfigSelect (Address, 2);
  MmioWrite32 (
    MT7988_PCIE3_BASE + PCIE_CFG_OFFSET_ADDR + (Address & 0xFFC),
    (UINT32)Value << ((Address & 0x2) * 8)
    );
  return Value;
}

/**
  Write a 32-bit register of the configuration space.
**/
UINT32
Mt7988PcieConfigWrite32 (
  IN UINTN   Address,
  IN UINT32  Value
  )
{
  PcieConfigSelect (Address, 4);
  MmioWrite32 (MT7988_PCIE3_BASE + PCIE_CFG_OFFSET_ADDR + (Address & 0xFFC), Value);
  return Value;
}
