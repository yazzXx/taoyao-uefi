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
