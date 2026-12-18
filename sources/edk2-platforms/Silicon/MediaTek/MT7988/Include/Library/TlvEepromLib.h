/** @file
  Reader and writer for EEPROMs formatted as an ONIE TlvInfo table.

  Format (ONIE design specification, "TLV EEPROM Format"):

    0x00  "TlvInfo" + NUL     8 bytes
    0x08  version             0x01
    0x09  TLV info length     big-endian, bytes after the header, CRC included
    0x0B  TLV entries         type (1), length (1), value (length)
    ...   CRC-32 TLV          type 0xFE, length 4, CRC-32 (big-endian) of all
                              the bytes before the CRC value itself
    ...   0xFF up to the end of the EEPROM

  Writing (TlvInfoStart / TlvInfoAppend / TlvInfoFinish) follows the layout
  rules of U-Boot's cmd/tlv_eeprom (update_crc): the entries keep their
  order, the CRC entry is always last and gets no alignment padding.

  Pure parser: knows nothing about I2C or any other transport.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef TLV_EEPROM_LIB_H_
#define TLV_EEPROM_LIB_H_

#include <Uefi/UefiBaseType.h>

#define TLV_INFO_SIGNATURE_SIZE   8      // "TlvInfo" followed by NUL
#define TLV_INFO_VERSION_1        0x01
#define TLV_INFO_HEADER_SIZE      11
//
// The CRC entry: type, length, the four bytes of the value.
//
#define TLV_INFO_CRC_ENTRY_SIZE   6
//
// One length byte per entry.
//
#define TLV_INFO_VALUE_MAX_LEN    255
//
// Limit of the ONIE readers (TLV_INFO_MAX_LEN): header plus TLV area.
//
#define TLV_INFO_MAX_LEN          2048

//
// TLV type codes of the ONIE design specification.
//
#define TLV_CODE_PRODUCT_NAME    0x21
#define TLV_CODE_PART_NUMBER     0x22
#define TLV_CODE_SERIAL_NUMBER   0x23
#define TLV_CODE_MAC_BASE        0x24
#define TLV_CODE_MANUF_DATE      0x25
#define TLV_CODE_DEVICE_VERSION  0x26
#define TLV_CODE_LABEL_REVISION  0x27
#define TLV_CODE_PLATFORM_NAME   0x28
#define TLV_CODE_ONIE_VERSION    0x29
#define TLV_CODE_MAC_SIZE        0x2A
#define TLV_CODE_MANUF_NAME      0x2B
#define TLV_CODE_MANUF_COUNTRY   0x2C
#define TLV_CODE_VENDOR_NAME     0x2D
#define TLV_CODE_DIAG_VERSION    0x2E
#define TLV_CODE_SERVICE_TAG     0x2F
#define TLV_CODE_VENDOR_EXT      0xFD
#define TLV_CODE_CRC_32          0xFE

//
// Size of a base MAC address: six bytes in the EEPROM, 17 characters as
// "XX:XX:XX:XX:XX:XX" plus the terminator.
//
#define TLV_MAC_BYTES            6
#define TLV_MAC_CHARS            17

///
/// A validated table. The entries are addressed through the original buffer,
/// which must stay alive while the table is in use.
///
typedef struct {
  CONST UINT8   *Tlv;        // first entry, right after the header
  UINTN          TlvLength;  // bytes up to (not including) the CRC entry
  UINT32         Crc;        // CRC-32 stored in the last entry
} TLV_INFO_TABLE;

/**
  Validate a TlvInfo image: header, entry boundaries, CRC-32 of the table.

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
  );

/**
  Validate the layout of a TlvInfo image without comparing its CRC-32.

  @return  TRUE when the header is sound, the entries end exactly at a CRC
            entry, and the entries can be walked.
**/
BOOLEAN
TlvInfoParseLayout (
  IN  CONST UINT8      *Eeprom,
  IN  UINTN            EepromSize,
  OUT TLV_INFO_TABLE   *Table
  );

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
  );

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
  );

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
  );

/**
  Tell a blank EEPROM from a programmed one.

  @return  TRUE when every byte is 0x00 or 0xFF (erased, zeroed, or both).
**/
BOOLEAN
TlvInfoIsBlank (
  IN CONST UINT8  *Eeprom,
  IN UINTN        EepromSize
  );

/**
  Start a new table: the header, no entries. Add the entries with
  TlvInfoAppend(), close the table with TlvInfoFinish().
**/
VOID
TlvInfoStart (
  OUT UINT8  *Eeprom
  );

/**
  Append an entry to a table started with TlvInfoStart().

  @param[in,out]  Eeprom      the image
  @param[in]      EepromSize  bytes available at Eeprom
  @param[in]      Type        TLV type code
  @param[in]      Value       the raw value, NULL allowed for Length 0
  @param[in]      Length      bytes at Value, 0..TLV_INFO_VALUE_MAX_LEN

  @return  TRUE when the entry was added. FALSE when the arguments are bad or
            there is no room for it together with the CRC entry that
            TlvInfoFinish() appends.
**/
BOOLEAN
TlvInfoAppend (
  IN OUT UINT8       *Eeprom,
  IN     UINTN       EepromSize,
  IN     UINT8       Type,
  IN CONST UINT8     *Value   OPTIONAL,
  IN     UINTN       Length
  );

/**
  Close a table: append the CRC-32 entry over the header and all entries.
  The caller provides the room TlvInfoAppend() has reserved.

  @param[in,out]  Eeprom  the image

  @return  length of the image in bytes: the header and all entries, the CRC
            entry included. This is what has to be written to the EEPROM.
**/
UINTN
TlvInfoFinish (
  IN OUT UINT8  *Eeprom
  );

/**
  Recompute the CRC-32 entry of a complete image whose layout is sound: the
  work of TlvInfoFinish(), or a table whose sum went wrong on its own.

  @param[in,out]  Eeprom     the image
  @param[in]      EepromSize bytes available at Eeprom
  @param[out]     CrcOffset  where the four bytes of the sum are, optional

  @return  TRUE when the layout is sound and the sum is correct now.
**/
BOOLEAN
TlvInfoFixCrc (
  IN OUT UINT8   *Eeprom,
  IN     UINTN   EepromSize,
  OUT UINTN      *CrcOffset  OPTIONAL
  );

/**
  Parse a MAC address. Accepted spellings: "XX:XX:XX:XX:XX:XX", the same
  with '-' instead of ':', or without separators, in any case. The address
  must be a unicast one (the rule of U-Boot's is_valid_ethaddr): not
  00:00:00:00:00:00, not broadcast, no multicast bit.

  @param[in]  Text  NUL terminated
  @param[out] Mac   the six bytes

  @return  TRUE when Text is such an address.
**/
BOOLEAN
TlvInfoParseMac (
  IN  CONST CHAR16  *Text,
  OUT UINT8         Mac[TLV_MAC_BYTES]
  );

/**
  Format a MAC address as "XX:XX:XX:XX:XX:XX".

  @param[out] Text  TLV_MAC_CHARS characters plus the terminator
**/
VOID
TlvInfoFormatMac (
  IN  CONST UINT8  Mac[TLV_MAC_BYTES],
  OUT CHAR16       Text[TLV_MAC_CHARS + 1]
  );

/**
  Copy a Unicode string into an ASCII value of an entry: leading and
  trailing spaces are dropped, characters outside the printable ASCII range
  are dropped altogether (the EEPROM format has no way to keep them).

  @param[in]  Source       NUL terminated
  @param[out] Destination  the ASCII string, NUL terminated
  @param[in]  DestMax      size of Destination in bytes, the terminator included

  @return  number of bytes written, at most DestMax - 1
**/
UINTN
TlvInfoCopyAscii (
  IN  CONST CHAR16  *Source   OPTIONAL,
  OUT CHAR8         *Destination,
  IN  UINTN         DestMax
  );

#endif // TLV_EEPROM_LIB_H_
