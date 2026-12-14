# 03 — Inventaris Firmware dan Hasil Reverse Engineering

Ringkasan bukti yang dapat direproduksi. Semua artefak berasal dari partisi perangkat asli
yang ditarik **read-only** (`dd if=/dev/block/by-name/<part>`).

## 1. Artefak yang ditarik

| Partisi | Ukuran | Format terdeteksi | SHA-256 (256 KiB pertama) |
|---|---|---|---|
| `xbl_a` | 8 MiB | ELF64 AArch64, 15 PT_LOAD, FV @0x98000 | `a3d21189…a983` |
| `xbl_config_a` | 512 KiB | ELF64 (config/cookie) | `ec5d661f…09f0` |
| `abl_a` | 2 MiB | ELF32 container → FV @0x3000 (192 KiB) | `21bad975…34ca` |
| `tz_a` | 4 MiB | ELF64 AArch64, 38 PT_LOAD | `f4beb649…3685` |
| `hyp_a` | 8 MiB | ELF64 AArch64, type EXEC | `8d43a791…4792` |
| `aop_a` | 512 KiB | ELF32 ARM (Cortex-M / AOP) | `44453285…fd76` |
| `devcfg_a` | 256 KiB | ELF64 AArch64 | `7d5e2e5e…f4a6` |
| `qupfw_a` | 128 KiB | ELF32 (machine 164) | `fdae968e…13b1` |
| `uefisecapp_a` | 2 MiB | ELF32 ARM, type DYN, tanpa FV | `d1cb2147…9c74` |
| `dtbo_a` | 24 MiB | Qualcomm DTBO (magic `d7b7ab1e`) | `831da720…2c2c` |

File lengkap ada di `ReverseEngineering/Firmware/taoyao-fw/` dan checksum di
`ReverseEngineering/DeviceDump/fw-checksums.txt`.

## 2. Struktur FV yang berhasil dipetakan

| Sumber | FV | FFS file | Section | Catatan |
|---|---|---|---|---|
| `xbl_a` | 3 | 138 | 342 | core + drivers + nested FV |
| `abl_a` | 2 | 3 | 5 | FV 192 KiB → nested 947 KiB → LinuxLoader |

Detail lengkap: `Reports/xbl_fv.txt`, `Reports/abl_fv.txt`, `Reports/*.json`.

### Rantai kompresi yang ditemukan (dan ditangani)

1. ABL: FV → `GUID_DEFINED` **LZMA** (`EE4E5898-3914-4259-9D6E-DC7BD79403CF`) → nested FV.
2. XBL: FV → `GUID_DEFINED` GUID **`1D301FE9-BE79-4353-91C2-D23BC959AE0C`** →
   payload **gzip** (`1f 8b 08`) → nested FV 3.4 MB / 2.9 MB.
   GUID ini proprietary Qualcomm dan **tidak** terdaftar di spesifikasi PI.
3. Tiano compression **tidak muncul** pada kedua image ini (tidak perlu implementasi).

## 3. Modul UEFI yang menjadi target porting

| Modul | Peran | Mengapa penting untuk Windows |
|---|---|---|
| `DxeCore` | dispatcher UEFI | fondasi lingkungan 64-bit |
| `ArmCpuDxe` | CPU/MMU | wajib |
| `ArmGicDxe` | GICv3 | wajib (MADT harus cocok) |
| `ArmTimerDxe` | arch timer | wajib (GTDT) |
| `UFSDxe` | storage host | wajib untuk boot dari UFS |
| `PartitionDxe`, `DiskIoDxe`, `Fat` | GPT + FAT | wajib untuk ESP |
| `DisplayDxe`, `GraphicsConsoleDxe` | panel + teks | GOP untuk Windows boot UI |
| `XhciDxe`, `UsbBusDxe`, `UsbKbDxe`, `UsbMassStorageDxe` | USB host | input & instalasi |
| `QcomBds` | BDS Qualcomm | perlu diganti BDS yang kompatibel Windows |
| `Ebl` | EFI Boot Loader | referensi implementasi boot menu |
| `PILDxe`, `ScmDxeLA`, `TzDxeLA`, `ShmBridgeDxeLA` | komunikasi TrustZone | dibutuhkan untuk secure service |

**Implikasi:** driver-driver ini sudah ada dalam bentuk AArch64 di perangkat. Sumber
EDK2-nya tidak tersedia publik (Qualcomm proprietary), tetapi binary-nya dapat dianalisis
dengan REA/Ghidra dan perilakunya dapat direkonstruksi dari register map + DTB Linux.

## 4. Analisis REA pada `LinuxLoader` (ABL)

Target: `ReverseEngineering/Firmware/LinuxLoader.efi` (PE32+ AARCH64, 946176 byte,
SHA-256 `6049182d…7133`). Provider: Ghidra 12.1.4, AArch64 v8A.

- Total procedure teranalisis: **1215**.
- String terdefinisi: **2028**.
- Hitungan string yang relevan:
  `ACPI` = **0**, `DSDT` = **0**, `RSDP` = **0** → **tidak ada pembuatan ACPI**.
  `FDT`/`FDT_ERR_*` banyak → handoff berbasis device tree.
- Fungsi `BootLinux` ditemukan pada **`0x162F8`** (36990 karakter pseudocode,
  1643 baris assembly). Bukti: instruksi `0x164f4: add x1,x1,#0x962` mereferensikan
  string `"BootLinux: invalid parameter Info"` di `0xB8962`.
- String kunci lain yang terverifikasi: `"LinuxLoader Load Address to debug ABL: 0x%llx"`,
  `"LoadImageAndAuth failed: %r"`, `"Partition not found : %s"`,
  `"model does not exist in device tree"`, `"qcom,board-id (%d) …"`.

Laporan lengkap + potongan kode: `ReverseEngineering/REA/rea-session-01.md`.
Evidence bundle mentah: `ReverseEngineering/REA/rea-evidence-session01.json` (1.2 MB, 13 record).

## 5. Tingkat keyakinan

| Klaim | Keyakinan | Dasar |
|---|---|---|
| ABL berisi aplikasi UEFI AArch64 `LinuxLoader` | **Observed** | FV/FFS parse + PE header + string |
| XBL memuat DxeCore AArch64 dan 130+ driver | **Observed** | FFS walk + machine type |
| Tidak ada ACPI di ABL | **Observed** | 0 hit string + `EnableACPIFallback=0` |
| Peta memori UEFI platform | **Observed** | `uefiplat.cfg` dari FV |
| Header ELF32 pada `abl_a` hanya container | **Inferred** | payload AArch64; mekanisme XBL belum dibaca |
| UFS dapat dipakai Windows | **Unknown** | butuh bukti driver Windows |

## 6. Belum dikerjakan

- Disassembly mendalam `UFSDxe` dan `DisplayDxe` (register-level init sequence).
- Rekonstruksi `QcomBds` untuk memahami boot option/variable yang dipakai.
- Analisis `imagefv` (48 MiB) dan `uefivarstore` (UEFI variable store).
- Analisis `tz_a`/`hyp_a` (di luar cakupan awal, hanya jika diperlukan).
