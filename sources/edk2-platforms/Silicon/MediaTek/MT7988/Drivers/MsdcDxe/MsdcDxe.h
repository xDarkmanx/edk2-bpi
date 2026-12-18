/** @file
  MSDC (MediaTek SD/MMC controller) host driver for MT7988A.

  Header with register definitions, ported from the ARM Trusted Firmware:
  plat/mediatek/apsoc_common/drivers/mmc/mtk-sd.c
  Copyright (c) 2019, MediaTek Inc. All rights reserved. (BSD-3-Clause)

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MSDC_DXE_H_
#define MSDC_DXE_H_

#include <Uefi.h>
#include <Library/IoLib.h>
#include <Protocol/SdMmcPassThru.h>

typedef volatile UINT32  MSDC_REG;

//
// MSDC register block. Offsets are implied by the struct layout; every
// register is 32 bit wide.
//
typedef struct {
  MSDC_REG  MsdcCfg;          // 0x000
  MSDC_REG  MsdcIocon;        // 0x004
  MSDC_REG  MsdcPs;           // 0x008
  MSDC_REG  MsdcInt;          // 0x00C
  MSDC_REG  MsdcInten;        // 0x010
  MSDC_REG  MsdcFifocs;       // 0x014
  MSDC_REG  MsdcTxdata;       // 0x018
  MSDC_REG  MsdcRxdata;       // 0x01C
  MSDC_REG  Reserved0[4];     // 0x020..0x02C
  MSDC_REG  SdcCfg;           // 0x030
  MSDC_REG  SdcCmd;           // 0x034
  MSDC_REG  SdcArg;           // 0x038
  MSDC_REG  SdcSts;           // 0x03C
  MSDC_REG  SdcResp[4];       // 0x040..0x04C
  MSDC_REG  SdcBlkNum;        // 0x050
  MSDC_REG  SdcVolChg;        // 0x054
  MSDC_REG  SdcCsts;          // 0x058
  MSDC_REG  SdcCstsEn;        // 0x05C
  MSDC_REG  SdcDatcrcSts;     // 0x060
  MSDC_REG  SdcAdvCfg0;       // 0x064
  MSDC_REG  Reserved1[2];     // 0x068..0x06C
  MSDC_REG  EmmcCfg0;         // 0x070
  MSDC_REG  EmmcCfg1;         // 0x074
  MSDC_REG  EmmcSts;          // 0x078
  MSDC_REG  EmmcIocon;        // 0x07C
  MSDC_REG  SdAcmdResp;       // 0x080
  MSDC_REG  SdAcmd19Trg;      // 0x084
  MSDC_REG  SdAcmd19Sts;      // 0x088
  MSDC_REG  DmaSaHigh4bit;    // 0x08C
  MSDC_REG  DmaSa;            // 0x090
  MSDC_REG  DmaCa;            // 0x094
  MSDC_REG  DmaCtrl;          // 0x098
  MSDC_REG  DmaCfg;           // 0x09C
  MSDC_REG  SwDbgSel;         // 0x0A0
  MSDC_REG  SwDbgOut;         // 0x0A4
  MSDC_REG  DmaLength;        // 0x0A8
  MSDC_REG  Reserved2;        // 0x0AC
  MSDC_REG  PatchBit0;        // 0x0B0
  MSDC_REG  PatchBit1;        // 0x0B4
  MSDC_REG  PatchBit2;        // 0x0B8
  MSDC_REG  Reserved3;        // 0x0BC
  MSDC_REG  Dat0TuneCrc;      // 0x0C0
  MSDC_REG  Dat1TuneCrc;      // 0x0C4
  MSDC_REG  Dat2TuneCrc;      // 0x0C8
  MSDC_REG  Dat3TuneCrc;      // 0x0CC
  MSDC_REG  CmdTuneCrc;       // 0x0D0
  MSDC_REG  SdioTuneWind;     // 0x0D4
  MSDC_REG  Reserved4[5];     // 0x0D8..0x0E8
  MSDC_REG  PadTune;          // 0x0EC
  MSDC_REG  PadTune0;         // 0x0F0
  MSDC_REG  PadTune1;         // 0x0F4
  MSDC_REG  DatRdDly[4];      // 0x0F8..0x104
  MSDC_REG  Reserved5[2];     // 0x108..0x10C
  MSDC_REG  HwDbgSel;         // 0x110
  MSDC_REG  MainVer;          // 0x114
  MSDC_REG  EcoVer;           // 0x118
  MSDC_REG  Reserved6[27];    // 0x11C..0x184
  MSDC_REG  PadDsTune;        // 0x188
  MSDC_REG  Reserved7[31];    // 0x18C..0x204
  MSDC_REG  Emmc50Cfg0;       // 0x208
  MSDC_REG  Reserved8[7];     // 0x20C..0x224
  MSDC_REG  SdcFifoCfg;       // 0x228
} MSDC_REGS;

//
// MSDC_TOP register block (pad delay / tuning control)
//
typedef struct {
  MSDC_REG  EmmcTopControl;   // 0x00
  MSDC_REG  EmmcTopCmd;       // 0x04
  MSDC_REG  Emmc50PadCtl0;    // 0x08
  MSDC_REG  Emmc50PadDsTune;  // 0x0C
} MSDC_TOP_REGS;

/* MSDC_CFG */
#define MSDC_CFG_HS400_CK_MODE_EXT     BIT22
#define MSDC_CFG_CKMOD_EXT_M           0x300000
#define MSDC_CFG_CKMOD_EXT_S           20
#define MSDC_CFG_CKDIV_EXT_M           0xfff00
#define MSDC_CFG_CKDIV_EXT_S           8
#define MSDC_CFG_HS400_CK_MODE         BIT18
#define MSDC_CFG_CKMOD_M               0x30000
#define MSDC_CFG_CKMOD_S               16
#define MSDC_CFG_CKDIV_M               0xff00
#define MSDC_CFG_CKDIV_S               8
#define MSDC_CFG_CKSTB                 BIT7
#define MSDC_CFG_PIO                   BIT3
#define MSDC_CFG_RST                   BIT2
#define MSDC_CFG_CKPDN                 BIT1
#define MSDC_CFG_MODE                  BIT0

/* MSDC_IOCON */
#define MSDC_IOCON_W_DSPL              BIT8
#define MSDC_IOCON_DSPL                BIT2
#define MSDC_IOCON_RSPL                BIT1

/* MSDC_PS */
#define MSDC_PS_DAT0                   BIT16
#define MSDC_PS_CDDBCE_M               0xf000
#define MSDC_PS_CDDBCE_S               12
#define MSDC_PS_CDSTS                  BIT1
#define MSDC_PS_CDEN                   BIT0

/* MSDC_INT */
#define MSDC_INT_ACMDRDY               BIT3
#define MSDC_INT_ACMDTMO               BIT4
#define MSDC_INT_ACMDCRCERR            BIT5
#define MSDC_INT_CMDRDY                BIT8
#define MSDC_INT_CMDTMO                BIT9
#define MSDC_INT_RSPCRCERR             BIT10
#define MSDC_INT_XFER_COMPL            BIT12
#define MSDC_INT_DATTMO                BIT14
#define MSDC_INT_DATCRCERR             BIT15

/* MSDC_FIFOCS */
#define MSDC_FIFOCS_CLR                BIT31
#define MSDC_FIFOCS_TXCNT_M            0xff0000
#define MSDC_FIFOCS_TXCNT_S            16
#define MSDC_FIFOCS_RXCNT_M            0xff
#define MSDC_FIFOCS_RXCNT_S            0

/* SDC_CFG */
#define SDC_CFG_DTOC_M                 0xff000000
#define SDC_CFG_DTOC_S                 24
#define SDC_CFG_SDIOIDE                BIT20
#define SDC_CFG_SDIO                   BIT19
#define SDC_CFG_BUSWIDTH_M             0x30000
#define SDC_CFG_BUSWIDTH_S             16

/* SDC_CMD */
#define SDC_CMD_BLK_LEN_M              0xfff0000
#define SDC_CMD_BLK_LEN_S              16
#define SDC_CMD_STOP                   BIT14
#define SDC_CMD_WR                     BIT13
#define SDC_CMD_DTYPE_M                0x1800
#define SDC_CMD_DTYPE_S                11
#define SDC_CMD_RSPTYP_M               0x380
#define SDC_CMD_RSPTYP_S               7
#define SDC_CMD_CMD_M                  0x3f
#define SDC_CMD_CMD_S                  0

/* SDC_STS */
#define SDC_STS_CMDBUSY                BIT1
#define SDC_STS_SDCBUSY                BIT0

/* SDC_ADV_CFG0 */
#define SDC_RX_ENHANCE_EN              BIT20

/* PATCH_BIT0 */
#define MSDC_INT_DAT_LATCH_CK_SEL_M    0x380
#define MSDC_INT_DAT_LATCH_CK_SEL_S    7

/* PATCH_BIT1 */
#define MSDC_PB1_STOP_DLY_M            0xf00
#define MSDC_PB1_STOP_DLY_S            8

/* PATCH_BIT2 */
#define MSDC_PB2_CRCSTSENSEL_M         0xe0000000
#define MSDC_PB2_CRCSTSENSEL_S         29
#define MSDC_PB2_CFGCRCSTS             BIT28
#define MSDC_PB2_RESPSTSENSEL_M        0x70000
#define MSDC_PB2_RESPSTSENSEL_S        16
#define MSDC_PB2_CFGRESP               BIT15
#define MSDC_PB2_RESPWAIT_M            0x0c
#define MSDC_PB2_RESPWAIT_S            2

/* PAD_TUNE */
#define MSDC_PAD_TUNE_CMDRRDLY_M       0x7c00000
#define MSDC_PAD_TUNE_CMDRRDLY_S       22
#define MSDC_PAD_TUNE_CMD_SEL          BIT21
#define MSDC_PAD_TUNE_CMDRDLY_M        0x1f0000
#define MSDC_PAD_TUNE_CMDRDLY_S        16
#define MSDC_PAD_TUNE_RXDLYSEL         BIT15
#define MSDC_PAD_TUNE_RD_SEL           BIT13
#define MSDC_PAD_TUNE_DATRRDLY_M       0x1f00
#define MSDC_PAD_TUNE_DATRRDLY_S       8
#define MSDC_PAD_TUNE_DATWRDLY_M       0x1f
#define MSDC_PAD_TUNE_DATWRDLY_S       0

/* EMMC50_CFG0 */
#define EMMC50_CFG_CFCSTS_SEL          BIT4

/* SDC_FIFO_CFG */
#define SDC_FIFO_CFG_WRVALIDSEL        BIT24
#define SDC_FIFO_CFG_RDVALIDSEL        BIT25

/* EMMC_TOP_CONTROL */
#define PAD_RXDLY_SEL                  BIT0
#define DELAY_EN                       BIT1
#define PAD_DAT_RD_RXSEL2_M            0x7c
#define PAD_DAT_RD_RXSEL2_S            2
#define PAD_DAT_RD_RXSEL_M             0xf80
#define PAD_DAT_RD_RXSEL_S             7
#define PAD_DAT_RD_RXDLY2_SEL          BIT12
#define PAD_DAT_RD_RXDLY_SEL           BIT13
#define DATA_K_VALUE_SEL               BIT14
#define SDC_RX_ENH_EN                  BIT15

/* EMMC_TOP_CMD */
#define PAD_CMD_RXDLY2_M               0x1f
#define PAD_CMD_RXDLY2_S               0
#define PAD_CMD_RXDLY_M                0x3e0
#define PAD_CMD_RXDLY_S                5
#define PAD_CMD_RD_RXDLY2_SEL          BIT10
#define PAD_CMD_RD_RXDLY_SEL           BIT11

/* SDC_CFG_BUSWIDTH */
#define MSDC_BUS_1BITS                 0x0
#define MSDC_BUS_4BITS                 0x1
#define MSDC_BUS_8BITS                 0x2

#define MSDC_FIFO_SIZE                 128

//
// Response types as encoded in SDC_CMD.RSPTYP
//
#define MSDC_RSP_NONE                  0x0
#define MSDC_RSP_48                    0x1
#define MSDC_RSP_136                   0x2
#define MSDC_RSP_48_NOCRC              0x3
#define MSDC_RSP_48_BUSY               0x7
#define MSDC_RSP_48_NOCRC_SDIO         0x4     // R4, SDIO only
#define MSDC_RSP_48_NOCRC_SDIO         0x4

//
// Bus clock during SD initialization should be low to make sure commands
// are stable. 25 MHz is what BL2 uses on this board; UHS modes need tuning
// and are not attempted.
//
#define MSDC_INIT_CLK_FREQ             400000
#define MSDC_DEFAULT_CLK_FREQ          25000000

#define CMD_INTS_MASK  \
  (MSDC_INT_CMDRDY | MSDC_INT_RSPCRCERR | MSDC_INT_CMDTMO)
#define DATA_INTS_MASK \
  (MSDC_INT_XFER_COMPL | MSDC_INT_DATTMO | MSDC_INT_DATCRCERR)

//
// Controller variant: MT7988A
//
typedef struct {
  UINT8   ClkDivBits;        // width of the clock divider field
  BOOLEAN PadTune0;          // tuning register is PAD_TUNE0
  BOOLEAN AsyncFifo;
  BOOLEAN AsyncFifoCrcsts;
  BOOLEAN DataTune;
  BOOLEAN BusyCheck;
  BOOLEAN StopClkFix;
  BOOLEAN EnhanceRx;
  BOOLEAN RSmpl;
  UINT32  LatchCk;
} MSDC_COMPAT;

typedef struct {
  MSDC_REGS          *Base;
  MSDC_TOP_REGS      *TopBase;
  const MSDC_COMPAT  *DevComp;

  UINT32             SrcClkFreq;     // source clock
  UINT32             Mclk;           // requested bus clock
  UINT32             Sclk;           // actual bus clock
  UINT32             TimeoutNs;      // operation timeout
  UINT32             TimeoutClks;

  UINT32             LastRespType;   // MSDC_RSP_* of the last command
  BOOLEAN            LastDataWrite;
} MSDC_HOST;

typedef struct {
  UINT32             Rca;
  UINT32             Ocr;
  UINT32             Csd[4];
  UINT32             Cid[4];
  BOOLEAN            HighCapacity;   // SDHC/SDXC: block addressed
  UINT32             BlockSize;
  UINT64             DeviceSize;     // bytes
  UINT32             MaxBusFreq;
  BOOLEAN             BusWidth4;      // card supports the 4 bit bus
} MSDC_CARD;

//
// MsdcHw.c: controller level
//
VOID
MsdcInitHw (
  IN OUT MSDC_HOST  *Host
  );

VOID
MsdcSetBusWidth (
  IN OUT MSDC_HOST  *Host,
  IN UINT32         Width
  );

VOID
MsdcSetMclk (
  IN OUT MSDC_HOST  *Host,
  IN UINT32         Hz
  );

EFI_STATUS
MsdcStartCommand (
  IN OUT MSDC_HOST                  *Host,
  IN EFI_SD_MMC_COMMAND_BLOCK       *SdMmcCmdBlk,
  OUT EFI_SD_MMC_STATUS_BLOCK       *SdMmcStatusBlk,
  IN OUT VOID                       *Buffer          OPTIONAL,
  IN UINT32                         Length,
  IN BOOLEAN                        Write,
  IN UINT64                         TimeoutUsec
  );

BOOLEAN
MsdcCardBusy (
  IN OUT MSDC_HOST  *Host
  );

//
// MsdcCard.c: SD card identification and mode selection
//
EFI_STATUS
MsdcCardInit (
  IN OUT MSDC_HOST   *Host,
  OUT MSDC_CARD      *Card
  );

#endif // MSDC_DXE_H_
