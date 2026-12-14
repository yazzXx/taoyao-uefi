# 01 — Laporan Investigasi Perangkat Keras (taoyao / SM7325)

Semua data di bawah diambil langsung dari perangkat fisik melalui ADB (root), bukan dari
asumsi atau dokumentasi pihak ketiga. Sumber file dicantumkan pada setiap baris.

Perangkat: Xiaomi 12 Lite, model 2203129G, serial `[SERIAL-REDACTED]`, terhubung via ADB
wireless (alamat LAN lokal disembunyikan).

> Identitas perangkat (serial, IMEI, alamat LAN) sengaja diredaksi dari salinan dump yang
> dipublikasikan. `Tools/redact.py` melakukan ini secara otomatis dan dapat diaudit;
> dump mentah tidak pernah masuk repositori (lihat `.gitignore`).

---

## 0. Identitas dan status keamanan

| Properti | Nilai | Sumber |
|---|---|---|
| Fingerprint | `Xiaomi/taoyao_global/taoyao:13/RKQ1.211001.001/V816.0.34.0.ULIMIXM` | `DeviceDump/props.txt` |
| Machine model (kernel) | `taoyao based Qualcomm Technologies, Inc. Yupik IDP + PM7250B` | `DeviceDump/dmesg.txt` |
| Platform board | `lahaina` (`ro.board.platform`), hardware `qcom` | `props.txt` |
| Bootloader | unlocked, `verifiedbootstate=orange`, `flash.locked=0` | `props.txt` |
| Secure boot | `androidboot.secureboot=1` (ABL tetap memverifikasi) | `cmdline.txt` |
| AVB | v1.0, sha256, vbmeta size 7936, state `unlocked` | `cmdline.txt` |
| Kernel | 5.4.259-qgki (dmesg) / 5.4.289-qgki (pstore, build lebih baru) | `dmesg.txt`, `pstore.txt` |
| Security patch | 2026-08-01 | `getprop` |
| Root | Magisk, `su` berfungsi (`u:r:magisk:s0`) | sesi ADB |

Catatan: `pstore.txt` menunjukkan kernel 5.4.289 dengan tanggal build 2026-05-25, sedangkan
`dmesg.txt` 5.4.259 build 2024-07-15. Perangkat saat ini berjalan pada build yang lebih baru
dari dump `dmesg.txt` di `D:\`. Ini didokumentasikan sebagai perbedaan yang belum dijelaskan.

## 1. CPU

- Jumlah core: **8** (`NumCpus = 8`, `NumActiveCores = 8` di `uefiplat.cfg`).
- Boot CPU MIDR = `0x412fd050` → implementer `0x41` (ARM), part `0xd05` → **Cortex-A55**.
  Ini konsisten dengan konfigurasi big.LITTLE Kryo 670 (4×Cortex-A78 + 4×Cortex-A55);
  core boot adalah core A55.
- `rcu_nocbs=0-7` pada cmdline menegaskan 8 CPU logis aktif.
- Kontroler frekuensi: `18591000.qcom,cpufreq-hw` dengan 3 frequency domain
  (`/proc/iomem`: `18591000`, `18592000`, `18593000`).

## 2. Memori (DRAM)

- DRAM base: **0x8000_0000**. Awal memori 6 MiB (0x600000) tidak dapat dipakai
  (`UnusableDDRMemorySizeAtBeginning = 0x600000`).
- Alamat fisik tertinggi yang dilaporkan sebagai System RAM: `0x27FFF_FFFF`
  → kapasitas total **8 GiB**.
- Region RAM yang terlihat kernel (`/proc/iomem`):
  `80894000-808fefff`, `83600000-861fffff`, `8a700000-8acfffff`, `8b71c000-8b7fffff`,
  `9e500000-b96fffff`, `c6800000-d07fffff`, `d8000000-debfffff`, `df400000-27fffffff`.
- Reserved memory penting untuk UEFI (dari `reserved-memory.txt`):

| Node | Alamat | Ukuran | Catatan |
|---|---|---|---|
| `hyp@80000000` | 0x80000000 | 0x600000 | image hypervisor (Hyp) |
| `xbl_aop_mem@80600000` | 0x80600000 | 0x260000 | shared XBL↔AOP |
| `reserved_xbl_uefi@80880000` | 0x80880000 | 0x14000 | **area handoff XBL/UEFI** |
| `secdata_apss@808ff000` | 0x808ff000 | 0x1000 | |
| `smem@80900000` | 0x80900000 | 0x200000 | shared memory |
| `mpss@8b800000` | 0x8b800000 | 0xf600000 | modem |
| `ramoops` | 0xa9000000 | 0x200000 | pstore |
| `removed_region@c0000000` | 0xc0000000 | 0x6800000 | |
| `splash_region` | 0xe1000000 | 0x2300000 | framebuffer splash |

## 3. Interrupt controller dan timer

| Blok | Alamat | Bukti |
|---|---|---|
| GIC (v3) distributor | **0x17A0_0000** | DTB node `interrupt-controller@17a00000`, compatible `arm,gic-v3` |
| Second interrupt controller | 0xB220_0000 | DTB `interrupt-controller@b220000` (PICC untuk wake-up) |
| Arch memory timer | 0x17C2_1000 | `/proc/iomem` `arch_mem_timer` |

Konsekuensi implementasi: platform AArch64 kita wajib memakai **GICv3** dengan GICR
berbasis region (bukan GICC MMIO seperti GICv2), dan timer memakai `CNTFRQ_EL0`/`CNTV`
standar ARM.

## 4. Penyimpanan (UFS)

| Blok | Alamat | Bukti |
|---|---|---|
| UFS host controller | **0x1D84_0000** (span 0x3000) | `/proc/iomem`, cmdline `androidboot.bootdevice=1d84000.ufshc` |
| UFS PHY | 0x1D87_0000 (span 0xE00) | `1d87000.ufsphy_mem` |
| ICE (inline crypto) | 0x1D88_0000 | `ufs_ice` |
| ICE HWKM | 0x1D90_0000 | `ufs_ice_hwkm` |
| PHY compatible | `qcom,ufs-phy-qmp-v4-yupik` | DTB string |
| UFS ID | `0x1AD` | `androidboot.ufsid` |

Topologi LUN UFS (dari `by-name`, `partitions.txt`):

| LUN | Perangkat | Isi |
|---|---|---|
| 0 | `sda` (236 GB) | GPT aplikasi/Android: `super`, `userdata`, `metadata`, `persist`, `modemst`… |
| 1 | `sdb` | `xbl_a`, `xbl_config_a` |
| 2 | `sdc` | `xbl_b`, `xbl_config_b` |
| 3 | `sdd` | `ALIGN_TO_128K_1`, `cdt`, `ddr` |
| 4 | `sde` | A/B firmware utama: `abl`, `tz`, `hyp`, `aop`, `devcfg`, `qupfw`, `uefisecapp`, `imagefv`, `boot`, `vendor_boot`, `dtbo`, `vbmeta`, `uefivarstore`… |
| 5 | `sdf` | `fsg`, `fsc`, `modemst1/2` |

Ukuran partisi kunci (byte, dari `blockdev --getsize64`):
`xbl_a` 8 MiB, `xbl_config_a` 512 KiB, `abl_a` 2 MiB, `tz_a` 4 MiB, `hyp_a` 8 MiB,
`aop_a` 512 KiB, `devcfg_a` 256 KiB, `qupfw_a` 128 KiB, `uefisecapp_a` 2 MiB,
`imagefv_a` 48 MiB, `dtbo_a` 24 MiB, `boot_a` 192 MiB, `vendor_boot_a` 96 MiB,
`vbmeta_a` 128 KiB.

## 5. USB

| Fungsi | Alamat | Bukti |
|---|---|---|
| USB0 DWC3 (device/host) | **0xA600_0000** | cmdline `androidboot.usbcontroller=a600000.dwc3`, `/proc/iomem` `a600000.dwc3` |
| QUSB2 PHY (HS) | 0x088E_3000 (`hsphy`) | `/proc/iomem` `88e3000.hsphy` |
| EUD (Embedded USB Debugger) | 0x088E_0000 / enable 0x088E2000 | `88e0000.qcom,msm-eud`, `uefiplat.cfg: EUDEnableAddr` |

Untuk Windows, xHCI generik Windows dapat memakai DWC3 dalam mode host **jika** firmware
menyiapkan controller dan PHY dengan benar. Ini masih berupa hipotesis yang harus diuji.

## 6. Display

| Blok | Alamat / nilai | Bukti |
|---|---|---|
| MDSS (MDP) | 0x0AE0_0000 | DTB `qcom,mdss_mdp@ae00000` |
| Panel aktif | `qcom,mdss_dsi_l9_42_02_0a_dsc_cmd` | cmdline `msm_drm.dsi_display0` |
| Resolusi | 1080 × 2400, 24 bpp | XML panel `Panel_L9_42_02_0a_amoled_dsc_cmd.xml` |
| DSI | 4 lane, channel 2, command mode, DSC v1.1 (profile 8, slice 1080) | XML panel |
| Timing | HFP/HBP/HSP = 32/32/32, VFP/VBP/VSP = 1300/1335/32 | XML panel |
| Splash/logo | region `0xe1000000` 0x2300000; `imagefv` 48 MiB | `reserved-memory`, `uefiplat.cfg: EnableDisplayImageFv=1` |

## 7. PCIe

`uefiplat.cfg` menonaktifkan root port (`#PCIeRPNumber=0x0101` dikomentari). Ini berarti
tidak ada perangkat PCIe yang diharapkan pada platform ini. Semua peripheral utama
(UFS, USB, display, PMIC) berbasis MMIO langsung, bukan PCIe.

## 8. Yang belum terverifikasi (jujur, belum diklaim)

- Nomor interupsi (SPI/PPI) per peripheral belum dipetakan; perlu parse DTB penuh.
- Model PMIC (PM7250B terkonfirmasi dari `machine model`; PMR735A dan lainnya belum).
- Touchscreen controller, Wi-Fi (WCN6750 — muncul sebagai `17a10040.qcom,wcn6750`), audio
  codec, dan kamera belum dianalisis.
- Kapasitas RAM per varian (6 GB vs 8 GB) — unit ini 8 GiB; varian lain belum diperiksa.
