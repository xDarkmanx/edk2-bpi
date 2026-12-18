/** @file
  Reader for EEPROMs formatted as an ONIE TlvInfo table.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/TlvEepromLib.h>

STATIC CONST UINT8  mSignature[TLV_INFO_SIGNATURE_SIZE] = { 'T', 'l', 'v', 'I', 'n', 'f', 'o', 0x00 };

/**
  Read a big-endian 16-bit value.
**/
STATIC
UINTN
ReadBe16 (
  IN CONST UINT8  *Data
  )
{
  return ((UINTN)Data[0] << 8) | Data[1];
}

/**
  Read a big-endian 32-bit value.
**/
STATIC
UINT32
ReadBe32 (
  IN CONST UINT8  *Data
  )
{
  return ((UINT32)Data[0] << 24) | ((UINT32)Data[1] << 16) |
         ((UINT32)Data[2] << 8) | Data[3];
}

/**
  Validate the layout of a TlvInfo image: header, entry boundaries, the CRC
  entry where the entries end. The CRC-32 itself is not compared.

  @param[in]  Eeprom      the EEPROM contents
  @param[in]  EepromSize  bytes available at Eeprom
  @param[out] Table       description of the table, only on success

  @return  TRUE when the entries can be walked.
**/
BOOLEAN
TlvInfoParseLayout (
  IN  CONST UINT8      *Eeprom,
  IN  UINTN            EepromSize,
  OUT TLV_INFO_TABLE   *Table
  )
{
  UINTN   TotalLength;
  UINTN   TlvLength;
  UINTN   Offset;
  UINTN   CrcOffset;

  if ((Eeprom == NULL) || (Table == NULL) || (EepromSize < TLV_INFO_HEADER_SIZE)) {
    return FALSE;
  }

  if (CompareMem (Eeprom, mSignature, TLV_INFO_SIGNATURE_SIZE) != 0) {
    return FALSE;
  }

  if (Eeprom[8] != TLV_INFO_VERSION_1) {
    return FALSE;
  }

  //
  // "TLV Info Length" counts the bytes after the header, CRC entry included.
  // This is how the reference readers treat it (U-Boot cmd/tlv_eeprom.c and
  // Linux drivers/nvmem/layouts/onie-tlv.c) and how the factory image of
  // this board's EEPROM is written.
  //
  TotalLength = ReadBe16 (&Eeprom[9]);
  if ((TotalLength < 6) || (TotalLength + TLV_INFO_HEADER_SIZE > EepromSize) ||
      (TotalLength + TLV_INFO_HEADER_SIZE > TLV_INFO_MAX_LEN))
  {
    return FALSE;
  }

  //
  // Walk the entries: they must end exactly where the CRC entry begins.
  //
  TlvLength = TotalLength - 6;
  Offset    = 0;
  while (Offset < TlvLength) {
    if (Offset + 2 > TlvLength) {
      return FALSE;
    }

    Offset += 2 + Eeprom[TLV_INFO_HEADER_SIZE + Offset + 1];
  }

  if (Offset != TlvLength) {
    return FALSE;
  }

  CrcOffset = TLV_INFO_HEADER_SIZE + TlvLength;
  if ((Eeprom[CrcOffset] != TLV_CODE_CRC_32) || (Eeprom[CrcOffset + 1] != 4)) {
    return FALSE;
  }

  Table->Tlv       = &Eeprom[TLV_INFO_HEADER_SIZE];
  Table->TlvLength = TlvLength;
  Table->Crc       = ReadBe32 (&Eeprom[CrcOffset + 2]);

  return TRUE;
}

/**
  Validate a TlvInfo image: the layout, and the CRC-32 of the table.

  @param[in]  Eeprom      the EEPROM contents
  @param[in]  EepromSize  bytes available at Eeprom
  @param[out] Table       description of the table, only on success

  @return  TRUE when the image is a valid TlvInfo table with a matching CRC.
**/
BOOLEAN
TlvInfoParse (
  IN  CONST UINT8      *Eeprom,
  IN  UINTN            EepromSize,
  OUT TLV_INFO_TABLE   *Table
  )
{
  UINTN  CrcOffset;

  if (!TlvInfoParseLayout (Eeprom, EepromSize, Table)) {
    return FALSE;
  }

  //
  // The CRC-32 covers everything from the "T" of "TlvInfo" up to and
  // including the length byte of the CRC entry itself. EDK2's CalculateCrc32
  // is the same CRC-32 as Python's binascii.crc32().
  //
  CrcOffset = TLV_INFO_HEADER_SIZE + Table->TlvLength;
  if (CalculateCrc32 ((VOID *)Eeprom, CrcOffset + 2) != Table->Crc) {
    return FALSE;
  }

  return TRUE;
}

/**
  Find an entry of a given type.

  @param[in]   Table   a validated table
  @param[in]   Type    TLV type code
  @param[out]  Length  length of the value, optional

  @return  pointer to the value (inside the EEPROM buffer) or NULL.
**/
CONST UINT8 *
TlvInfoFind (
  IN  CONST TLV_INFO_TABLE  *Table,
  IN  UINT8                 Type,
  OUT UINTN                 *Length  OPTIONAL
  )
{
  UINTN  Offset;
  UINTN  EntryLength;

  if (Table == NULL) {
    return NULL;
  }

  for (Offset = 0; (Offset + 2) <= Table->TlvLength; Offset += 2 + EntryLength) {
    EntryLength = Table->Tlv[Offset + 1];
    if (Table->Tlv[Offset] == Type) {
      if (Length != NULL) {
        *Length = EntryLength;
      }

      return &Table->Tlv[Offset + 2];
    }
  }

  return NULL;
}

/**
  Copy an ASCII entry into a NUL terminated Unicode string.
  Unprintable bytes become '?'.

  @param[in]  Table         a validated table
  @param[in]  Type          TLV type code
  @param[out] Destination   output string
  @param[in]  DestMax       size of the output string in CHAR16, NUL included

  @return  TRUE when the entry exists (possibly empty).
**/
BOOLEAN
TlvInfoFindString (
  IN  CONST TLV_INFO_TABLE  *Table,
  IN  UINT8                 Type,
  OUT CHAR16                *Destination,
  IN  UINTN                 DestMax
  )
{
  CONST UINT8  *Value;
  UINTN        Length;
  UINTN        Index;

  if ((Destination == NULL) || (DestMax == 0)) {
    return FALSE;
  }

  Destination[0] = L'\0';

  Value = TlvInfoFind (Table, Type, &Length);
  if (Value == NULL) {
    return FALSE;
  }

  for (Index = 0; (Index < Length) && (Index + 1 < DestMax); Index++) {
    Destination[Index] = ((Value[Index] >= 0x20) && (Value[Index] <= 0x7E)) ? Value[Index] : L'?';
  }

  Destination[Index] = L'\0';

  return TRUE;
}

/**
  Copy an ASCII entry into a NUL terminated ASCII string.
  Unprintable bytes become '?'. SMBIOS takes its strings in ASCII, so
  they are taken straight from the EEPROM without the Unicode detour.

  @param[in]  Table         a validated table
  @param[in]  Type          TLV type code
  @param[out] Destination   output string
  @param[in]  DestMax       size of the output string in CHAR8, NUL included

  @return  TRUE when the entry exists (possibly empty).
**/
BOOLEAN
TlvInfoFindAscii (
  IN  CONST TLV_INFO_TABLE  *Table,
  IN  UINT8                 Type,
  OUT CHAR8                 *Destination,
  IN  UINTN                 DestMax
  )
{
  CONST UINT8  *Value;
  UINTN        Length;
  UINTN        Index;

  if ((Destination == NULL) || (DestMax == 0)) {
    return FALSE;
  }

  Destination[0] = '\0';

  Value = TlvInfoFind (Table, Type, &Length);
  if (Value == NULL) {
    return FALSE;
  }

  for (Index = 0; (Index < Length) && (Index + 1 < DestMax); Index++) {
    Destination[Index] = ((Value[Index] >= 0x20) && (Value[Index] <= 0x7E)) ? Value[Index] : '?';
  }

  Destination[Index] = '\0';

  return TRUE;
}
