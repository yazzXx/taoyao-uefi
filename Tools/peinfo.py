#!/usr/bin/env python3
"""taoyao-uefi :: report PE/COFF (and TE) machine type + subsystem for UEFI images."""
import sys, struct, os

MACH = {0x014c: "I386", 0x01c0: "ARM", 0x01c2: "THUMB/ARMNT", 0x01c4: "ARMv7",
        0x8664: "AMD64", 0xaa64: "AARCH64", 0x0200: "IA64", 0x5064: "RISCV64"}

def info(p):
    d = open(p, "rb").read()
    if d[:2] == b"VZ":                      # TE image
        mach, stripped = struct.unpack_from("<HH", d, 2)
        return {"fmt": "TE", "machine": MACH.get(mach, hex(mach)), "stripped": stripped,
                "size": len(d)}
    if d[:2] == b"MZ":
        pe = struct.unpack_from("<I", d, 0x3c)[0]
        if d[pe:pe+4] != b"PE\0\0":
            return {"fmt": "MZ(no PE)", "machine": "?"}
        mach = struct.unpack_from("<H", d, pe+4)[0]
        opt = pe + 24
        magic = struct.unpack_from("<H", d, opt)[0]
        subsys = struct.unpack_from("<H", d, opt + (68 if magic == 0x20b else 68))[0]
        return {"fmt": "PE32+" if magic == 0x20b else "PE32",
                "machine": MACH.get(mach, hex(mach)),
                "subsystem": subsys, "size": len(d)}
    return {"fmt": "unknown", "machine": d[:8].hex()}

if __name__ == "__main__":
    for p in sys.argv[1:]:
        i = info(p)
        print(f"{os.path.basename(p)[:64]:<66} {i['fmt']:<6} {i['machine']:<9} {i.get('size','')}")
