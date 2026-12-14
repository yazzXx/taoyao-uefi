#!/usr/bin/env python3
"""taoyao-uefi :: quick triage of a firmware blob (entropy, zero pages, magic)."""
import sys, math, collections, os

MAGIC = {
    b"\x1f\x8b": "gzip", b"\x28\xb5\x2f\xfd": "zstd", b"\x04\x22\x4d\x18": "lz4-frame",
    b"\x02\x21\x4c\x18": "lz4-block", b"PK\x03\x04": "zip", b"\x5d\x00\x00": "lzma",
    b"\x89LZO": "lzo", b"\x7fELF": "elf", b"MZ": "pe/dos", b"\xfd7zXZ\x00": "xz",
    b"\x89PNG": "png", b"\xd7\xb7\xab\x1e": "qualcomm-dtbo",
}

def hm(data, bs=4096):
    out = []
    for i in range(0, len(data), bs):
        ch = data[i:i+bs]
        if not ch:
            continue
        c = collections.Counter(ch)
        e = -sum((v/len(ch))*math.log2(v/len(ch)) for v in c.values())
        out.append((i, e, len(set(ch))))
    return out

def main():
    p = sys.argv[1]
    d = open(p, "rb").read()
    print(f"file={os.path.basename(p)} size={len(d)}")
    for m, n in MAGIC.items():
        if d.startswith(m):
            print(f"magic@0: {n}")
    # overall stats
    c = collections.Counter(d)
    e = -sum((v/len(d))*math.log2(v/len(d)) for v in c.values())
    print(f"entropy={e:.3f} bits/byte  unique={len(c)}  zero%={100*c[0]/len(d):.2f}")
    blocks = hm(d)
    z = [b for b in blocks if b[1] < 0.2]
    print(f"blocks={len(blocks)} low-entropy blocks(<0.2)={len(z)}")
    print("first 16 blocks (offset, entropy, uniques):")
    for b in blocks[:16]:
        print(f"  0x{b[0]:08x}  {b[1]:.3f}  {b[2]}")
    print("first 96 bytes:", d[:96].hex(" "))
    # locate first sustained printable run
    import re
    m = re.search(rb"[\x20-\x7e]{30,}", d)
    if m:
        print(f"first long printable at 0x{m.start():x}: {m.group()[:120]!r}")
    else:
        print("no printable run >=30 bytes")

main()
