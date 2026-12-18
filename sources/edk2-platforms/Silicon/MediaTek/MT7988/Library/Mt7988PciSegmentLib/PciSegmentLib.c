/** @file
  PciSegmentLib of the MT7988A: segment 0 is pcie3, and its configuration
  space is reached through the CFGNUM window of the controller (Mt7988PcieLib),
  not through ECAM.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Base.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/PciSegmentLib.h>
#include <Library/Mt7988PcieLib.h>

//
// Bits 63:32 and 31:28 (any segment but 0) must be clear, as well as the bits
// below the access size.
//
#define ASSERT_INVALID_PCI_SEGMENT_ADDRESS(A, M) \
  ASSERT (((A) & (0xfffffffff0000000ULL | (M))) == 0)

/**
  Nothing to do: the CFGNUM window is memory mapped and survives ExitBootServices.
**/
RETURN_STATUS
EFIAPI
PciSegmentRegisterForRuntimeAccess (
  IN UINTN  Address
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 0);
  return RETURN_SUCCESS;
}

UINT8
EFIAPI
PciSegmentRead8 (
  IN UINTN  Address
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 0);
  return Mt7988PcieConfigRead8 (Address);
}

UINT16
EFIAPI
PciSegmentRead16 (
  IN UINTN  Address
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 1);
  return Mt7988PcieConfigRead16 (Address);
}

UINT32
EFIAPI
PciSegmentRead32 (
  IN UINTN  Address
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 3);
  return Mt7988PcieConfigRead32 (Address);
}

UINT64
EFIAPI
PciSegmentRead64 (
  IN UINTN  Address
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 7);
  ASSERT ((Address & (UINTN)0x3) == 0);
  return LShiftU64 (Mt7988PcieConfigRead32 (Address + 4), 32) | Mt7988PcieConfigRead32 (Address);
}

UINT8
EFIAPI
PciSegmentWrite8 (
  IN UINTN  Address,
  IN UINT8  Value
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 0);
  return Mt7988PcieConfigWrite8 (Address, Value);
}

UINT16
EFIAPI
PciSegmentWrite16 (
  IN UINTN   Address,
  IN UINT16  Value
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 1);
  return Mt7988PcieConfigWrite16 (Address, Value);
}

UINT32
EFIAPI
PciSegmentWrite32 (
  IN UINTN   Address,
  IN UINT32  Value
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 3);
  return Mt7988PcieConfigWrite32 (Address, Value);
}

UINT64
EFIAPI
PciSegmentWrite64 (
  IN UINTN  Address,
  IN UINT64 Value
  )
{
  ASSERT_INVALID_PCI_SEGMENT_ADDRESS (Address, 7);
  ASSERT ((Address & (UINTN)0x3) == 0);
  Mt7988PcieConfigWrite32 (Address, (UINT32)Value);
  Mt7988PcieConfigWrite32 (Address + 4, (UINT32)RShiftU64 (Value, 32));
  return Value;
}

UINT8
EFIAPI
PciSegmentOr8 (
  IN UINTN  Address,
  IN UINT8  OrData
  )
{
  return PciSegmentWrite8 (Address, (UINT8)(PciSegmentRead8 (Address) | OrData));
}

UINT8
EFIAPI
PciSegmentAnd8 (
  IN UINTN  Address,
  IN UINT8  AndData
  )
{
  return PciSegmentWrite8 (Address, (UINT8)(PciSegmentRead8 (Address) & AndData));
}

UINT8
EFIAPI
PciSegmentAndThenOr8 (
  IN UINTN  Address,
  IN UINT8  AndData,
  IN UINT8  OrData
  )
{
  return PciSegmentWrite8 (Address, (UINT8)((PciSegmentRead8 (Address) & AndData) | OrData));
}

UINT8
EFIAPI
PciSegmentBitFieldRead8 (
  IN UINTN  Address,
  IN UINTN  StartBit,
  IN UINTN  EndBit
  )
{
  ASSERT (EndBit < sizeof (UINT8) * 8);
  return BitFieldRead8 (PciSegmentRead8 (Address), StartBit, EndBit);
}

UINT8
EFIAPI
PciSegmentBitFieldWrite8 (
  IN UINTN  Address,
  IN UINTN  StartBit,
  IN UINTN  EndBit,
  IN UINT8  Value
  )
{
  ASSERT (EndBit < sizeof (UINT8) * 8);
  return PciSegmentWrite8 (Address, BitFieldWrite8 (PciSegmentRead8 (Address), StartBit, EndBit, Value));
}

UINT8
EFIAPI
PciSegmentBitFieldOr8 (
  IN UINTN  Address,
  IN UINTN  StartBit,
  IN UINTN  EndBit,
  IN UINT8  OrData
  )
{
  ASSERT (EndBit < sizeof (UINT8) * 8);
  return PciSegmentWrite8 (Address, BitFieldOr8 (PciSegmentRead8 (Address), StartBit, EndBit, OrData));
}

UINT8
EFIAPI
PciSegmentBitFieldAnd8 (
  IN UINTN  Address,
  IN UINTN  StartBit,
  IN UINTN  EndBit,
  IN UINT8  AndData
  )
{
  ASSERT (EndBit < sizeof (UINT8) * 8);
  return PciSegmentWrite8 (Address, BitFieldAnd8 (PciSegmentRead8 (Address), StartBit, EndBit, AndData));
}

UINT8
EFIAPI
PciSegmentBitFieldAndThenOr8 (
  IN UINTN  Address,
  IN UINTN  StartBit,
  IN UINTN  EndBit,
  IN UINT8  AndData,
  IN UINT8  OrData
  )
{
  ASSERT (EndBit < sizeof (UINT8) * 8);
  return PciSegmentWrite8 (
           Address,
           BitFieldAndThenOr8 (PciSegmentRead8 (Address), StartBit, EndBit, AndData, OrData)
           );
}

UINT16
EFIAPI
PciSegmentOr16 (
  IN UINTN   Address,
  IN UINT16  OrData
  )
{
  return PciSegmentWrite16 (Address, (UINT16)(PciSegmentRead16 (Address) | OrData));
}

UINT16
EFIAPI
PciSegmentAnd16 (
  IN UINTN   Address,
  IN UINT16  AndData
  )
{
  return PciSegmentWrite16 (Address, (UINT16)(PciSegmentRead16 (Address) & AndData));
}

UINT16
EFIAPI
PciSegmentAndThenOr16 (
  IN UINTN   Address,
  IN UINT16  AndData,
  IN UINT16  OrData
  )
{
  return PciSegmentWrite16 (Address, (UINT16)((PciSegmentRead16 (Address) & AndData) | OrData));
}

UINT16
EFIAPI
PciSegmentBitFieldRead16 (
  IN UINTN  Address,
  IN UINTN  StartBit,
  IN UINTN  EndBit
  )
{
  ASSERT (EndBit < sizeof (UINT16) * 8);
  return BitFieldRead16 (PciSegmentRead16 (Address), StartBit, EndBit);
}

UINT16
EFIAPI
PciSegmentBitFieldWrite16 (
  IN UINTN   Address,
  IN UINTN   StartBit,
  IN UINTN   EndBit,
  IN UINT16  Value
  )
{
  ASSERT (EndBit < sizeof (UINT16) * 8);
  return PciSegmentWrite16 (Address, BitFieldWrite16 (PciSegmentRead16 (Address), StartBit, EndBit, Value));
}

UINT16
EFIAPI
PciSegmentBitFieldOr16 (
  IN UINTN   Address,
  IN UINTN   StartBit,
  IN UINTN   EndBit,
  IN UINT16  OrData
  )
{
  ASSERT (EndBit < sizeof (UINT16) * 8);
  return PciSegmentWrite16 (Address, BitFieldOr16 (PciSegmentRead16 (Address), StartBit, EndBit, OrData));
}

UINT16
EFIAPI
PciSegmentBitFieldAnd16 (
  IN UINTN   Address,
  IN UINTN   StartBit,
  IN UINTN   EndBit,
  IN UINT16  AndData
  )
{
  ASSERT (EndBit < sizeof (UINT16) * 8);
  return PciSegmentWrite16 (Address, BitFieldAnd16 (PciSegmentRead16 (Address), StartBit, EndBit, AndData));
}

UINT16
EFIAPI
PciSegmentBitFieldAndThenOr16 (
  IN UINTN   Address,
  IN UINTN   StartBit,
  IN UINTN   EndBit,
  IN UINT16  AndData,
  IN UINT16  OrData
  )
{
  ASSERT (EndBit < sizeof (UINT16) * 8);
  return PciSegmentWrite16 (
           Address,
           BitFieldAndThenOr16 (PciSegmentRead16 (Address), StartBit, EndBit, AndData, OrData)
           );
}

UINT32
EFIAPI
PciSegmentOr32 (
  IN UINTN   Address,
  IN UINT32  OrData
  )
{
  return PciSegmentWrite32 (Address, PciSegmentRead32 (Address) | OrData);
}

UINT32
EFIAPI
PciSegmentAnd32 (
  IN UINTN   Address,
  IN UINT32  AndData
  )
{
  return PciSegmentWrite32 (Address, PciSegmentRead32 (Address) & AndData);
}

UINT32
EFIAPI
PciSegmentAndThenOr32 (
  IN UINTN   Address,
  IN UINT32  AndData,
  IN UINT32  OrData
  )
{
  return PciSegmentWrite32 (Address, (PciSegmentRead32 (Address) & AndData) | OrData);
}

UINT32
EFIAPI
PciSegmentBitFieldRead32 (
  IN UINTN  Address,
  IN UINTN  StartBit,
  IN UINTN  EndBit
  )
{
  ASSERT (EndBit < sizeof (UINT32) * 8);
  return BitFieldRead32 (PciSegmentRead32 (Address), StartBit, EndBit);
}

UINT32
EFIAPI
PciSegmentBitFieldWrite32 (
  IN UINTN   Address,
  IN UINTN   StartBit,
  IN UINTN   EndBit,
  IN UINT32  Value
  )
{
  ASSERT (EndBit < sizeof (UINT32) * 8);
  return PciSegmentWrite32 (Address, BitFieldWrite32 (PciSegmentRead32 (Address), StartBit, EndBit, Value));
}

UINT32
EFIAPI
PciSegmentBitFieldOr32 (
  IN UINTN   Address,
  IN UINTN   StartBit,
  IN UINTN   EndBit,
  IN UINT32  OrData
  )
{
  ASSERT (EndBit < sizeof (UINT32) * 8);
  return PciSegmentWrite32 (Address, BitFieldOr32 (PciSegmentRead32 (Address), StartBit, EndBit, OrData));
}

UINT32
EFIAPI
PciSegmentBitFieldAnd32 (
  IN UINTN   Address,
  IN UINTN   StartBit,
  IN UINTN   EndBit,
  IN UINT32  AndData
  )
{
  ASSERT (EndBit < sizeof (UINT32) * 8);
  return PciSegmentWrite32 (Address, BitFieldAnd32 (PciSegmentRead32 (Address), StartBit, EndBit, AndData));
}

UINT32
EFIAPI
PciSegmentBitFieldAndThenOr32 (
  IN UINTN   Address,
  IN UINTN   StartBit,
  IN UINTN   EndBit,
  IN UINT32  AndData,
  IN UINT32  OrData
  )
{
  ASSERT (EndBit < sizeof (UINT32) * 8);
  return PciSegmentWrite32 (
           Address,
           BitFieldAndThenOr32 (PciSegmentRead32 (Address), StartBit, EndBit, AndData, OrData)
           );
}

/**
  Read a range of the configuration space. Bytes up to the next 32-bit
  boundary and a trailing remainder are read one by one.
**/
RETURN_STATUS
EFIAPI
PciSegmentReadBuffer (
  IN UINTN  StartAddress,
  IN UINTN  Size,
  OUT VOID  *Buffer
  )
{
  UINTN  Address;
  UINT8  *Data;

  if ((Buffer == NULL) || (Size == 0)) {
    return RETURN_INVALID_PARAMETER;
  }

  Address = StartAddress;
  Data    = Buffer;
  while ((Size > 0) && ((Address & 0x3) != 0)) {
    *Data++ = PciSegmentRead8 (Address++);
    Size--;
  }

  while (Size >= 4) {
    *(UINT32 *)(VOID *)Data = PciSegmentRead32 (Address);
    Data    += 4;
    Address += 4;
    Size    -= 4;
  }

  while (Size > 0) {
    *Data++ = PciSegmentRead8 (Address++);
    Size--;
  }

  return RETURN_SUCCESS;
}

/**
  Write a range of the configuration space, the mirror of PciSegmentReadBuffer().
**/
RETURN_STATUS
EFIAPI
PciSegmentWriteBuffer (
  IN UINTN  StartAddress,
  IN UINTN  Size,
  IN VOID   *Buffer
  )
{
  UINTN  Address;
  UINT8  *Data;

  if ((Buffer == NULL) || (Size == 0)) {
    return RETURN_INVALID_PARAMETER;
  }

  Address = StartAddress;
  Data    = Buffer;
  while ((Size > 0) && ((Address & 0x3) != 0)) {
    PciSegmentWrite8 (Address++, *Data++);
    Size--;
  }

  while (Size >= 4) {
    PciSegmentWrite32 (Address, *(UINT32 *)(VOID *)Data);
    Data    += 4;
    Address += 4;
    Size    -= 4;
  }

  while (Size > 0) {
    PciSegmentWrite8 (Address++, *Data++);
    Size--;
  }

  return RETURN_SUCCESS;
}
