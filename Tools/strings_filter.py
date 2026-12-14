#!/usr/bin/env python3
"""taoyao-uefi :: dependency-free strings extractor with keyword filter."""
import sys, re, os

def strings(data, minlen=5):
    pat = re.compile(rb"[\x20-\x7e]{%d,}" % minlen)
    for m in pat.finditer(data):
        yield m.start(), m.group().decode("latin1")

def main():
    path = sys.argv[1]
    kws = [k.lower() for k in sys.argv[2:]]
    with open(path, "rb") as f:
        data = f.read()
    n = 0
    for off, s in strings(data):
        if kws and not any(k in s.lower() for k in kws):
            continue
        print(f"{off:08x}  {s}")
        n += 1
    print(f"--- {n} match(es) in {os.path.basename(path)}", file=sys.stderr)

main()
