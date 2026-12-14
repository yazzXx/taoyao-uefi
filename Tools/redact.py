#!/usr/bin/env python3
"""Redact device identifiers from captured dumps before publishing.

The captures in ``ReverseEngineering/DeviceDump`` come from a real handset and
contain identifiers that must not end up in a public repository: the boot
serial, the IMEI values, LAN addresses of the test setup and occasionally a
Wi-Fi/Bluetooth MAC.  This tool rewrites those in place using a fixed rule set
so the redaction is auditable and reproducible (no manual editing drift).

Usage:
    python Tools/redact.py --check  <files...>   # report only, exit 1 if dirty
    python Tools/redact.py          <files...>   # rewrite in place

Only plain-text files are touched; binary blobs are skipped by extension.
"""

from __future__ import annotations

import argparse
import os
import re
import sys

BINARY_EXT = {".dtb", ".img", ".efi", ".bin", ".bmp", ".fv", ".te", ".gz", ".lzma"}

# Ordered rules. Each entry is (compiled pattern, replacement, label).
RULES = [
    # ro.boot.serialno -> keep the key, drop the value
    (re.compile(r"(?im)^(\[[^\]]*serialno[^\]]*\]\s*:\s*\[)[^\]]*(\])"),
     r"\1REDACTED\2", "serialno property"),
    # imei / imei1 / imei2 properties
    (re.compile(r"(?im)^(\[[^\]]*imei[^\]]*\]\s*:\s*\[)\d+(\])"),
     r"\1REDACTED\2", "imei property"),
    # bare 15-digit IMEI anywhere else (dmesg, docs)
    (re.compile(r"\b86\d{13}\b"), "[IMEI-REDACTED]", "imei literal"),
    # serialno= value on the kernel command line
    (re.compile(r"(androidboot\.serialno=)[^\s\"',]+"), r"\1[REDACTED]", "cmdline serial"),
    # MAC addresses (dmesg / sysfs captures)
    (re.compile(r"\b(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b"),
     "[MAC-REDACTED]", "mac address"),
    # private LAN address of the ADB-over-Wi-Fi test link
    (re.compile(r"\b192\.168\.\d{1,3}\.\d{1,3}(?::\d{2,5})?\b"),
     "<adb-host>", "lan address"),
    # local Windows home directory of the working machine
    (re.compile(r"C:\\Users\\[^\\\s\"]+"), "<home>", "home path"),
]


def redact_text(text: str) -> tuple[str, dict[str, int]]:
    counts: dict[str, int] = {}
    for pattern, repl, label in RULES:
        new, n = pattern.subn(repl, text)
        if n and new != text:          # ignore matches that rewrite to themselves
            counts[label] = counts.get(label, 0) + n
            text = new
    return text, counts


def process(path: str, check_only: bool) -> tuple[int, dict[str, int]]:
    if os.path.splitext(path)[1].lower() in BINARY_EXT:
        return 0, {}
    try:
        with open(path, "r", encoding="utf-8", errors="surrogateescape", newline="") as fh:
            original = fh.read()
    except OSError as exc:
        print(f"skip  {path}: {exc}", file=sys.stderr)
        return 0, {}

    redacted, counts = redact_text(original)
    if not counts:
        return 0, {}

    if not check_only:
        with open(path, "w", encoding="utf-8", errors="surrogateescape", newline="") as fh:
            fh.write(redacted)
    return sum(counts.values()), counts


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("files", nargs="+")
    ap.add_argument("--check", action="store_true",
                    help="report findings and exit 1 instead of rewriting")
    args = ap.parse_args(argv[1:])

    dirty = 0
    for path in args.files:
        n, counts = process(path, args.check)
        if n:
            dirty += n
            detail = ", ".join(f"{k}={v}" for k, v in sorted(counts.items()))
            print(f"{'DIRTY' if args.check else 'fixed'} {path}: {detail}")

    if args.check and dirty:
        print(f"\n{dirty} identifier(s) still present", file=sys.stderr)
        return 1
    print(f"\n{dirty} identifier(s) {'found' if args.check else 'redacted'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
