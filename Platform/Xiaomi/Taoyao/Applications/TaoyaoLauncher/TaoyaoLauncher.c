/** @file
  TaoyaoLauncher - install the taoyao ACPI tables at runtime and report what
  the stock Qualcomm firmware actually provides.

  Why this exists
  ---------------
  The vendor firmware on taoyao (xbl_a.img) already contains a complete EDK2
  DXE stack for this exact SoC: DxeCore plus 132 drivers including UFSDxe,
  XhciDxe, DisplayDxe, GraphicsConsoleDxe, Fat, PartitionDxe, DiskIoDxe,
  ArmGicDxe, ArmTimerDxe and QcomBds.  What it does not contain is any ACPI
  support at all - no AcpiTableDxe, no AcpiPlatformDxe, no table inside either
  FV.  That is consistent with the stage 1 finding that ABL hands Android a
  device tree and never touches ACPI.

  QcomBds is a normal EDK2 BDS: it honours BootOrder/Boot####/BootNext and it
  contains the removable-media fallback path "\EFI\BOOT\BOOTAA64.EFI" together
  with a "Boot USB First" menu toggle (AttemptUSBFirst).  So an EFI application
  on a FAT32 USB stick can be launched by the untouched vendor firmware.

  This application is therefore the first taoyao firmware component that can be
  executed on the real handset without writing a single boot partition:

    1. print the firmware environment (UEFI revision, config tables, memory
       map, block/file-system/GOP handles, BootOrder and Boot#### descriptions);
    2. read Facp.acpi, Madt.acpi, Gtdt.acpi and Dsdt.aml from \EFI\taoyao\ on
       the same volume it was loaded from;
    3. allocate EfiACPIReclaimMemory, copy the four tables into it, patch
       FADT.Dsdt/XDsdt to point at the installed DSDT, and recompute every
       checksum - byte for byte the same algorithm MdeModulePkg's AcpiTableDxe
       uses in AddTableToList()/PublishTables()/ChecksumCommonTables();
    4. build RSDT, XSDT and a 36-byte RSDP revision 2, then publish them through
       gBS->InstallConfigurationTable() under gEfiAcpi20TableGuid and
       gEfiAcpi10TableGuid;
    5. re-read the EFI configuration table and re-verify every checksum from
       the installed copy, so the PASS/FAIL on screen is measured, not asserted;
    6. optionally chain-load \EFI\Microsoft\Boot\bootmgfw.efi, but only when
       \EFI\taoyao\boot-windows.txt exists, so that a plain probe run never
       starts an installer by accident.

  Nothing is written to the device: no variable, no partition, no flash.  The
  only side effects are RAM allocations and EFI configuration table entries,
  both of which disappear at the next reset.

  Copyright (c) 2026, taoyao-uefi project. SPDX-License-Identifier: MIT
**/

#include <Uefi.h>

#include <Guid/Acpi.h>
#include <Guid/FileInfo.h>
#include <Guid/GlobalVariable.h>

#include <IndustryStandard/Acpi60.h>

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>

//
// Directory and file names used on the FAT32 stick.  The tables are read from
// files instead of being compiled in, so that iterating on ACPI means copying
// the freshly built .acpi files to the stick - the same bytes that
// Tools/acpiinfo.py validated - without rebuilding this application.
//
#define TAOYAO_STAGE_DIR        L"\\EFI\\taoyao"
#define TAOYAO_WINDOWS_FLAG     L"\\EFI\\taoyao\\boot-windows.txt"
#define TAOYAO_WINDOWS_LOADER   L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi"

//
// Virtual address boundary below which 32-bit ACPI pointers are still valid.
//
#define TAOYAO_BASE_4GB         0x100000000ULL

//
// Base of the vendor's "UEFI FD" region in uefiplat.cfg, reported by the memory
// map probe so we can see whether a real firmware image lives there.
//
#define TAOYAO_UEFI_FD_VIRTUAL_BASE  0x9FC00000ULL

//
// Refuse to load an absurdly large file; the largest ACPI table here is well
// under 4 KiB before GenFw padding.
//
#define TAOYAO_MAX_FILE_SIZE    (16 * 1024 * 1024)

typedef struct {
  CHAR16    *Path;
  UINT32    Signature;
  CHAR8     *Name;
} TAOYAO_ACPI_INPUT;

//
// Order matters: the FADT must be the first entry in RSDT and XSDT, because
// several operating systems only look at the first few entries when searching
// for it.  This mirrors the comment in AcpiTableDxe's PublishTables().
//
STATIC TAOYAO_ACPI_INPUT  mAcpiInputs[] = {
  { L"\\EFI\\taoyao\\Facp.acpi", EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE,          "FACP" },
  { L"\\EFI\\taoyao\\Madt.acpi", EFI_ACPI_6_0_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE,        "APIC" },
  { L"\\EFI\\taoyao\\Gtdt.acpi", EFI_ACPI_6_0_GENERIC_TIMER_DESCRIPTION_TABLE_SIGNATURE,        "GTDT" },
  { L"\\EFI\\taoyao\\Dsdt.aml",  EFI_ACPI_6_0_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE, "DSDT" },
};

//
// The volume this application was loaded from, and its root directory.  The
// root stays open for the whole run; it is never written to.
//
STATIC EFI_HANDLE                 mVolumeHandle     = NULL;
STATIC EFI_DEVICE_PATH_PROTOCOL  *mVolumeDevicePath = NULL;
STATIC EFI_FILE_PROTOCOL         *mVolumeRoot      = NULL;

//
// The installed RSDP, kept so that VerifyAcpi() can re-check the published
// structure rather than the buffers it was built from.
//
STATIC EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER  *mInstalledRsdp = NULL;

/**
  Return the low byte of the sum of a buffer.

  @param[in] Buffer  Start of the data.
  @param[in] Length  Number of bytes to add.

  @return Sum of the bytes, modulo 256.
**/
STATIC
UINT8
Sum8 (
  IN CONST VOID  *Buffer,
  IN UINTN       Length
  )
{
  CONST UINT8  *Byte;
  UINT8        Sum;

  Byte = (CONST UINT8 *)Buffer;
  Sum  = 0;
  while (Length-- != 0) {
    Sum = (UINT8)(Sum + *Byte++);
  }

  return Sum;
}

/**
  Make an ACPI table self-consistent by setting the byte that makes its
  checksum sum to zero.

  @param[in,out] Header  Table whose Header.Checksum is written.
**/
STATIC
VOID
FixTableChecksum (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *Header
  )
{
  Header->Checksum = 0;
  Header->Checksum = (UINT8)(0x100 - Sum8 (Header, Header->Length));
}

/**
  Print a four-character ACPI signature without assuming it is printable.

  @param[in] Signature  Signature as the little-endian UINT32 stored in a table.
**/
STATIC
VOID
PrintSignature (
  IN UINT32  Signature
  )
{
  CHAR8  Text[5];

  Text[0] = (CHAR8)(Signature & 0xFF);
  Text[1] = (CHAR8)((Signature >> 8) & 0xFF);
  Text[2] = (CHAR8)((Signature >> 16) & 0xFF);
  Text[3] = (CHAR8)((Signature >> 24) & 0xFF);
  Text[4] = '\0';
  Print (L"%a", Text);
}

/**
  Return a human-readable name for an EFI memory type.

  @param[in] Type  EFI_MEMORY_TYPE value from a memory descriptor.

  @return Constant ASCII string.
**/
STATIC
CHAR8 *
MemoryTypeName (
  IN EFI_MEMORY_TYPE  Type
  )
{
  switch (Type) {
    case EfiReservedMemoryType:      return "Reserved";
    case EfiLoaderCode:              return "LoaderCode";
    case EfiLoaderData:              return "LoaderData";
    case EfiBootServicesCode:        return "BootSvcCode";
    case EfiBootServicesData:        return "BootSvcData";
    case EfiRuntimeServicesCode:     return "RuntimeCode";
    case EfiRuntimeServicesData:     return "RuntimeData";
    case EfiConventionalMemory:      return "Conventional";
    case EfiUnusableMemory:          return "Unusable";
    case EfiACPIReclaimMemory:       return "ACPIReclaim";
    case EfiACPIMemoryNVS:           return "ACPINVS";
    case EfiMemoryMappedIO:          return "MMIO";
    case EfiMemoryMappedIOPortSpace: return "MMIOPort";
    case EfiPalCode:                 return "PalCode";
    case EfiPersistentMemory:        return "Persistent";
    default:                         return "Unknown";
  }
}

/**
  Read a whole file into pool memory allocated with AllocatePool().

  The caller owns the returned buffer.

  @param[in]  Directory  Root directory of an opened file system.
  @param[in]  Path       Absolute path, for example L"\\EFI\\taoyao\\Madt.acpi".
  @param[out] Data       Receives the file contents.
  @param[out] Size       Receives the file size in bytes.

  @retval EFI_SUCCESS            File read completely.
  @retval EFI_NOT_FOUND          File does not exist.
  @retval EFI_OUT_OF_RESOURCES   Allocation failed.
  @retval Others                 Propagated from the file protocol.
**/
STATIC
EFI_STATUS
ReadWholeFile (
  IN  EFI_FILE_PROTOCOL  *Directory,
  IN  CHAR16             *Path,
  OUT UINT8              **Data,
  OUT UINTN              *Size
  )
{
  EFI_STATUS      Status;
  EFI_FILE_INFO   *Info;
  EFI_FILE_PROTOCOL *File;
  UINTN           InfoSize;
  UINTN           ReadSize;
  UINT8           *Buffer;

  *Data = NULL;
  *Size = 0;

  Status = Directory->Open (Directory, &File, Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // EFI_FILE_INFO has a variable-length name at the end; leave room for it.
  //
  InfoSize = sizeof (EFI_FILE_INFO) + 512;
  Status   = gBS->AllocatePool (EfiBootServicesData, InfoSize, (VOID **)&Info);
  if (EFI_ERROR (Status)) {
    File->Close (File);
    return Status;
  }

  Status = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSize, Info);
  if (EFI_ERROR (Status)) {
    gBS->FreePool (Info);
    File->Close (File);
    return Status;
  }

  if (Info->FileSize > (UINT64)TAOYAO_MAX_FILE_SIZE) {
    gBS->FreePool (Info);
    File->Close (File);
    return EFI_UNSUPPORTED;
  }

  Buffer = NULL;
  if (Info->FileSize != 0) {
    Status = gBS->AllocatePool (EfiBootServicesData, (UINTN)Info->FileSize, (VOID **)&Buffer);
    if (EFI_ERROR (Status)) {
      gBS->FreePool (Info);
      File->Close (File);
      return Status;
    }

    ReadSize = (UINTN)Info->FileSize;
    Status   = File->Read (File, &ReadSize, Buffer);
    if (EFI_ERROR (Status) || (ReadSize != (UINTN)Info->FileSize)) {
      gBS->FreePool (Buffer);
      gBS->FreePool (Info);
      File->Close (File);
      return EFI_DEVICE_ERROR;
    }
  }

  *Data = Buffer;
  *Size = (UINTN)Info->FileSize;

  gBS->FreePool (Info);
  File->Close (File);
  return EFI_SUCCESS;
}

/**
  Check whether a file exists on the already opened root directory.

  @param[in] Path  Absolute path to test.

  @retval TRUE   The file opens for reading.
  @retval FALSE  It does not.
**/
STATIC
BOOLEAN
FileExists (
  IN CHAR16  *Path
  )
{
  EFI_STATUS      Status;
  EFI_FILE_PROTOCOL *File;

  if (mVolumeRoot == NULL) {
    return FALSE;
  }

  Status = mVolumeRoot->Open (mVolumeRoot, &File, Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    return FALSE;
  }

  File->Close (File);
  return TRUE;
}

/**
  Number of handles that publish a given protocol.
**/
STATIC
UINTN
CountProtocolHandles (
  IN EFI_GUID  *Protocol
  )
{
  EFI_STATUS  Status;
  UINTN       Count;
  EFI_HANDLE  *Handles;

  Count  = 0;
  Status = gBS->LocateHandleBuffer (ByProtocol, Protocol, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return 0;
  }

  gBS->FreePool (Handles);
  return Count;
}

/**
  Find the file system this application was loaded from.

  The loaded image's DeviceHandle is tried first, which is what BDS reports for
  a removable-media launch.  If that does not carry a SimpleFileSystem, every
  SimpleFileSystem handle is probed for the stage directory instead, so the
  application also works when it is started by another loader.

  @retval EFI_SUCCESS    mVolumeHandle/mVolumeRoot/mVolumeDevicePath are set.
  @retval EFI_NOT_FOUND  No file system holds \EFI\taoyao\Facp.acpi.
**/
STATIC
EFI_STATUS
FindStageVolume (
  VOID
  )
{
  EFI_STATUS                  Status;
  EFI_LOADED_IMAGE_PROTOCOL   *LoadedImage;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem;
  EFI_FILE_PROTOCOL           *Root;
  EFI_HANDLE                  *Handles;
  UINTN                       Count;
  UINTN                       Index;

  //
  // Preferred route: the handle we were loaded from.
  //
  LoadedImage = NULL;
  Status      = gBS->HandleProtocol (gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&LoadedImage);
  if (!EFI_ERROR (Status) && (LoadedImage->DeviceHandle != NULL)) {
    FileSystem = NULL;
    Status     = gBS->HandleProtocol (LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&FileSystem);
    if (!EFI_ERROR (Status)) {
      Root   = NULL;
      Status = FileSystem->OpenVolume (FileSystem, &Root);
      if (!EFI_ERROR (Status) && FileExists (L"\\EFI\\taoyao\\Facp.acpi")) {
        mVolumeHandle     = LoadedImage->DeviceHandle;
        mVolumeRoot       = Root;
        mVolumeDevicePath = DevicePathFromHandle (mVolumeHandle);
        Print (L"  stage volume     : loaded-image device handle\n");
        return EFI_SUCCESS;
      }

      if (!EFI_ERROR (Status)) {
        Root->Close (Root);
      }
    }
  }

  //
  // Fallback: every SimpleFileSystem handle in the system.
  //
  Handles = NULL;
  Count   = 0;
  Status  = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return EFI_NOT_FOUND;
  }

  for (Index = 0; Index < Count; Index++) {
    FileSystem = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&FileSystem))) {
      continue;
    }

    Root = NULL;
    if (EFI_ERROR (FileSystem->OpenVolume (FileSystem, &Root))) {
      continue;
    }

    if (FileExists (L"\\EFI\\taoyao\\Facp.acpi")) {
      mVolumeHandle     = Handles[Index];
      mVolumeRoot       = Root;
      mVolumeDevicePath = DevicePathFromHandle (mVolumeHandle);
      Print (L"  stage volume     : file system handle %d of %d\n", (UINT32)Index, (UINT32)Count);
      gBS->FreePool (Handles);
      return EFI_SUCCESS;
    }

    Root->Close (Root);
  }

  gBS->FreePool (Handles);
  return EFI_NOT_FOUND;
}

/**
  Report what the vendor firmware says about itself.
**/
STATIC
VOID
ProbeFirmware (
  VOID
  )
{
  Print (L"  UEFI revision    : %d.%d\n",
         (UINT32)((gST->Hdr.Revision >> 16) & 0xFFFF),
         (UINT32)(gST->Hdr.Revision & 0xFFFF));
  Print (L"  firmware vendor  : %s\n", gST->FirmwareVendor != NULL ? gST->FirmwareVendor : L"(null)");
  Print (L"  firmware revision: 0x%lx\n", (UINT64)gST->FirmwareRevision);
  Print (L"  config tables    : %d\n", (UINT32)gST->NumberOfTableEntries);

  if (gST->ConOut != NULL) {
    Print (L"  console          : %s\n", gST->ConOut->Mode->Mode == 0 ? L"text" : L"text+graphics");
  }
}

/**
  Walk the memory map and report the numbers that decide whether a real UEFI
  firmware image could live in the vendor's "UEFI FD" region.
**/
STATIC
VOID
ProbeMemoryMap (
  VOID
  )
{
  EFI_STATUS             Status;
  EFI_MEMORY_DESCRIPTOR  *Map;
  UINTN                  MapSize;
  UINTN                  MapKey;
  UINTN                  DescriptorSize;
  UINT32                 DescriptorVersion;
  UINTN                  Count;
  UINTN                  Index;
  UINT64                 ConventionalBytes;
  UINT64                 TotalBytes;
  EFI_MEMORY_DESCRIPTOR  *Entry;

  MapSize = 0;
  Status  = gBS->GetMemoryMap (&MapSize, NULL, &MapKey, &DescriptorSize, &DescriptorVersion);
  if (Status != EFI_BUFFER_TOO_SMALL) {
    Print (L"  memory map       : unavailable (%r)\n", Status);
    return;
  }

  MapSize += 8 * DescriptorSize;
  Status   = gBS->AllocatePool (EfiBootServicesData, MapSize, (VOID **)&Map);
  if (EFI_ERROR (Status)) {
    Print (L"  memory map       : allocation failed\n");
    return;
  }

  Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescriptorSize, &DescriptorVersion);
  if (EFI_ERROR (Status)) {
    Print (L"  memory map       : query failed (%r)\n", Status);
    gBS->FreePool (Map);
    return;
  }

  Count             = MapSize / DescriptorSize;
  ConventionalBytes = 0;
  TotalBytes        = 0;

  for (Index = 0; Index < Count; Index++) {
    Entry = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Index * DescriptorSize);
    TotalBytes += MultU64x64 (Entry->NumberOfPages, EFI_PAGE_SIZE);
    if (Entry->Type == EfiConventionalMemory) {
      ConventionalBytes += MultU64x64 (Entry->NumberOfPages, EFI_PAGE_SIZE);
    }
  }

  Print (L"  memory map       : %d descriptors, %ld MiB mapped, %ld MiB free\n",
         (UINT32)Count, RShiftU64 (TotalBytes, 20), RShiftU64 (ConventionalBytes, 20));

  //
  // The vendor platform config declares a "UEFI FD" window at 0x9FC00000 with a
  // size of 0x300000.  Reporting which memory type covers it tells us whether a
  // real firmware image is sitting there right now.
  //
  for (Index = 0; Index < Count; Index++) {
    Entry = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Index * DescriptorSize);
    if ((Entry->PhysicalStart <= TAOYAO_UEFI_FD_VIRTUAL_BASE) &&
        ((Entry->PhysicalStart + MultU64x64 (Entry->NumberOfPages, EFI_PAGE_SIZE)) > TAOYAO_UEFI_FD_VIRTUAL_BASE))
    {
      Print (L"  0x9FC00000       : %a, %ld KiB at 0x%lx\n",
             MemoryTypeName (Entry->Type),
             RShiftU64 (MultU64x64 (Entry->NumberOfPages, EFI_PAGE_SIZE), 10),
             Entry->PhysicalStart);
      break;
    }
  }

  gBS->FreePool (Map);
}

/**
  Print a Boot#### description, bounded so a corrupt variable cannot run away.

  EFI_LOAD_OPTION is: UINT32 Attributes, UINT16 FilePathListLength, then a
  NUL-terminated CHAR16 description.
**/
STATIC
VOID
PrintLoadOptionDescription (
  IN UINT8  *Option,
  IN UINTN  Size
  )
{
  CHAR16  Text[64];
  UINTN   Offset;
  UINTN   Index;
  CHAR16  Character;

  if (Size <= 6) {
    Print (L"(malformed)");
    return;
  }

  Offset = 6;
  Index  = 0;
  while (((Offset + sizeof (CHAR16)) <= Size) && (Index < (ARRAY_SIZE (Text) - 1))) {
    CopyMem (&Character, Option + Offset, sizeof (CHAR16));
    if (Character == 0) {
      break;
    }

    Text[Index++] = Character;
    Offset       += sizeof (CHAR16);
  }

  Text[Index] = 0;
  Print (L"%s", Text);
}

/**
  Report the vendor's boot configuration.  This is what QcomBds reads before it
  decides what to start, so it shows whether a USB boot entry can survive.
**/
STATIC
VOID
ProbeVariables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT16      *Order;
  UINT16      Current;
  UINTN       Index;
  UINT16      Number;
  CHAR16      Name[16];
  UINT8       *Option;
  UINTN       OptionSize;

  Size   = 0;
  Status = gRT->GetVariable (L"BootCurrent", &gEfiGlobalVariableGuid, NULL, &Size, NULL);
  if ((Status == EFI_BUFFER_TOO_SMALL) && (Size == sizeof (UINT16))) {
    Status = gRT->GetVariable (L"BootCurrent", &gEfiGlobalVariableGuid, NULL, &Size, &Current);
    if (!EFI_ERROR (Status)) {
      Print (L"  BootCurrent      : Boot%04x\n", (UINT32)Current);
    }
  } else {
    Print (L"  BootCurrent      : not set\n");
  }

  Size   = 0;
  Status = gRT->GetVariable (L"BootOrder", &gEfiGlobalVariableGuid, NULL, &Size, NULL);
  if ((Status != EFI_BUFFER_TOO_SMALL) || (Size < sizeof (UINT16))) {
    Print (L"  BootOrder        : not set (BDS will use its built-in order)\n");
    return;
  }

  Status = gBS->AllocatePool (EfiBootServicesData, Size, (VOID **)&Order);
  if (EFI_ERROR (Status)) {
    return;
  }

  Status = gRT->GetVariable (L"BootOrder", &gEfiGlobalVariableGuid, NULL, &Size, Order);
  if (EFI_ERROR (Status)) {
    gBS->FreePool (Order);
    return;
  }

  Print (L"  BootOrder        : %d entries\n", (UINT32)(Size / sizeof (UINT16)));

  for (Index = 0; Index < (Size / sizeof (UINT16)); Index++) {
    Number = Order[Index];
    UnicodeSPrint (Name, sizeof (Name), L"Boot%04x", (UINT32)Number);

    OptionSize = 0;
    Status     = gRT->GetVariable (Name, &gEfiGlobalVariableGuid, NULL, &OptionSize, NULL);
    if ((Status != EFI_BUFFER_TOO_SMALL) || (OptionSize == 0)) {
      Print (L"    [%d] Boot%04x (variable missing)\n", (UINT32)Index, (UINT32)Number);
      continue;
    }

    Status = gBS->AllocatePool (EfiBootServicesData, OptionSize, (VOID **)&Option);
    if (EFI_ERROR (Status)) {
      continue;
    }

    Status = gRT->GetVariable (Name, &gEfiGlobalVariableGuid, NULL, &OptionSize, Option);
    if (!EFI_ERROR (Status)) {
      Print (L"    [%d] Boot%04x \"", (UINT32)Index, (UINT32)Number);
      PrintLoadOptionDescription (Option, OptionSize);
      Print (L"\"\n");
    }

    gBS->FreePool (Option);
  }

  gBS->FreePool (Order);
}

/**
  Report the storage, file system and graphics capabilities the vendor DXE
  drivers produce.  These are the protocols Windows needs before ACPI matters.
**/
STATIC
VOID
ProbeDevices (
  VOID
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL   *Gop;
  EFI_HANDLE                     *Handles;
  UINTN                          Count;
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *ModeInfo;

  Print (L"  BlockIo handles  : %d\n", (UINT32)CountProtocolHandles (&gEfiBlockIoProtocolGuid));
  Print (L"  file systems     : %d\n", (UINT32)CountProtocolHandles (&gEfiSimpleFileSystemProtocolGuid));
  Print (L"  GOP handles      : %d\n", (UINT32)CountProtocolHandles (&gEfiGraphicsOutputProtocolGuid));

  Handles = NULL;
  Count   = 0;
  Status  = gBS->LocateHandleBuffer (ByProtocol, &gEfiGraphicsOutputProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status) || (Count == 0)) {
    return;
  }

  Gop = NULL;
  if (!EFI_ERROR (gBS->HandleProtocol (Handles[0], &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop)) && (Gop != NULL)) {
    Print (L"  GOP mode         : %d, %d mode(s)\n", (UINT32)Gop->Mode->Mode, (UINT32)(Gop->Mode->MaxMode));
    ModeInfo = Gop->Mode->Info;
    if (ModeInfo != NULL) {
      Print (L"  GOP resolution   : %d x %d, format %d\n",
             (UINT32)ModeInfo->HorizontalResolution,
             (UINT32)ModeInfo->VerticalResolution,
             (UINT32)ModeInfo->PixelFormat);
    }
  }

  gBS->FreePool (Handles);
}

/**
  Wait up to Seconds seconds for a key press.

  @param[in] Seconds  Maximum time to wait.

  @retval TRUE   A key was pressed.
  @retval FALSE  The timeout expired or there is no console input.
**/
STATIC
BOOLEAN
WaitForKey (
  IN UINTN  Seconds
  )
{
  UINTN          Iteration;
  EFI_INPUT_KEY  Key;

  if ((gST->ConIn == NULL) || (gST->ConIn->ReadKeyStroke == NULL)) {
    gBS->Stall (Seconds * 1000000);
    return FALSE;
  }

  //
  // Ten polls per second, no timer events: the vendor firmware has a working
  // Stall() but we do not want to depend on event services here.
  //
  for (Iteration = 0; Iteration < Seconds * 10; Iteration++) {
    if (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key) == EFI_SUCCESS) {
      return TRUE;
    }

    gBS->Stall (100000);
  }

  return FALSE;
}

/**
  Load the four ACPI tables from the stick, install them and publish the RSDP.

  @retval EFI_SUCCESS            Tables installed and published.
  @retval EFI_NOT_FOUND          One or more input files are missing.
  @retval EFI_INVALID_PARAMETER  A file is too small or has the wrong signature.
  @retval EFI_OUT_OF_RESOURCES   Allocation failed.
**/
STATIC
EFI_STATUS
InstallAcpi (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT8       *FileData[ARRAY_SIZE (mAcpiInputs)];
  UINTN       FileSize[ARRAY_SIZE (mAcpiInputs)];
  UINT32      TableLength[ARRAY_SIZE (mAcpiInputs)];
  EFI_ACPI_DESCRIPTION_HEADER *Header;
  UINTN       Count;
  UINTN       Index;
  UINTN       Offset;
  UINTN       OffsetRsdp10;
  UINTN       OffsetRsdt;
  UINTN       OffsetXsdt;
  UINTN       OffsetTable[ARRAY_SIZE (mAcpiInputs)];
  UINTN       RsdtBytes;
  UINTN       XsdtBytes;
  UINTN       Pages;
  EFI_PHYSICAL_ADDRESS Base;
  UINT8       *Arena;
  EFI_ACPI_DESCRIPTION_HEADER          *Rsdt;
  EFI_ACPI_DESCRIPTION_HEADER          *Xsdt;
  EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER *Rsdp;
  EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE    *Fadt;
  UINT64      *XsdtEntry;
  UINT32      *RsdtEntry;
  UINT64      DsdtAddress;

  Count  = ARRAY_SIZE (mAcpiInputs);
  Status = EFI_SUCCESS;

  for (Index = 0; Index < Count; Index++) {
    FileData[Index]    = NULL;
    FileSize[Index]    = 0;
    TableLength[Index] = 0;
  }

  //
  // 1. Read and sanity-check every input file.
  //
  for (Index = 0; Index < Count; Index++) {
    Status = ReadWholeFile (mVolumeRoot, mAcpiInputs[Index].Path, &FileData[Index], &FileSize[Index]);
    if (EFI_ERROR (Status)) {
      Print (L"  ACPI %a         : %s\n", mAcpiInputs[Index].Name, L"file not found");
      return EFI_NOT_FOUND;
    }

    if (FileSize[Index] < sizeof (EFI_ACPI_DESCRIPTION_HEADER)) {
      Print (L"  ACPI %a         : %s\n", mAcpiInputs[Index].Name, L"shorter than an ACPI header");
      return EFI_INVALID_PARAMETER;
    }

    Header = (EFI_ACPI_DESCRIPTION_HEADER *)FileData[Index];
    if (Header->Signature != mAcpiInputs[Index].Signature) {
      Print (L"  ACPI %a         : %s\n", mAcpiInputs[Index].Name, L"wrong signature");
      return EFI_INVALID_PARAMETER;
    }

    if ((Header->Length < sizeof (EFI_ACPI_DESCRIPTION_HEADER)) || (Header->Length > FileSize[Index])) {
      Print (L"  ACPI %a         : %s\n", mAcpiInputs[Index].Name, L"bad Length field");
      return EFI_INVALID_PARAMETER;
    }

    //
    // GenFw pads the compiled blob (708 -> 1024 bytes for the MADT), so the
    // header Length field, not the file size, decides what gets installed.
    //
    TableLength[Index] = Header->Length;
    Print (L"  ACPI %a         : %d B loaded from %d B file\n",
           mAcpiInputs[Index].Name,
           TableLength[Index],
           (UINT32)FileSize[Index]);
  }

  //
  // 2. One block of EfiACPIReclaimMemory carries RSDP, RSDT, XSDT and the four
  //    tables.  AllocateMaxAddress keeps it below 4 GiB so that the 32-bit
  //    RsdtAddress and the legacy RSDT entries stay valid.
  //
  RsdtBytes = sizeof (EFI_ACPI_DESCRIPTION_HEADER) + Count * sizeof (UINT32);
  XsdtBytes = sizeof (EFI_ACPI_DESCRIPTION_HEADER) + Count * sizeof (UINT64);

  Offset     = 0;
  Offset    += sizeof (EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER);
  Offset     = ALIGN_VALUE (Offset, 8);
  OffsetRsdp10 = Offset;
  Offset    += 20;                      // ACPI 1.0 RSDP: 20 bytes, no XSDT field
  Offset     = ALIGN_VALUE (Offset, 8);
  OffsetRsdt = Offset;
  Offset    += RsdtBytes;
  Offset     = ALIGN_VALUE (Offset, 8);
  OffsetXsdt = Offset;
  Offset    += XsdtBytes;
  Offset     = ALIGN_VALUE (Offset, 8);

  for (Index = 0; Index < Count; Index++) {
    OffsetTable[Index] = Offset;
    Offset            += ALIGN_VALUE (TableLength[Index], 8);
  }

  Pages  = EFI_SIZE_TO_PAGES (Offset);
  Base   = 0xFFFFFFFFULL;
  Status = gBS->AllocatePages (AllocateMaxAddress, EfiACPIReclaimMemory, Pages, &Base);
  if (EFI_ERROR (Status)) {
    Print (L"  ACPI allocation  : %s (%r)\n", L"failed", Status);
    return Status;
  }

  Arena = (UINT8 *)(UINTN)Base;
  ZeroMem (Arena, EFI_PAGES_TO_SIZE (Pages));

  //
  // 3. Copy the tables and recompute each checksum.  The .aslc sources carry
  //    checksum 0 on purpose: recomputing is the installer's job.
  //
  for (Index = 0; Index < Count; Index++) {
    CopyMem (Arena + OffsetTable[Index], FileData[Index], TableLength[Index]);
    FixTableChecksum ((EFI_ACPI_DESCRIPTION_HEADER *)(Arena + OffsetTable[Index]));
  }

  //
  // 4. Patch the FADT so that it points at the DSDT we just installed.  This is
  //    what AcpiTableDxe does when a DSDT is added; XDsdt always holds the full
  //    address, Dsdt only when the address fits in 32 bits.
  //
  Fadt        = (EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE *)(Arena + OffsetTable[0]);
  DsdtAddress = (UINT64)(UINTN)(Arena + OffsetTable[Count - 1]);
  Fadt->XDsdt = DsdtAddress;
  Fadt->Dsdt  = (DsdtAddress < TAOYAO_BASE_4GB) ? (UINT32)DsdtAddress : 0;
  FixTableChecksum (&Fadt->Header);

  //
  // 5. RSDT (32-bit entries) and XSDT (64-bit entries), FADT first.
  //
  Rsdt = (EFI_ACPI_DESCRIPTION_HEADER *)(Arena + OffsetRsdt);
  ZeroMem (Rsdt, RsdtBytes);
  Rsdt->Signature = EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_TABLE_SIGNATURE;
  Rsdt->Length    = (UINT32)RsdtBytes;
  Rsdt->Revision  = EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_TABLE_REVISION;
  CopyMem (Rsdt->OemId, "TAOYAO", 6);
  CopyMem (&Rsdt->OemTableId, "TAOYAORS", 8);
  Rsdt->OemRevision     = 1;
  Rsdt->CreatorId       = SIGNATURE_32 ('T', 'Y', 'O', 'U');
  Rsdt->CreatorRevision = 0x20260101;

  RsdtEntry = (UINT32 *)((UINT8 *)Rsdt + sizeof (EFI_ACPI_DESCRIPTION_HEADER));
  for (Index = 0; Index < Count; Index++) {
    RsdtEntry[Index] = (UINT32)(UINTN)(Arena + OffsetTable[Index]);
  }

  FixTableChecksum (Rsdt);

  Xsdt = (EFI_ACPI_DESCRIPTION_HEADER *)(Arena + OffsetXsdt);
  ZeroMem (Xsdt, XsdtBytes);
  Xsdt->Signature = EFI_ACPI_6_0_EXTENDED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE;
  Xsdt->Length    = (UINT32)XsdtBytes;
  Xsdt->Revision  = EFI_ACPI_6_0_EXTENDED_SYSTEM_DESCRIPTION_TABLE_REVISION;
  CopyMem (Xsdt->OemId, "TAOYAO", 6);
  CopyMem (&Xsdt->OemTableId, "TAOYAOXS", 8);
  Xsdt->OemRevision     = 1;
  Xsdt->CreatorId       = SIGNATURE_32 ('T', 'Y', 'O', 'U');
  Xsdt->CreatorRevision = 0x20260101;

  XsdtEntry = (UINT64 *)((UINT8 *)Xsdt + sizeof (EFI_ACPI_DESCRIPTION_HEADER));
  for (Index = 0; Index < Count; Index++) {
    XsdtEntry[Index] = (UINT64)(UINTN)(Arena + OffsetTable[Index]);
  }

  FixTableChecksum (Xsdt);

  //
  // 6. The RSDP.  Two checksums are required for revision 2: the legacy one
  //    over the first 20 bytes, and the extended one over all 36.
  //
  Rsdp = (EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER *)Arena;
  ZeroMem (Rsdp, sizeof (*Rsdp));
  Rsdp->Signature = EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER_SIGNATURE;
  CopyMem (Rsdp->OemId, "TAOYAO", 6);
  Rsdp->Revision     = EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER_REVISION;
  Rsdp->RsdtAddress  = (UINT32)(UINTN)Rsdt;
  Rsdp->Length       = sizeof (*Rsdp);
  Rsdp->XsdtAddress  = (UINT64)(UINTN)Xsdt;
  Rsdp->Checksum     = (UINT8)(0x100 - Sum8 (Rsdp, 20));
  Rsdp->ExtendedChecksum = (UINT8)(0x100 - Sum8 (Rsdp, sizeof (*Rsdp)));

  {
    //
    // ACPI 1.0 RSDP: same 20-byte prefix with revision 0 and no RSDT above 4 GiB.
    //
    UINT8  *Legacy;

    Legacy = Arena + OffsetRsdp10;
    ZeroMem (Legacy, 20);
    CopyMem (Legacy, &Rsdp->Signature, 8);
    CopyMem (Legacy + 8 + 1, Rsdp->OemId, 6);
    Legacy[15] = 0;                                     // Revision 0
    CopyMem (Legacy + 16, &Rsdp->RsdtAddress, 4);
    Legacy[9] = (UINT8)(0x100 - Sum8 (Legacy, 20));

    Status = gBS->InstallConfigurationTable (&gEfiAcpi10TableGuid, Legacy);
    Print (L"  ACPI 1.0 RSDP    : 0x%lx (%r)\n", (UINT64)(UINTN)Legacy, Status);
  }

  Status = gBS->InstallConfigurationTable (&gEfiAcpi20TableGuid, Rsdp);
  if (EFI_ERROR (Status)) {
    Print (L"  ACPI 2.0 RSDP    : install failed (%r)\n", Status);
    return Status;
  }

  mInstalledRsdp = Rsdp;
  Print (L"  ACPI 2.0 RSDP    : 0x%lx installed\n", (UINT64)(UINTN)Rsdp);
  Print (L"  XSDT / RSDT      : 0x%lx / 0x%lx\n", (UINT64)(UINTN)Xsdt, (UINT64)(UINTN)Rsdt);

  //
  // 7. Verify what is now visible through the EFI system table, not the
  //    buffers we kept in local variables.
  //
  {
    EFI_CONFIGURATION_TABLE  *Entry;
    UINTN                    TableIndex;

    for (TableIndex = 0; TableIndex < gST->NumberOfTableEntries; TableIndex++) {
      Entry = &gST->ConfigurationTable[TableIndex];
      if (CompareGuid (&Entry->VendorGuid, &gEfiAcpi20TableGuid)) {
        Print (L"  config table     : ACPI 2.0 at index %d\n", (UINT32)TableIndex);
        if ((UINT64)(UINTN)Entry->VendorTable != (UINT64)(UINTN)Rsdp) {
          Print (L"  config table     : %s\n", L"pointer mismatch!");
          return EFI_DEVICE_ERROR;
        }
      }
    }
  }

  return EFI_SUCCESS;
}

/**
  Re-validate the installed ACPI structure from scratch.

  Walks RSDP -> XSDT -> each table, recomputes every checksum and cross-checks
  that the FADT points at the installed DSDT.

  @retval EFI_SUCCESS    Everything checks out.
  @retval EFI_NOT_FOUND  No ACPI 2.0 table in the configuration table.
  @retval EFI_CRC_ERROR  A checksum or a cross-reference is wrong.
**/
STATIC
EFI_STATUS
VerifyAcpi (
  VOID
  )
{
  EFI_CONFIGURATION_TABLE *Entry;
  UINTN          Index;
  UINTN          EntryCount;
  EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER *Rsdp;
  EFI_ACPI_DESCRIPTION_HEADER *Xsdt;
  UINT64         *XsdtEntry;
  EFI_ACPI_DESCRIPTION_HEADER *Table;
  EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE *Fadt;
  UINT64         DsdtAddress;
  BOOLEAN        Failed;

  Rsdp = NULL;
  for (Index = 0; Index < gST->NumberOfTableEntries; Index++) {
    Entry = &gST->ConfigurationTable[Index];
    if (CompareGuid (&Entry->VendorGuid, &gEfiAcpi20TableGuid)) {
      Rsdp = (EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER *)Entry->VendorTable;
      break;
    }
  }

  if (Rsdp == NULL) {
    Print (L"  verify           : %s\n", L"no ACPI 2.0 table");
    return EFI_NOT_FOUND;
  }

  Failed = FALSE;

  if (Rsdp->Signature != EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER_SIGNATURE) {
    Print (L"  verify           : RSDP signature wrong\n");
    Failed = TRUE;
  }

  if ((Sum8 (Rsdp, 20) != 0) || (Sum8 (Rsdp, sizeof (*Rsdp)) != 0)) {
    Print (L"  verify           : RSDP checksum wrong\n");
    Failed = TRUE;
  }

  if ((Rsdp->Revision < 2) || (Rsdp->Length < sizeof (*Rsdp)) || (Rsdp->XsdtAddress == 0)) {
    Print (L"  verify           : RSDP revision/length/XSDT invalid\n");
    return EFI_CRC_ERROR;
  }

  Xsdt = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)Rsdp->XsdtAddress;
  if ((Xsdt->Signature != EFI_ACPI_6_0_EXTENDED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) ||
      (Sum8 (Xsdt, Xsdt->Length) != 0))
  {
    Print (L"  verify           : XSDT signature or checksum wrong\n");
    return EFI_CRC_ERROR;
  }

  EntryCount = (Xsdt->Length - sizeof (EFI_ACPI_DESCRIPTION_HEADER)) / sizeof (UINT64);
  XsdtEntry  = (UINT64 *)((UINT8 *)Xsdt + sizeof (EFI_ACPI_DESCRIPTION_HEADER));
  Print (L"  verify           : XSDT %d entries\n", (UINT32)EntryCount);

  for (Index = 0; Index < EntryCount; Index++) {
    Table = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)XsdtEntry[Index];

    Print (L"    [%d] ", (UINT32)Index);
    PrintSignature (Table->Signature);
    Print (L"  len %d  at 0x%lx  ",
           Table->Length,
           (UINT64)(UINTN)Table);

    if ((Table->Length < sizeof (EFI_ACPI_DESCRIPTION_HEADER)) || (Sum8 (Table, Table->Length) != 0)) {
      Print (L"checksum FAIL\n");
      Failed = TRUE;
    } else {
      Print (L"checksum ok\n");
    }
  }

  //
  // The FADT must name the installed DSDT; that is the field Windows uses to
  // find the namespace.
  //
  Fadt = NULL;
  for (Index = 0; Index < EntryCount; Index++) {
    Table = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)XsdtEntry[Index];
    if (Table->Signature == EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE) {
      Fadt = (EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE *)Table;
      break;
    }
  }

  if (Fadt == NULL) {
    Print (L"  verify           : no FADT in XSDT\n");
    return EFI_CRC_ERROR;
  }

  DsdtAddress = 0;
  for (Index = 0; Index < EntryCount; Index++) {
    Table = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)XsdtEntry[Index];
    if (Table->Signature == EFI_ACPI_6_0_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) {
      DsdtAddress = (UINT64)(UINTN)Table;
      break;
    }
  }

  if ((DsdtAddress == 0) || (Fadt->XDsdt != DsdtAddress)) {
    Print (L"  verify           : FADT.XDsdt does not point at the DSDT\n");
    Failed = TRUE;
  } else {
    Print (L"  verify           : FADT.XDsdt -> DSDT 0x%lx ok\n", DsdtAddress);
  }

  if (Fadt->Dsdt != 0) {
    if ((UINT64)Fadt->Dsdt != DsdtAddress) {
      Print (L"  verify           : FADT.Dsdt mismatches XDsdt\n");
      Failed = TRUE;
    }
  }

  if (Failed) {
    Print (L"  verify           : RESULT FAIL\n");
    return EFI_CRC_ERROR;
  }

  Print (L"  verify           : RESULT PASS\n");
  return EFI_SUCCESS;
}

/**
  Chain-load Windows Boot Manager from the same volume.

  The caller has already installed the ACPI tables, so bootmgfw will find them
  through the EFI configuration table.

  @retval EFI_SUCCESS  bootmgfw ran and returned.
  @retval Others       Propagated from LoadImage/StartImage.
**/
STATIC
EFI_STATUS
LaunchWindows (
  VOID
  )
{
  EFI_STATUS                 Status;
  FILEPATH_DEVICE_PATH       *FilePathNode;
  EFI_DEVICE_PATH_PROTOCOL   *FilePath;
  EFI_HANDLE                 ImageHandle;
  UINTN                      NodeSize;

  if ((mVolumeDevicePath == NULL) || (mVolumeRoot == NULL)) {
    Print (L"  launch           : %s\n", L"no volume device path");
    return EFI_NOT_FOUND;
  }

  //
  // Build the device path of the loader: volume device path + file path node.
  //
  NodeSize     = sizeof (FILEPATH_DEVICE_PATH) + StrSize (TAOYAO_WINDOWS_LOADER);
  Status       = gBS->AllocatePool (EfiBootServicesData, NodeSize, (VOID **)&FilePathNode);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  FilePathNode->Header.Type    = MEDIA_DEVICE_PATH;
  FilePathNode->Header.SubType = MEDIA_FILEPATH_DP;
  SetDevicePathNodeLength (&FilePathNode->Header, NodeSize);
  CopyMem (FilePathNode->PathName, TAOYAO_WINDOWS_LOADER, StrSize (TAOYAO_WINDOWS_LOADER));

  FilePath = AppendDevicePathNode (mVolumeDevicePath, &FilePathNode->Header);
  gBS->FreePool (FilePathNode);
  if (FilePath == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Print (L"  launch           : loading bootmgfw.efi\n");

  ImageHandle = NULL;
  Status      = gBS->LoadImage (FALSE, gImageHandle, FilePath, NULL, 0, &ImageHandle);
  gBS->FreePool (FilePath);
  if (EFI_ERROR (Status)) {
    Print (L"  launch           : LoadImage failed (%r)\n", Status);
    return Status;
  }

  Status = gBS->StartImage (ImageHandle, NULL, NULL);
  Print (L"  launch           : bootmgfw returned (%r)\n", Status);
  return Status;
}

/**
  Entry point.

  @param[in] ImageHandle  Image handle of this application.
  @param[in] SystemTable  Pointer to the EFI system table.

  @retval EFI_SUCCESS  Always, so that BDS continues its normal boot.
**/
EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  Print (L"\n");
  Print (L"taoyao-uefi launcher 0.1\n");
  Print (L"========================\n\n");

  Print (L"[firmware]\n");
  ProbeFirmware ();

  Print (L"\n[memory]\n");
  ProbeMemoryMap ();

  Print (L"\n[devices]\n");
  ProbeDevices ();

  Print (L"\n[boot configuration]\n");
  ProbeVariables ();

  Print (L"\n[acpi]\n");
  Status = FindStageVolume ();
  if (EFI_ERROR (Status)) {
    Print (L"  stage volume     : %s\n", L"not found (missing \\EFI\\taoyao\\Facp.acpi)");
    Print (L"  ACPI             : skipped\n");
  } else {
    Status = InstallAcpi ();
    if (!EFI_ERROR (Status)) {
      VerifyAcpi ();
    }
  }

  Print (L"\n[boot]\n");
  if (FileExists (TAOYAO_WINDOWS_FLAG) && FileExists (TAOYAO_WINDOWS_LOADER)) {
    Print (L"  Windows loader found. Press any key to launch, or wait 15 s.\n");
    if (WaitForKey (15)) {
      LaunchWindows ();
    } else {
      Print (L"  launch           : skipped by timeout\n");
    }
  } else {
    Print (L"  Windows launch   : disabled\n");
    Print (L"  (create \\EFI\\taoyao\\boot-windows.txt and place bootmgfw.efi\n");
    Print (L"   at \\EFI\\Microsoft\\Boot\\bootmgfw.efi to enable it)\n");
  }

  Print (L"\nProbe finished. Press any key to return to BDS, or wait 60 s.\n");
  WaitForKey (60);

  //
  // Always return success: the ACPI tables stay installed either way, and BDS
  // should continue to its own boot option so the device remains usable.
  //
  return EFI_SUCCESS;
}
