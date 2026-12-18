/** @file
  Writer for EEPROMs formatted as an ONIE TlvInfo table, and the helpers for
  the values of the entries.

  The layout rules are those of U-Boot's cmd/tlv_eeprom (update_crc): the
  CRC-32 entry is the last one and there is no alignment padding before it,
  which is also how the readers (U-Boot, Linux onie-tlv) treat the image.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/TlvEepromLib.h>

STATIC CONST UINT8  mSignature[TLV_INFO_SIGNATURE_SIZE] = { 'T', 'l', 'v', 'I', 'n', 'f', 'o', 0x00 };

STATIC CONST CHAR16  mHexDigits[] = L"0123456789ABCDEF";

/**
  Space or tab: what TlvInfoCopyAscii() trims at both ends.
**/
STATIC
BOOLEAN
IsBlankChar (
  IN CHAR16  Character
  )
{
  return (Character == L' ') || (Character == L'\t');
}

STATIC
UINTN
ReadBe16 (
  IN CONST UINT8  *Data
  )
{
  return ((UINTN)Data[0] << 8) | Data[1];
}

STATIC
VOID
WriteBe16 (
  OUT UINT8  *Data,
  IN  UINTN  Value
  )
{
  Data[0] = (UINT8)(Value >> 8);
  Data[1] = (UINT8)Value;
}

/**
  Value of a hex digit, or 0xFF when the character is not one.
**/
STATIC
UINT8
HexDigitValue (
  IN CHAR16  Character
  )
{
  if ((Character >= L'0') && (Character <= L'9')) {
    return (UINT8)(Character - L'0');
  }

  if ((Character >= L'A') && (Character <= L'F')) {
    return (UINT8)(Character - L'A' + 10);
  }

  if ((Character >= L'a') && (Character <= L'f')) {
    return (UINT8)(Character - L'a' + 10);
  }

  return 0xFF;
}

/**
  See TlvEepromLib.h.
**/
BOOLEAN
TlvInfoIsBlank (
  IN CONST UINT8  *Eeprom,
  IN UINTN        EepromSize
  )
{
  UINTN  Index;

  if ((Eeprom == NULL) || (EepromSize == 0)) {
    return TRUE;
  }

  for (Index = 0; Index < EepromSize; Index++) {
    if ((Eeprom[Index] != 0x00) && (Eeprom[Index] != 0xFF)) {
      return FALSE;
    }
  }

  return TRUE;
}

/**
  See TlvEepromLib.h.
**/
VOID
TlvInfoStart (
  OUT UINT8  *Eeprom
  )
{
  ASSERT (Eeprom != NULL);
  if (Eeprom == NULL) {
    return;
  }

  CopyMem (Eeprom, mSignature, TLV_INFO_SIGNATURE_SIZE);
  Eeprom[8] = TLV_INFO_VERSION_1;
  WriteBe16 (&Eeprom[9], 0);
}

/**
  See TlvEepromLib.h.
**/
BOOLEAN
TlvInfoAppend (
  IN OUT UINT8       *Eeprom,
  IN     UINTN       EepromSize,
  IN     UINT8       Type,
  IN CONST UINT8     *Value   OPTIONAL,
  IN     UINTN       Length
  )
{
  UINTN  Total;
  UINTN  Offset;

  if ((Eeprom == NULL) || (Length > TLV_INFO_VALUE_MAX_LEN) || ((Value == NULL) && (Length != 0))) {
    return FALSE;
  }

  Total = ReadBe16 (&Eeprom[9]);
  if (TLV_INFO_HEADER_SIZE + Total > EepromSize) {
    return FALSE;
  }

  Offset = TLV_INFO_HEADER_SIZE + Total;
  if (Offset + 2 + Length + TLV_INFO_CRC_ENTRY_SIZE > EepromSize) {
    return FALSE;
  }

  Eeprom[Offset]     = Type;
  Eeprom[Offset + 1] = (UINT8)Length;
  if (Length != 0) {
    CopyMem (&Eeprom[Offset + 2], Value, Length);
  }

  WriteBe16 (&Eeprom[9], Total + 2 + Length);
  return TRUE;
}

/**
  See TlvEepromLib.h.
**/
UINTN
TlvInfoFinish (
  IN OUT UINT8  *Eeprom
  )
{
  UINTN    Total;
  UINTN    CrcOffset;
  UINT32   Crc;

  ASSERT (Eeprom != NULL);
  if (Eeprom == NULL) {
    return 0;
  }

  Total     = ReadBe16 (&Eeprom[9]);
  CrcOffset = TLV_INFO_HEADER_SIZE + Total;

  //
  // The length in the header counts the CRC entry, and the sum covers the
  // header: so the length goes in first, as U-Boot's update_crc does.
  //
  WriteBe16 (&Eeprom[9], Total + TLV_INFO_CRC_ENTRY_SIZE);

  //
  // The CRC-32 covers everything up to the value of the CRC entry itself:
  // the header (the "T" of "TlvInfo") and all the entries before it. This is
  // the range the readers check (U-Boot, Linux, TlvInfoParse of this
  // library), and CalculateCrc32 is the same polynomial and start value.
  //
  Eeprom[CrcOffset]     = TLV_CODE_CRC_32;
  Eeprom[CrcOffset + 1] = 4;
  Crc                   = CalculateCrc32 (Eeprom, CrcOffset + 2);
  Eeprom[CrcOffset + 2] = (UINT8)(Crc >> 24);
  Eeprom[CrcOffset + 3] = (UINT8)(Crc >> 16);
  Eeprom[CrcOffset + 4] = (UINT8)(Crc >> 8);
  Eeprom[CrcOffset + 5] = (UINT8)Crc;

  return TLV_INFO_HEADER_SIZE + Total + TLV_INFO_CRC_ENTRY_SIZE;
}

/**
  See TlvEepromLib.h.
**/
BOOLEAN
TlvInfoFixCrc (
  IN OUT UINT8   *Eeprom,
  IN     UINTN   EepromSize,
  OUT UINTN      *CrcOffset  OPTIONAL
  )
{
  TLV_INFO_TABLE  Table;
  UINTN           Offset;
  UINT32          Crc;

  if ((Eeprom == NULL) || !TlvInfoParseLayout (Eeprom, EepromSize, &Table)) {
    return FALSE;
  }

  Offset = TLV_INFO_HEADER_SIZE + Table.TlvLength + 2;
  Crc    = CalculateCrc32 (Eeprom, Offset);

  Eeprom[Offset]     = (UINT8)(Crc >> 24);
  Eeprom[Offset + 1] = (UINT8)(Crc >> 16);
  Eeprom[Offset + 2] = (UINT8)(Crc >> 8);
  Eeprom[Offset + 3] = (UINT8)Crc;

  if (CrcOffset != NULL) {
    *CrcOffset = Offset;
  }

  return TRUE;
}

/**
  See TlvEepromLib.h.
**/
BOOLEAN
TlvInfoParseMac (
  IN  CONST CHAR16  *Text,
  OUT UINT8         Mac[TLV_MAC_BYTES]
  )
{
  UINTN   Index;
  UINTN   Digits;
  UINT8   Digit;
  UINT8   Low;
  UINT8   Or;
  UINT8   And;

  if ((Text == NULL) || (Mac == NULL)) {
    return FALSE;
  }

  Low    = 0;
  Digits = 0;
  for (Index = 0; Text[Index] != L'\0'; Index++) {
    if ((Text[Index] == L':') || (Text[Index] == L'-')) {
      continue;
    }

    Digit = HexDigitValue (Text[Index]);
    if ((Digit == 0xFF) || (Digits >= 2 * TLV_MAC_BYTES)) {
      return FALSE;
    }

    if ((Digits & 1) == 0) {
      Low = (UINT8)(Digit << 4);
    } else {
      Mac[Digits >> 1] = (UINT8)(Low | Digit);
    }

    Digits++;
  }

  if (Digits != 2 * TLV_MAC_BYTES) {
    return FALSE;
  }

  //
  // A unicast address only: bit 0 of the first byte is the multicast bit.
  //
  Or  = 0;
  And = 0xFF;
  for (Index = 0; Index < TLV_MAC_BYTES; Index++) {
    Or  |= Mac[Index];
  And &= Mac[Index];
  }

  return ((Mac[0] & 0x01) == 0) && (Or != 0x00) && (And != 0xFF);
}

/**
  See TlvEepromLib.h.
**/
VOID
TlvInfoFormatMac (
  IN  CONST UINT8  Mac[TLV_MAC_BYTES],
  OUT CHAR16       Text[TLV_MAC_CHARS + 1]
  )
{
  UINTN  Index;

  ASSERT ((Mac != NULL) && (Text != NULL));
  if ((Mac == NULL) || (Text == NULL)) {
    return;
  }

  for (Index = 0; Index < TLV_MAC_BYTES; Index++) {
    Text[Index * 3]     = mHexDigits[Mac[Index] >> 4];
    Text[Index * 3 + 1] = mHexDigits[Mac[Index] & 0x0F];
    Text[Index * 3 + 2] = (Index < TLV_MAC_BYTES - 1) ? L':' : L'\0';
  }
}

/**
  See TlvEepromLib.h.
**/
UINTN
TlvInfoCopyAscii (
  IN  CONST CHAR16  *Source   OPTIONAL,
  OUT CHAR8         *Destination,
  IN  UINTN         DestMax
  )
{
  UINTN  Start;
  UINTN  End;
  UINTN  Count;
  UINTN  Index;

  if ((Destination == NULL) || (DestMax == 0)) {
    return 0;
  }

  Destination[0] = '\0';
  if ((Source == NULL) || (DestMax == 1)) {
    return 0;
  }

  Start = 0;
  while (IsBlankChar (Source[Start])) {
    Start++;
  }

  End = StrLen (Source);
  while ((End > Start) && IsBlankChar (Source[End - 1])) {
    End--;
  }

  Count = 0;
  for (Index = Start; (Index < End) && (Count + 1 < DestMax); Index++) {
    if ((Source[Index] >= 0x20) && (Source[Index] <= 0x7E)) {
      Destination[Count++] = (CHAR8)Source[Index];
    }
  }

  Destination[Count] = '\0';
  return Count;
}
