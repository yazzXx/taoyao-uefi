# Stage 4 — a runtime ACPI harness that needs no flashing

Stage 3 produced four ACPI tables and proved, byte by byte, that they match the
device tree. That still left the interesting question untouched: *does anything
on this handset actually install an ACPI table set at runtime?* This stage
answers it by putting a UEFI application on a FAT32 USB stick that the stock
firmware launches, and having that application install the tables and then
re-verify them.

The headline result is that **no boot partition has to be touched** for this to
work, because the vendor DXE already contains a BDS that looks for
`\EFI\BOOT\BOOTAA64.EFI` on removable media. The second result is less
convenient: the interactive "Boot USB First" menu that the firmware ships a
configuration file for **is not implemented in this build**, so the removable
path is opportunistic rather than selectable. Both are documented below with the
evidence that produced them.

Sources of record:

- `Documentation/logs/06-launcher-build.log` — full build transcript
- `Documentation/logs/06-launcher-validation.log` — full validation transcript
- `Tools/acpi_scan_vendor.py` — the ACPI producer scan described in §2.3

---

## 1. What is new in this stage

| Artefact | Purpose |
|---|---|
| `Platform/Xiaomi/Taoyao/Applications/TaoyaoLauncher/TaoyaoLauncher.c` | 1,264-line UEFI application: firmware probe, memory-map dump, device inventory, boot-variable dump, ACPI table loader, RSDP/RSDT/XSDT publisher, self-verifier, optional `bootmgfw.efi` chain-load. |
| `.../TaoyaoLauncher.inf` | `UEFI_APPLICATION`, GUID `7c1f9e2a-3b44-4f0d-9c51-6a8d2e0b7f13`. |
| `TaoyaoPkg.dsc` | Six library classes plus the application component; `CompilerIntrinsicsLib` force-linked (see §4.2). |
| `Scripts/build-taoyao.sh` | Stages `Build/usb/` = the four tables + `TaoyaoLauncher.efi`, and hard-fails unless the launcher is a PE32+ ARM64 EFI *application*. |
| `Scripts/validate-acpi.sh` | Adds PE layout, header dump, string census, and a byte-identity check between the validated tables and the payload that goes on the stick. |
| `Scripts/make-usb-stick.ps1` | Host-side staging to a FAT32 volume, with a machine-type guard on the launcher. Formats nothing unless `-Format` is given and the drive letter is retyped. |
| `Scripts/make-usb-stick.cmd` | Execution-policy wrapper for the above, matching `Scripts/publish-github.cmd`. |
| `Tools/acpi_scan_vendor.py` | GUID-level scan of every extracted vendor PE32 for ACPI producer/consumer signatures. |

Nothing under `ReverseEngineering/Firmware/` or `ReverseEngineering/Extracted/`
is published; the scan tool is, the inputs are not.

---

## 2. Why no flashing is needed

### 2.1 The vendor firmware is already an EDK2 DXE stack

`Tools/fvparse.py` over `xbl_a.img` (stage 1, `ReverseEngineering/Reports/xbl_fv.txt`):

```
== xbl_a.img  FV=3  FFS=138  sections=342

FV @0x00000000 FFSv2 len=0x347000 files=57 prefix=FIRMWARE_VOLUME_IMAGE_9e21fd93_45000//
FV @0x00000000 FFSv2 len=0x2cc000 files=76 prefix=FIRMWARE_VOLUME_IMAGE_d14c51ed_1616a0//
FV @0x00098000 FFSv2 len=0x272000 files=5  prefix=
```

Of the 138 FFS files, 94 carry a PE32 image: 91 `DRIVER`, 2 `APPLICATION`
(`Ebl`, `QcomChargerApp`) and 1 `DXE_CORE`. The rest are 38 freeform resources,
3 pads and 2 nested FV images. Every one of the 94 was carved out and is
readable.

The subset that matters for booting an application off a stick:

| Module | Role |
|---|---|
| `DxeCore` | DXE dispatcher |
| `DevicePathDxe`, `FvSimpleFileSystem`, `FvDxe` | device paths, FV access |
| `DiskIoDxe`, `PartitionDxe`, `Fat` | GPT/MBR → FAT32 on USB |
| `XhciDxe`, `XhciPciEmulation`, `UsbBusDxe`, `UsbMassStorageDxe` | USB host stack |
| `DisplayDxe`, `GraphicsConsoleDxe`, `ConSplitterDxe`, `EnglishDxe`, `FontDxe` | text on the panel |
| `QcomBds` | boot manager |
| `Ebl` | Qualcomm's EFI boot loader shell |
| `ArmGicDxe`, `ArmTimerDxe`, `ArmCpuDxe`, `RuntimeDxe` | architecture support |
| `VariableDxe`, `CapsuleRuntimeDxe` | non-volatile storage |

That is a complete enough stack to read a FAT32 volume over USB, print to the
panel and launch an application. Nothing in the plan below needs a driver that
is missing from the list.

### 2.2 `QcomBds` implements the standard removable-media fallback

String evidence from the extracted `QcomBds` PE32
(`ReverseEngineering/Extracted/xbl/pe32/…__DRIVER_5a50aa81_325570`, 122,880 bytes):

```
16b9c  Could not find bootable handle
16bbc  USB path found
16bcc  Invalid device path
16c30  DefaultBDSBootApp
16c42  [QcomBds] ABL not loaded, Status : %r
16cc2  [QcomBds] Removable boot path
```

plus, as UTF-16LE:

```
16b28  AttemptUSBFirst
16a9e  BootUsbFirstDelayValue
16b60  BootNext
16b72  Boot%04X
16b84  BootCurrent
16d22  BootOrder
```

The build path embedded in the image names the source files:

```
/home/work/data/miui_codes/build_home_rom/vendor/qcom/non-hlos-sm8350-la10/
  BOOT.MXF.1.0/boot_images/Build/KodiakLAA/Core/RELEASE_CLANG100LINUX/
  AARCH64/QcomPkg/Drivers/QcomBds/QcomBds/DEBUG/QcomBds.dll
```

with debug strings from `QcomBds.c`, `BdsBoot.c`, `BdsMisc.c`, `BdsConsole.c`
and `QcomBdsLibFilePath.c`. So this is Qualcomm's `QcomBds` layered on the stock
EDK2 boot manager, not a bespoke loader.

**The removable path is real code, not a dead string.** Disassembling the
image and looking for `adrp`/`add` pairs that materialise the
`\EFI\BOOT\BOOTAA64.EFI` literal yields exactly two sites, `0xed28` and
`0x115b0`. At `0xed28` the string is passed to a helper that opens the file,
and the result is then validated against two constants:

```
ed78:  tbnz  x0, #63, 0xed94          ; open failed -> next handle
ed7c:  ldrh  w8, [sp, #12]
ed80:  cmp   w8, w26                  ; w26 = 0xaa64
ed84:  b.ne  0xed94                   ; not AArch64 -> next handle
ed88:  ldrh  w8, [sp, #100]
ed8c:  cmp   w8, #0xa
ed90:  b.eq  0xee3c                   ; Subsystem == 10 (EFI application) -> launch
```

`0xAA64` is `IMAGE_FILE_MACHINE_ARM64`; `10` is
`IMAGE_SUBSYSTEM_EFI_APPLICATION`. In other words the firmware walks every
`EFI_SIMPLE_FILE_SYSTEM_PROTOCOL` handle, looks for `\EFI\BOOT\BOOTAA64.EFI`,
and only boots it if it is an AArch64 EFI application. That is the same check
`Scripts/build-taoyao.sh` and `Scripts/make-usb-stick.ps1` now enforce at build
and staging time, which is reassuring: a wrong-architecture artefact would be
rejected identically by both ends.

### 2.3 There is no ACPI producer anywhere in the vendor DXE

It is tempting to summarise the vendor firmware as containing "zero ACPI code",
but that would be wrong: there are real ACPI references, they just all belong to
consumers or to generic EDK2 furniture. `Tools/acpi_scan_vendor.py` answers the
question precisely by looking for the GUIDs that an ACPI producer cannot be
built without:

```
$ python3 Tools/acpi_scan_vendor.py ReverseEngineering/Extracted
scanning 189 extracted PE32 image(s)

GUID presence (number of images):
  gEfiAcpiTableGuid        0
  gEfiAcpi10TableGuid      0
  gEfiAcpiTableProtocol    0
  gEfiAcpiSdtProtocol      2

ASCII signature presence (number of images):
  DSDT   2
  FACP   0
  APIC   0
  GTDT   0

RESULT: no ACPI table producer. No image references the ACPI table
        protocol or the ACPI 2.0 RSDP configuration-table GUID, so
        nothing in this firmware can install or publish a table.
        gEfiAcpiSdtProtocol is referenced by a consumer only.
```

(The 189 is 94 images × 2 because the `xbl` and `bds` partitions yield
byte-identical module sets, plus `LinuxLoader` from `abl_a.img`.)

So:

- **No producer.** No image references `gEfiAcpiTableGuid` or
  `gEfiAcpi10TableGuid`, so nothing publishes an RSDP; no image references
  `gEfiAcpiTableProtocolGuid`, so `AcpiTableDxe` is not present in any form.
  There is no `AcpiPlatformDxe`, no `EmbeddedAcpiTableDxe`, and no FFS section
  anywhere with a `FACP`/`APIC`/`GTDT` signature.
- **One consumer.** `gEfiAcpiSdtProtocolGuid` appears in exactly one module,
  identified by its own log strings as `UsbConfigDxe`:

  ```
  [UsbConfig] ACPI table pointer == NULL
  [UsbConfig] Error gAcpiSdt->FindPath, Status = (0x%x) or NULL handle
  [UsbConfig] UsbConfigUpdateACPIEntry: Failed to Locate SDT protocol
  ```

  That is a driver that *would* patch itself into a DSDT if one existed, and
  that survives its absence. It is a consumer, and it is why the string `DSDT`
  shows up in its image.
- **The rest of the ACPI-looking strings are generic EDK2 furniture.**
  `Acpi(0x%08x,0x%x)`, `AcpiAdr`, `AcpiEx(...)` are the ACPI *device-path node*
  formatters from `DevicePathToText`, compiled into `DevicePathDxe`,
  `SecurityStubDxe` and `DxeCore`. `Entry->Type != EfiACPIMemoryNVS` and
  `Entry->Type != EfiACPIReclaimMemory` are `DxeCore` assertions. `Ebl` and
  `QcomBds` each carry a `memmap`-style memory-type name table
  (`ACPI_NVS`, `ACPI_recl`, `ACPIMNVS`, `ACPIRM`). None of this is table
  support.

This is the finding that justifies the whole approach: it is not that the
firmware's ACPI is broken, it is that it has none, and the only way to get any
onto this handset without replacing firmware is to add it at runtime from
something the existing BDS will run.

### 2.4 What is *not* confirmed: the interactive menu

The firmware ships `BDS_Menu.cfg` as a 0xbbc-byte freeform FFS file
(GUID `a91d838e-a5fa-4138-825d-455e2303079e`), and it reads like a real menu:

```
Label = "Enter Shell"
App   = Shell
Arg   = "-nomap -nostartup"

Label = "Boot USB First"
App   = Cmd
Arg   = "BootUSBFirst"

Label = "UEFI Menu"
App   = Menu
Arg   = "Uefi_Menu.cfg"
```

It is a trap. Searching every one of the 94 extracted PE32 images for the
strings that the menu would have to contain turns up nothing:

| Needle | Images containing it |
|---|---|
| `BDS_Menu` | 0 |
| `MenuHelp` | 0 |
| `Exit BDS Menu` | 0 |
| `Boot USB First` | 0 |
| `BootUSBFirst` | 0 |

(Also checked by hand in the raw `xbl_a.img`: `BootUSBFirst` does not appear
anywhere in the partition, ASCII or UTF-16LE.)

The configuration file describes a menu whose parser and renderer are not in
this build. It is a resource left over from a build variant, and the
`EnableShell = 0x1` line in `uefiplat.cfg` cannot be honoured either: no UEFI
Shell binary exists in any of the ten partitions — shell GUID
`7C04A583-9E3E-4F1C-AD65-E05268D0B4D1` is absent from all of them.

One related observation, offered as an observation and not a conclusion: the
`uefiplat.cfg` freeform is byte-identical in the `xbl` and `bds` partitions
(SHA-256 `4859f589…8ec7`), and its `[ConfigParameters]` section sets
`PlatConfigFileName = "uefiplatLA.cfg"` while no FFS file of that name exists —
the file present is `uefiplat.cfg`. Whether the loader matches by FFS name or by
that inner string was not determined.

**Consequence for testing.** USB-first ordering is a *runtime variable*, not a
compile-time constant: `QcomBds` reads a UEFI variable named `AttemptUSBFirst`
(and a config value `BootUsbFirstDelayValue`) during startup. On a handset that
has never had that variable written, USB-first is not enabled. The removable
scan at `0xed28` still exists and is still called, but the order in which it is
tried relative to `DefaultBDSBootApp = "LinuxLoader"` was not established, and
`LinuxLoader` is what normally boots Android.

Stated plainly: **inserting the stick and powering on may or may not reach the
launcher, and that has to be measured on the device.** Nothing in this
repository claims otherwise.

---

## 3. What the launcher does

`TaoyaoLauncher` is a `UEFI_APPLICATION` with no dependency on our own
SEC/PEI/DXE, so it runs on the vendor stack unchanged. Its sections:

```
[firmware]            UEFI revision, firmware vendor/revision, configuration table
                      count, console mode
[memory]              descriptor count, MiB mapped, MiB free, and the state of the
                      vendor's 0x9FC00000 "UEFI FD" region
[devices]             BlockIo / SimpleFileSystem / GOP handle counts, GOP mode,
                      resolution and pixel format
[boot configuration]  BootCurrent, BootOrder, and every Boot#### description
[acpi]                per-table load, allocation, RSDP/RSDT/XSDT installation and a
                      byte-level re-verification of what was published
[boot]                optional bootmgfw.efi chain-load
```

### 3.1 Inputs are files, not constants

The four tables are read from `\EFI\taoyao\` on the volume the application was
loaded from:

```
\EFI\taoyao\Facp.acpi
\EFI\taoyao\Madt.acpi
\EFI\taoyao\Gtdt.acpi
\EFI\taoyao\Dsdt.aml
```

They are not compiled in. Rebuilding a table and copying one file onto the stick
changes exactly what gets installed, and the bytes installed are the bytes
`Tools/acpiinfo.py` validated (the validation transcript now proves this with
`cmp`). Each file is checked for signature and for a sane `Length` field, and
only `Length` bytes are copied: `GenFw` pads the compiled blobs (the 708-byte
MADT is a 1,024-byte section), so the file size is not the table size.

### 3.2 Installation mirrors `AcpiTableDxe`

The loader reproduces the algorithm of
`MdeModulePkg/Universal/Acpi/AcpiTableDxe/AcpiTableProtocol.c` rather than
inventing one:

1. one allocation of `EfiACPIReclaimMemory` via `AllocateMaxAddress` capped at
   `0xFFFFFFFF`, so that the 32-bit `RsdtAddress` and the RSDT's 32-bit entries
   stay valid;
2. tables copied in FADT-first order on 8-byte boundaries;
3. `FADT.XDsdt` patched to the installed DSDT, `FADT.Dsdt` only when the address
   fits in 32 bits;
4. every table checksum recomputed — the `.aslc` sources deliberately ship
   checksum 0;
5. RSDT, XSDT and a 36-byte revision-2 RSDP built, with the RSDP's two
   checksums (20-byte legacy and 36-byte extended);
6. `InstallConfigurationTable()` called under `gEfiAcpi10TableGuid` with the
   20-byte legacy RSDP, and under `gEfiAcpi20TableGuid` with the full one.

### 3.3 The PASS on screen is measured

After installing, the launcher does not trust itself. It re-reads
`gST->ConfigurationTable`, finds the `gEfiAcpi20TableGuid` entry, and
re-verifies: RSDP signature and both checksums, RSDP revision/length/XSDT
pointer, XSDT signature and checksum, every entry's signature and checksum, the
presence of a FADT, and that `FADT.XDsdt` points at the DSDT it just installed.
Only then does it print `verify : RESULT PASS`. A failure names the specific
check. This is why the on-device screenshot is worth taking: it is evidence, not
an assertion.

### 3.4 What it will not do

- It writes no variable, no file, and no flash. Nothing on the handset is
  modified.
- `bootmgfw.efi` is chain-loaded **only** if both
  `\EFI\taoyao\boot-windows.txt` and `\EFI\Microsoft\Boot\bootmgfw.efi`
  exist, so a plain probe run can never start an installer by accident.
- It returns to BDS after 60 s, or on a key press.

---

## 4. Build integration

### 4.1 DSC and INF changes

`TaoyaoPkg.dsc` gained `DevicePathLib`, `MemoryAllocationLib`,
`UefiApplicationEntryPoint`, `UefiBootServicesTableLib`,
`UefiRuntimeServicesTableLib`, `UefiLib` and `StackCheckLib|…StackCheckLibNull`,
plus the component entry. `TaoyaoLauncher.inf` declares `UEFI_APPLICATION`,
`ENTRY_POINT = UefiMain`, consumes the four protocols and the four GUIDs it
prints, and produces the two ACPI configuration-table GUIDs.

### 4.2 Two build problems worth recording

**`StackCheckLib` is mandatory in current edk2.** The first build failed with
`error 4000: Instance of library class [StackCheckLib] is not found`. edk2-stable202611
lists it in `MdePkg.dec` and every module needs an instance;
`MdePkg/Library/StackCheckLibNull` is the do-nothing one.

**LTO makes GCC emit `memcpy` and EDK2 does not link a C library.** With
`-flto`, GCC 15 rewrites the copy loops inside `BasePrintLib`'s
`UnicodeVSPrint` into a call to `memcpy`, and the link fails:

```
PrintLib.c:73:(.text.UnicodeVSPrint+0x28): undefined reference to `memcpy'
```

The fix is not a flag but a library: `MdePkg/Library/CompilerIntrinsicsLib`
exists to supply `memcpy`/`memset` for exactly this, and it is force-linked
through the DSC component block:

```
Platform/Xiaomi/Taoyao/Applications/TaoyaoLauncher/TaoyaoLauncher.inf {
  <LibraryClasses>
    NULL|MdePkg/Library/CompilerIntrinsicsLib/CompilerIntrinsicsLib.inf
}
```

Putting `NULL|…` in the INF's `[LibraryClasses]` instead crashes BaseTools with
`AttributeError: 'str' object has no attribute 'Type'` — the `NULL|` form is
only legal in a DSC.

Two C-level details, both caught by `-Werror`: `EFI_DEVICE_PATH_PROTOCOL.Length`
is `UINT8 Length[2]`, not a `UINT16`, so the node length has to go through
`SetDevicePathNodeLength()`; and `EFI_ACPI_DESCRIPTION_HEADER.OemTableId` is a
`UINT64` field, so it needs its address, not its value.

### 4.3 Results

```
$ python3 Tools/peinfo.py Build/usb/TaoyaoLauncher.efi
TaoyaoLauncher.efi                          PE32+  AARCH64   32768
  file: PE32+ executable for EFI (application), ARM64, 3 sections

Magic                020b  (PE32+)
AddressOfEntryPoint  0000000000002620
ImageBase            0000000000000000
SectionAlignment     00001000
SizeOfImage          00008000
Subsystem            0000000a  (EFI application)
DllCharacteristics   00000100  (NX_COMPAT)

  0 .text   00005000  VMA 0x1000  RVA 0x1000
  1 .data   00001000  VMA 0x6000  RVA 0x6000
  2 .reloc  00001000  VMA 0x7000  RVA 0x7000
```

Payload staged in `Build/usb/`:

| File | On disk | ACPI `Length` | SHA-256 |
|---|---|---|---|
| `Facp.acpi` | 608 | 276 | `a557176a8114688238a14c0d1ab43c6f38261fa5bf01084e388593bda765b198` |
| `Gtdt.acpi` | 416 | 96 | `1dce6b892ae67d27a9290e007cbd6befd2ac11300aebf69e0b63551b8835ea88` |
| `Madt.acpi` | 1024 | 708 | `d952f1366814d6a3d4fbb8698675ffdc870d883613b5ba657c98c59fb2b75ac1` |
| `Dsdt.aml` | 36 | 36 | `459ae17fec233b0af4de7463b4f2a0cf938fe616b05d5ed7506b07d6dc9c327c` |
| `TaoyaoLauncher.efi` | 32768 | — | `c8e63a2ccce5c22b39210739594ecf89802f014b09b439be1b03c2e495c6fedb` |

`Tools/acpiinfo.py` still reports `== PASSED == 4 table(s) checked against
Platform.h`, the tables in `Build/usb/` are byte-identical to the validated
copies, `Tools/fvparse.py` still parses `TAOYAO.fd` as 1 FV / 2 FFS / 5 sections,
and `iasl -d` still round-trips the DSDT.

---

## 5. On-device procedure

### 5.1 Prepare the stick

On Windows:

```powershell
.\Scripts\make-usb-stick.cmd -Target E:\            # FAT32 stick already formatted
.\Scripts\make-usb-stick.cmd -Target E:\ -Format    # reformats; asks you to retype the letter
.\Scripts\make-usb-stick.cmd -Target D:\usb-tree    # or just build the tree for review
```

(The `.cmd` wrapper exists because this machine's execution policy refuses to run
`.ps1` files directly; `powershell -ExecutionPolicy Bypass -File
Scripts\make-usb-stick.ps1 …` is the same thing.)

The script refuses a non-FAT32 volume, refuses to format a non-removable disk,
verifies the launcher is `IMAGE_FILE_MACHINE_ARM64`, and writes:

```
\EFI\BOOT\BOOTAA64.EFI     <- TaoyaoLauncher.efi
\EFI\taoyao\Facp.acpi
\EFI\taoyao\Madt.acpi
\EFI\taoyao\Gtdt.acpi
\EFI\taoyao\Dsdt.aml
\EFI\taoyao\README.txt
```

### 5.2 Boot it

1. Power the handset off completely.
2. Insert the stick. USB-C OTG is fine; a USB-A stick through an OTG adapter
   also works if the adapter is powered or the stick is low-power.
3. Power on and let it reach the bootloader.

Nothing about the expected sequence is assumed here, because §2.4 shows the
entry path is not established. What to record is what happens:

| Observed | Meaning |
|---|---|
| The launcher's `taoyao-uefi launcher 0.1` banner appears | the removable scan ran before `LinuxLoader` — the harness is usable as-is |
| Android boots normally | `LinuxLoader` won; the removable scan either ran afterwards or not at all |
| A menu appears with `Boot USB First` | the menu *is* present after all, and §2.4's static result is wrong — photograph it |
| `verify : RESULT PASS` | tables installed and independently re-verified |
| `verify : RESULT FAIL` plus a named check | a real defect; the named check says which |

### 5.3 What to photograph

Four screens, in this order, because the output is longer than the panel:

1. the banner and the whole `[firmware]` and `[memory]` block;
2. `[devices]` and `[boot configuration]`;
3. `[acpi]` including every `ACPI <name> : <n> B loaded from <m> B file` line;
4. the `verify : …` lines and the `RESULT` line.

If the run ends with `Probe finished.` it did not hang; if the screen freezes
with garbage, that is itself a result and should be photographed too.

### 5.4 What is deliberately not provided

There is no script here that writes `BootOrder`, `BootNext` or `AttemptUSBFirst`,
and none that touches `abl_a.img`. Those are the two ways to *force* the
removable path, both are boot-affecting, and both need an explicit decision
rather than a default:

- **Variable writes** (`AttemptUSBFirst`, or a `Boot####` entry pointing at the
  stick's device path plus a `BootOrder` that puts it first) are reversible and
  do not modify any partition, but they do change what the device boots.
- **Replacing `LinuxLoader` in `abl_a.img`** would make the launcher the default
  boot application, and is a flash write. Not proposed.

---

## 6. Status: what is real and what is not

| Item | Status |
|---|---|
| ACPI table bytes for FACP/MADT/GTDT/DSDT | **Working**, byte-validated against the device tree |
| Launcher builds as PE32+ AArch64 EFI application | **Working**, 32,768 bytes, entry `0x2620`, subsystem 10 |
| Launcher installs and re-verifies the tables | **Implemented, not yet executed on hardware** — the verifier is part of the same binary |
| USB payload staging | **Working**, byte-identity proven |
| Vendor DXE stack boots an app from `\EFI\BOOT\BOOTAA64.EFI` | **Code present and disassembled**; execution order unverified |
| Reaching a BDS menu on this build | **Not supported** — no menu implementation found |
| USB-first boot ordering | **Not enabled by default**; needs a variable write, which needs approval |
| Running our own SEC/PEI/DXE on the handset | **Not started** — that is the flashing stage and stays out of scope until asked |
| Windows 11 ARM64 boot | **Not attempted**; see `Documentation/04-windows-arm64-feasibility.md` |
| SPCR / DBG2 | **Deliberately absent** — the debug UART is a Qualcomm GENI block, not PL011/16550 |
| MCFG | **Deliberately absent** — PCIe root ports are disabled in `uefiplat.cfg` (`PCIeRPNumber` commented out) |
| DSDT content | **Empty namespace (36 bytes)** — no device objects yet; a real Windows boot needs a populated DSDT |
| IORT, PPTT, SPMI, MPAM, NHLT | **Not written** |

---

## 7. Next

1. Measure §5.2 on the device and record the four screens.
2. If the removable scan runs first, the harness is usable for iteration: rebuild
   a table, copy one file, reboot.
3. If it does not, decide between a `Boot####`/`AttemptUSBFirst` variable write
   (reversible, needs approval) and stopping here.
4. Independently of the entry path, the next firmware work is the DSDT: an empty
   namespace proves the installer works but boots nothing. The decompiled device
   tree at `D:\taoyao-build\taoyao.dts` supplies the candidates, each of which
   needs a verified register window and interrupt before it can be declared:
   `/soc/ufshc@1d84000` with its QMP PHY at `/soc/ufsphy_mem@1d87000` (the
   Android bootargs name `1d84000.ufshc` as the boot device), the DWC3
   controller behind `androidboot.usbcontroller=a600000.dwc3`, the GENI serial
   block the kernel console uses (`earlycon=msm_geni_serial,0x994000`,
   `console=ttyMSM0`), `timer@17c20000` for the GIC timer frames, and
   `qcom,wdt@17c10000` for the watchdog.
