# Firmware — not redistributed

This directory holds firmware images extracted **read-only** from the target handset
(`dd if=/dev/block/by-name/<part>`). They are deliberately excluded from version
control by `.gitignore`:

| Why it is not committed | |
|---|---|
| Copyright | `xbl`, `abl`, `tz`, `hyp`, `aop`, `devcfg`, `qupfw`, `uefisecapp` are Xiaomi/Qualcomm binaries. |
| Size | ~52 MB of opaque blobs with no review value. |
| Safety | Publishing someone's device firmware invites flashing accidents. |

The repository keeps only *derived, human-readable* evidence: FV/FFS inventories
(`ReverseEngineering/Reports/*.txt`), hardware maps (`ReverseEngineering/DeviceDump/*.txt`),
and the analysis write-ups in `Documentation/`.

## Reproducing locally

```bash
# 1. dump the partitions you own the device for (read-only, requires root)
adb push Scripts/device-pull-firmware.sh /data/local/tmp/
adb shell "su -c 'sh /data/local/tmp/device-pull-firmware.sh'"
adb pull /data/local/tmp/taoyao-fw ReverseEngineering/Firmware/taoyao-fw

# 2. verify against the checksums that ARE committed
#    (ReverseEngineering/DeviceDump/fw-checksums.txt)

# 3. re-run the parsers
python Tools/fvparse.py ReverseEngineering/Firmware/taoyao-fw/xbl_a.img \
       --json ReverseEngineering/Reports/xbl_fv.json \
       --extract ReverseEngineering/Extracted/xbl
python Tools/fvparse.py ReverseEngineering/Firmware/taoyao-fw/abl_a.img \
       --json ReverseEngineering/Reports/abl_fv.json \
       --extract ReverseEngineering/Extracted/abl
```

Anything you re-extract into `ReverseEngineering/Extracted/` stays git-ignored as well.
Run `python Tools/redact.py --check $(git ls-files '*.md' '*.txt')` before publishing
to make sure no device identifier slipped into a new capture.
