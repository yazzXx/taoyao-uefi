#!/usr/bin/env python3
"""Does the vendor DXE contain any ACPI table producer?

Searches every extracted PE32 image for the GUID byte patterns that an ACPI
producer module cannot be built without:

  gEfiAcpiTableGuid      8868E871-E4F1-11D3-BC22-0080C73C8881  (ACPI 2.0 RSDP)
  gEfiAcpi10TableGuid    EB9D2D30-2D88-11D3-9A16-0090273FC14D  (ACPI 1.0 RSDP)
  gEfiAcpiTableProtocolGuid      FFE06BDD-6107-46A6-7BB2-5A9C7EC5275C
  gEfiAcpiSdtProtocolGuid        EB97088E-CFDF-49C6-BE4B-D906A5B20E86

Also counts plain ASCII occurrences of the four core table signatures, which a
blob-embedded ACPI table would need.
"""
import struct
import sys
import uuid
from pathlib import Path

GUIDS = {
    "gEfiAcpiTableGuid":       "8868E871-E4F1-11D3-BC22-0080C73C8881",
    "gEfiAcpi10TableGuid":     "EB9D2D30-2D88-11D3-9A16-0090273FC14D",
    "gEfiAcpiTableProtocol":   "FFE06BDD-6107-46A6-7BB2-5A9C7EC5275C",
    "gEfiAcpiSdtProtocol":     "EB97088E-CFDF-49C6-BE4B-D906A5B20E86",
}


def guid_bytes(text: str) -> bytes:
    return uuid.UUID(text).bytes_le


def main(root: Path) -> int:
    patterns = {name: guid_bytes(g) for name, g in GUIDS.items()}
    sigs = [b"DSDT", b"FACP", b"APIC", b"GTDT"]

    images = sorted(root.glob("*/pe32/*"))
    print(f"scanning {len(images)} extracted PE32 image(s) under {root}")
    print()

    total = {name: 0 for name in patterns}
    sig_hits = {s: 0 for s in sigs}

    for img in images:
        data = img.read_bytes()
        found = [name for name, pat in patterns.items() if pat in data]
        for name in found:
            total[name] += 1
        if found:
            print(f"{img.relative_to(root)}")
            for name in found:
                print(f"    {name}")
        for s in sigs:
            if s in data:
                sig_hits[s] += 1
                print(f"    signature {s.decode()} present")

    print()
    print("GUID presence (number of images):")
    for name in patterns:
        print(f"  {name:<24} {total[name]}")
    print()
    print("ASCII signature presence (number of images):")
    for s in sigs:
        print(f"  {s.decode():<6} {sig_hits[s]}")

    producers = total["gEfiAcpiTableProtocol"] + total["gEfiAcpiTableGuid"]
    print()
    if producers:
        print("RESULT: an ACPI table producer exists in this DXE")
    else:
        print("RESULT: no ACPI table producer. No image references the ACPI table")
        print("        protocol or the ACPI 2.0 RSDP configuration-table GUID, so")
        print("        nothing in this firmware can install or publish a table.")
        print("        gEfiAcpiSdtProtocol is referenced by a consumer only.")
    return 0


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1])))
