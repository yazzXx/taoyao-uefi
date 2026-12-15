<#
.SYNOPSIS
    Stage the taoyao-uefi removable-media test payload onto a FAT32 volume.

.DESCRIPTION
    The stock vendor firmware on the Xiaomi 12 Lite already ships a complete
    EDK2 DXE stack whose BDS honours BootOrder/Boot####/BootNext and, failing
    that, the removable path \EFI\BOOT\BOOTAA64.EFI. That means the ACPI
    tables and the launcher can be exercised on the handset without writing a
    single byte to any boot partition: everything is read from a USB stick.

    This script only ever copies files. It will not format a volume unless the
    caller passes -Format and confirms, because formatting the wrong disk is
    not recoverable.

    Resulting layout:

        \EFI\BOOT\BOOTAA64.EFI        TaoyaoLauncher.efi
        \EFI\taoyao\Facp.acpi         from the build staging directory
        \EFI\taoyao\Madt.acpi
        \EFI\taoyao\Gtdt.acpi
        \EFI\taoyao\Dsdt.aml
        \EFI\taoyao\README.txt        what this stick is, for future you

    bootmgfw.efi and boot-windows.txt are NOT staged: the launcher only
    chain-loads Windows when both are present, and a missing bootmgfw.efi on
    FAT32 would just fail to load. Add them by hand once the ACPI install has
    been confirmed to work.

.PARAMETER Target
    Drive root ("E:\") or an existing directory to stage into. A directory is
    useful for reviewing the tree before copying it to the stick.

.PARAMETER Source
    Directory holding Facp.acpi, Madt.acpi, Gtdt.acpi, Dsdt.aml and
    TaoyaoLauncher.efi. Defaults to the repository's Build\usb directory,
    which Scripts/build-taoyao.sh populates.

.PARAMETER Format
    Format Target as FAT32 first. Destructive; requires -Confirm:$false or an
    interactive "yes".

.EXAMPLE
    .\Scripts\make-usb-stick.ps1 -Target E:\

.EXAMPLE
    .\Scripts\make-usb-stick.ps1 -Target D:\taoyao-build\usb-tree
#>

[CmdletBinding()]
param (
    [Parameter(Mandatory = $true)]
    [string] $Target,

    [string] $Source,

    [switch] $Format
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $Source) {
    $Source = Join-Path $repoRoot 'Build\usb'
}

$required = @(
    'TaoyaoLauncher.efi',
    'Facp.acpi',
    'Madt.acpi',
    'Gtdt.acpi',
    'Dsdt.aml'
)

Write-Host "taoyao-uefi USB staging"
Write-Host "  source : $Source"
Write-Host "  target : $Target"
Write-Host ""

# ---------------------------------------------------------------- source check

if (-not (Test-Path -LiteralPath $Source -PathType Container)) {
    throw "source directory not found: $Source (run Scripts/build-taoyao.sh first)"
}

$missing = @()
foreach ($name in $required) {
    $path = Join-Path $Source $name
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        $missing += $name
    }
}
if ($missing.Count -gt 0) {
    throw ("source is incomplete, missing: " + ($missing -join ', '))
}

# The launcher must be an AArch64 EFI application; a wrong-arch file would be
# rejected by the firmware with a useless "not found" style error.
$launcher = Join-Path $Source 'TaoyaoLauncher.efi'
$pe = [System.IO.File]::ReadAllBytes($launcher)
if ($pe.Length -lt 0x40 -or $pe[0] -ne 0x4D -or $pe[1] -ne 0x5A) {
    throw "$launcher is not a PE image (missing MZ header)"
}
$peOffset = [BitConverter]::ToInt32($pe, 0x3C)
if ($peOffset -lt 0x40 -or ($peOffset + 6) -ge $pe.Length) {
    throw "$launcher has a nonsense e_lfanew"
}
if ([BitConverter]::ToUInt32($pe, $peOffset) -ne 0x00004550) {
    throw "$launcher has no PE signature"
}
$machine = [BitConverter]::ToUInt16($pe, $peOffset + 4)
if ($machine -ne 0xAA64) {
    throw ("{0} is machine 0x{1:X4}, expected 0xAA64 (ARM64)" -f $launcher, $machine)
}
Write-Host ("  launcher: PE32+ ARM64, {0:N0} bytes, {1} sections" -f `
    $pe.Length, [BitConverter]::ToUInt16($pe, $peOffset + 6))

# ---------------------------------------------------------------- target check

$isDriveRoot = $Target -match '^[A-Za-z]:\\?$'
if ($isDriveRoot) {
    $letter = $Target.Substring(0, 2).ToUpperInvariant()
    $volume = Get-Volume -DriveLetter $letter.Substring(0, 1) -ErrorAction SilentlyContinue
    if (-not $volume) {
        throw "no volume mounted at $letter"
    }
    Write-Host ("  volume : {0} {1}, {2:N1} GiB free of {3:N1} GiB" -f `
        $volume.FileSystemLabel, $volume.FileSystem,
        ($volume.SizeRemaining / 1GB), ($volume.Size / 1GB))

    if ($Format) {
        if ($volume.DriveType -ne 'Removable') {
            throw "$letter is a $($volume.DriveType) disk; refusing to format. Pass a USB stick."
        }
        Write-Warning "This erases everything on $letter ($($volume.FileSystemLabel))."
        $answer = Read-Host "Type the drive letter ($($volume.DriveLetter.Substring(0,1))) to confirm"
        if ($answer -ne $volume.DriveLetter.Substring(0, 1)) {
            throw "not confirmed; nothing was written"
        }
        Format-Volume -DriveLetter $volume.DriveLetter -FileSystem FAT32 -NewFileSystemLabel 'TAOYAO' -Confirm:$false | Out-Null
        Write-Host "  formatted as FAT32"
    } elseif ($volume.FileSystem -ne 'FAT32') {
        throw ("$letter is {0}; the vendor BDS only reads FAT32 from removable media. Re-run with -Format." -f $volume.FileSystem)
    }
} else {
    New-Item -ItemType Directory -Force -Path $Target | Out-Null
    Write-Host "  volume : plain directory (not a drive root), no format check"
}

# ---------------------------------------------------------------- copy

$bootDir = Join-Path $Target 'EFI\BOOT'
$acpiDir = Join-Path $Target 'EFI\taoyao'
New-Item -ItemType Directory -Force -Path $bootDir, $acpiDir | Out-Null

Copy-Item -LiteralPath $launcher -Destination (Join-Path $bootDir 'BOOTAA64.EFI') -Force
foreach ($name in $required[1..($required.Count - 1)]) {
    Copy-Item -LiteralPath (Join-Path $Source $name) -Destination (Join-Path $acpiDir $name) -Force
}

$readme = @'
taoyao-uefi removable-media test payload
=======================================

This stick boots the Xiaomi 12 Lite (taoyao / SM7325) into a UEFI application
that installs a taoyao-specific ACPI table set at runtime and prints what the
vendor firmware reports about itself. It writes nothing to the phone.

  \EFI\BOOT\BOOTAA64.EFI   TaoyaoLauncher, a UEFI_APPLICATION for AARCH64
  \EFI\taoyao\*.acpi       FACP, APIC (MADT), GTDT
  \EFI\taoyao\Dsdt.aml     DSDT

The launcher reads the tables from this directory rather than embedding them,
so replacing a file here changes exactly what gets installed.

Read the screen output. The sections are [firmware], [memory], [devices],
[boot configuration], [acpi] and [boot]. The last [acpi] line is either
"verify : RESULT PASS" or a specific failure.

Windows chain-loading is off by default. To try it, add
\EFI\Microsoft\Boot\bootmgfw.efi and an empty \EFI\taoyao\boot-windows.txt.
'@
Set-Content -LiteralPath (Join-Path $acpiDir 'README.txt') -Value $readme -Encoding ASCII

# ---------------------------------------------------------------- verify

Write-Host ""
Write-Host "staged:"
$total = 0
foreach ($name in @('EFI\BOOT\BOOTAA64.EFI', 'EFI\taoyao\Facp.acpi',
                    'EFI\taoyao\Madt.acpi', 'EFI\taoyao\Gtdt.acpi',
                    'EFI\taoyao\Dsdt.aml', 'EFI\taoyao\README.txt')) {
    $path = Join-Path $Target $name
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "staging verification failed: $path missing"
    }
    $len = (Get-Item -LiteralPath $path).Length
    $total += $len
    Write-Host ("  {0,-28} {1,9:N0} B" -f $name, $len)
}
Write-Host ("  {0,-28} {1,9:N0} B" -f 'total', $total)
Write-Host ""
Write-Host "Done. Safely eject, then boot the handset with the stick inserted."
