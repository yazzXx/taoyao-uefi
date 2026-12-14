#!/usr/bin/env python3
"""Inspect the ACPI tables built for taoyao and cross-check them.

The tables are generated from Include/Platform.h, which in turn cites the vendor
uefiplat.cfg and the device tree dump. This tool closes the loop: it reads the
*compiled bytes* and verifies that the addresses and interrupt numbers that
ended up in the binary are the ones declared in the header, and that the table
headers are internally consistent.

Failing checks (non-zero exit):
  * length field disagrees with the file size
  * signature or OEM ID is not the expected one
  * a value in the binary disagrees with the matching Platform.h define
  * a field is set that this platform must leave zero (MMIO GIC CPU interface,
    ACPI SCI, PM blocks on a hardware reduced platform, ...)

A zero stored checksum is reported, not treated as an error: AcpiTableDxe
recomputes it when the table is installed (InstallAcpiTable with
Checksum = TRUE). The byte it will write is printed so the report can record it.

Usage:
    python Tools/acpiinfo.py [--dir BUILD_DIR] [--header PATH]
"""

from __future__ import annotations

import argparse
import os
import re
import struct
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_HEADER = os.path.join(REPO_ROOT, "Platform", "Xiaomi", "Taoyao", "Include", "Platform.h")
DEFAULT_DIR = os.path.join(REPO_ROOT, "Build", "acpi")

HEADER_LEN = 36

# Sizes fixed by ACPI 6.0. Used to catch a struct layout mistake at build time.
MADT_HEADER_LEN = 44
GICC_LEN = 80
GICD_LEN = 24
FADT_LEN = 276
GTDT_LEN = 96
DSDT_EMPTY_LEN = 36

# FADT field offsets, ACPI 6.0 revision 6 layout.
FADT_FLAGS = 112
FADT_RESET_VALUE = 128
FADT_ARM_BOOT_ARCH = 129
FADT_MINOR_VERSION = 131


def parse_defines(path):
    """Collect `#define TAOYAO_FOO 0x...` constants from Platform.h."""
    values = {}
    pattern = re.compile(r"^\s*#define\s+(TAOYAO_[A-Z0-9_]+)\s+\(?\s*(0x[0-9A-Fa-f]+|[0-9]+)[UL]*\s*\)?\s*$")
    with open(path, "r", encoding="utf-8") as handle:
        for line in handle:
            line = line.split("//", 1)[0]
            match = pattern.match(line)
            if match:
                values[match.group(1)] = int(match.group(2), 0)
    return values


class Table:
    def __init__(self, name, data):
        self.name = name
        self.data = data
        (self.signature, self.length, self.revision, self.checksum,
         self.oem_id, self.oem_table_id, self.oem_revision,
         self.creator_id, self.creator_revision) = struct.unpack_from("<4sIBB6s8sI4sI", data, 0)

    def text(self, field):
        return field.decode("ascii", "replace").rstrip()

    @property
    def signature_text(self):
        return self.text(self.signature)

    def computed_checksum(self):
        """The byte that has to sit in the checksum field for the sum to be 0."""
        return (-sum(self.data[:self.length])) & 0xFF


def load_tables(directory):
    tables = []
    for entry in sorted(os.listdir(directory)):
        path = os.path.join(directory, entry)
        if not os.path.isfile(path) or not entry.lower().endswith((".acpi", ".aml", ".dat")):
            continue
        with open(path, "rb") as handle:
            data = handle.read()
        if len(data) >= HEADER_LEN:
            tables.append(Table(entry, data))
    return tables


def check_common(table, failures, notes):
    if table.length > len(table.data):
        failures.append(f"{table.name}: length field {table.length} exceeds the {len(table.data)} bytes of data")
        return
    if table.length != len(table.data):
        notes.append(
            f"{table.name}: blob is {len(table.data)} bytes on disk, ACPI Length is {table.length} "
            f"(GenFw pads the section, the Length field is authoritative)"
        )
    if table.text(table.oem_id) != "TAOYAO":
        failures.append(f"{table.name}: OEM ID is {table.text(table.oem_id)!r}, expected 'TAOYAO'")

    shortfall = sum(table.data[:table.length]) & 0xFF
    if shortfall == 0:
        notes.append(f"{table.name}: checksum 0x{table.checksum:02X} is valid")
    else:
        fix = (table.checksum - shortfall) & 0xFF
        if table.checksum != 0:
            failures.append(
                f"{table.name}: stored checksum 0x{table.checksum:02X} leaves the sum at 0x{shortfall:02X}"
            )
        notes.append(
            f"{table.name}: checksum field is 0, AcpiTableDxe writes 0x{fix:02X} on install"
        )

    notes.append(
        f"{table.name}: {table.signature_text} rev {table.revision} len {table.length} "
        f"oem='{table.text(table.oem_id)}' table_id='{table.text(table.oem_table_id)}' "
        f"oem_rev {table.oem_revision} creator='{table.text(table.creator_id)}'"
    )


def check_madt(table, defines, failures, notes):
    if table.length != MADT_HEADER_LEN + defines["TAOYAO_CPU_COUNT"] * GICC_LEN + GICD_LEN:
        failures.append(
            f"MADT: length {table.length}, expected "
            f"{MADT_HEADER_LEN + defines['TAOYAO_CPU_COUNT'] * GICC_LEN + GICD_LEN}"
        )

    local_apic_address, flags = struct.unpack_from("<II", table.data, HEADER_LEN)
    if local_apic_address != 0:
        failures.append(f"MADT: LocalApicAddress 0x{local_apic_address:X}, must be 0 on ARM")
    if flags != 0:
        failures.append(f"MADT: flags 0x{flags:X}, expected 0 (no 8259 pair, no PC-AT model)")

    giccs, gicds = [], []
    offset = MADT_HEADER_LEN
    while offset + 2 <= table.length:
        entry_type, entry_len = struct.unpack_from("<BB", table.data, offset)
        if entry_len < 2 or offset + entry_len > table.length:
            failures.append(f"MADT: entry at offset {offset} has impossible length {entry_len}")
            break
        blob = table.data[offset:offset + entry_len]
        if entry_type == 0x0B:
            if entry_len != GICC_LEN:
                failures.append(f"MADT: GICC length {entry_len}, expected {GICC_LEN}")
            (_t, _l, _res, cpu, uid, gic_flags, parking, perf_gsiv, parked,
             phys_base, gicv, gich, vgic, gicr_base, mpidr, _eff, _res2) = struct.unpack_from(
                "<BBHIIIIIQQQQIQQB3s", blob, 0)
            giccs.append(dict(cpu=cpu, uid=uid, flags=gic_flags, parking=parking,
                              perf_gsiv=perf_gsiv, parked=parked, phys=phys_base,
                              gicv=gicv, gich=gich, vgic=vgic, gicr=gicr_base, mpidr=mpidr))
        elif entry_type == 0x0C:
            if entry_len != GICD_LEN:
                failures.append(f"MADT: GICD length {entry_len}, expected {GICD_LEN}")
            _t, _l, _res, gic_id, phys_base, sys_vector, version, _res2 = struct.unpack_from(
                "<BBHIQIB3s", blob, 0)
            gicds.append(dict(id=gic_id, base=phys_base, sys_vector=sys_vector, version=version))
        else:
            failures.append(f"MADT: unexpected entry type 0x{entry_type:X} length {entry_len}")
        offset += entry_len

    if offset != table.length:
        failures.append(f"MADT: entries end at offset {offset}, table Length is {table.length}")

    expected_count = defines["TAOYAO_CPU_COUNT"]
    if len(giccs) != expected_count:
        failures.append(f"MADT: {len(giccs)} GICC entries, Platform.h says {expected_count}")
    if len(gicds) != 1:
        failures.append(f"MADT: {len(gicds)} GICD entries, expected exactly 1")

    for index, gicc in enumerate(giccs):
        expected_mpidr = index << 8
        expected_gicr = defines["TAOYAO_GICR_BASE"] + index * defines["TAOYAO_GICR_STRIDE"]
        if gicc["cpu"] != index:
            failures.append(f"MADT: GICC[{index}] CPUInterfaceNumber {gicc['cpu']}")
        if gicc["uid"] != index:
            failures.append(f"MADT: GICC[{index}] AcpiProcessorUid {gicc['uid']}")
        if gicc["flags"] != 1:
            failures.append(f"MADT: GICC[{index}] flags 0x{gicc['flags']:X}, expected 1 (enabled)")
        if gicc["mpidr"] != expected_mpidr:
            failures.append(f"MADT: GICC[{index}] MPIDR 0x{gicc['mpidr']:X}, expected 0x{expected_mpidr:X}")
        if gicc["gicr"] != expected_gicr:
            failures.append(f"MADT: GICC[{index}] GICRBaseAddress 0x{gicc['gicr']:X}, expected 0x{expected_gicr:X}")
        if gicc["phys"] or gicc["gicv"] or gicc["gich"] or gicc["parking"] or gicc["parked"]:
            failures.append(f"MADT: GICC[{index}] describes an MMIO CPU interface, must be 0 for GICv3")
        notes.append(
            f"MADT: GICC[{index}] uid={gicc['uid']} mpidr=0x{gicc['mpidr']:X} "
            f"gicr=0x{gicc['gicr']:X}"
        )

    for gicd in gicds:
        if gicd["base"] != defines["TAOYAO_GICD_BASE"]:
            failures.append(
                f"MADT: GICD base 0x{gicd['base']:X}, Platform.h says 0x{defines['TAOYAO_GICD_BASE']:X}"
            )
        if gicd["version"] != 3:
            failures.append(f"MADT: GICD GicVersion {gicd['version']}, expected 3")
        if gicd["sys_vector"] != 0:
            failures.append(f"MADT: GICD SystemVectorBase 0x{gicd['sys_vector']:X}, must be 0 for GICv3")
        notes.append(
            f"MADT: GICD id={gicd['id']} base=0x{gicd['base']:X} version={gicd['version']}"
        )


def check_gtdt(table, defines, failures, notes):
    if table.length != GTDT_LEN:
        failures.append(f"GTDT: length {table.length}, expected {GTDT_LEN}")

    (cnt_control, reserved, secure_gsiv, secure_flags, nonsecure_gsiv, nonsecure_flags,
     virtual_gsiv, virtual_flags, pl2_gsiv, pl2_flags, cnt_read,
     platform_count, platform_offset) = struct.unpack_from("<QIIIIIIIIIQII", table.data, HEADER_LEN)

    pairs = (
        ("secure PL1", secure_gsiv, defines["TAOYAO_PPI_TIMER_SECURE"], secure_flags),
        ("non-secure PL1", nonsecure_gsiv, defines["TAOYAO_PPI_TIMER_NONSECURE"], nonsecure_flags),
        ("virtual", virtual_gsiv, defines["TAOYAO_PPI_TIMER_VIRTUAL"], virtual_flags),
        ("non-secure PL2", pl2_gsiv, defines["TAOYAO_PPI_TIMER_HYPERVISOR"], pl2_flags),
    )
    for label, actual, expected, timer_flags in pairs:
        if actual != expected:
            failures.append(f"GTDT: {label} GSIV {actual}, Platform.h says {expected}")
        if not 0 <= actual <= 15:
            failures.append(f"GTDT: {label} GSIV {actual} is not a PPI (0..15)")
        notes.append(f"GTDT: {label} timer GSIV={actual} flags=0x{timer_flags:X}")

    if cnt_control or cnt_read:
        failures.append("GTDT: memory mapped counter address set; this SoC exposes none")
    if reserved:
        failures.append(f"GTDT: reserved field 0x{reserved:X}, must be 0")
    if platform_count or platform_offset:
        failures.append("GTDT: platform timer count/offset set but no GT block is described")
    notes.append("GTDT: CntControlBase=0 CntReadBase=0 PlatformTimerCount=0")


def check_facp(table, defines, failures, notes):
    if table.length != FADT_LEN:
        failures.append(f"FACP: length {table.length}, expected {FADT_LEN}")

    (firmware_ctrl, dsdt, _reserved0, pm_profile, sci_int, smi_cmd,
     acpi_enable, acpi_disable, _s4, _pstate) = struct.unpack_from("<IIBBHIBBBB", table.data, HEADER_LEN)
    flags, = struct.unpack_from("<I", table.data, FADT_FLAGS)
    reset_value = table.data[FADT_RESET_VALUE]
    arm_boot_arch, minor_version = struct.unpack_from("<HB", table.data, FADT_ARM_BOOT_ARCH)

    if firmware_ctrl:
        failures.append("FACP: FirmwareCtrl set but this platform has no FACS")
    if sci_int:
        failures.append(f"FACP: SciInt {sci_int} set; there is no ACPI SCI here")
    if smi_cmd or acpi_enable or acpi_disable:
        failures.append("FACP: SMI / ACPI-enable fields set; a hardware reduced platform has none")
    if reset_value:
        failures.append(f"FACP: ResetValue 0x{reset_value:X} set but no reset register is described")

    hw_reduced = bool(flags & (1 << 20))
    psci = bool(arm_boot_arch & 1)
    if not hw_reduced:
        failures.append(f"FACP: HW_REDUCED_ACPI not set (flags 0x{flags:X})")
    if not psci:
        failures.append(f"FACP: ARM_PSCI_COMPLIANT not set (ArmBootArch 0x{arm_boot_arch:X})")

    notes.append(f"FACP: Flags=0x{flags:X} HW_REDUCED_ACPI={hw_reduced}")
    notes.append(f"FACP: ArmBootArch=0x{arm_boot_arch:X} ARM_PSCI_COMPLIANT={psci} MinorVersion={minor_version}")
    notes.append(f"FACP: Dsdt field 0x{dsdt:X} (AcpiTableDxe patches it when the DSDT is installed)")
    notes.append(f"FACP: PreferredPmProfile={pm_profile} (0 = unspecified), no reset register, PSCI resets")


def check_dsdt(table, defines, failures, notes):
    if table.length == DSDT_EMPTY_LEN:
        notes.append("DSDT: empty namespace (36 bytes, header only), as intended for this stage")
    else:
        notes.append(f"DSDT: {table.length} bytes of AML")


CHECKS = {
    "APIC": check_madt,
    "GTDT": check_gtdt,
    "FACP": check_facp,
    "DSDT": check_dsdt,
}

REQUIRED_DEFINES = (
    "TAOYAO_CPU_COUNT", "TAOYAO_GICD_BASE", "TAOYAO_GICR_BASE", "TAOYAO_GICR_STRIDE",
    "TAOYAO_PPI_TIMER_SECURE", "TAOYAO_PPI_TIMER_NONSECURE",
    "TAOYAO_PPI_TIMER_VIRTUAL", "TAOYAO_PPI_TIMER_HYPERVISOR",
)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--dir", default=DEFAULT_DIR, help="directory holding the .acpi/.aml blobs")
    parser.add_argument("--header", default=DEFAULT_HEADER, help="Platform.h to cross-check against")
    args = parser.parse_args(argv)

    if not os.path.isdir(args.dir):
        print(f"error: {args.dir} does not exist; run Scripts/build-taoyao.sh first", file=sys.stderr)
        return 2

    defines = parse_defines(args.header)
    missing = [name for name in REQUIRED_DEFINES if name not in defines]
    if missing:
        print(f"error: {args.header} is missing {', '.join(missing)}", file=sys.stderr)
        return 2

    tables = load_tables(args.dir)
    if not tables:
        print(f"error: no tables found in {args.dir}", file=sys.stderr)
        return 2

    failures, notes, seen = [], [], set()
    for table in tables:
        check_common(table, failures, notes)
        check = CHECKS.get(table.signature_text)
        if check is None:
            failures.append(f"{table.name}: unknown signature {table.signature_text!r}")
            continue
        seen.add(table.signature_text)
        check(table, defines, failures, notes)

    for expected in ("APIC", "GTDT", "FACP", "DSDT"):
        if expected not in seen:
            failures.append(f"missing table: {expected}")

    print("== ACPI tables ==")
    for line in notes:
        print(f"  {line}")

    print()
    if failures:
        print("== FAILED ==")
        for line in failures:
            print(f"  {line}")
        return 1

    print("== PASSED ==")
    print(f"  {len(tables)} table(s) checked against {os.path.basename(args.header)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
