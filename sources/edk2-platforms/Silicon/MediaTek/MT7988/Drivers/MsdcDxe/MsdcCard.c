/** @file
  SD card identification and bus mode selection for the MSDC controller.

  The command sequence follows TF-A drivers/mmc/mmc.c (SD path), the code
  BL2 runs on this controller at every boot. What differs:
   * every loop is bounded (no card in UEFI must not hang the driver);
   * CSD and SCR are decoded per the SD Physical Layer Simplified
     Specification. TF-A copies the response words into a bitfield struct in
     the wrong order and tests the 4 bit capability at a bit of the
     SD_SECURITY field. It gets away with it because BL2 never needs the
     capacity and most cards have that bit set anyway.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include "MsdcDxe.h"

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>

#define SEND_OP_COND_MAX_RETRIES     100
#define CARD_STATE_MAX_RETRIES       100

#define CARD_CMD_TIMEOUT_US          1000000    // 1 s per initialization command

#define OCR_POWERUP                  BIT31
#define OCR_HCS                      BIT30
#define OCR_3_3_3_4                  BIT21
#define OCR_3_2_3_3                  BIT20

#define CMD8_CHECK_PATTERN           0xAA
#define CMD8_VOLTAGE_27_36           BIT8

//
// The SCR arrives as two words. The card sends the register MSB first and
// the controller puts the first byte into the least significant byte of a
// word, so SCR[63:32] is the first word. SD_BUS_WIDTHS is SCR[11:10] and
// lives in the byte that carries SCR[15:8], i.e. in bits [23:16] of the
// second word. SCR[10] means "4 bit bus supported".
//
#define SCR_BUS_WIDTH_4_BIT          18

#define RCA_SHIFT                    16

#define R1_READY_FOR_DATA            BIT8
#define R1_SWITCH_ERROR              BIT7
#define R1_CURRENT_STATE(Resp)       (((Resp) >> 9) & 0xF)
#define CARD_STATE_TRAN              4
#define CARD_STATE_PRG               7

typedef struct {
  UINT32  Index;
  UINT32  Arg;
  UINT32  CommandType;    // EFI_SD_MMC_COMMAND_TYPE
  UINT32  ResponseType;   // EFI_SD_MMC_RESPONSE_TYPE, ignored for broadcast commands
} SD_CMD;

STATIC CONST SD_CMD  mCmdGoIdle      = { 0, 0, SdMmcCommandTypeBc,  SdMmcResponseTypeR1  };
STATIC CONST SD_CMD  mCmdSendIfCond  = { 8, 0, SdMmcCommandTypeBcr, SdMmcResponseTypeR7  };
STATIC CONST SD_CMD  mCmdAppCmd      = { 55, 0, SdMmcCommandTypeAc, SdMmcResponseTypeR5  };
STATIC CONST SD_CMD  mCmdAppOpCond   = { 41, 0, SdMmcCommandTypeBcr, SdMmcResponseTypeR3 };
STATIC CONST SD_CMD  mCmdAllSendCid  = { 2, 0, SdMmcCommandTypeBcr, SdMmcResponseTypeR2  };
STATIC CONST SD_CMD  mCmdSetRca      = { 3, 0, SdMmcCommandTypeBcr, SdMmcResponseTypeR6  };
STATIC CONST SD_CMD  mCmdSendCsd     = { 9, 0, SdMmcCommandTypeAc, SdMmcResponseTypeR2  };
STATIC CONST SD_CMD  mCmdSelect      = { 7, 0, SdMmcCommandTypeAc, SdMmcResponseTypeR1  };
STATIC CONST SD_CMD  mCmdSendStatus  = { 13, 0, SdMmcCommandTypeAc, SdMmcResponseTypeR1 };
STATIC CONST SD_CMD  mCmdAppSendScr  = { 51, 0, SdMmcCommandTypeAdtc, SdMmcResponseTypeR1 };
STATIC CONST SD_CMD  mCmdAppSetWidth = { 6, 0, SdMmcCommandTypeAc, SdMmcResponseTypeR1  };

/**
  Send a command of the initialization sequence, optionally with data.
**/
STATIC
EFI_STATUS
SdSend (
  IN OUT MSDC_HOST                *Host,
  IN CONST SD_CMD                 *Cmd,
  IN UINT32                       Arg,
  OUT EFI_SD_MMC_STATUS_BLOCK     *Status OPTIONAL,
  IN OUT VOID                     *Data    OPTIONAL,
  IN UINT32                       Length,
  IN BOOLEAN                      Write
  )
{
  EFI_SD_MMC_COMMAND_BLOCK  CmdBlk;
  EFI_SD_MMC_STATUS_BLOCK   LocalStatus;
  EFI_STATUS                StatusEfi;

  ZeroMem (&CmdBlk, sizeof (CmdBlk));
  CmdBlk.CommandIndex    = Cmd->Index;
  CmdBlk.CommandArgument = Arg;
  CmdBlk.CommandType     = Cmd->CommandType;
  CmdBlk.ResponseType    = Cmd->ResponseType;

  StatusEfi = MsdcStartCommand (
                Host,
                &CmdBlk,
                (Status != NULL) ? Status : &LocalStatus,
                Data,
                Length,
                Write,
                CARD_CMD_TIMEOUT_US
                );

  if (EFI_ERROR (StatusEfi)) {
    DEBUG ((DEBUG_ERROR, "MSDC: CMD%u failed with %r\n", Cmd->Index, StatusEfi));
  }

  return StatusEfi;
}

/**
  Send an application specific command (CMD55 followed by the ACMD).
**/
STATIC
EFI_STATUS
SdSendApp (
  IN OUT MSDC_HOST             *Host,
  IN UINT32                    Rca,
  IN CONST SD_CMD              *Cmd,
  IN UINT32                    Arg,
  OUT EFI_SD_MMC_STATUS_BLOCK  *Status OPTIONAL,
  IN OUT VOID                  *Data    OPTIONAL,
  IN UINT32                    Length
  )
{
  EFI_STATUS  StatusEfi;

  StatusEfi = SdSend (Host, &mCmdAppCmd, Rca << RCA_SHIFT, NULL, NULL, 0, FALSE);
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  return SdSend (Host, Cmd, Arg, Status, Data, Length, FALSE);
}

/**
  Read the card state with CMD13. Retries while the card is busy with an
  internal operation (not ready for data).
**/
STATIC
EFI_STATUS
SdGetState (
  IN OUT MSDC_HOST  *Host,
  IN UINT32         Rca,
  OUT UINT32        *State
  )
{
  EFI_SD_MMC_STATUS_BLOCK  Status;
  EFI_STATUS               StatusEfi;
  UINTN                    Retries;

  for (Retries = 0; Retries < CARD_STATE_MAX_RETRIES; Retries++) {
    StatusEfi = SdSend (Host, &mCmdSendStatus, Rca << RCA_SHIFT, &Status, NULL, 0, FALSE);
    if (EFI_ERROR (StatusEfi)) {
      return StatusEfi;
    }

    if ((Status.Resp0 & R1_SWITCH_ERROR) != 0) {
      return EFI_DEVICE_ERROR;
    }

    if ((Status.Resp0 & R1_READY_FOR_DATA) == 0) {
      MicroSecondDelay (1000);
      continue;
    }

    *State = R1_CURRENT_STATE (Status.Resp0);
    return EFI_SUCCESS;
  }

  return EFI_TIMEOUT;
}

/**
  Wait until the card is in the given state.
**/
STATIC
EFI_STATUS
SdWaitState (
  IN OUT MSDC_HOST  *Host,
  IN UINT32         Rca,
  IN UINT32         State
  )
{
  EFI_STATUS  StatusEfi;
  UINT32      Current;
  UINTN       Retries;

  for (Retries = 0; Retries < CARD_STATE_MAX_RETRIES; Retries++) {
    StatusEfi = SdGetState (Host, Rca, &Current);
    if (EFI_ERROR (StatusEfi)) {
      return StatusEfi;
    }

    if (Current == State) {
      return EFI_SUCCESS;
    }
  }

  return EFI_TIMEOUT;
}

/**
  Fill in block size and capacity from the CSD.

  Card->Csd[0..3] hold the register as CSD[127:96], [95:64], [63:32], [31:0],
  each word with its most significant bit at the top.
**/
STATIC
VOID
DecodeCsd (
  IN OUT MSDC_CARD  *Card
  )
{
  CONST UINT32  *Csd    = Card->Csd;
  UINT32        Csize;
  UINT32        Mult;
  UINT32        BlLen;

  switch ((Csd[0] >> 29) & 0x3) {
    case 1:                                   // SDHC / SDXC (CSD version 2.0)
      Card->BlockSize = 512;
      Csize            = ((Csd[1] & 0x3F) << 16) | (Csd[2] >> 16);
      Card->DeviceSize = MultU64x32 (Csize + 1, 512 * 1024);
      break;

    case 0:                                   // SDSC (CSD version 1.0)
      BlLen            = (Csd[1] >> 16) & 0xF;
      Csize            = (((Csd[2] >> 30) & 0x3) << 10) | (Csd[1] & 0x3FF);
      Mult             = (Csd[2] >> 15) & 0x7;
      Card->BlockSize  = BlLen < 15 ? (UINT32)(1U << BlLen) : 512;
      Card->DeviceSize = MultU64x32 (Csize + 1, (UINT32)(1U << (Mult + 2)) * Card->BlockSize);
      break;

    default:
      Card->BlockSize = 512;
      break;
  }
}

/**
  Identify the SD card in the slot and bring it into 4 bit, 25 MHz mode.

  On return the card is selected and in the transfer state. Upper layers
  (SdDxe) continue with CMD7/CMD3 of their own.

  @retval EFI_SUCCESS       Card is ready for block I/O
  @retval EFI_NO_MEDIA      No card, or it does not answer
  @retval Others            Card answered with errors
**/
EFI_STATUS
MsdcCardInit (
  IN OUT MSDC_HOST   *Host,
  OUT MSDC_CARD      *Card
  )
{
  EFI_SD_MMC_STATUS_BLOCK  Status;
  EFI_STATUS               StatusEfi;
  UINT32                   Scr[2];
  UINT32                   Arg;
  UINT32                   BusWidth;
  UINT32                   OcrVoltage = OCR_3_2_3_3 | OCR_3_3_3_4;
  UINTN                    Retries;

  ZeroMem (Card, sizeof (*Card));

  MsdcInitHw (Host);

  //
  // CMD0: reset the card to idle. It also drops the bus width back to 1 bit,
  // whatever BL2 left it at.
  //
  StatusEfi = SdSend (Host, &mCmdGoIdle, 0, NULL, NULL, 0, FALSE);
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  MicroSecondDelay (2000);

  //
  // CMD8: interface condition. A card that does not answer is not there,
  // or is older than version 2 and is not worth supporting.
  //
  StatusEfi = SdSend (Host, &mCmdSendIfCond, CMD8_VOLTAGE_27_36 | CMD8_CHECK_PATTERN, &Status, NULL, 0, FALSE);
  if (EFI_ERROR (StatusEfi) || ((Status.Resp0 & 0xFF) != CMD8_CHECK_PATTERN)) {
    DEBUG ((DEBUG_INFO, "MSDC: no SD card in the slot (CMD8 %r, resp 0x%08x)\n", StatusEfi, Status.Resp0));
    return EFI_NO_MEDIA;
  }

  //
  // ACMD41: wait for the card to finish its power up
  //
  Arg = OCR_HCS | OcrVoltage;
  for (Retries = 0; Retries < SEND_OP_COND_MAX_RETRIES; Retries++) {
    StatusEfi = SdSendApp (Host, 0, &mCmdAppOpCond, Arg, &Status, NULL, 0);
    if (EFI_ERROR (StatusEfi)) {
      return StatusEfi;
    }

    if ((Status.Resp0 & OCR_POWERUP) != 0) {
      Card->Ocr            = Status.Resp0;
      Card->HighCapacity   = ((Status.Resp0 & OCR_HCS) != 0);
      break;
    }

    MicroSecondDelay (10000);
  }

  if (Retries == SEND_OP_COND_MAX_RETRIES) {
    DEBUG ((DEBUG_ERROR, "MSDC: card does not power up (ACMD41)\n"));
    return EFI_DEVICE_ERROR;
  }

  //
  // CMD2 / CMD3: identification and relative address
  //
  StatusEfi = SdSend (Host, &mCmdAllSendCid, 0, &Status, NULL, 0, FALSE);
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  Card->Cid[0] = Status.Resp0;
  Card->Cid[1] = Status.Resp1;
  Card->Cid[2] = Status.Resp2;
  Card->Cid[3] = Status.Resp3;

  StatusEfi = SdSend (Host, &mCmdSetRca, 0, &Status, NULL, 0, FALSE);
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  Card->Rca = (Status.Resp0 >> RCA_SHIFT) & 0xFFFF;

  StatusEfi = SdSend (Host, &mCmdSendCsd, Card->Rca << RCA_SHIFT, &Status, NULL, 0, FALSE);
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  Card->Csd[0] = Status.Resp0;
  Card->Csd[1] = Status.Resp1;
  Card->Csd[2] = Status.Resp2;
  Card->Csd[3] = Status.Resp3;
  DecodeCsd (Card);

  //
  // CMD7: select the card
  //
  StatusEfi = SdSend (Host, &mCmdSelect, Card->Rca << RCA_SHIFT, &Status, NULL, 0, FALSE);
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  StatusEfi = SdWaitState (Host, Card->Rca, CARD_STATE_TRAN);
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  //
  // ACMD51: read the SCR to learn whether 4 bit mode is supported
  //
  StatusEfi = SdSendApp (Host, Card->Rca, &mCmdAppSendScr, Card->Rca << RCA_SHIFT, &Status, Scr, sizeof (Scr));
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  BusWidth = ((Scr[1] >> SCR_BUS_WIDTH_4_BIT) & 0x1) != 0 ? 4 : 1;
  if (BusWidth == 1) {
    DEBUG ((DEBUG_WARN, "MSDC: card does not support 4 bit mode, staying at 1 bit\n"));
  }

  //
  // ACMD6: switch the card to the widest bus it supports
  //
  StatusEfi = SdSendApp (Host, Card->Rca, &mCmdAppSetWidth, (BusWidth == 4) ? 2 : 0, &Status, NULL, 0);
  if (EFI_ERROR (StatusEfi)) {
    return StatusEfi;
  }

  for (Retries = 0; Retries < CARD_STATE_MAX_RETRIES; Retries++) {
    UINT32  State;

    StatusEfi = SdGetState (Host, Card->Rca, &State);
    if (EFI_ERROR (StatusEfi)) {
      return StatusEfi;
    }

    if (State != CARD_STATE_PRG) {
      break;
    }
  }

  //
  // Now the controller follows: bus width, then the working clock
  //
  MsdcSetBusWidth (Host, BusWidth);
  MsdcSetMclk (Host, MSDC_DEFAULT_CLK_FREQ);

  DEBUG ((
    DEBUG_INFO,
    "MSDC: SD%s card, RCA %u, %u bit, %u MiB\n",
    Card->HighCapacity ? "HC/XC" : "SC",
    Card->Rca,
    BusWidth,
    (UINTN)DivU64x32 (Card->DeviceSize, 1024 * 1024)
    ));

  return EFI_SUCCESS;
}
