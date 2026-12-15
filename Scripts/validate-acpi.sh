#!/usr/bin/env bash
#
# Re-run the validators against the staged build products and print a single
# transcript that can be committed as evidence.
#
# Copyright (c) 2026, taoyao-uefi project. SPDX-License-Identifier: MIT
#
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TAOYAO_SRC="${TAOYAO_SRC:-$(cd "${script_dir}/.." && pwd)}"
STAGE="${TAOYAO_SRC}/Build/acpi"
FD="${STAGE}/TAOYAO.fd"

if [ ! -d "${STAGE}" ]; then
  echo "error: ${STAGE} does not exist; run Scripts/build-taoyao.sh first" >&2
  exit 1
fi

echo "== environment =="
aarch64-linux-gnu-gcc --version | head -1
iasl -v | sed -n '3p'
python3 --version
echo

echo "== artifacts =="
( cd "${STAGE}" && ls -l && sha256sum ./*.acpi ./*.aml ./*.fd )
echo

USB="${TAOYAO_SRC}/Build/usb"
if [ -d "${USB}" ]; then
  echo "== usb payload =="
  ( cd "${USB}" && ls -l && sha256sum ./* )
  echo
  echo "== Tools/peinfo.py (launcher) =="
  python3 "${TAOYAO_SRC}/Tools/peinfo.py" "${USB}/TaoyaoLauncher.efi"
  echo "  file: $(file -b "${USB}/TaoyaoLauncher.efi")"
  echo
  echo "== launcher PE layout =="
  aarch64-linux-gnu-objdump -h "${USB}/TaoyaoLauncher.efi" | sed -n '4,20p'
  echo
  aarch64-linux-gnu-objdump -p "${USB}/TaoyaoLauncher.efi" |
    grep -E 'Magic|AddressOfEntryPoint|ImageBase|SectionAlignment|Subsystem|SizeOfImage|SizeOfCode|DllCharacteristics' 
  echo
  echo "== launcher strings (UTF-16) =="
  strings -a -el "${USB}/TaoyaoLauncher.efi" | grep -c . | sed 's/^/  UTF-16LE strings: /'
  strings -a -el "${USB}/TaoyaoLauncher.efi" | grep -E 'verify|stage volume|bootmgfw' | head -12
  echo
  echo "== payload/tables byte identity =="
  for blob in Facp.acpi Gtdt.acpi Madt.acpi Dsdt.aml; do
    if cmp -s "${STAGE}/${blob}" "${USB}/${blob}"; then
      echo "  ${blob}: identical to validated copy"
    else
      echo "  ${blob}: MISMATCH" >&2
      exit 1
    fi
  done
  echo
else
  echo "== usb payload =="
  echo "  ${USB} not present; run Scripts/build-taoyao.sh first"
  echo
fi

echo "== Tools/acpiinfo.py =="
python3 "${TAOYAO_SRC}/Tools/acpiinfo.py" --dir "${STAGE}"
echo

echo "== Tools/fvparse.py =="
python3 "${TAOYAO_SRC}/Tools/fvparse.py" "${FD}"
echo

echo "== iasl -d (DSDT round trip) =="
work="$(mktemp -d)"
cp "${STAGE}/Dsdt.aml" "${work}/Dsdt.aml"
( cd "${work}" && iasl -d Dsdt.aml >/dev/null 2>&1 && sed -n '/Original Table Header/,/^}/p' Dsdt.dsl )
rm -rf "${work}"
