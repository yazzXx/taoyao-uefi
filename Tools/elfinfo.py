#!/usr/bin/env python3
"""taoyao-uefi :: minimal ELF header / program header inspector (no deps)."""
import sys, struct, os

EM = {0:"NONE",2:"SPARC",3:"x86",8:"MIPS",20:"PPC",21:"PPC64",40:"ARM",62:"x86_64",183:"AARCH64",243:"RISCV"}

def elf_info(path):
    with open(path, "rb") as f:
        d = f.read()
    if d[:4] != b"\x7fELF":
        return {"file": os.path.basename(path), "error": "not ELF"}
    cls = d[4]
    is64 = cls == 2
    e = "<" if d[5] == 1 else ">"
    if is64:
        (e_type, e_machine, e_version, e_entry, e_phoff, e_shoff, e_flags,
         e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx) = \
            struct.unpack_from(e + "HHIQQQIHHHHHH", d, 16)
    else:
        (e_type, e_machine, e_version, e_entry, e_phoff, e_shoff, e_flags,
         e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx) = \
            struct.unpack_from(e + "HHIIIIIHHHHHH", d, 16)
    info = {
        "file": os.path.basename(path),
        "size": len(d),
        "class": "ELF64" if is64 else "ELF32",
        "endian": "LE" if e == "<" else "BE",
        "machine": EM.get(e_machine, str(e_machine)),
        "type": e_type,
        "entry": hex(e_entry),
        "flags": hex(e_flags),
        "phnum": e_phnum,
        "shnum": e_shnum,
        "shstrndx": e_shstrndx,
    }
    # section names
    names = []
    if e_shoff and e_shnum and e_shstrndx < e_shnum:
        def sh(i):
            off = e_shoff + i * e_shentsize
            if is64:
                return struct.unpack_from(e + "IIQQQQIIQQ", d, off)
            return struct.unpack_from(e + "IIIIIIIIII", d, off)
        strtab_off = sh(e_shstrndx)[4]
        for i in range(e_shnum):
            nm_off = sh(i)[0]
            end = d.find(b"\x00", strtab_off + nm_off)
            if end > 0:
                names.append(d[strtab_off + nm_off:end].decode("latin1"))
    info["sections"] = names
    return info

if __name__ == "__main__":
    for p in sys.argv[1:]:
        i = elf_info(p)
        print("=" * 70)
        for k, v in i.items():
            if k == "sections":
                print(f"  sections({len(v)}): {', '.join(v[:24])}{' ...' if len(v) > 24 else ''}")
            else:
                print(f"  {k}: {v}")
