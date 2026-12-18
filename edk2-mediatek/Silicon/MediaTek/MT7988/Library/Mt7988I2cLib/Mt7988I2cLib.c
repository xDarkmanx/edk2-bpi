/** @file
  Polled bus master for the I2C controllers of the MT7988A.

  The controller (IP revision v3: "mediatek,mt7988-i2c", "mediatek,mt7981-i2c")
  moves data only through its private APDMA block, there is no CPU visible
  data FIFO. Everything runs by polling INTR_STAT, no interrupts are used.

  Port of U-Boot drivers/i2c/mtk_i2c.c (mt7981_soc_data: register set v3,
  dma_sync, ltiming_adjust), cross-checked against Linux
  drivers/i2c/busses/i2c-mt65xx.c (mt7981_compat).

  Access widths: 32 bit for everything, exactly like U-Boot's mtk_i2c.c
  (writel/readl for both the controller and APDMA). The register manual lists
  the channel registers as 16 bit wide (chapter 3.4 "imp_iic_wrap") and Linux
  uses readw/writew; on this board both widths behaved identically (the
  failures were elsewhere), so the reference driver is followed one to one.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/Mt7988I2cLib.h>

//
// Clock gates in INFRACFG, set/clr/status triplets (register manual
// "Infrasys DCM control register - Software CG"): one bit per gate,
//   CLK_INFRA_66M_AP_DMA_BCK  INFRA1, shift 21
//   CLK_INFRA_I2C_BCK         INFRA2, shift 1
//
// The polarity is inverted: a set bit means "clock gating enabled", i.e. the
// clock is OFF. The SET register gates the clock, the CLR register lets it
// run; the status bit shows the gate, 0 = clock running. This is what Linux
// does (mtk_clk_gate_ops_setclr: enable = mtk_cg_clr_bit, is_enabled =
// bit cleared). Writing the SET register on 15.12.2026 switched both clocks
// off, the status bits proudly read 1, and the I2C block answered with a
// bus error on every access (six runs chased the PLL and the mux).
//
#define MT7988_INFRACFG_BASE            0x10001000UL
#define MT7988_INFRA1_CLK_CLR           0x44
#define MT7988_INFRA1_CLK_STA           0x48
#define MT7988_INFRA2_CLK_CLR           0x54
#define MT7988_INFRA2_CLK_STA           0x58
#define MT7988_CLK_INFRA_66M_AP_DMA_BCK BIT21
#define MT7988_CLK_INFRA_I2C_BCK        BIT1

//
// Parent of the I2C clock: the TOPCKGEN "i2c_sel" mux (bits 9:8), parents
// 0 = top_xtal (40 MHz), 1 = net1pll_d5_d4, 2 = mpll_d4, 3 = net1pll_d8_d4,
// own power-down bit pdn_i2c_bclk (bit 15), and a glitch-free update bit in
// CLK_CFG_UPDATE0 (register manual, "Top Clock Generator").
//
// BL2 programs parent 1 into it (mtk_pll_init, CLK_CFG4_SET = 0x01010101),
// but leaves the digital dividers of NET1PLL (CON0 bits 31..24) mostly off:
// only div4, div5 and div8 are on after reset plus BL2. Linux (mtk_pll_prepare)
// and U-Boot (clk_enable walks up to the PLL) set all of them, UEFI does not.
// With parent 1 the I2C block has no clock and answers with a bus error
// (SError on the very first access, 15.12.2026).
//
// Two steps therefore. First the same write as mtk_pll_prepare(): all digital
// dividers of NET1PLL on, so that the *current* parent of the mux runs. Then
// the crystal is selected: it is always running and gives a known 40 MHz.
// A set/clr write only changes the shadow, the mux really switches on the
// update bit i2c_bclk_ck_update (bit 17); the switch is glitch-free, so it
// needs the running clock it is switching away from.
//
// Only the I2C controllers are fed from this mux (the SPI muxes select their
// own parents in BL2).
//
#define MT7988_TOPCKGEN_BASE        0x1001B000UL
#define MT7988_CLK_TOP_I2C_SEL_REG  0x40
#define MT7988_CLK_TOP_I2C_SEL_SET  0x44
#define MT7988_CLK_TOP_I2C_SEL_CLR  0x48
#define MT7988_CLK_CFG_UPDATE0      0x1C0
#define MT7988_CLK_I2C_BCLK_PDN     BIT15
#define MT7988_CLK_I2C_BCLK_UPDATE  BIT17   // i2c_bclk_ck_update, self clearing
#define MT7988_CLK_I2C_BCLK_PARENT1 BIT8   // net1pll_d5_d4
#define MT7988_I2C_SEL_SHIFT        8
#define MT7988_I2C_SEL_WIDTH        2
#define MT7988_I2C_CLK_XTAL_HZ      40000000

//
// APMIXED: NET1PLL control 0. Bits 31..24 RG_NET1PLL_DIG_DIV2..DIV9_EN,
// bit 23 RG_NET1PLL_DIV_RSTB, bit 0 RG_NET1PLL_EN (register manual). The
// enable mask is the one Linux uses for this PLL (en_mask).
//
#define MT7988_APMIXED_BASE         0x1001E000UL
#define MT7988_NET1PLL_CON0         0x144
#define MT7988_NET1PLL_EN_MASK      0xFF000001UL
#define MT7988_NET1PLL_DIV_RSTB     BIT23

//
// Bring-up traces of the first hardware runs: every step of the controller
// setup is announced before it runs, so that an SError (imprecise by nature)
// can be attributed to a step. Reads probe a block before it is written to.
// DEBUG_VERBOSE: off at the default debug level, on with 0x400000.
//
#define I2C_TRACE(Message)  DEBUG ((DEBUG_VERBOSE, "Mt7988I2c: " Message "\n"))

//
// Controller registers, IP revision v3 (mt_i2c_regs_v3 in U-Boot and Linux),
// 16 bit wide, accessed as 32 bit like U-Boot does.
//
#define I2C_REG_INTR_MASK         0x08
#define I2C_REG_INTR_STAT         0x0C
#define I2C_REG_CONTROL           0x10
#define I2C_REG_TRANSFER_LEN      0x14
#define I2C_REG_TRANSAC_LEN       0x18
#define I2C_REG_DELAY_LEN         0x1C
#define I2C_REG_TIMING            0x20
#define I2C_REG_START             0x24
#define I2C_REG_EXT_CONF          0x28
#define I2C_REG_LTIMING           0x2C
#define I2C_REG_HS                0x30
#define I2C_REG_IO_CONFIG         0x34
#define I2C_REG_FIFO_ADDR_CLR     0x38
#define I2C_REG_TRANSFER_LEN_AUX  0x44
#define I2C_REG_CLOCK_DIV         0x48
#define I2C_REG_SOFTRESET         0x50
#define I2C_REG_SLAVE_ADDR        0x94

//
// Security block of the I2C wrapper, common for all three channels
// (register manual 3.4: SEC_CONTROL, CHANNEL_LOCK, CHANNEL_SEC with bits
// [4:0] "channel which should be protected"; reset values are 0).
// Read only here, for the trace.
//
#define MT7988_I2C_WRAP_SEC_CONTROL   0x11007F00UL
#define MT7988_I2C_WRAP_CHANNEL_LOCK  0x11007F80UL
#define MT7988_I2C_WRAP_CHANNEL_SEC   0x11007F84UL

#define I2C_CONTROL_WRAPPER        BIT0
#define I2C_CONTROL_RS             BIT1
#define I2C_CONTROL_DMA_EN         BIT2
#define I2C_CONTROL_CLK_EXT_EN     BIT3
#define I2C_CONTROL_DIR_CHANGE     BIT4
#define I2C_CONTROL_ACKERR_DET_EN  BIT5
#define I2C_CONTROL_DMAACK         BIT8
#define I2C_CONTROL_ASYNC          BIT9

#define I2C_TRANSAC_COMP     BIT0
#define I2C_TRANSAC_START    BIT0
#define I2C_ACKERR           BIT1
#define I2C_HS_NACKERR       BIT2
#define I2C_ARB_LOST         BIT3
#define I2C_RS_TRANSFER      BIT4
#define I2C_TRANS_ADDR_ONLY  BIT8   // slave address without data (device detect)
#define I2C_RS_MUL_TRIG      BIT14

#define I2C_DMA_INT_FLAG      0x00
#define I2C_DMA_EN            0x08
#define I2C_DMA_RST           0x0C
#define I2C_DMA_CON           0x18
#define I2C_DMA_TX_MEM_ADDR   0x1C
#define I2C_DMA_RX_MEM_ADDR   0x20
#define I2C_DMA_TX_LEN        0x24
#define I2C_DMA_RX_LEN        0x28
#define I2C_DMA_CON_TX        0
#define I2C_DMA_CON_RX        1
#define I2C_DMA_START_EN      1
#define I2C_DMA_CLR_FLAG      0
#define I2C_DMA_HARD_RST      2

#define I2C_MAX_SAMPLE_CNT_DIV   8
#define I2C_MAX_STEP_CNT_DIV     64     // standard and fast modes
#define I2C_CLK_DIV              4      // fixed prescaler, CLOCK_DIV gets 3 (as U-Boot does)
#define I2C_ST_START_CON         0x8001
#define I2C_FS_START_CON         0x1800
#define I2C_WRRD_TRANAC_VALUE    2
#define I2C_IO_CONFIG_OPEN_DRAIN 0x0003
#define I2C_FIFO_ADDR_CLR        0x0001
#define I2C_DELAY_LEN            0x0002
#define I2C_TIME_CLR_VALUE       0x0000
#define I2C_SOFT_RST             0x0001
#define I2C_CHN_CLR_FLAG         0x0000

#define I2C_DMA_BUF_PAGES   1        // 4 KiB per direction, far more than 255 bytes
#define I2C_CACHE_LINE      64       // Cortex-A73
#define I2C_POLL_US         10
#define I2C_TIMEOUT_US      100000   // 64 bytes at 100 kHz take about 6 ms

//
// Accessors. Everything is 32 bit, as in U-Boot's mtk_i2c.c.
//
#define I2C_READ(I2c, Reg)        MmioRead32 ((I2c)->Base + (Reg))
#define I2C_WRITE(I2c, Reg, Val)  MmioWrite32 ((I2c)->Base + (Reg), (UINT32)(Val))
#define DMA_WRITE(I2c, Reg, Val)  MmioWrite32 ((I2c)->DmaBase + (Reg), (UINT32)(Val))

/**
  Timing pair for  bus = ClkSrcHz / (2 * SampleCnt * StepCnt).

  The hardware counts from 1. The best product is the smallest one that is not
  less than ClkSrcHz / 2 / TargetHz (mtk_i2c_calculate_speed in U-Boot and Linux).

  @param[out]  StepCnt    register value (count - 1)
  @param[out]  SampleCnt  register value (count - 1)
**/
STATIC
VOID
I2cCalculateSpeed (
  IN  UINTN  ClkSrcHz,
  IN  UINTN  TargetHz,
  OUT UINTN  *StepCnt,
  OUT UINTN  *SampleCnt
  )
{
  UINTN  Step;
  UINTN  Sample;
  UINTN  Mul;
  UINTN  OptDiv;
  UINTN  BestStep;
  UINTN  BestSample;
  UINTN  BestMul;

  OptDiv     = ((ClkSrcHz / 2) + TargetHz - 1) / TargetHz;
  BestStep   = I2C_MAX_STEP_CNT_DIV;
  BestSample = I2C_MAX_SAMPLE_CNT_DIV;
  BestMul    = I2C_MAX_SAMPLE_CNT_DIV * I2C_MAX_STEP_CNT_DIV;

  for (Sample = 1; Sample <= I2C_MAX_SAMPLE_CNT_DIV; Sample++) {
    Step = (OptDiv + Sample - 1) / Sample;
    Mul  = Step * Sample;
    if (Step > I2C_MAX_STEP_CNT_DIV) {
      continue;
    }

    if (Mul < BestMul) {
      BestMul    = Mul;
      BestStep   = Step;
      BestSample = Sample;
      if (Mul == OptDiv) {
        break;
      }
    }
  }

  *StepCnt   = BestStep - 1;
  *SampleCnt = BestSample - 1;
}

/**
  Reset and program the controller. Also used to recover after an error.
**/
STATIC
VOID
I2cInitHw (
  IN OUT MT7988_I2C_CONTROLLER  *I2c
  )
{
  UINTN  Step;
  UINTN  Sample;

  I2C_TRACE ("probe APDMA");
  DEBUG ((
    DEBUG_INFO,
    "Mt7988I2c: APDMA 0x%x, EN = 0x%08x\n",
    I2c->DmaBase,
    MmioRead32 (I2c->DmaBase + I2C_DMA_EN)
    ));

  I2C_TRACE ("probe I2C");
  DEBUG ((
    DEBUG_INFO,
    "Mt7988I2c: I2C 0x%x, CONTROL = 0x%08x, SEC_CONTROL 0x%08x, CHANNEL_LOCK 0x%08x, CHANNEL_SEC 0x%08x\n",
    I2c->Base,
    I2C_READ (I2c, I2C_REG_CONTROL),
    MmioRead32 (MT7988_I2C_WRAP_SEC_CONTROL),
    MmioRead32 (MT7988_I2C_WRAP_CHANNEL_LOCK),
    MmioRead32 (MT7988_I2C_WRAP_CHANNEL_SEC)
    ));

  //
  // Hard reset of the APDMA block, then drop the reset flags.
  //
  I2C_TRACE ("APDMA hard reset");
  DMA_WRITE (I2c, I2C_DMA_RST, I2C_DMA_HARD_RST);
  MicroSecondDelay (50);
  I2C_TRACE ("APDMA reset release");
  DMA_WRITE (I2c, I2C_DMA_RST, I2C_DMA_CLR_FLAG);

  //
  // Drop the "channel busy" flag, clear pending statuses, soft reset.
  //
  I2C_TRACE ("I2C channel clear");
  I2C_WRITE (I2c, I2C_REG_START, I2C_CHN_CLR_FLAG);
  I2C_TRACE ("I2C status clear");
  I2C_WRITE (I2c, I2C_REG_INTR_STAT, I2C_READ (I2c, I2C_REG_INTR_STAT));
  I2C_TRACE ("I2C soft reset");
  I2C_WRITE (I2c, I2C_REG_SOFTRESET, I2C_SOFT_RST);

  //
  // Open drain outputs. Linux does not touch the DCM register of this IP
  // revision (dcm = 0 in mt7981_compat), neither does this driver.
  //
  I2C_TRACE ("I2C timing");
  I2C_WRITE (I2c, I2C_REG_IO_CONFIG, I2C_IO_CONFIG_OPEN_DRAIN);

  I2cCalculateSpeed (I2c->ClockHz / I2C_CLK_DIV, I2c->SpeedHz, &Step, &Sample);
  I2C_WRITE (I2c, I2C_REG_TIMING, (Sample << 8) | Step);
  I2C_WRITE (I2c, I2C_REG_LTIMING, (Sample << 6) | Step);
  I2C_WRITE (I2c, I2C_REG_HS, I2C_TIME_CLR_VALUE);   // high speed mode off
  I2C_WRITE (I2c, I2C_REG_CLOCK_DIV, I2C_CLK_DIV - 1);
  I2C_WRITE (
    I2c,
    I2C_REG_EXT_CONF,
    (I2c->SpeedHz > 100000) ? I2C_FS_START_CON : I2C_ST_START_CON
    );

  //
  // DMAACK and ASYNC: the handshake mode of this IP revision ("dma_sync").
  //
  I2C_WRITE (
    I2c,
    I2C_REG_CONTROL,
    I2C_CONTROL_ACKERR_DET_EN | I2C_CONTROL_CLK_EXT_EN |
    I2C_CONTROL_DMAACK | I2C_CONTROL_ASYNC
    );
  I2C_WRITE (I2c, I2C_REG_DELAY_LEN, I2C_DELAY_LEN);

  DEBUG ((
    DEBUG_INFO,
    "Mt7988I2c: TIMING 0x%08x, LTIMING 0x%08x, CLOCK_DIV 0x%08x, CONTROL 0x%08x\n",
    I2C_READ (I2c, I2C_REG_TIMING),
    I2C_READ (I2c, I2C_REG_LTIMING),
    I2C_READ (I2c, I2C_REG_CLOCK_DIV),
    I2C_READ (I2c, I2C_REG_CONTROL)
    ));
  I2C_TRACE ("I2C init done");
}

/**
  Prepare a controller: clocks, timing, reset, DMA buffers.

  @param[in,out]  I2c       controller, Base and DmaBase must be set
  @param[in]      SpeedHz   bus speed, 1..400000 (standard and fast modes)

  @retval EFI_SUCCESS            the controller is ready
  @retval EFI_INVALID_PARAMETER  bad arguments
  @retval EFI_OUT_OF_RESOURCES   could not allocate the DMA buffers
**/
EFI_STATUS
Mt7988I2cInit (
  IN OUT MT7988_I2C_CONTROLLER  *I2c,
  IN     UINTN                  SpeedHz
  )
{
  EFI_STATUS           Status;
  EFI_PHYSICAL_ADDRESS Memory;
  UINTN                Index;

  if ((I2c == NULL) || (I2c->Base == 0) || (I2c->DmaBase == 0) ||
      (SpeedHz == 0) || (SpeedHz > 400000))
  {
    return EFI_INVALID_PARAMETER;
  }

  //
  // Ungate both clocks: CLR, not SET (see above).
  //
  I2C_TRACE ("ungate AP_DMA_BCK and I2C_BCK");
  MmioWrite32 (MT7988_INFRACFG_BASE + MT7988_INFRA1_CLK_CLR, MT7988_CLK_INFRA_66M_AP_DMA_BCK);
  MmioWrite32 (MT7988_INFRACFG_BASE + MT7988_INFRA2_CLK_CLR, MT7988_CLK_INFRA_I2C_BCK);

  DEBUG ((
    DEBUG_INFO,
    "Mt7988I2c: clock gating (bit 1 = gated): INFRA1 sta 0x%08x, INFRA2 sta 0x%08x, CLK_CFG4 0x%08x\n",
    MmioRead32 (MT7988_INFRACFG_BASE + MT7988_INFRA1_CLK_STA),
    MmioRead32 (MT7988_INFRACFG_BASE + MT7988_INFRA2_CLK_STA),
    MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_TOP_I2C_SEL_REG)
    ));

  //
  // Step 1: give the current parent of the mux a clock (see above).
  //
  I2C_TRACE ("NET1PLL digital dividers on");
  MmioWrite32 (
    MT7988_APMIXED_BASE + MT7988_NET1PLL_CON0,
    MmioRead32 (MT7988_APMIXED_BASE + MT7988_NET1PLL_CON0) |
    MT7988_NET1PLL_EN_MASK | MT7988_NET1PLL_DIV_RSTB
    );
  MicroSecondDelay (20);

  //
  // Step 2: select the crystal and drop the power-down bit. The set/clr
  // writes change the shadow, the update bit makes the mux switch; it clears
  // by itself when the switch is done. If it never clears, the mux did not
  // switch: fall back to parent 1, which is running since step 1.
  //
  I2C_TRACE ("i2c_sel -> top_xtal");
  MmioWrite32 (
    MT7988_TOPCKGEN_BASE + MT7988_CLK_TOP_I2C_SEL_CLR,
    (((1UL << MT7988_I2C_SEL_WIDTH) - 1) << MT7988_I2C_SEL_SHIFT) | MT7988_CLK_I2C_BCLK_PDN
    );
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_TOP_I2C_SEL_SET, 0);
  MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_UPDATE0, MT7988_CLK_I2C_BCLK_UPDATE);
  for (Index = 0; Index < 1000; Index++) {
    if ((MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_UPDATE0) & MT7988_CLK_I2C_BCLK_UPDATE) == 0) {
      break;
    }

    MicroSecondDelay (10);
  }

  I2c->ClockHz = MT7988_I2C_CLK_XTAL_HZ;

  if ((MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_UPDATE0) & MT7988_CLK_I2C_BCLK_UPDATE) != 0) {
    //
    // Still updating after 10 ms: put the shadow back to the parent that is
    // known to run. The real rate of net1pll/20 is not known here, the bus
    // will be slower than 100 kHz, which every slave tolerates.
    //
    MmioWrite32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_TOP_I2C_SEL_SET, MT7988_CLK_I2C_BCLK_PARENT1);
    I2c->ClockHz = MT7988_I2C_CLK_XTAL_HZ * 2;
    DEBUG ((DEBUG_WARN, "Mt7988I2c0x%x: i2c_sel stuck on net1pll/20, assuming %d Hz\n", I2c->Base, I2c->ClockHz));
  }

  DEBUG ((
    DEBUG_INFO,
    "Mt7988I2c: i2c_sel = %d (CLK_CFG4 0x%08x, update bit %d), NET1PLL_CON0 0x%08x\n",
    (MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_TOP_I2C_SEL_REG) >> MT7988_I2C_SEL_SHIFT) &
    ((1UL << MT7988_I2C_SEL_WIDTH) - 1),
    MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_TOP_I2C_SEL_REG),
    (MmioRead32 (MT7988_TOPCKGEN_BASE + MT7988_CLK_CFG_UPDATE0) & MT7988_CLK_I2C_BCLK_UPDATE) ? 1 : 0,
    MmioRead32 (MT7988_APMIXED_BASE + MT7988_NET1PLL_CON0)
    ));

  I2c->SpeedHz = SpeedHz;

  if (I2c->TxBuf == NULL) {
    //
    // The APDMA addresses 33 bits; below 4 GiB is good enough and keeps the
    // high address registers out of the picture. Pages are cache line aligned.
    //
    Memory = SIZE_4GB - 1;
    Status = gBS->AllocatePages (AllocateMaxAddress, EfiBootServicesData, I2C_DMA_BUF_PAGES, &Memory);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    I2c->TxBuf  = (UINT8 *)(UINTN)Memory;
    I2c->TxPhys = (EFI_PHYSICAL_ADDRESS)(UINTN)I2c->TxBuf;

    Memory = SIZE_4GB - 1;
    Status = gBS->AllocatePages (AllocateMaxAddress, EfiBootServicesData, I2C_DMA_BUF_PAGES, &Memory);
    if (EFI_ERROR (Status)) {
      FreePages (I2c->TxBuf, I2C_DMA_BUF_PAGES);
      I2c->TxBuf  = NULL;
      I2c->TxPhys = 0;
      return Status;
    }

    I2c->RxBuf  = (UINT8 *)(UINTN)Memory;
    I2c->RxPhys = (EFI_PHYSICAL_ADDRESS)(UINTN)I2c->RxBuf;
  }

  I2cInitHw (I2c);

  DEBUG ((
    DEBUG_INFO,
    "Mt7988I2c0x%x: ready, %d Hz (source %d Hz), APDMA 0x%x\n",
    I2c->Base,
    I2c->SpeedHz,
    I2c->ClockHz,
    I2c->DmaBase
    ));

  return EFI_SUCCESS;
}

/**
  One polled transaction with a 7-bit slave address.

  WriteSize > 0, ReadSize == 0   write
  WriteSize == 0, ReadSize > 0   read from the current word address
  both > 0                       write, repeated START, read (no STOP between)
  both == 0                      address only: checks whether the slave is there

  @param[in]  I2c        prepared controller
  @param[in]  Address7   7-bit slave address
  @param[in]  WriteData  bytes to write, optional
  @param[in]  WriteSize  number of bytes to write, at most MT7988_I2C_MAX_TRANSFER
  @param[out] ReadData   where to put the bytes read, optional
  @param[in]  ReadSize   number of bytes to read, at most MT7988_I2C_MAX_TRANSFER
  @param[in]  Quiet      a missing acknowledge is not reported, and does not
                         reset the controller (the caller polls for it)

  @retval EFI_SUCCESS            done
  @retval EFI_INVALID_PARAMETER  bad arguments
  @retval EFI_NO_RESPONSE        the slave did not acknowledge
  @retval EFI_TIMEOUT            the controller did not finish (bus stuck)
**/
STATIC
EFI_STATUS
I2cTransfer (
  IN OUT MT7988_I2C_CONTROLLER  *I2c,
  IN     UINTN                  Address7,
  IN CONST UINT8                *WriteData   OPTIONAL,
  IN     UINTN                  WriteSize,
  OUT UINT8                     *ReadData    OPTIONAL,
  IN     UINTN                  ReadSize,
  IN     BOOLEAN                 Quiet
  )
{
  UINTN      Control;
  UINTN      AddrReg;
  UINTN      Flags;
  UINTN      StartReg;
  UINTN      Elapsed;
  UINT32     IntrStat;
  EFI_STATUS Status;
  BOOLEAN    IsRead;
  BOOLEAN    IsWriteRead;

  if ((I2c == NULL) || (I2c->TxBuf == NULL) || (I2c->RxBuf == NULL) ||
      (Address7 > 0x7F) ||
      (WriteSize > MT7988_I2C_MAX_TRANSFER) || (ReadSize > MT7988_I2C_MAX_TRANSFER) ||
      ((WriteSize != 0) && (WriteData == NULL)) ||
      ((ReadSize != 0) && (ReadData == NULL)))
  {
    return EFI_INVALID_PARAMETER;
  }

  IsRead      = (WriteSize == 0) && (ReadSize != 0);
  IsWriteRead = (WriteSize != 0) && (ReadSize != 0);

  //
  // The buffers sit in cached memory: push the bytes to send out to DRAM and
  // drop stale lines over the receive buffer before the DMA writes there.
  // The lengths are rounded up to the cache line; the buffers are whole pages.
  //
  if (WriteSize != 0) {
    CopyMem (I2c->TxBuf, WriteData, WriteSize);
    WriteBackInvalidateDataCacheRange (I2c->TxBuf, ALIGN_VALUE (WriteSize, I2C_CACHE_LINE));
  }

  if (ReadSize != 0) {
    WriteBackInvalidateDataCacheRange (I2c->RxBuf, ALIGN_VALUE (ReadSize, I2C_CACHE_LINE));
  }

  Control = I2C_READ (I2c, I2C_REG_CONTROL) & ~(I2C_CONTROL_DIR_CHANGE | I2C_CONTROL_RS);
  if (IsWriteRead) {
    Control |= I2C_CONTROL_DIR_CHANGE | I2C_CONTROL_RS;
  }

  Control |= I2C_CONTROL_DMA_EN;
  I2C_WRITE (I2c, I2C_REG_CONTROL, Control);
  I2C_WRITE (
    I2c,
    I2C_REG_EXT_CONF,
    (I2c->SpeedHz > 100000) ? I2C_FS_START_CON : I2C_ST_START_CON
    );

  AddrReg = Address7 << 1;
  if (IsRead) {
    AddrReg |= 1;
  } else if (WriteSize == 0) {
    AddrReg |= I2C_TRANS_ADDR_ONLY;
  }

  I2C_WRITE (I2c, I2C_REG_SLAVE_ADDR, AddrReg);

  //
  // Clear the statuses and arm them. RS_TRANSFER only exists for a lone
  // message: a write-read pair runs as one combined transaction instead.
  //
  Flags = I2C_HS_NACKERR | I2C_ACKERR | I2C_ARB_LOST | I2C_TRANSAC_COMP |
          ((IsWriteRead ? 0 : I2C_RS_TRANSFER));
  I2C_WRITE (I2c, I2C_REG_INTR_STAT, Flags);
  I2C_WRITE (I2c, I2C_REG_FIFO_ADDR_CLR, I2C_FIFO_ADDR_CLR);
  I2C_WRITE (I2c, I2C_REG_INTR_MASK, Flags);

  if (IsWriteRead) {
    I2C_WRITE (I2c, I2C_REG_TRANSFER_LEN, WriteSize);
    I2C_WRITE (I2c, I2C_REG_TRANSFER_LEN_AUX, ReadSize);
    I2C_WRITE (I2c, I2C_REG_TRANSAC_LEN, I2C_WRRD_TRANAC_VALUE);
  } else {
    I2C_WRITE (I2c, I2C_REG_TRANSFER_LEN, IsRead ? ReadSize : WriteSize);
    I2C_WRITE (I2c, I2C_REG_TRANSAC_LEN, 1);
  }

  DMA_WRITE (I2c, I2C_DMA_INT_FLAG, 0);
  DMA_WRITE (I2c, I2C_DMA_CON, IsRead ? I2C_DMA_CON_RX : I2C_DMA_CON_TX);
  if (!IsRead) {
    DMA_WRITE (I2c, I2C_DMA_TX_MEM_ADDR, (UINT32)I2c->TxPhys);
    DMA_WRITE (I2c, I2C_DMA_TX_LEN, WriteSize);
  }

  if (ReadSize != 0) {
    DMA_WRITE (I2c, I2C_DMA_RX_MEM_ADDR, (UINT32)I2c->RxPhys);
    DMA_WRITE (I2c, I2C_DMA_RX_LEN, ReadSize);
  }

  DMA_WRITE (I2c, I2C_DMA_EN, I2C_DMA_START_EN);

  StartReg = I2C_TRANSAC_START;
  if (!IsWriteRead) {
    StartReg |= I2C_RS_MUL_TRIG;
  }

  I2C_WRITE (I2c, I2C_REG_START, StartReg);

  //
  // Wait for the transaction to complete, STOP included.
  //
  IntrStat = 0;
  for (Elapsed = 0; Elapsed < I2C_TIMEOUT_US; Elapsed += I2C_POLL_US) {
    IntrStat = I2C_READ (I2c, I2C_REG_INTR_STAT);
    if ((IntrStat & I2C_TRANSAC_COMP) != 0) {
      break;
    }

    MicroSecondDelay (I2C_POLL_US);
  }

  I2C_WRITE (I2c, I2C_REG_INTR_MASK, ~Flags);

  if ((IntrStat & I2C_TRANSAC_COMP) == 0) {
    Status = EFI_TIMEOUT;
  } else if ((IntrStat & (I2C_HS_NACKERR | I2C_ACKERR)) != 0) {
    Status = EFI_NO_RESPONSE;
  } else {
    Status = EFI_SUCCESS;
  }

  if (Quiet && (Status == EFI_NO_RESPONSE)) {
    //
    // The caller asked whether the slave is there: "no" is an answer, not an
    // error (an EEPROM acknowledges nothing while it writes). Nothing to
    // log, and the next transfer programs the controller from scratch.
    //
    return Status;
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_WARN,
      "Mt7988I2c0x%x: %r, slave 0x%02x, INTR_STAT 0x%08x\n",
      I2c->Base,
      Status,
      Address7,
      IntrStat
      ));

    //
    // The controller may be mid-transaction on a stuck bus: start over.
    //
    I2cInitHw (I2c);
    return Status;
  }

  if (ReadSize != 0) {
    InvalidateDataCacheRange (I2c->RxBuf, ALIGN_VALUE (ReadSize, I2C_CACHE_LINE));
    CopyMem (ReadData, I2c->RxBuf, ReadSize);
  }

  return EFI_SUCCESS;
}

/**
  See Mt7988I2cLib.h.
**/
EFI_STATUS
Mt7988I2cXfer (
  IN OUT MT7988_I2C_CONTROLLER  *I2c,
  IN     UINTN                  Address7,
  IN CONST UINT8                *WriteData   OPTIONAL,
  IN     UINTN                  WriteSize,
  OUT UINT8                     *ReadData    OPTIONAL,
  IN     UINTN                  ReadSize
  )
{
  return I2cTransfer (I2c, Address7, WriteData, WriteSize, ReadData, ReadSize, FALSE);
}

/**
  See Mt7988I2cLib.h.
**/
EFI_STATUS
Mt7988I2cProbe (
  IN OUT MT7988_I2C_CONTROLLER  *I2c,
  IN     UINTN                  Address7
  )
{
  return I2cTransfer (I2c, Address7, NULL, 0, NULL, 0, TRUE);
}
