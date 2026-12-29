/** @file
 *
 *  Flattened Device Tree platform driver.
 *
 *  Publishes the board DTB (compiled into the firmware volume) as the EFI
 *  configuration table for the OS loader, as the EBBR model expects: GRUB
 *  and the kernel EFI stub take the device tree from there when the loader
 *  does not supply one of its own.
 *
 *  The platform may publish gMt7988FdtOverlayListProtocolGuid with the
 *  overlays selected for the board ("Board Options" of BPI-R4). They are
 *  compiled into the firmware volume and are merged into the firmware DTB
 *  at ReadyToBoot, before any loader is started.
 *
 *  When a boot loader is started, the file system it was loaded from is
 *  searched for an override and overlays:
 *    \\dtb\\<PcdDeviceTreeName>.dtb   replaces the firmware DTB, overlays of
 *                                 the platform included
 *    \\dtb\\overlays\\*.dtbo          applied on top, in directory order
 *    \\dtb\\overlays\\<name>\\*.dtbo  applied after the common ones
 *
 *  Copyright (c) 2026, Netrix Team
 *  Copyright (c) 2023-2025, Mario Bălănică <mariobalanica02@gmail.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Protocol/LoadedImage.h>
#include <Protocol/Mt7988FdtOverlayList.h>
#include <Protocol/SimpleFileSystem.h>

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/DxeServicesLib.h>
#include <Library/FdtLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiLib.h>

#include <Guid/Fdt.h>
#include <Guid/FileInfo.h>

#define MAX_PATH_LENGTH  512

//
// The FDT ends with a strings block.
// See https://devicetree-specification.readthedocs.io/en/stable/flattened-format.html
//
#define FdtUsedSize(Fdt)  (FdtOffsetDtStrings (Fdt) + FdtSizeDtStrings (Fdt))

STATIC  VOID   *mPlatformFdt;
STATIC  VOID   *mLoadedImageEventRegistration;
STATIC  CHAR16  mDtbOverridePath[MAX_PATH_LENGTH];
STATIC  CHAR16  mDtbOverlayPaths[2][MAX_PATH_LENGTH];

/**
  Case-insensitive comparison of two strings.
**/
STATIC
INTN
StriCmp (
  IN CONST  CHAR16  *String1,
  IN CONST  CHAR16  *String2
  )
{
  while ((*String1 != L'\0') && (CharToUpper (*String1) == CharToUpper (*String2))) {
    String1++;
    String2++;
  }

  return CharToUpper (*String1) - CharToUpper (*String2);
}

/**
  Case-insensitive comparison of the end of a string with an extension.
**/
STATIC
BOOLEAN
StrEndsWith (
  IN CONST  CHAR16  *String,
  IN CONST  CHAR16  *Extension
  )
{
  UINTN  StringLength    = StrLen (String);
  UINTN  ExtensionLength = StrLen (Extension);

  if (StringLength < ExtensionLength) {
    return FALSE;
  }

  return StriCmp (String + StringLength - ExtensionLength, Extension) == 0;
}

/**
  Copy an FDT into a fresh buffer of the given size, growing it if needed.
**/
STATIC
EFI_STATUS
FdtOpenIntoAlloc (
  IN OUT  VOID   **Fdt,
  IN OUT  VOID   **DestinationFdt  OPTIONAL,
  IN      UINTN  Size
  )
{
  VOID  *NewFdt;
  INTN  Ret;

  NewFdt = AllocatePool (Size);
  if (NewFdt == NULL) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Not enough resources to reallocate FDT (%d bytes).\n", Size));
    return EFI_OUT_OF_RESOURCES;
  }

  Ret = FdtOpenInto (*Fdt, NewFdt, Size);
  if (Ret != 0) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to copy FDT. Ret=%a\n", FdtStrerror (Ret)));
    FreePool (NewFdt);
    return EFI_LOAD_ERROR;
  }

  if (DestinationFdt != NULL) {
    *DestinationFdt = NewFdt;
  } else {
    FreePool (*Fdt);
    *Fdt = NewFdt;
  }

  return EFI_SUCCESS;
}

/**
  Read a DTB (or DTBO) file from a volume and check its header.
**/
STATIC
EFI_STATUS
ReadFdtFromFilePath (
  IN      EFI_FILE_PROTOCOL  *Root,
  IN      CHAR16             *Path,
  IN OUT  UINTN              *FileSize  OPTIONAL,
  IN OUT  VOID               **Fdt
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *File;
  UINTN              FileBufferSize;
  UINTN              FileInfoSize;
  EFI_FILE_INFO      *FileInfo = NULL;
  INT32              Ret;

  *Fdt = NULL;

  Status = Root->Open (Root, &File, Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    DEBUG ((
      Status == EFI_NOT_FOUND ? DEBUG_VERBOSE : DEBUG_ERROR,
      "FdtPlatform: Couldn't open '%s'. Status=%r\n",
      Path,
      Status
      ));
    return Status;
  }

  if (FileSize == NULL) {
    FileInfoSize = 0;
    Status       = File->GetInfo (File, &gEfiFileInfoGuid, &FileInfoSize, NULL);
    if (EFI_ERROR (Status) && (FileInfoSize == 0)) {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to get '%s' file info size. Status=%r\n", Path, Status));
      goto Exit;
    }

    FileInfo = AllocatePool (FileInfoSize);
    if (FileInfo == NULL) {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: Not enough resources for '%s' file info (%d bytes).\n", Path, FileInfoSize));
      Status = EFI_OUT_OF_RESOURCES;
      goto Exit;
    }

    Status = File->GetInfo (File, &gEfiFileInfoGuid, &FileInfoSize, FileInfo);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to get '%s' file info. Status=%r\n", Path, Status));
      goto Exit;
    }

    FileBufferSize = FileInfo->FileSize;
  } else {
    FileBufferSize = *FileSize;
  }

  *Fdt = AllocatePool (FileBufferSize);
  if (*Fdt == NULL) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Not enough resources for '%s' file buffer (%d bytes).\n", Path, FileBufferSize));
    Status = EFI_OUT_OF_RESOURCES;
    goto Exit;
  }

  Status = File->Read (File, &FileBufferSize, *Fdt);
  if (EFI_ERROR (Status)) {
    if (FileSize != NULL) {
      *FileSize = FileBufferSize;
    }

    DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to read '%s' (%d bytes). Status=%r\n", Path, FileBufferSize, Status));
    goto Exit;
  }

  Ret = FdtCheckHeader (*Fdt);
  if (Ret != 0) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: '%s' has an invalid header! Ret=%a\n", Path, FdtStrerror (Ret)));
    Status = EFI_LOAD_ERROR;
    goto Exit;
  }

Exit:
  Root->Close (File);
  if (FileInfo != NULL) {
    FreePool (FileInfo);
  }

  if (EFI_ERROR (Status) && (*Fdt != NULL)) {
    FreePool (*Fdt);
    *Fdt = NULL;
  }

  return Status;
}

/**
  Apply one overlay to the FDT, growing the FDT buffer when the overlay
  does not fit. EFI_LOAD_ERROR means the FDT is damaged and must not be used.
**/
STATIC
EFI_STATUS
ApplyOverlay (
  IN OUT  VOID   **Fdt,
  IN      VOID   *FdtOverlay,
  IN      UINTN  OverlaySize
  )
{
  EFI_STATUS  Status;
  INT32       Ret;

  if (FdtUsedSize (*Fdt) + OverlaySize >= FdtTotalSize (*Fdt)) {
    //
    // Expand the buffer by at least 8 KB, so we don't end up
    // reallocating for every small overlay.
    //
    Status = FdtOpenIntoAlloc (Fdt, NULL, FdtTotalSize (*Fdt) + MAX (OverlaySize, SIZE_8KB));
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  Ret = FdtOverlayApply (*Fdt, FdtOverlay);
  if (Ret != 0) {
    DEBUG ((
      DEBUG_ERROR,
      "FdtPlatform: Failed to apply overlay (%d bytes). Ret=%a\n",
      OverlaySize,
      FdtStrerror (Ret)
      ));
    if (Ret == -FDT_ERR_NOSPACE) {
      DEBUG ((
        DEBUG_ERROR,
        "FdtPlatform:   FDT bytes used: %d, total: %d\n",
        FdtUsedSize (*Fdt),
        FdtTotalSize (*Fdt)
        ));
    }

    return EFI_LOAD_ERROR;
  }

  return EFI_SUCCESS;
}

/**
  Apply every *.dtbo of a directory to the FDT, growing the FDT buffer
  when an overlay does not fit.
**/
STATIC
EFI_STATUS
InstallOverlaysFromDirectoryPath (
  IN      EFI_FILE_PROTOCOL  *Root,
  IN      CHAR16             *Path,
  IN OUT  VOID               **Fdt,
  IN OUT  UINTN              *OverlaysCount
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *Dir;
  UINTN              DirEntryInfoSize;
  UINTN              CurrentInfoSize;
  EFI_FILE_INFO      *DirEntryInfo;
  VOID               *FdtOverlay;

  Status = Root->Open (Root, &Dir, Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    DEBUG ((
      Status == EFI_NOT_FOUND ? DEBUG_VERBOSE : DEBUG_ERROR,
      "FdtPlatform: Couldn't open directory '%s'. Status=%r\n",
      Path,
      Status
      ));
    return Status;
  }

  DirEntryInfoSize = sizeof (EFI_FILE_INFO) + MAX_PATH_LENGTH;
  DirEntryInfo     = AllocatePool (DirEntryInfoSize);
  if (DirEntryInfo == NULL) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Not enough resources for '%s' directory entry info.\n", Path));
    Root->Close (Dir);
    return EFI_OUT_OF_RESOURCES;
  }

  DEBUG ((DEBUG_INFO, "FdtPlatform: Processing overlays in directory '%s'\n", Path));

  while (TRUE) {
    CurrentInfoSize = DirEntryInfoSize;
    Status          = Dir->Read (Dir, &CurrentInfoSize, (VOID *)DirEntryInfo);
    if (EFI_ERROR (Status) || (CurrentInfoSize == 0)) {
      // End of directory.
      break;
    }

    if ((DirEntryInfo->Attribute & EFI_FILE_DIRECTORY) != 0) {
      continue;
    }

    if (!StrEndsWith (DirEntryInfo->FileName, L".dtbo")) {
      continue;
    }

    DEBUG ((DEBUG_INFO, "FdtPlatform: Applying overlay '%s\\%s'\n", Path, DirEntryInfo->FileName));

    Status = ReadFdtFromFilePath (Dir, DirEntryInfo->FileName, &DirEntryInfo->FileSize, &FdtOverlay);
    if (EFI_ERROR (Status)) {
      if (Status == EFI_OUT_OF_RESOURCES) {
        break;
      }

      continue;
    }

    Status = ApplyOverlay (Fdt, FdtOverlay, DirEntryInfo->FileSize);
    FreePool (FdtOverlay);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: Giving up on '%s\\%s'.\n", Path, DirEntryInfo->FileName));

      //
      // Out of resources, or the FDT is damaged and we can't continue.
      //
      break;
    }

    *OverlaysCount += 1;
  }

  FreePool (DirEntryInfo);
  Root->Close (Dir);

  return Status;
}

/**
  Look for a base DTB override and overlays on a file system and publish
  the result as the configuration table.
**/
STATIC
EFI_STATUS
FdtPlatformProcessFileSystem (
  IN  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *FileSystem
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *Root;
  UINTN              Index;
  VOID               *Fdt          = NULL;
  VOID               *NewFdt       = NULL;
  VOID               *FdtToInstall = NULL;
  UINTN              OverlaysCount = 0;
  INT32              Ret;

  Status = FileSystem->OpenVolume (FileSystem, &Root);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to open volume. Status=%r\n", Status));
    return Status;
  }

  //
  // Look for a base FDT override, otherwise start from the firmware FDT.
  //
  Status = ReadFdtFromFilePath (Root, mDtbOverridePath, NULL, &Fdt);
  if (!EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "FdtPlatform: Loaded FDT override '%s'.\n", mDtbOverridePath));
  } else {
    Fdt    = mPlatformFdt;
    Status = EFI_SUCCESS;
  }

  if (Fdt == NULL) {
    Root->Close (Root);
    return EFI_NOT_FOUND;
  }

  //
  // Clone the FDT so that we can fall back to the original one
  // in case it gets damaged by an overlay.
  //
  Status = FdtOpenIntoAlloc (&Fdt, &NewFdt, FdtTotalSize (Fdt));
  if (EFI_ERROR (Status)) {
    Root->Close (Root);
    return Status;
  }

  //
  // Apply the overlays; a damaged FDT stops the processing, other
  // errors are not fatal.
  //
  for (Index = 0; Index < ARRAY_SIZE (mDtbOverlayPaths); Index++) {
    Status = InstallOverlaysFromDirectoryPath (Root, mDtbOverlayPaths[Index], &NewFdt, &OverlaysCount);
    if ((Status == EFI_LOAD_ERROR) || (Status == EFI_OUT_OF_RESOURCES)) {
      break;
    }

    Status = EFI_SUCCESS;
  }

  //
  // Use the new FDT if it overrides the firmware default and/or has
  // overlays installed.
  //
  if (!EFI_ERROR (Status)) {
    Ret = FdtCheckHeader (NewFdt);
    if (Ret == 0) {
      if ((Fdt != mPlatformFdt) || (OverlaysCount > 0)) {
        FdtToInstall = NewFdt;
        DEBUG ((DEBUG_INFO, "FdtPlatform: Using FDT with %d overlays merged.\n", OverlaysCount));
      }
    } else {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: New FDT has an invalid header! Ret=%a\n", FdtStrerror (Ret)));
    }
  }

  if (FdtToInstall != NewFdt) {
    FreePool (NewFdt);
  }

  //
  // In case the new FDT was unsuitable, fall back to the override
  // without overlays, if there was one.
  //
  if (Fdt != mPlatformFdt) {
    if (FdtToInstall == NULL) {
      FdtToInstall = Fdt;
      DEBUG ((DEBUG_INFO, "FdtPlatform: Using original FDT without overlays.\n"));
    } else {
      FreePool (Fdt);
    }
  }

  if (FdtToInstall != NULL) {
    Status = gBS->InstallConfigurationTable (&gFdtTableGuid, FdtToInstall);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to install the new FDT as config table. Status=%r\n", Status));
      if (FdtToInstall != mPlatformFdt) {
        FreePool (FdtToInstall);
      }
    } else {
      Status = EFI_SUCCESS;
    }
  } else {
    Status = EFI_NOT_FOUND;
  }

  Root->Close (Root);
  return Status;
}

/**
  Size of a device path up to (but excluding) the last node.
**/
STATIC
UINTN
GetParentDevicePathSize (
  IN CONST  EFI_DEVICE_PATH_PROTOCOL  *DevicePath
  )
{
  CONST EFI_DEVICE_PATH_PROTOCOL  *Node;

  if ((DevicePath == NULL) || IsDevicePathEnd (DevicePath)) {
    return 0;
  }

  Node = DevicePath;

  while (!IsDevicePathEnd (NextDevicePathNode (Node))) {
    Node = NextDevicePathNode (Node);
  }

  return (UINTN)((UINT8 *)Node - (UINT8 *)DevicePath);
}

/**
  Find the file system a loaded image came from and process it.
**/
STATIC
EFI_STATUS
FdtPlatformProcessLoadedImage (
  IN  EFI_LOADED_IMAGE_PROTOCOL  *LoadedImage
  )
{
  EFI_STATUS                       Status;
  EFI_DEVICE_PATH_PROTOCOL         *ImageDevicePath;
  UINTN                            DevicePathSize;
  EFI_DEVICE_PATH_PROTOCOL         *DevicePath;
  EFI_HANDLE                       *Handles;
  UINTN                            HandleCount;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *FileSystem;

  if ((LoadedImage == NULL) || (LoadedImage->DeviceHandle == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  ImageDevicePath = DevicePathFromHandle (LoadedImage->DeviceHandle);
  if (ImageDevicePath == NULL) {
    return EFI_NOT_FOUND;
  }

  DevicePathSize = GetParentDevicePathSize (ImageDevicePath);
  if (DevicePathSize == 0) {
    DevicePathSize = GetDevicePathSize (ImageDevicePath);
  }

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleFileSystemProtocolGuid,
                  NULL,
                  &HandleCount,
                  &Handles
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EFI_NOT_FOUND;

  for (Index = 0; Index < HandleCount; Index++) {
    DevicePath = DevicePathFromHandle (Handles[Index]);
    if (DevicePath == NULL) {
      continue;
    }

    if (CompareMem (DevicePath, ImageDevicePath, DevicePathSize) != 0) {
      continue;
    }

    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiSimpleFileSystemProtocolGuid,
                    (VOID **)&FileSystem
                    );
    if (EFI_ERROR (Status)) {
      continue;
    }

    Status = FdtPlatformProcessFileSystem (FileSystem);
    if (Status == EFI_NOT_FOUND) {
      // Nothing to override on this file system.
      continue;
    }

    break;
  }

  FreePool (Handles);

  return Status;
}

STATIC
VOID
EFIAPI
NotifyLoadedImage (
  IN  EFI_EVENT  Event,
  IN  VOID       *Context
  )
{
  EFI_STATUS                 Status;
  EFI_HANDLE                 *Handles;
  UINTN                      HandleCount;
  EFI_LOADED_IMAGE_PROTOCOL  *LoadedImage;

  while (TRUE) {
    Status = gBS->LocateHandleBuffer (
                    ByRegisterNotify,
                    NULL,
                    mLoadedImageEventRegistration,
                    &HandleCount,
                    &Handles
                    );
    if (EFI_ERROR (Status)) {
      if (Status != EFI_NOT_FOUND) {
        DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to locate gEfiLoadedImageProtocolGuid. Status=%r\n", Status));
      }

      break;
    }

    Status = gBS->HandleProtocol (
                    Handles[0],
                    &gEfiLoadedImageProtocolGuid,
                    (VOID **)&LoadedImage
                    );
    FreePool (Handles);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to get gEfiLoadedImageProtocolGuid. Status=%r\n", Status));
      break;
    }

    FdtPlatformProcessLoadedImage (LoadedImage);
  }
}

/**
  Load the board DTB from the firmware volume.
**/
STATIC
EFI_STATUS
LoadPlatformFdt (
  OUT  VOID  **PlatformFdt
  )
{
  EFI_STATUS  Status;
  VOID        *Fdt;
  UINTN       FdtSize;
  INT32       Ret;

  Status = GetSectionFromAnyFv (
             (CONST EFI_GUID *)PcdGetPtr (PcdDeviceTreeFileGuid),
             EFI_SECTION_RAW,
             0,
             &Fdt,
             &FdtSize
             );
  if (EFI_ERROR (Status)) {
    return EFI_NOT_FOUND;
  }

  Ret = FdtCheckHeader (Fdt);
  if (Ret != 0) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Firmware FDT has an invalid header! Ret=%a\n", FdtStrerror (Ret)));
    return EFI_NOT_FOUND;
  }

  //
  // Work on a copy with room for the overlays.
  //
  *PlatformFdt = NULL;
  return FdtOpenIntoAlloc (&Fdt, PlatformFdt, FdtTotalSize (Fdt) + SIZE_64KB);
}

/**
  Merge the overlays the platform selected for the board into the firmware
  DTB and publish the result. Runs once, at ReadyToBoot: the selection can be
  changed in Setup, which runs before.
**/
STATIC
VOID
ApplyFirmwareOverlays (
  VOID
  )
{
  MT7988_FDT_OVERLAY_LIST  *List;
  EFI_STATUS               Status;
  VOID                     *FdtOverlay;
  UINTN                    OverlaySize;
  UINTN                    Index;
  UINTN                    OverlaysCount = 0;

  Status = gBS->LocateProtocol (&gMt7988FdtOverlayListProtocolGuid, NULL, (VOID **)&List);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "FdtPlatform: The platform selected no firmware overlays.\n"));
    return;
  }

  for (Index = 0; Index < List->Count; Index++) {
    Status = GetSectionFromAnyFv (&List->Guids[Index], EFI_SECTION_RAW, 0, &FdtOverlay, &OverlaySize);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: Overlay %g is not in the firmware. Status=%r\n", &List->Guids[Index], Status));
      continue;
    }

    Status = ApplyOverlay (&mPlatformFdt, FdtOverlay, OverlaySize);
    FreePool (FdtOverlay);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "FdtPlatform: Firmware overlay %g could not be applied.\n", &List->Guids[Index]));
      //
      // The DTB may be damaged: publish the firmware DTB as it was compiled.
      //
      FreePool (mPlatformFdt);
      if (EFI_ERROR (LoadPlatformFdt (&mPlatformFdt))) {
        mPlatformFdt = NULL;
        return;
      }

      break;
    }

    OverlaysCount++;
  }

  Status = gBS->InstallConfigurationTable (&gFdtTableGuid, mPlatformFdt);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to publish the firmware DTB with %d overlays. Status=%r\n", OverlaysCount, Status));
  } else {
    DEBUG ((DEBUG_INFO, "FdtPlatform: Firmware DTB published with %d overlays merged.\n", OverlaysCount));
  }
}

STATIC
VOID
EFIAPI
NotifyReadyToBoot (
  IN  EFI_EVENT  Event,
  IN  VOID       *Context
  )
{
  CONST CHAR8  *FdtName;

  gBS->CloseEvent (Event);

  FdtName = (CONST CHAR8 *)PcdGetPtr (PcdDeviceTreeName);

  UnicodeSPrint (mDtbOverridePath, sizeof (mDtbOverridePath), L"\\dtb\\%a.dtb", FdtName);
  UnicodeSPrint (mDtbOverlayPaths[0], sizeof (mDtbOverlayPaths[0]), L"\\dtb\\overlays");
  UnicodeSPrint (mDtbOverlayPaths[1], sizeof (mDtbOverlayPaths[1]), L"\\dtb\\overlays\\%a", FdtName);

  ApplyFirmwareOverlays ();

  EfiCreateProtocolNotifyEvent (
    &gEfiLoadedImageProtocolGuid,
    TPL_CALLBACK,
    NotifyLoadedImage,
    NULL,
    &mLoadedImageEventRegistration
    );
}

STATIC
VOID
EFIAPI
NotifyExitBootServices (
  IN  EFI_EVENT  Event,
  IN  VOID       *Context
  )
{
  EFI_STATUS  Status;
  VOID        *Dtb;

  Status = EfiGetSystemConfigurationTable (&gFdtTableGuid, &Dtb);
  if (EFI_ERROR (Status) || (Dtb == NULL)) {
    DEBUG ((DEBUG_WARN, "FdtPlatform: No FDT installed!\n"));
  } else if (FdtTotalSize (Dtb) <= SIZE_4KB) {
    // Some loaders may install a dummy table, warn in this case too.
    DEBUG ((DEBUG_WARN, "FdtPlatform: No usable FDT installed!\n"));
  } else {
    DEBUG ((DEBUG_INFO, "FdtPlatform: Handing over FDT of %d bytes.\n", FdtTotalSize (Dtb)));
  }
}

EFI_STATUS
EFIAPI
FdtPlatformDxeInitialize (
  IN  EFI_HANDLE        ImageHandle,
  IN  EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_EVENT   Event;

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  NotifyReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &Event
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  NotifyExitBootServices,
                  NULL,
                  &gEfiEventExitBootServicesGuid,
                  &Event
                  );
  ASSERT_EFI_ERROR (Status);

  Status = LoadPlatformFdt (&mPlatformFdt);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to load the firmware FDT. Status=%r\n", Status));
    return EFI_SUCCESS;
  }

  Status = gBS->InstallConfigurationTable (&gFdtTableGuid, mPlatformFdt);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "FdtPlatform: Failed to install the firmware DTB as config table. Status=%r\n", Status));
  } else {
    DEBUG ((DEBUG_INFO, "FdtPlatform: Firmware DTB '%a' installed as config table (%d bytes).\n", (CONST CHAR8 *)PcdGetPtr (PcdDeviceTreeName), FdtTotalSize (mPlatformFdt)));
  }

  return EFI_SUCCESS;
}
