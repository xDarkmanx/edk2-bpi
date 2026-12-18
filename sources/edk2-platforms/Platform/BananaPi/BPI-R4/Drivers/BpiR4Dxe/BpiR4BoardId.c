/** @file
  Board identity of the Banana Pi BPI-R4: the ID EEPROM with an ONIE TlvInfo table.

  Path to the EEPROM (the same in the vendor, the netrix U-Boot and the mainline
  device trees):

    I2C2 (0x11005000, pins 71/72, group "i2c2_1")
      -> PCA9545 at 0x70, reset = GPIO5 (active low)
           channel 0  PCF8563 RTC at 0x51, AT24C02 ID EEPROM at 0x57
           channel 1  SFP1 cage
           channel 2  SFP2 cage
           channel 3  EEPROMs of the WiFi modules (0x51, 0x52)

  The EEPROM is 256 bytes with a one byte word address and 8 byte pages.

  The EEPROM is read once, when the driver is dispatched. It is written by
  SetIdentity of the protocol (BoardIdSetIdentity below): the new image is assembled in
  memory with the layout rules of U-Boot's cmd/tlv_eeprom (the entries keep
  their order, a changed field is replaced where it was, a new one goes to
  the end, the CRC entry is always last), the first page is zeroed first (a
  power loss in the middle leaves an invalid table rather than an old one
  with mixed content), then the whole image is written and read back.
  A table whose layout is sound but whose CRC-32 is wrong is repaired when
  it is first read.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/Mt7988GpioLib.h>
#include <Library/Mt7988I2cLib.h>
#include <Library/TlvEepromLib.h>

#include "BpiR4BoardId.h"

#define BPI_R4_I2C_SCL_PIN          71
#define BPI_R4_I2C_SDA_PIN          72
#define BPI_R4_I2C_PIN_FUNCTION     1     // "i2c" in the pin table
#define BPI_R4_MUX_RESET_GPIO       5     // PCA9545 RESET_N, active low
#define BPI_R4_MUX_ADDRESS          0x70
#define BPI_R4_MUX_CHANNEL          0
#define BPI_R4_EEPROM_ADDRESS       0x57
#define BPI_R4_EEPROM_SIZE          256
#define BPI_R4_EEPROM_WORD_ADDR_LEN 1
#define BPI_R4_EEPROM_CHUNK         64
#define BPI_R4_EEPROM_PAGE          8
#define BPI_R4_EEPROM_POLL_STEP     500     // us; the probe is quiet, an EEPROM gives no acknowledge while it writes
#define BPI_R4_EEPROM_POLL_TIMEOUT  50000   // us; the write cycle of the 24C02 is 5 ms at most
#define BPI_R4_I2C_SPEED_HZ         100000

STATIC MT7988_I2C_CONTROLLER  mI2c;
STATIC UINT8                  mEeprom[BPI_R4_EEPROM_SIZE];   // what the EEPROM holds
STATIC UINT8                  mImage[BPI_R4_EEPROM_SIZE];    // the image being written
STATIC UINT8                  mZeroPage[BPI_R4_EEPROM_PAGE];
STATIC BOOLEAN                mI2cReady;
STATIC BOOLEAN                mLoaded;
STATIC BOOLEAN                mTableValid;
STATIC EFI_STATUS             mLoadStatus;
STATIC BPI_R4_BOARD_ID        mBoardId;
STATIC TLV_INFO_TABLE         mTable;
STATIC EFI_HANDLE             mProtocolHandle;

//
// The editable string fields, in the order of the form.
//
typedef struct {
  UINT8  Type;
  UINTN  IdentityOffset;
} IDENTITY_FIELD;

STATIC CONST IDENTITY_FIELD  mStringFields[] = {
  { TLV_CODE_PRODUCT_NAME,   OFFSET_OF (BPI_R4_BOARD_IDENTITY, ProductName)    },
  { TLV_CODE_PART_NUMBER,    OFFSET_OF (BPI_R4_BOARD_IDENTITY, PartNumber)     },
  { TLV_CODE_SERIAL_NUMBER,  OFFSET_OF (BPI_R4_BOARD_IDENTITY, SerialNumber)   },
  { TLV_CODE_MANUF_NAME,     OFFSET_OF (BPI_R4_BOARD_IDENTITY, Manufacturer)   },
  { TLV_CODE_VENDOR_NAME,    OFFSET_OF (BPI_R4_BOARD_IDENTITY, Vendor)         },
  { TLV_CODE_MANUF_COUNTRY,  OFFSET_OF (BPI_R4_BOARD_IDENTITY, CountryCode)    },
};

STATIC
EFI_STATUS
EFIAPI
BoardIdSetIdentity (
  IN CONST BPI_R4_BOARD_IDENTITY  *Identity
  );

STATIC EFI_BPI_R4_BOARD_ID_PROTOCOL  mProtocol = { &mBoardId, NULL, BoardIdSetIdentity };

/**
  16 bytes per line at DEBUG_VERBOSE: the raw image, to compare against
  i2cdump on a running Linux.
**/
STATIC
VOID
DebugHexDump (
  IN CONST CHAR8  *Title,
  IN CONST UINT8  *Data,
  IN UINTN        Size
  )
{
  DEBUG_CODE_BEGIN ();
  UINTN  Row;
  UINTN  Col;
  UINTN  Pos;
  CHAR8  Line[80];

  DEBUG ((DEBUG_VERBOSE, "%a (%d bytes)\n", Title, Size));

  for (Row = 0; Row < Size; Row += 16) {
    Pos = AsciiSPrint (Line, sizeof (Line), "%04x:", Row);

    for (Col = 0; Col < 16; Col++) {
      if (Row + Col < Size) {
        Pos += AsciiSPrint (Line + Pos, sizeof (Line) - Pos, " %02x", Data[Row + Col]);
      } else {
        Pos += AsciiSPrint (Line + Pos, sizeof (Line) - Pos, "   ");
      }
    }

    Pos += AsciiSPrint (Line + Pos, sizeof (Line) - Pos, "  ");

    for (Col = 0; (Col < 16) && (Row + Col < Size); Col++) {
      UINT8  Char = Data[Row + Col];

      Line[Pos++] = ((Char >= 0x20) && (Char <= 0x7E)) ? Char : '.';
    }

    Line[Pos] = '\0';
    DEBUG ((DEBUG_VERBOSE, "%a\n", Line));
  }

  DEBUG_CODE_END ();
}

/**
  Bring up the path to the EEPROM: pins, I2C2 controller, reset of the mux.
  Safe to call more than once.
**/
EFI_STATUS
BpiR4BoardIdInit (
  VOID
  )
{
  EFI_STATUS  Status;

  if (mI2cReady) {
    return EFI_SUCCESS;
  }

  Mt7988GpioSetMode (BPI_R4_I2C_SCL_PIN, BPI_R4_I2C_PIN_FUNCTION);
  Mt7988GpioSetMode (BPI_R4_I2C_SDA_PIN, BPI_R4_I2C_PIN_FUNCTION);

  //
  // Release the mux from reset: GPIO5 high. No internal pull-ups are possible
  // on these I2C pads (pull-down only), the board has its own.
  //
  Mt7988GpioSetMode (BPI_R4_MUX_RESET_GPIO, 0);
  Mt7988GpioDirectionOutput (BPI_R4_MUX_RESET_GPIO, 1);
  MicroSecondDelay (100);

  mI2c.Base    = MT7988_I2C2_BASE;
  mI2c.DmaBase = MT7988_I2C2_DMA_BASE;

  Status = Mt7988I2cInit (&mI2c, BPI_R4_I2C_SPEED_HZ);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "BpiR4BoardId: I2C2 init failed: %r\n", Status));
    return Status;
  }

  mI2cReady = TRUE;
  return EFI_SUCCESS;
}

/**
  Point the mux at the channel with the EEPROM and the RTC.
**/
STATIC
EFI_STATUS
MuxSelectChannel0 (
  VOID
  )
{
  UINT8  Control = (UINT8)(1U << BPI_R4_MUX_CHANNEL);

  return Mt7988I2cXfer (&mI2c, BPI_R4_MUX_ADDRESS, &Control, 1, NULL, 0);
}

/**
  Sequential read from the EEPROM: word address, repeated START, data.
**/
STATIC
EFI_STATUS
EepromRead (
  IN  UINTN  Offset,
  OUT UINT8  *Data,
  IN  UINTN  Size
  )
{
  EFI_STATUS  Status = EFI_SUCCESS;
  UINT8       WordAddress;
  UINTN       Chunk;

  while (Size > 0) {
    Chunk       = MIN (Size, BPI_R4_EEPROM_CHUNK);
    WordAddress = (UINT8)Offset;

    Status = MuxSelectChannel0 ();
    if (EFI_ERROR (Status)) {
      break;
    }

    Status = Mt7988I2cXfer (
               &mI2c,
               BPI_R4_EEPROM_ADDRESS,
               &WordAddress,
               BPI_R4_EEPROM_WORD_ADDR_LEN,
               Data,
               Chunk
               );
    if (EFI_ERROR (Status)) {
      break;
    }

    Offset += Chunk;
    Data   += Chunk;
    Size   -= Chunk;
  }

  return Status;
}

/**
  Wait for the end of the internal write cycle of the EEPROM: while it is
  busy it does not acknowledge its own address.
**/
STATIC
EFI_STATUS
EepromWaitReady (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Waited;

  for (Waited = 0;; Waited += BPI_R4_EEPROM_POLL_STEP) {
    //
    // The probe has to reach the EEPROM: point the mux at its channel first.
    //
    Status = MuxSelectChannel0 ();
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = Mt7988I2cProbe (&mI2c, BPI_R4_EEPROM_ADDRESS);
    if (Status != EFI_NO_RESPONSE) {
      return Status;
    }

    if (Waited >= BPI_R4_EEPROM_POLL_TIMEOUT) {
      return EFI_TIMEOUT;
    }

    MicroSecondDelay (BPI_R4_EEPROM_POLL_STEP);
  }
}

/**
  Write to the EEPROM page by page: a page is 8 bytes and a write must not
  cross a page boundary. Every page is followed by a wait for the write cycle.
**/
STATIC
EFI_STATUS
EepromWrite (
  IN UINTN        Offset,
  IN CONST UINT8  *Data,
  IN UINTN        Size
  )
{
  EFI_STATUS  Status;
  UINT8       Buffer[1 + BPI_R4_EEPROM_PAGE];
  UINTN       Chunk;

  while (Size > 0) {
    Chunk = MIN (Size, BPI_R4_EEPROM_PAGE - (Offset % BPI_R4_EEPROM_PAGE));

    Status = MuxSelectChannel0 ();
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Buffer[0] = (UINT8)Offset;
    CopyMem (&Buffer[1], Data, Chunk);
    Status = Mt7988I2cXfer (&mI2c, BPI_R4_EEPROM_ADDRESS, Buffer, 1 + Chunk, NULL, 0);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = EepromWaitReady ();
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Offset += Chunk;
    Data   += Chunk;
    Size   -= Chunk;
  }

  return EFI_SUCCESS;
}

/**
  Program the EEPROM with the image in mImage and check it by reading it back.

  @param[in]  Length  bytes of Image; the rest of the EEPROM becomes 0xFF
**/
STATIC
EFI_STATUS
EepromProgram (
  IN UINTN  Length
  )
{
  EFI_STATUS  Status;

  ASSERT (Length <= sizeof (mImage));
  if (Length > sizeof (mImage)) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // The signature goes first: with the first page zeroed nothing in the
  // EEPROM parses as a table until the new image is complete.
  //
  Status = EepromWrite (0, mZeroPage, sizeof (mZeroPage));
  if (EFI_ERROR (Status)) {
    return Status;
  }

  SetMem (&mImage[Length], sizeof (mImage) - Length, 0xFF);
  Status = EepromWrite (0, mImage, sizeof (mImage));
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EepromRead (0, mEeprom, sizeof (mEeprom));
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return (CompareMem (mEeprom, mImage, sizeof (mImage)) == 0) ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

/**
  Write the CRC-32 of the image read last over what the EEPROM holds, for a
  table whose layout is sound but whose sum went wrong. Only the page or two
  with the four bytes are rewritten, and a page write is atomic for the
  EEPROM: a power loss cannot leave the table worse than it was.
**/
STATIC
EFI_STATUS
EepromRepairCrc (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       CrcOffset;
  UINTN       Page;
  UINTN       Size;
  UINT8       Check[2 * BPI_R4_EEPROM_PAGE];

  if (!TlvInfoFixCrc (mEeprom, sizeof (mEeprom), &CrcOffset)) {
    return EFI_CRC_ERROR;
  }

  Page = CrcOffset & ~(UINTN)(BPI_R4_EEPROM_PAGE - 1);
  Size = ALIGN_VALUE (CrcOffset + sizeof (UINT32), BPI_R4_EEPROM_PAGE) - Page;

  Status = EepromWrite (Page, &mEeprom[Page], Size);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EepromRead (Page, Check, Size);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return (CompareMem (Check, &mEeprom[Page], Size) == 0) ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

/**
  Decode the image read last: the fields of the protocol and the console line.

  A blank EEPROM is not an error: the fields stay empty and the status says
  so. A table that is there but malformed is one.

  @param[out]  BoardId  filled in on every exit
  @param[out]  Table    the parsed entries, zeroed when the image is not valid
**/
STATIC
EFI_STATUS
BoardIdDecode (
  OUT BPI_R4_BOARD_ID  *BoardId,
  OUT TLV_INFO_TABLE   *Table
  )
{
  CONST UINT8  *Value;
  UINTN        Length;
  UINTN        Gmac;
  UINT8        Mac[TLV_MAC_BYTES];

  ASSERT ((BoardId != NULL) && (Table != NULL));
  if ((BoardId == NULL) || (Table == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (BoardId, sizeof (*BoardId));
  ZeroMem (Table, sizeof (*Table));
  AsciiStrToUnicodeStrS (BPI_R4_PLATFORM_NAME, BoardId->PlatformName, ARRAY_SIZE (BoardId->PlatformName));

  if (TlvInfoIsBlank (mEeprom, sizeof (mEeprom))) {
    StrCpyS (BoardId->Status, ARRAY_SIZE (BoardId->Status), L"blank, not programmed");
    return EFI_SUCCESS;
  }

  if (!TlvInfoParse (mEeprom, sizeof (mEeprom), Table)) {
    StrCpyS (
      BoardId->Status,
      ARRAY_SIZE (BoardId->Status),
      (CompareMem (mEeprom, "TlvInfo", 7) == 0) ?
      L"TlvInfo found, but the table is malformed or its CRC-32 is wrong" :
      L"no TlvInfo signature, EEPROM not programmed"
      );
    return EFI_CRC_ERROR;
  }

  BoardId->Valid = TRUE;
  UnicodeSPrint (
    BoardId->Status,
    sizeof (BoardId->Status),
    L"TlvInfo v%d, %d bytes of TLV, CRC-32 %08x",
    mEeprom[8],
    Table->TlvLength,
    Table->Crc
    );

  //
  // A field missing from the table stays empty: that is what the form shows,
  // and an empty field is what BoardIdSetIdentity() drops.
  //
  TlvInfoFindString (Table, TLV_CODE_PRODUCT_NAME, BoardId->ProductName, ARRAY_SIZE (BoardId->ProductName));
  TlvInfoFindString (Table, TLV_CODE_PART_NUMBER, BoardId->PartNumber, ARRAY_SIZE (BoardId->PartNumber));
  TlvInfoFindString (Table, TLV_CODE_SERIAL_NUMBER, BoardId->SerialNumber, ARRAY_SIZE (BoardId->SerialNumber));
  TlvInfoFindString (Table, TLV_CODE_MANUF_NAME, BoardId->Manufacturer, ARRAY_SIZE (BoardId->Manufacturer));
  TlvInfoFindString (Table, TLV_CODE_VENDOR_NAME, BoardId->Vendor, ARRAY_SIZE (BoardId->Vendor));
  TlvInfoFindString (Table, TLV_CODE_MANUF_COUNTRY, BoardId->CountryCode, ARRAY_SIZE (BoardId->CountryCode));

  Value = TlvInfoFind (Table, TLV_CODE_MAC_BASE, &Length);
  if ((Value != NULL) && (Length == TLV_MAC_BYTES)) {
    CopyMem (Mac, Value, sizeof (Mac));

    //
    // One address per GMAC: base, base + 1, base + 2, counting in the last
    // byte with carry, the way U-Boot's tlv_data.c does it.
    //
    for (Gmac = 0; Gmac < BPI_R4_GMAC_COUNT; Gmac++) {
      TlvInfoFormatMac (Mac, BoardId->Mac[Gmac]);

      if (++Mac[5] == 0) {
        if (++Mac[4] == 0) {
          if (++Mac[3] == 0) {
            Mac[0] = 0;
            Mac[1] = 0;
            Mac[2] = 0;
          }
        }
      }
    }

    CopyMem (BoardId->MacBase, BoardId->Mac[0], sizeof (BoardId->MacBase));
  }

  //
  // Two bytes per the specification; the factory image of this board carries
  // the number in one byte. Both are read.
  //
  Value = TlvInfoFind (Table, TLV_CODE_MAC_SIZE, &Length);
  if ((Value != NULL) && (Length == 1)) {
    BoardId->MacCount = Value[0];
  } else if ((Value != NULL) && (Length == 2)) {
    BoardId->MacCount = ((UINTN)Value[0] << 8) | Value[1];
  }

  return EFI_SUCCESS;
}

/**
  Read the ID EEPROM and decode it.

  @retval EFI_SUCCESS       the table was read and its CRC-32 matched, or
                            the EEPROM is blank
  @retval others            from the I2C layer, or EFI_CRC_ERROR for a table
                            that is present but malformed
**/
STATIC
EFI_STATUS
BoardIdReadFromHw (
  VOID
  )
{
  EFI_STATUS       Status;
  TLV_INFO_TABLE   Layout;

  Status = BpiR4BoardIdInit ();
  if (EFI_ERROR (Status)) {
    StrCpyS (mBoardId.Status, ARRAY_SIZE (mBoardId.Status), L"I2C2 controller init failed");
    return Status;
  }

  Status = EepromRead (0, mEeprom, sizeof (mEeprom));
  if (EFI_ERROR (Status)) {
    StrCpyS (
      mBoardId.Status,
      ARRAY_SIZE (mBoardId.Status),
      (Status == EFI_NO_RESPONSE) ?
      L"no response at I2C2 / PCA9545 channel 0 / 0x57" :
      L"read timeout at I2C2 / PCA9545 channel 0 / 0x57"
      );
    return Status;
  }

  DebugHexDump ("BpiR4BoardId: ID EEPROM", mEeprom, sizeof (mEeprom));

  //
  // A sound layout with a wrong CRC-32 is repaired on the spot: every entry
  // is there, only the four bytes of the sum are not (a write that lost
  // power in its last bytes, or a firmware with a wrong sum of its own).
  // Left alone, the form would show an empty identity, and saving that would
  // drop the entries the form does not carry.
  //
  if (TlvInfoParseLayout (mEeprom, sizeof (mEeprom), &Layout) &&
      !TlvInfoParse (mEeprom, sizeof (mEeprom), &Layout))
  {
    DEBUG ((DEBUG_WARN, "%a: ID EEPROM has a wrong CRC-32, repairing\n", __func__));
    if (EFI_ERROR (EepromRepairCrc ())) {
      DEBUG ((DEBUG_WARN, "%a: ID EEPROM CRC-32 not repaired\n", __func__));
    }
  }

  return BoardIdDecode (&mBoardId, &mTable);
}

/**
  Make the result of a decode the published one.
**/
STATIC
VOID
BoardIdPublish (
  IN EFI_STATUS  Status
  )
{
  mLoadStatus     = Status;
  mTableValid     = !EFI_ERROR (Status);
  mProtocol.Table = mTableValid ? &mTable : NULL;
}

/**
  The field of an identity as a string.
**/
STATIC
CONST CHAR16 *
IdentityString (
  IN CONST BPI_R4_BOARD_IDENTITY  *Identity,
  IN UINTN                        Field
  )
{
  return (CONST CHAR16 *)((CONST UINT8 *)Identity + mStringFields[Field].IdentityOffset);
}

/**
  Add a raw entry to the image.
**/
STATIC
EFI_STATUS
AppendBytes (
  IN OUT UINT8     *Image,
  IN     UINT8     Type,
  IN CONST UINT8   *Value,
  IN     UINTN     Length
  )
{
  return TlvInfoAppend (Image, BPI_R4_EEPROM_SIZE, Type, Value, Length) ?
         EFI_SUCCESS : EFI_BUFFER_TOO_SMALL;
}

/**
  Add an editable string field to the image. An empty field is not stored:
  EFI_SUCCESS without adding anything.
**/
STATIC
EFI_STATUS
AppendStringField (
  IN OUT UINT8                     *Image,
  IN UINTN                        Field,
  IN CONST BPI_R4_BOARD_IDENTITY  *Identity
  )
{
  CHAR8  Ascii[BPI_R4_BOARD_ID_STRING_MAX];
  UINTN  Length;

  Length = TlvInfoCopyAscii (IdentityString (Identity, Field), Ascii, sizeof (Ascii));
  if (Length == 0) {
    return EFI_SUCCESS;
  }

  return AppendBytes (Image, mStringFields[Field].Type, (CONST UINT8 *)Ascii, Length);
}

/**
  Assemble the new image: the entries of the current table in their order,
  the editable ones replaced where they are (an emptied field loses its
  entry), then what the table was missing, in the order of the form.

  @param[out]  Image        the new table
  @param[out]  ImageLength  bytes to write
  @param[out]  Empty        nothing of the identity is set and the EEPROM has
                            no table: there is nothing to write at all
**/
STATIC
EFI_STATUS
BuildImage (
  IN  CONST BPI_R4_BOARD_IDENTITY  *Identity,
  OUT UINT8                        *Image,
  OUT UINTN                        *ImageLength,
  OUT BOOLEAN                      *Empty
  )
{
  CONST TLV_INFO_TABLE  *Old;
  CONST UINT8           *Value;
  EFI_STATUS            Status = EFI_SUCCESS;
  UINTN                 Length;
  UINTN                 Offset;
  UINTN                 Field;
  UINT8                 Type;
  BOOLEAN               Seen[ARRAY_SIZE (mStringFields)];
  BOOLEAN               HaveMac;
  BOOLEAN               HaveMacBase;
  BOOLEAN               HaveMacCount;
  BOOLEAN               HavePlatform;
  BOOLEAN               HaveUserdata;
  UINT8                 Mac[TLV_MAC_BYTES];
  UINT8                 MacCount[2];

  HaveMac = (Identity->MacBase[0] != L'\0');

  HaveUserdata = HaveMac;
  for (Field = 0; Field < ARRAY_SIZE (mStringFields); Field++) {
    Seen[Field]   = FALSE;
    HaveUserdata |= (IdentityString (Identity, Field)[0] != L'\0');
  }

  //
  // A blank EEPROM stays blank until there is something to put into it.
  //
  *Empty = !HaveUserdata && !mTableValid;
  if (*Empty) {
    return EFI_SUCCESS;
  }

  if (HaveMac && !TlvInfoParseMac (Identity->MacBase, Mac)) {
    return EFI_INVALID_PARAMETER;
  }

  TlvInfoStart (Image);

  HaveMacBase  = FALSE;
  HaveMacCount = FALSE;
  HavePlatform = FALSE;

  //
  // 1. The entries of the current table, in their order.
  //
  Old = mTableValid ? &mTable : NULL;
  for (Offset = 0; (Old != NULL) && (Offset + 2 <= Old->TlvLength); Offset += 2 + Old->Tlv[Offset + 1]) {
    Type   = Old->Tlv[Offset];
    Length = Old->Tlv[Offset + 1];
    Value  = &Old->Tlv[Offset + 2];

    for (Field = 0; (Field < ARRAY_SIZE (mStringFields)) && (mStringFields[Field].Type != Type); Field++) {
    }

    if (Field < ARRAY_SIZE (mStringFields)) {
      Seen[Field] = TRUE;
      Status      = AppendStringField (Image, Field, Identity);
      if (EFI_ERROR (Status)) {
        return Status;
      }

      continue;
    }

    if (Type == TLV_CODE_MAC_SIZE) {
      HaveMacCount = TRUE;
    }

    switch (Type) {
      case TLV_CODE_CRC_32:
        //
        // Written by TlvInfoFinish().
        //
        break;

      case TLV_CODE_PLATFORM_NAME:
        //
        // Always the fixed value, whatever the EEPROM said.
        //
        HavePlatform = TRUE;
        Status        = AppendBytes (
                          Image,
                          Type,
                          (CONST UINT8 *)BPI_R4_PLATFORM_NAME,
                          sizeof (BPI_R4_PLATFORM_NAME) - 1
                          );
        break;

      case TLV_CODE_MAC_BASE:
        HaveMacBase = TRUE;
        Status       = HaveMac ? AppendBytes (Image, Type, Mac, sizeof (Mac)) : EFI_SUCCESS;
        break;

      default:
        //
        // What the form does not show (manufacture date, device version,
        // ONIE version, vendor extension, padding): kept as it is. The
        // number of MACs only next to a base address.
        //
        if ((Type == TLV_CODE_MAC_SIZE) && !HaveMac) {
          Status = EFI_SUCCESS;
        } else {
          Status = AppendBytes (Image, Type, Value, Length);
        }

        break;
    }

    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  //
  // 2. What the current table did not have.
  //
  for (Field = 0; Field < ARRAY_SIZE (mStringFields); Field++) {
    if (!Seen[Field]) {
      Status = AppendStringField (Image, Field, Identity);
      if (EFI_ERROR (Status)) {
        return Status;
      }
    }
  }

  if (!HavePlatform) {
    Status = AppendBytes (Image, TLV_CODE_PLATFORM_NAME, (CONST UINT8 *)BPI_R4_PLATFORM_NAME, sizeof (BPI_R4_PLATFORM_NAME) - 1);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  if (HaveMac) {
    if (!HaveMacBase) {
      Status = AppendBytes (Image, TLV_CODE_MAC_BASE, Mac, sizeof (Mac));
      if (EFI_ERROR (Status)) {
        return Status;
      }
    }

    if (!HaveMacCount) {
      MacCount[0] = 0;
      MacCount[1] = BPI_R4_GMAC_COUNT;
      Status      = AppendBytes (Image, TLV_CODE_MAC_SIZE, MacCount, sizeof (MacCount));
      if (EFI_ERROR (Status)) {
        return Status;
      }
    }
  }

  *ImageLength = TlvInfoFinish (Image);
  return EFI_SUCCESS;
}

/**
  EFI_BPI_R4_BOARD_ID_PROTOCOL.SetIdentity
**/
STATIC
EFI_STATUS
EFIAPI
BoardIdSetIdentity (
  IN CONST BPI_R4_BOARD_IDENTITY  *Identity
  )
{
  EFI_STATUS  Status;
  UINTN       Length;
  BOOLEAN     Empty;

  if ((Identity == NULL) || !mLoaded) {
    return EFI_INVALID_PARAMETER;
  }

  Status = BuildImage (Identity, mImage, &Length, &Empty);
  if (EFI_ERROR (Status) || Empty) {
    return Status;
  }

  //
  // Nothing to do when this is what the EEPROM already holds.
  //
  if (mTableValid && (CompareMem (mImage, mEeprom, Length) == 0)) {
    return EFI_SUCCESS;
  }

  Status = EepromProgram (Length);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: ID EEPROM write failed: %r\n", __func__, Status));

    //
    // Publish what the EEPROM holds now, whatever it is.
    //
    ZeroMem (mEeprom, sizeof (mEeprom));
    if (!EFI_ERROR (EepromRead (0, mEeprom, sizeof (mEeprom)))) {
      BoardIdPublish (BoardIdDecode (&mBoardId, &mTable));
    } else {
      BoardIdPublish (Status);
    }

    return Status;
  }

  CopyMem (mEeprom, mImage, sizeof (mEeprom));
  Status = BoardIdDecode (&mBoardId, &mTable);
  BoardIdPublish (Status);

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: ID EEPROM programmed, but the image does not parse: %s\n", __func__, mBoardId.Status));
  } else {
    DEBUG ((DEBUG_INFO, "%a: ID EEPROM programmed: %d bytes, %s\n", __func__, Length, mBoardId.Status));
  }

  return Status;
}

/**
  Read the ID EEPROM and decode it. The hardware is read by the first call
  only; later calls return the cached result.

  @param[out]  BoardId  filled in on every exit; when the table cannot be
                         read or validated, Status says why and Valid is FALSE

  @retval EFI_SUCCESS       the table was read and its CRC-32 matched, or
                            the EEPROM is blank
  @retval others            from the I2C layer, or EFI_CRC_ERROR for a table
                            that is present but malformed
**/
EFI_STATUS
BpiR4BoardIdLoad (
  OUT BPI_R4_BOARD_ID  *BoardId
  )
{
  EFI_STATUS  Status;

  ASSERT (BoardId != NULL);
  if (BoardId == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (!mLoaded) {
    mLoaded = TRUE;
    BoardIdPublish (BoardIdReadFromHw ());

    //
    // Hand the result to other drivers: the ID EEPROM form now, the device
    // tree overlays and the network stack later.
    //
    Status = gBS->InstallProtocolInterface (
                    &mProtocolHandle,
                    &gBpiR4BoardIdProtocolGuid,
                    EFI_NATIVE_INTERFACE,
                    &mProtocol
                    );
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_WARN, "%a: board id protocol not installed: %r\n", __func__, Status));
    }
  }

  CopyMem (BoardId, &mBoardId, sizeof (*BoardId));

  return mLoadStatus;
}

/**
  Return the cached result of BpiR4BoardIdLoad(), NULL before the first call.
**/
CONST BPI_R4_BOARD_ID *
BpiR4BoardIdGet (
  VOID
  )
{
  return mLoaded ? &mBoardId : NULL;
}

/**
  Return the validated table of the cached result.
  The entries point into the EEPROM image owned by this module.

  @return  the table or NULL when the EEPROM was not read or not valid
**/
CONST TLV_INFO_TABLE *
BpiR4BoardIdGetTable (
  VOID
  )
{
  return (mLoaded && mTableValid) ? &mTable : NULL;
}
