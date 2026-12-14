#!/usr/bin/env bash
#
# Build the taoyao (Xiaomi 12 Lite / SM7325) EDK2 platform.
#
# Runs inside WSL2 Ubuntu with edk2 checked out at a sibling directory. All
# paths are configurable so this works from any checkout location.
#
#   TAOYAO_SRC      repository root of taoyao-uefi   (default: this script's parent)
#   EDK2_DIR        edk2 checkout                    (default: /mnt/d/taoyao-build/edk2)
#   TARGET          DEBUG or RELEASE                 (default: DEBUG)
#   CROSS_PREFIX    AArch64 GCC prefix               (default: aarch64-linux-gnu-)
#
# Copyright (c) 2026, taoyao-uefi project. SPDX-License-Identifier: MIT
#
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TAOYAO_SRC="${TAOYAO_SRC:-$(cd "${script_dir}/.." && pwd)}"
EDK2_DIR="${EDK2_DIR:-/mnt/d/taoyao-build/edk2}"
TARGET="${TARGET:-DEBUG}"
CROSS_PREFIX="${CROSS_PREFIX:-aarch64-linux-gnu-}"
LOG_DIR="${TAOYAO_SRC}/Build"
LOG="${LOG_DIR}/build-${TARGET,,}.log"

if [ ! -d "${EDK2_DIR}" ]; then
  echo "error: edk2 not found at ${EDK2_DIR}" >&2
  exit 1
fi
if [ ! -f "${TAOYAO_SRC}/Platform/Xiaomi/Taoyao/TaoyaoPkg.dsc" ]; then
  echo "error: TaoyaoPkg.dsc not found under ${TAOYAO_SRC}" >&2
  exit 1
fi

if ! command -v "${CROSS_PREFIX}gcc" >/dev/null 2>&1; then
  echo "error: ${CROSS_PREFIX}gcc not in PATH (install gcc-aarch64-linux-gnu)" >&2
  exit 1
fi
if ! command -v iasl >/dev/null 2>&1; then
  echo "error: iasl not in PATH (install acpica-tools)" >&2
  exit 1
fi

mkdir -p "${LOG_DIR}"

#
# edk2 rejects any PACKAGES_PATH entry containing a space. When the checkout
# lives under a directory with a space in its name, publish the same tree
# through a space-free symlink next to the edk2 checkout and build through it.
#
SRC_FOR_BUILD="${TAOYAO_SRC}"
if [[ "${SRC_FOR_BUILD}" == *" "* ]]; then
  SRC_ALIAS="$(dirname "${EDK2_DIR}")/taoyao-src"
  rm -f "${SRC_ALIAS}"
  if ! ln -s "${TAOYAO_SRC}" "${SRC_ALIAS}" 2>/dev/null; then
    sudo ln -s "${TAOYAO_SRC}" "${SRC_ALIAS}"
  fi
  SRC_FOR_BUILD="${SRC_ALIAS}"
fi

cd "${EDK2_DIR}"
export WORKSPACE="${EDK2_DIR}"
export PACKAGES_PATH="${SRC_FOR_BUILD}:${EDK2_DIR}"
export GCC_AARCH64_PREFIX="${CROSS_PREFIX}"

# edksetup.sh is not idempotent about PATH, run it once per shell.
# It reads unset variables, so nounset has to be off while it runs.
set +u
# shellcheck disable=SC1091
. ./edksetup.sh BaseTools >/dev/null
set -u

echo "== taoyao build =="
echo "  source   : ${TAOYAO_SRC}"
echo "  edk2     : ${EDK2_DIR}"
echo "  target   : ${TARGET} / AARCH64 / GCC"
echo "  log      : ${LOG}"
echo

set -o pipefail
build \
  -a AARCH64 \
  -t GCC \
  -b "${TARGET}" \
  -p Platform/Xiaomi/Taoyao/TaoyaoPkg.dsc \
  -n "$(nproc)" \
  2>&1 | tee "${LOG}"

echo
echo "== artifacts =="
find "${EDK2_DIR}/Build/Taoyao" -name '*.acpi' -o -name '*.aml' | sort

#
# Stage the blobs somewhere with a stable path so Tools/acpiinfo.py and the
# reports can refer to them without knowing the build layout.
#
ACPI_OUT="${EDK2_DIR}/Build/Taoyao/${TARGET}_GCC/AARCH64/Platform/Xiaomi/Taoyao/AcpiTables/AcpiTables/OUTPUT"
STAGE="${TAOYAO_SRC}/Build/acpi"
rm -rf "${STAGE}"
mkdir -p "${STAGE}"
for blob in Facp.acpi Gtdt.acpi Madt.acpi Dsdt.aml; do
  if [ -f "${ACPI_OUT}/${blob}" ]; then
    cp -f "${ACPI_OUT}/${blob}" "${STAGE}/${blob}"
  else
    echo "error: expected ${ACPI_OUT}/${blob} to exist" >&2
    exit 1
  fi
done

echo
echo "== validation =="
python3 "${TAOYAO_SRC}/Tools/acpiinfo.py" --dir "${STAGE}"

#
# The FD is what actually ships: a 3 MiB image that covers the vendor's UEFI FD
# region and holds the tables in one FV. Parse it back with the same tool used
# for the vendor firmware in stage 1.
#
FD="${EDK2_DIR}/Build/Taoyao/${TARGET}_GCC/FV/TAOYAO.fd"
if [ -f "${FD}" ]; then
  cp -f "${FD}" "${STAGE}/TAOYAO.fd"
  echo
  echo "== flash image =="
  python3 "${TAOYAO_SRC}/Tools/fvparse.py" "${STAGE}/TAOYAO.fd"
else
  echo "warning: ${FD} was not produced" >&2
fi
