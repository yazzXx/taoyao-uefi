# taoyao-uefi — Platform UEFI EDK2 untuk Xiaomi 12 Lite (taoyao / SM7325)

Repositori kerja untuk penelitian, reverse engineering, dan pengembangan firmware UEFI
berbasis EDK2 bagi Xiaomi 12 Lite (codename **taoyao**, model 2203129G, SoC Snapdragon 778G /
SM7325, platform Yupik).

> **Status saat ini: TAHAP 1 (Investigasi) — selesai untuk sebagian besar bidang.**
> Belum ada kode platform yang dikompilasi. Semua klaim di bawah ini disertai bukti yang
> dapat direproduksi; lihat `Documentation/` dan `ReverseEngineering/`.

---

## 1. Ringkasan temuan terpenting

| # | Temuan | Bukti |
|---|---|---|
| 1 | Perangkat **sudah menjalankan stack UEFI AArch64 (EDK2)** di XBL: `DxeCore` AArch64 + 133 modul FFS | `ReverseEngineering/Reports/xbl_fv.txt` |
| 2 | Boot aplikasi utama adalah **`LinuxLoader` (PE32+ AARCH64)**, yaitu ABL Qualcomm | `Reports/abl_fv.txt`, `Tools/peinfo.py` |
| 3 | ABL **tidak memuat ACPI sama sekali** (0 string `ACPI`/`DSDT`/`RSDP`) — handoff ke Android memakai FDT | `ReverseEngineering/REA/rea-session-01.md` |
| 4 | Peta memori UEFI platform tersedia lengkap dan eksplisit (74 region) | `Extracted/xbl/raw/raw_uefiplat.cfg.bin` |
| 5 | Panel teridentifikasi: `l9 42 02 0a`, 1080×2400 24bpp, 4 lane DSI, DSC | `Extracted/xbl/raw/raw_Panel_L9_42_02_0a_amoled_dsc_cmd.xml.bin` |
| 6 | **PCIe root port tidak diaktifkan** (`PCIeRPNumber` dikomentari) | `uefiplat.cfg` §PCIE |
| 7 | UEFI Shell sudah diaktifkan di produksi (`EnableShell = 0x1`) | `uefiplat.cfg` |

Implikasi strategis: proyek ini **bukan** pekerjaan "menulis UEFI dari nol".
Perangkat sudah memiliki UEFI 64-bit; yang belum ada adalah **ACPI**, **BDS yang kompatibel
Windows**, dan **driver storage/display berbasis AArch64 yang bisa dipakai Windows**.

---

## 2. Struktur repositori

```
taoyao-uefi/
├── edk2/                      # (belum di-clone; lihat Scripts/00-fetch-edk2.sh)
├── Platform/Xiaomi/Taoyao/    # package platform (belum diisi)
├── Drivers/                   # driver AArch64 baru (belum diisi)
├── Acpi/                      # ASL/AML (belum diisi)
├── Tools/                     # tool analisis Python (sudah berfungsi)
├── ReverseEngineering/
│   ├── REA/                   # bukti sesi REA (evidence bundle + laporan)
│   ├── Ghidra/                # proyek/skrip Ghidra
│   ├── Reports/               # inventaris FV, JSON, log
│   ├── Firmware/              # partisi firmware asli (read-only)
│   ├── DeviceDump/            # dump runtime perangkat (DTB, dmesg, iomem, ...)
│   └── Extracted/             # hasil ekstraksi FV/PE32/konfigurasi
├── Documentation/             # laporan tahap 1
├── Build/                     # output build (kosong)
├── Scripts/                   # skrip on-device & build
└── README.md
```

## 3. Tool yang sudah tervalidasi di mesin ini

| Tool | Status | Catatan |
|---|---|---|
| REA (MCP `rea`, v6.7.0) | OK | 207 tool; provider Ghidra 12.1.4 aktif |
| Ghidra 12.1.4 + JDK 21 | OK | `D:\tools\ghidra_12.1.4_PUBLIC` |
| Python 3.15 | OK | tool parser FV/ELF/PE ditulis dengan stdlib saja |
| adb / fastboot | OK | `<home>\develop\platform-tools` |
| EDK2 | **belum ada** | belum di-clone |
| Clang/LLVM aarch64 | **belum ada** | perlu instalasi |
| `iasl`, `dtc`, `cmake`, `ninja`, `make` | **belum ada** | perlu instalasi |
| Ruang disk | **C: 3.9 GB, D: 10.4 GB** | kendala nyata; lihat §5 |

## 4. Reproduksi cepat

```powershell
# 1. dump lingkungan perangkat (read-only, butuh root/Magisk)
adb push Scripts/device-env-dump.sh /data/local/tmp/
adb shell "su -c 'sh /data/local/tmp/device-env-dump.sh'"
adb pull /data/local/tmp/taoyao-dump ReverseEngineering/DeviceDump

# 2. tarik partisi firmware (read-only)
adb push Scripts/device-pull-firmware.sh /data/local/tmp/
adb shell "su -c 'sh /data/local/tmp/device-pull-firmware.sh'"
adb pull /data/local/tmp/taoyao-fw ReverseEngineering/Firmware/taoyao-fw

# 3. inventaris FV/FFS
python Tools/fvparse.py ReverseEngineering/Firmware/taoyao-fw/xbl_a.img --json Reports/xbl_fv.json
```

## 5. Kendala yang harus diselesaikan sebelum Tahap 5 (build)

1. **Ruang disk**: EDK2 + submodule ±1.5 GB, output build ±0.5 GB, ISO Windows ARM64 ±5 GB.
   Total kebutuhan > 7 GB; kapasitas bebas saat ini (C: 3.9 GB, D: 10.4 GB) memaksa
   relokasi `edk2/` dan `Build/` ke D: (junction) serta menghapus artefak yang tidak perlu.
2. **Toolchain**: Clang/LLVM + `iasl` (ACPICA) + `cmake`/`ninja` belum terpasang.
3. **Keputusan arsitektur deployment** (Tahap 3) — lihat `Documentation/04-windows-arm64-feasibility.md`.

## 6. Aturan keselamatan

- Semua operasi ke perangkat sejauh ini **read-only** (`dd if=…`, tanpa `of=` ke partisi).
- Tidak ada partisi boot yang ditulis, di-flash, atau dihapus.
- Eksperimen tulis hanya boleh dilakukan setelah: backup terverifikasi, jalur recovery
  (fastboot/EDL) dipastikan, dan persetujuan eksplisit pemilik perangkat.

## 7. Apa yang **tidak** ada di repositori ini

Repositori ini hanya memuat hasil analisis, bukan material vendor. Yang sengaja
tidak di-commit (lihat `.gitignore`):

| Dikecualikan | Alasan |
|---|---|
| `ReverseEngineering/Firmware/**` (image `xbl`, `abl`, `tz`, `hyp`, …) | biner milik Xiaomi/Qualcomm, ~52 MB, tidak untuk didistribusikan |
| `ReverseEngineering/Extracted/**` (FV/PE32/section hasil carving) | turunan langsung biner vendor |
| `ReverseEngineering/REA/*.json` (evidence bundle) | memuat kode hasil dekompilasi vendor |
| `ReverseEngineering/DeviceDump/*.dtb`, `Reports/*.json` | biner / keluaran yang dapat diregenerasi |

Identitas perangkat (serial, IMEI, alamat LAN) **diredaksi** dari dump yang
di-commit menggunakan `Tools/redact.py`; skrip yang sama dipakai CI untuk menolak
commit yang membawa identifier baru.

## 8. Publikasi ke GitHub

```powershell
# opsi 1 (paling aman): token di environment, tidak pernah ditulis ke disk
$env:GITHUB_TOKEN = 'ghp_...'
Scripts\publish-github.cmd

# opsi 2: token diketik pada prompt tersembunyi
Scripts\publish-github.cmd

# repo sudah dibuat manual di github.com/new
Scripts\publish-github.cmd -SkipCreate
```

`Scripts\publish-github.cmd` hanyalah pembungkus `powershell -ExecutionPolicy Bypass`
untuk sistem yang memblokir skrip `.ps1`. Skrip utamanya
(`Scripts/publish-github.ps1`) melakukan:

1. validasi token lewat `GET /user` dan membaca username,
2. membuat repositori bila belum ada (`POST /user/repos`),
3. mengganti author commit placeholder (`fw@taoyao.local`) menjadi identitas
   noreply GitHub, mengubah branch ke `main`, mengatur `origin`,
4. push, lalu memasang topics repositori.

Token hanya hidup di memori proses (header HTTP + `http.extraheader` lewat
environment), tidak masuk `.git/config`, argumen command line, maupun file —
lihat blok `finally` yang membersihkan environment.

Token yang disarankan: classic PAT dengan scope `repo`. Token fine-grained perlu
izin *Administration: read and write* (membuat repo) dan *Contents: read and
write* (push). Untuk menambahkan workflow GitHub Actions, token classic juga
butuh scope `workflow`.

> CI belum aktif: `.github/workflows/checks.yml` disimpan sebagai
> `Scripts/ci/checks.yml` karena push workflow memerlukan scope `workflow`.
> Setelah token dengan scope tersebut tersedia, pindahkan kembali:
>
> ```powershell
> mkdir .github\workflows
> git mv Scripts/ci/checks.yml .github/workflows/checks.yml
> git commit -m "Aktifkan CI" ; git push
> ```

