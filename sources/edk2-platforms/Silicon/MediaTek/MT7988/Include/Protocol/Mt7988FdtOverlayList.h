/** @file
  The overlays a platform wants applied to the DTB FdtPlatformDxe publishes.

  Copyright (c) 2026, Netrix Team

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#ifndef MT7988_FDT_OVERLAY_LIST_PROTOCOL_H_
#define MT7988_FDT_OVERLAY_LIST_PROTOCOL_H_

#include <Uefi.h>

///
/// Overlays applied to the firmware DTB before it is handed to the OS loader,
/// in the order listed. Each GUID names a RAW file of a firmware volume that
/// holds one compiled overlay (a DeviceTree module with RuleOverride = DTB).
/// The platform installs the protocol with a list of its own and may change
/// the list while the user is in Setup: FdtPlatformDxe reads it once, at
/// ReadyToBoot. Overlays found on the boot medium (\dtb\overlays) are applied
/// after these; an override from the boot medium replaces the firmware DTB as
/// a whole, these overlays included.
///
typedef struct {
  UINT32    Count;
  EFI_GUID  *Guids;
} MT7988_FDT_OVERLAY_LIST;

extern EFI_GUID  gMt7988FdtOverlayListProtocolGuid;

#endif // MT7988_FDT_OVERLAY_LIST_PROTOCOL_H_
