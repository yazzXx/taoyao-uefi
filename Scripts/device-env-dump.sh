#!/system/bin/sh
# taoyao-uefi :: read-only device environment dump
# Runs on-device as root. Writes only to /data/local/tmp/taoyao-dump.
# NEVER writes to any block device or boot partition.

set -u
OUT=${1:-/data/local/tmp/taoyao-dump}
mkdir -p "$OUT"

log() { echo "[dump] $*"; }

# ---------- 1. build / boot identity ----------
{
  echo "## getprop (filtered)"
  getprop | grep -Ei 'ro\.(product|build|boot|soc|board|hardware)|ro\.treble|ro\.vendor|ro\.system' | sort
  echo
  echo "## uname"
  uname -a
  echo
  echo "## /proc/version"
  cat /proc/version
} > "$OUT/props.txt" 2>&1
log "props.txt"

# ---------- 2. kernel command line + boot handoff ----------
cat /proc/cmdline > "$OUT/cmdline.txt" 2>&1
log "cmdline.txt"

# ---------- 3. device tree (raw FDT, exact bytes) ----------
if [ -f /sys/firmware/fdt ]; then
  cp /sys/firmware/fdt "$OUT/device-tree.dtb"
elif [ -d /proc/device-tree ]; then
  # fallback: tar the live tree keeping raw property bytes
  cd /proc/device-tree && tar cf "$OUT/device-tree.tar" . 2>/dev/null
fi
log "device tree dumped"

# ---------- 4. memory map / reserved memory ----------
cat /proc/iomem > "$OUT/iomem.txt" 2>&1
cat /proc/meminfo > "$OUT/meminfo.txt" 2>&1
{
  echo "## /proc/device-tree/reserved-memory"
  for n in /proc/device-tree/reserved-memory/*; do
    [ -d "$n" ] || continue
    echo "--- $(basename "$n")"
    for p in "$n"/*; do
      [ -f "$p" ] || continue
      case "$(basename "$p")" in
        name) continue ;;
      esac
      printf '%s = ' "$(basename "$p")"
      od -An -tx1 "$p" | tr -d ' \n'
      echo
    done
  done
} > "$OUT/reserved-memory.txt" 2>&1
log "memory maps"

# ---------- 5. full dmesg ----------
dmesg > "$OUT/dmesg.txt" 2>&1
log "dmesg.txt"

# ---------- 6. storage topology ----------
{
  echo "## /proc/partitions"
  cat /proc/partitions
  echo
  echo "## by-name symlink table"
  ls -l /dev/block/by-name
  echo
  echo "## sizes (bytes)"
  for d in /dev/block/by-name/*; do
    n=$(basename "$d")
    s=$(blockdev --getsize64 "$d" 2>/dev/null)
    [ -n "$s" ] && printf '%-18s %12s\n' "$n" "$s"
  done
} > "$OUT/partitions.txt" 2>&1
log "partitions.txt"

# ---------- 7. UFS / USB / display / GIC / PCIe sysfs snapshot ----------
{
  echo "## ufs"
  ls -l /sys/class/scsi_host 2>/dev/null
  cat /sys/devices/platform/soc/*ufshc*/ufs_version 2>/dev/null
  echo "## usb"
  ls /sys/class/udc 2>/dev/null
  ls /sys/bus/platform/drivers 2>/dev/null | grep -Ei 'dwc3|xhci|dwc'
  echo "## interrupts (GIC)"
  head -60 /proc/interrupts
  echo "## pci"
  ls /sys/bus/pci/devices 2>/dev/null
} > "$OUT/sysfs-hw.txt" 2>&1
log "sysfs-hw.txt"

# ---------- 8. firmware partition checksums (evidence anchors) ----------
{
  for p in xbl_a xbl_config_a abl_a tz_a hyp_a aop_a aop_config_a devcfg_a qupfw_a uefisecapp_a imagefv_a dtbo_a boot_a vendor_boot_a vbmeta_a; do
    d=/dev/block/by-name/$p
    [ -e "$d" ] || { printf '%-16s MISSING\n' "$p"; continue; }
    printf '%-16s size=%-10s sha256=' "$p" "$(blockdev --getsize64 "$d")"
    dd if="$d" bs=4096 count=256 2>/dev/null | sha256sum | cut -d' ' -f1
  done
} > "$OUT/fw-checksums.txt" 2>&1
log "fw-checksums.txt"

log "done -> $OUT"
