#!/system/bin/sh
# taoyao-uefi :: read-only firmware partition extraction
# Strictly READ-ONLY: dd if=<partition> (never of=). Output goes to /data/local/tmp.
set -u
OUT=/data/local/tmp/taoyao-fw
mkdir -p "$OUT"

for p in xbl_a xbl_config_a abl_a aop_a devcfg_a qupfw_a uefisecapp_a tz_a hyp_a dtbo_a; do
  src=/dev/block/by-name/$p
  [ -e "$src" ] || { echo "SKIP $p (missing)"; continue; }
  dd if="$src" of="$OUT/$p.img" bs=1M 2>/dev/null
  echo "PULLED $p $(wc -c < "$OUT/$p.img") bytes"
done
chmod -R a+rX "$OUT"
echo DONE
