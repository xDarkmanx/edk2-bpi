/** @file
  MSDC (MediaTek SD/MMC controller) driver for MT7988A: controller level.

  Ported from the ARM Trusted Firmware:
  plat/mediatek/apsoc_common/drivers/mmc/mtk-sd.c
  Copyright (c) 2019, MediaTek Inc. All rights reserved.

  Differences from the original, all on purpose:
   * every wait is bounded by a timeout: in BL2 the card must be there, in
     UEFI it may be absent and the driver must fail instead of hanging;
   * a command with its data is one call (the ATF split it into
     prepare / send_cmd / read|write through file scope globals);
   * CMD3/CMD55 responses are requested from the controller (R6/R5 map to a
     48 bit response with CRC), as Linux mtk-sd does. ATF relied on the
     response register holding data after a "no response" command.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include "MsdcDxe.h"

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>

//
// CMD12 after an open ended multi block transfer, see MsdcStartCommand()
//
STATIC
EFI_STATUS
MsdcStopMultiBlock (
  IN OUT MSDC_HOST  *Host
  );

#define MSDC_RESET_TIMEOUT_US      1000000
#define MSDC_CMDBUSY_TIMEOUT_US       20000
#define MSDC_CMD_TIMEOUT_MIN_US     1000000
#define MSDC_DATA_TIMEOUT_MIN_US    1000000
#define MSDC_BUSY_TIMEOUT_MIN_US    1000000

//
// MT7988A instance of the controller (plat/mediatek/mt7988/bl2/bl2_dev_mmc.c)
//
STATIC CONST MSDC_COMPAT  mMt7988Compat = {
  .ClkDivBits     = 12,
  .PadTune0       = TRUE,
  .AsyncFifo      = TRUE,
  .DataTune       = TRUE,
  .BusyCheck      = TRUE,
  .StopClkFix     = TRUE,
};

#define MsdcRead(Reg)      MmioRead32 ((UINTN)(Reg))
#define MsdcWrite(Reg, V)  MmioWrite32 ((UINTN)(Reg), (V))

STATIC
VOID
MsdcRmw (
  IN volatile VOID  *Reg,
  IN UINT32         Clear,
  IN UINT32         Set
  )
{
  UINT32  Val;

  Val = MsdcRead (Reg);
  Val &= ~Clear;
  Val |= Set;
  MsdcWrite (Reg, Val);
}

STATIC
BOOLEAN
TimedOut (
  IN UINT64  Start,
  IN UINT64  TimeoutUsec
  )
{
  return GetTimeInNanoSecond (GetPerformanceCounter () - Start) >=
         MultU64x32 (TimeoutUsec, 1000);
}

STATIC
EFI_STATUS
WaitBitsSet (
  IN volatile VOID  *Reg,
  IN UINT32         Mask,
  IN UINT64         TimeoutUsec
  )
{
  UINT64  Start = GetPerformanceCounter ();

  while ((MsdcRead (Reg) & Mask) == 0) {
    if (TimedOut (Start, TimeoutUsec)) {
      return EFI_TIMEOUT;
    }
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
WaitBitsClear (
  IN volatile VOID  *Reg,
  IN UINT32         Mask,
  IN UINT64         TimeoutUsec
  )
{
  UINT64  Start = GetPerformanceCounter ();

  while ((MsdcRead (Reg) & Mask) != 0) {
    if (TimedOut (Start, TimeoutUsec)) {
      return EFI_TIMEOUT;
    }
  }

  return EFI_SUCCESS;
}

EFI_STATUS
MsdcResetHw (
  IN OUT MSDC_HOST  *Host
  )
{
  MsdcRmw (&Host->Base->MsdcCfg, 0, MSDC_CFG_RST);
  return WaitBitsClear (&Host->Base->MsdcCfg, MSDC_CFG_RST, MSDC_RESET_TIMEOUT_US);
}

STATIC
EFI_STATUS
MsdcFifoClr (
  IN OUT MSDC_HOST  *Host
  )
{
  MsdcRmw (&Host->Base->MsdcFifocs, 0, MSDC_FIFOCS_CLR);
  return WaitBitsClear (&Host->Base->MsdcFifocs, MSDC_FIFOCS_CLR, MSDC_RESET_TIMEOUT_US);
}

STATIC
UINT32
MsdcFifoRxBytes (
  IN OUT MSDC_HOST  *Host
  )
{
  return (MsdcRead (&Host->Base->MsdcFifocs) & MSDC_FIFOCS_RXCNT_M) >> MSDC_FIFOCS_RXCNT_S;
}

STATIC
UINT32
MsdcFifoTxBytes (
  IN OUT MSDC_HOST  *Host
  )
{
  return (MsdcRead (&Host->Base->MsdcFifocs) & MSDC_FIFOCS_TXCNT_M) >> MSDC_FIFOCS_TXCNT_S;
}

/**
  Encode an EFI_SD_MMC_RESPONSE_TYPE into SDC_CMD.RSPTYP.
**/
STATIC
UINT32
MsdcRawRespType (
  IN UINT32  ResponseType
  )
{
  switch (ResponseType) {
    case SdMmcResponseTypeR1:
      return MSDC_RSP_48;

    case SdMmcResponseTypeR1b:
      return MSDC_RSP_48_BUSY;

    case SdMmcResponseTypeR2:
      return MSDC_RSP_136;

    case SdMmcResponseTypeR3:
      return MSDC_RSP_48_NOCRC;

    case SdMmcResponseTypeR5:
    case SdMmcResponseTypeR6:
    case SdMmcResponseTypeR7:
      return MSDC_RSP_48;

    case SdMmcResponseTypeR5b:
      return MSDC_RSP_48_BUSY;

    case SdMmcResponseTypeR4:
      return MSDC_RSP_48_NOCRC_SDIO;

    default:
      return MSDC_RSP_NONE;
  }
}

/**
  Move one command's worth of data through the FIFO in 32 bit accesses only.

  TF-A and the kernel talk to these ports with 32 bit accesses; byte wide
  accesses are not known to work on this controller. Every SD transfer is a
  multiple of 4 bytes (block data, 64 byte switch status, 8 byte SCR), so
  no byte-wise tail handling is needed. The first byte off the wire ends up
  in the least significant byte of a word.
**/
STATIC
VOID
MsdcFifoMove (
  IN OUT MSDC_HOST  *Host,
  IN OUT VOID       *Buffer,
  IN UINT32         Size,
  IN BOOLEAN        Write
  )
{
  UINT32  *Words = Buffer;

  if ((Size & 3) != 0) {
    ASSERT ((Size & 3) == 0);
    Size &= ~3U;
  }

  while (Size >= 4) {
    if (Write) {
      MsdcWrite (&Host->Base->MsdcTxdata, *Words++);
    } else {
      *Words++ = MsdcRead (&Host->Base->MsdcRxdata);
    }

    Size -= 4;
  }
}

/**
  Move one command's worth of data through the FIFO in polled mode.
**/
STATIC
EFI_STATUS
MsdcTransferData (
  IN OUT MSDC_HOST  *Host,
  IN OUT VOID       *Buffer,
  IN UINT32         Size,
  IN BOOLEAN        Write,
  IN UINT64         TimeoutUsec
  )
{
  UINT32      *Words = Buffer;
  UINT32      Chunk;
  UINT32      Status;
  EFI_STATUS  StatusEfi = EFI_SUCCESS;
  UINT64      Start    = GetPerformanceCounter ();

  Host->LastDataWrite = Write;

  MsdcWrite (&Host->Base->MsdcInt, DATA_INTS_MASK);

  while (TRUE) {
    Status = MsdcRead (&Host->Base->MsdcInt);
    MsdcWrite (&Host->Base->MsdcInt, Status);
    Status &= DATA_INTS_MASK;

    if ((Status & MSDC_INT_DATCRCERR) != 0) {
      DEBUG ((DEBUG_ERROR, "MSDC: data CRC error\n"));
      StatusEfi = EFI_CRC_ERROR;
      break;
    }

    if ((Status & MSDC_INT_DATTMO) != 0) {
      DEBUG ((DEBUG_ERROR, "MSDC: data timeout\n"));
      StatusEfi = EFI_TIMEOUT;
      break;
    }

    Chunk = MIN (Size, (UINT32)MSDC_FIFO_SIZE) & ~3U;

    if (Write) {
      if (((Status & MSDC_INT_XFER_COMPL) != 0) || (Size == 0)) {
        if (Size != 0) {
          DEBUG ((DEBUG_ERROR, "MSDC: data is not fully written\n"));
          StatusEfi = EFI_DEVICE_ERROR;
        }

        break;
      }

      if ((MSDC_FIFO_SIZE - MsdcFifoTxBytes (Host)) >= Chunk) {
        MsdcFifoMove (Host, Words, Chunk, TRUE);
        Words += Chunk / 4;
        Size  -= Chunk;
      }
    } else {
      if (MsdcFifoRxBytes (Host) >= Chunk) {
        MsdcFifoMove (Host, Words, Chunk, FALSE);
        Words += Chunk / 4;
        Size  -= Chunk;
      }

      if (((Status & MSDC_INT_XFER_COMPL) != 0) || (Size == 0)) {
        if (Size != 0) {
          DEBUG ((DEBUG_ERROR, "MSDC: data is not fully read\n"));
          StatusEfi = EFI_DEVICE_ERROR;
        }

        break;
      }
    }

    if (TimedOut (Start, TimeoutUsec)) {
      DEBUG ((DEBUG_ERROR, "MSDC: data transfer stuck\n"));
      StatusEfi = EFI_TIMEOUT;
      break;
    }
  }

  if (EFI_ERROR (StatusEfi)) {
    MsdcResetHw (Host);
  }

  return StatusEfi;
}

/**
  TRUE while the card holds DAT0 low (busy).
**/
BOOLEAN
MsdcCardBusy (
  IN OUT MSDC_HOST  *Host
  )
{
  return (MsdcRead (&Host->Base->MsdcPs) & MSDC_PS_DAT0) == 0;
}

STATIC
EFI_STATUS
MsdcWaitCardReady (
  IN OUT MSDC_HOST  *Host,
  IN UINT64         TimeoutUsec
  )
{
  UINT64  Start = GetPerformanceCounter ();

  while (MsdcCardBusy (Host)) {
    if (TimedOut (Start, TimeoutUsec)) {
      DEBUG ((DEBUG_ERROR, "MSDC: card stuck busy\n"));
      MsdcResetHw (Host);
      return EFI_TIMEOUT;
    }
  }

  return EFI_SUCCESS;
}

/**
  Send one SD/MMC command, optionally followed by its data, in polled mode.

  @param[in]      Host           Controller state
  @param[in]      SdMmcCmdBlk    The command
  @param[out]     SdMmcStatusBlk Receives the response
  @param[in,out]  Buffer         Data buffer for commands with a data stage
  @param[in]      Length         Data length in bytes, 0 for none
  @param[in]      Write          TRUE for a write, FALSE for a read
  @param[in]      TimeoutUsec    Caller's timeout for the data stage

  @retval EFI_SUCCESS            The command (and its data) completed
  @retval EFI_TIMEOUT            Command or data timeout, or the card stayed busy
  @retval EFI_CRC_ERROR          CRC error in the response or the data
  @retval EFI_DEVICE_ERROR       Other controller error
**/
EFI_STATUS
MsdcStartCommand (
  IN OUT MSDC_HOST                  *Host,
  IN EFI_SD_MMC_COMMAND_BLOCK       *SdMmcCmdBlk,
  OUT EFI_SD_MMC_STATUS_BLOCK       *SdMmcStatusBlk,
  IN OUT VOID                       *Buffer          OPTIONAL,
  IN UINT32                         Length,
  IN BOOLEAN                        Write,
  IN UINT64                         TimeoutUsec
  )
{
  EFI_STATUS  StatusEfi;
  UINT32      RawCmd;
  UINT32      RawResp;
  UINT32      Status;
  UINT32      Blocks = 0;
  UINT32      Blksz  = 0;
  UINT32      Dtype  = 0;

  ZeroMem (SdMmcStatusBlk, sizeof (*SdMmcStatusBlk));

  //
  // The command line must be idle.
  //
  StatusEfi = WaitBitsClear (&Host->Base->SdcSts, SDC_STS_CMDBUSY, MSDC_CMDBUSY_TIMEOUT_US);
  if (EFI_ERROR (StatusEfi)) {
    DEBUG ((DEBUG_ERROR, "MSDC: CMD line busy detected\n"));
    MsdcResetHw (Host);
    return EFI_DEVICE_ERROR;
  }

  //
  // A write followed by a busy response leaves the card programming: wait
  // for DAT0 before disturbing it with the next command.
  //
  if ((Host->LastRespType == MSDC_RSP_48_BUSY) && Host->LastDataWrite) {
    StatusEfi = MsdcWaitCardReady (Host, MSDC_BUSY_TIMEOUT_MIN_US);
    if (EFI_ERROR (StatusEfi)) {
      return StatusEfi;
    }
  }

  MsdcFifoClr (Host);

  //
  // Broadcast commands have no response by definition (CMD0, CMD15).
  //
  if (SdMmcCmdBlk->CommandType == SdMmcCommandTypeBc) {
    RawResp = MSDC_RSP_NONE;
  } else {
    RawResp = MsdcRawRespType (SdMmcCmdBlk->ResponseType);
  }

  Host->LastRespType  = RawResp;
  Host->LastDataWrite = FALSE;

  if (Length > 0) {
    Blksz   = MIN (Length, 512);
    if ((Blksz == 0) || ((Length % Blksz) != 0)) {
      return EFI_INVALID_PARAMETER;
    }

    Blocks = Length / Blksz;
    Dtype  = (Blocks > 1) ? 2 : 1;
  }

  RawCmd = (((UINT32)SdMmcCmdBlk->CommandIndex << SDC_CMD_CMD_S) & SDC_CMD_CMD_M) |
           ((RawResp << SDC_CMD_RSPTYP_S) & SDC_CMD_RSPTYP_M) |
           ((Blksz << SDC_CMD_BLK_LEN_S) & SDC_CMD_BLK_LEN_M) |
           ((Dtype << SDC_CMD_DTYPE_S) & SDC_CMD_DTYPE_M);

  if (SdMmcCmdBlk->CommandIndex == 12) {
    RawCmd |= SDC_CMD_STOP;
  }

  if (Write) {
    RawCmd |= SDC_CMD_WR;
  }

  MsdcWrite (&Host->Base->MsdcInt, CMD_INTS_MASK);
  MsdcWrite (&Host->Base->SdcBlkNum, Blocks);
  MsdcWrite (&Host->Base->SdcArg, SdMmcCmdBlk->CommandArgument);
  MsdcWrite (&Host->Base->SdcCmd, RawCmd);

  StatusEfi = WaitBitsSet (&Host->Base->MsdcInt, CMD_INTS_MASK, MAX (TimeoutUsec, MSDC_CMD_TIMEOUT_MIN_US));
  Status    = MsdcRead (&Host->Base->MsdcInt);

  if (EFI_ERROR (StatusEfi)) {
    DEBUG ((DEBUG_ERROR, "MSDC: CMD%u no response\n", SdMmcCmdBlk->CommandIndex));
    MsdcResetHw (Host);
    return EFI_TIMEOUT;
  }

  //
  // Response: Resp0 holds bits [127:96] for a 136 bit response.
  //
  if (RawResp == MSDC_RSP_136) {
    SdMmcStatusBlk->Resp0 = MsdcRead (&Host->Base->SdcResp[3]);
    SdMmcStatusBlk->Resp1 = MsdcRead (&Host->Base->SdcResp[2]);
    SdMmcStatusBlk->Resp2 = MsdcRead (&Host->Base->SdcResp[1]);
    SdMmcStatusBlk->Resp3 = MsdcRead (&Host->Base->SdcResp[0]);
  } else if (RawResp != MSDC_RSP_NONE) {
    SdMmcStatusBlk->Resp0 = MsdcRead (&Host->Base->SdcResp[0]);
  }

  if ((Status & MSDC_INT_CMDRDY) == 0) {
    MsdcResetHw (Host);

    if ((Status & MSDC_INT_CMDTMO) != 0) {
      return EFI_TIMEOUT;
    }

    if ((Status & MSDC_INT_RSPCRCERR) != 0) {
      DEBUG ((DEBUG_ERROR, "MSDC: CMD%u response CRC error\n", SdMmcCmdBlk->CommandIndex));
      return EFI_CRC_ERROR;
    }

    DEBUG ((DEBUG_ERROR, "MSDC: CMD%u unexpected interrupt 0x%08x\n", SdMmcCmdBlk->CommandIndex, Status));
    return EFI_DEVICE_ERROR;
  }

  if (Length > 0) {
    StatusEfi = MsdcTransferData (Host, Buffer, Length, Write, MAX (TimeoutUsec, MSDC_DATA_TIMEOUT_MIN_US));
    if (EFI_ERROR (StatusEfi)) {
      return StatusEfi;
    }

    if ((SdMmcCmdBlk->CommandIndex == 18) || (SdMmcCmdBlk->CommandIndex == 25)) {
      StatusEfi = MsdcStopMultiBlock (Host);
      if (EFI_ERROR (StatusEfi)) {
        DEBUG ((DEBUG_ERROR, "MSDC: CMD12 after multi block transfer failed: %r\n", StatusEfi));
        return StatusEfi;
      }
    }
  }

  if (RawResp == MSDC_RSP_48_BUSY) {
    StatusEfi = MsdcWaitCardReady (Host, MAX (TimeoutUsec, MSDC_BUSY_TIMEOUT_MIN_US));
  }

  return StatusEfi;
}

/**
  Open ended multi block transfers need CMD12 to bring the card back to the
  transfer state. Upper layers (SdDxe) do not issue it, so it is sent here,
  exactly as TF-A does after CMD18/CMD25.
**/
STATIC
EFI_STATUS
MsdcStopMultiBlock (
  IN OUT MSDC_HOST  *Host
  )
{
  EFI_SD_MMC_COMMAND_BLOCK  Cmd;
  EFI_SD_MMC_STATUS_BLOCK   Status;

  ZeroMem (&Cmd, sizeof (Cmd));
  ZeroMem (&Status, sizeof (Status));

  Cmd.CommandIndex = 12;
  Cmd.CommandType  = SdMmcCommandTypeAc;
  Cmd.ResponseType = SdMmcResponseTypeR1b;

  return MsdcStartCommand (Host, &Cmd, &Status, NULL, 0, FALSE, MSDC_BUSY_TIMEOUT_MIN_US);
}

VOID
MsdcSetBusWidth (
  IN OUT MSDC_HOST  *Host,
  IN UINT32         Width
  )
{
  UINT32  Val;

  Val = MsdcRead (&Host->Base->SdcCfg) & ~SDC_CFG_BUSWIDTH_M;

  switch (Width) {
    case 4:
      Val |= MSDC_BUS_4BITS << SDC_CFG_BUSWIDTH_S;
      break;

    case 8:
      Val |= MSDC_BUS_8BITS << SDC_CFG_BUSWIDTH_S;
      break;

    default:
      Val |= MSDC_BUS_1BITS << SDC_CFG_BUSWIDTH_S;
      break;
  }

  MsdcWrite (&Host->Base->SdcCfg, Val);
}

STATIC
VOID
MsdcSetTimeout (
  IN OUT MSDC_HOST  *Host,
  IN UINT32         Ns,
  IN UINT32         Clks
  )
{
  UINT32  Timeout = 0;
  UINT32  ClkNs;
  UINT32  Mode = 0;

  Host->TimeoutNs   = Ns;
  Host->TimeoutClks = Clks;

  if (Host->Sclk != 0) {
    ClkNs   = 1000000000UL / Host->Sclk;
    Timeout = (Ns + ClkNs - 1) / ClkNs + Clks;

    // Unit is 1048576 sclk cycles
    Timeout = (Timeout + (1 << 20) - 1) >> 20;

    if (Host->DevComp->ClkDivBits == 8) {
      Mode = (MsdcRead (&Host->Base->MsdcCfg) & MSDC_CFG_CKMOD_M) >> MSDC_CFG_CKMOD_S;
    } else {
      Mode = (MsdcRead (&Host->Base->MsdcCfg) & MSDC_CFG_CKMOD_EXT_M) >> MSDC_CFG_CKMOD_EXT_S;
    }

    // DDR mode doubles the clk cycles for a data timeout
    Timeout = (Mode >= 2) ? Timeout * 2 : Timeout;
    Timeout = (Timeout > 1) ? Timeout - 1 : 0;
    Timeout = MIN (Timeout, 255);
  }

  MsdcRmw (&Host->Base->SdcCfg, SDC_CFG_DTOC_M, Timeout << SDC_CFG_DTOC_S);
}

/**
  Set the bus clock. The controller has an even divider: 0 means /2 and n
  means /4 * n.
**/
VOID
MsdcSetMclk (
  IN OUT MSDC_HOST  *Host,
  IN UINT32         Hz
  )
{
  UINT32  Mode;
  UINT32  Div;
  UINT32  Sclk;

  if (Hz == 0) {
    Host->Mclk = 0;
    MsdcRmw (&Host->Base->MsdcCfg, MSDC_CFG_CKPDN, 0);
    return;
  }

  if (Host->DevComp->ClkDivBits == 8) {
    MsdcRmw (&Host->Base->MsdcCfg, MSDC_CFG_HS400_CK_MODE, 0);
  } else {
    MsdcRmw (&Host->Base->MsdcCfg, MSDC_CFG_HS400_CK_MODE_EXT, 0);
  }

  if (Hz >= Host->SrcClkFreq) {
    Mode = 0x1;                   // no divisor
    Div  = 0;
    Sclk = Host->SrcClkFreq;
  } else {
    Mode = 0x0;                   // use divisor
    if (Hz >= (Host->SrcClkFreq >> 1)) {
      Div  = 0;                   // means div = 1/2
      Sclk = Host->SrcClkFreq >> 1;
    } else {
      Div  = (Host->SrcClkFreq + ((Hz << 2) - 1)) / (Hz << 2);
      Sclk = (Host->SrcClkFreq >> 2) / Div;
    }
  }

  MsdcRmw (&Host->Base->MsdcCfg, MSDC_CFG_CKPDN, 0);

  if (Host->DevComp->ClkDivBits == 8) {
    Div = MIN (Div, (UINT32)(MSDC_CFG_CKDIV_M >> MSDC_CFG_CKDIV_S));
    MsdcRmw (
      &Host->Base->MsdcCfg,
      MSDC_CFG_CKMOD_M | MSDC_CFG_CKDIV_M,
      (Mode << MSDC_CFG_CKMOD_S) | (Div << MSDC_CFG_CKDIV_S)
      );
  } else {
    Div = MIN (Div, (UINT32)(MSDC_CFG_CKDIV_EXT_M >> MSDC_CFG_CKDIV_EXT_S));
    MsdcRmw (
      &Host->Base->MsdcCfg,
      MSDC_CFG_CKMOD_EXT_M | MSDC_CFG_CKDIV_EXT_M,
      (Mode << MSDC_CFG_CKMOD_EXT_S) | (Div << MSDC_CFG_CKDIV_EXT_S)
      );
  }

  if (EFI_ERROR (WaitBitsSet (&Host->Base->MsdcCfg, MSDC_CFG_CKSTB, MSDC_RESET_TIMEOUT_US))) {
    DEBUG ((DEBUG_WARN, "MSDC: bus clock did not become stable\n"));
  }

  Host->Sclk = Sclk;
  Host->Mclk = Hz;

  // The timeout counter is driven by the bus clock
  MsdcSetTimeout (Host, Host->TimeoutNs, Host->TimeoutClks);

  DEBUG ((DEBUG_INFO, "MSDC: bus clock %u Hz\n", Sclk));
}

/**
  Bring the controller into a known state: SD/MMC mode, PIO, 400 kHz, 1 bit.
  The pinmux, I/O properties and clock gating of the pads are left as BL2
  set them up when it read this very card.
**/
VOID
MsdcInitHw (
  IN OUT MSDC_HOST  *Host
  )
{
  UINT32         Val;
  volatile VOID  *TuneReg = &Host->Base->PadTune;

  DEBUG ((
    DEBUG_INFO,
    "MSDC: controller version 0x%08x, eco %u\n",
    MsdcRead (&Host->Base->MainVer),
    MsdcRead (&Host->Base->EcoVer)
    ));

  Host->DevComp = &mMt7988Compat;
  if (Host->DevComp->PadTune0) {
    TuneReg = &Host->Base->PadTune0;
  }

  // SD/MMC mode, clock free running
  MsdcRmw (&Host->Base->MsdcCfg, 0, MSDC_CFG_MODE);

  // PIO mode
  MsdcRmw (&Host->Base->MsdcCfg, 0, MSDC_CFG_PIO);

  MsdcResetHw (Host);

  // Clear all pending interrupts
  Val = MsdcRead (&Host->Base->MsdcInt);
  MsdcWrite (&Host->Base->MsdcInt, Val);

  // The status bits are latched regardless; the GIC keeps this SPI masked,
  // so nothing reaches the CPU.
  MsdcWrite (&Host->Base->MsdcInten, DATA_INTS_MASK | CMD_INTS_MASK);

  MsdcWrite (TuneReg, 0);
  if (Host->TopBase != NULL) {
    MsdcWrite (&Host->TopBase->EmmcTopControl, 0);
    MsdcWrite (&Host->TopBase->EmmcTopCmd, 0);
  }

  MsdcWrite (&Host->Base->MsdcIocon, 0);
  MsdcRmw (&Host->Base->MsdcIocon, MSDC_IOCON_RSPL, Host->DevComp->RSmpl ? MSDC_IOCON_RSPL : 0);

  MsdcWrite (&Host->Base->PatchBit0, 0x403c0046);
  MsdcWrite (&Host->Base->PatchBit1, 0xffff4089);

  if (Host->DevComp->StopClkFix) {
    MsdcRmw (&Host->Base->SdcFifoCfg, SDC_FIFO_CFG_WRVALIDSEL | SDC_FIFO_CFG_RDVALIDSEL, 0);
    MsdcRmw (&Host->Base->PatchBit1, MSDC_PB1_STOP_DLY_M, 3 << MSDC_PB1_STOP_DLY_S);
  }

  if (Host->DevComp->BusyCheck) {
    MsdcRmw (&Host->Base->PatchBit1, (1 << 7), 0);
  }

  MsdcRmw (&Host->Base->Emmc50Cfg0, 0, EMMC50_CFG_CFCSTS_SEL);

  if (Host->DevComp->AsyncFifo) {
    MsdcRmw (&Host->Base->PatchBit2, MSDC_PB2_RESPWAIT_M, 3 << MSDC_PB2_RESPWAIT_S);

    if (Host->DevComp->EnhanceRx) {
      if (Host->TopBase != NULL) {
        MsdcRmw (&Host->TopBase->EmmcTopControl, 0, SDC_RX_ENH_EN);
      } else {
        MsdcRmw (&Host->Base->SdcAdvCfg0, 0, SDC_RX_ENHANCE_EN);
      }
    } else {
      MsdcRmw (&Host->Base->PatchBit2, MSDC_PB2_RESPSTSENSEL_M, 2 << MSDC_PB2_RESPSTSENSEL_S);
      MsdcRmw (&Host->Base->PatchBit2, MSDC_PB2_CRCSTSENSEL_M, 2 << MSDC_PB2_CRCSTSENSEL_S);
    }

    // Use the asynchronous FIFO to avoid tuning the internal delay
    MsdcRmw (&Host->Base->PatchBit2, MSDC_PB2_CFGRESP, 0);
    MsdcRmw (
      &Host->Base->PatchBit2,
      MSDC_PB2_CFGCRCSTS,
      Host->DevComp->AsyncFifoCrcsts ? MSDC_PB2_CFGCRCSTS : 0
      );
  }

  if (Host->DevComp->DataTune) {
    if (Host->TopBase != NULL) {
      MsdcRmw (&Host->TopBase->EmmcTopControl, DATA_K_VALUE_SEL, PAD_DAT_RD_RXDLY_SEL);
      MsdcRmw (&Host->TopBase->EmmcTopCmd, 0, PAD_CMD_RD_RXDLY_SEL);
    } else {
      MsdcRmw (TuneReg, 0, MSDC_PAD_TUNE_RD_SEL | MSDC_PAD_TUNE_CMD_SEL);
    }

    MsdcRmw (
      &Host->Base->PatchBit0,
      MSDC_INT_DAT_LATCH_CK_SEL_M,
      Host->DevComp->LatchCk << MSDC_INT_DAT_LATCH_CK_SEL_S
      );
  } else {
    // Clock tuning instead of pad tuning
    MsdcRmw (TuneReg, 0, MSDC_PAD_TUNE_RXDLYSEL);
  }

  // SDIO commands (CMD5) work, but SDIO interrupts are not forwarded
  MsdcRmw (&Host->Base->SdcCfg, SDC_CFG_SDIOIDE, SDC_CFG_SDIO);

  // Default data timeout
  MsdcRmw (&Host->Base->SdcCfg, SDC_CFG_DTOC_M, 3 << SDC_CFG_DTOC_S);

  Host->TimeoutNs   = 100000000;
  Host->TimeoutClks = 3 * 1048576;
  Host->Sclk        = 0;

  // Initial state: 1 bit bus, 400 kHz
  MsdcSetBusWidth (Host, 1);
  MsdcSetMclk (Host, MSDC_INIT_CLK_FREQ);
}
