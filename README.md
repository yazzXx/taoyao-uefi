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
| 4 | Peta memori UEFI platform tersedia lengkap dan eksplisit (25 region DDR, diverifikasi ulang) | `Extracted/xbl/raw/raw_uefiplat.cfg.bin` |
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
├── Platform/Xiaomi/Taoyao/    # package platform: DSC/FDF + ACPI (Tahap 3)
├── Drivers/                   # driver AArch64 baru (belum diisi)
├── Tools/                     # tool analisis Python (fvparse, peinfo, acpiinfo, redact)
├── ReverseEngineering/
│   ├── REA/                   # bukti sesi REA (evidence bundle + laporan)
│   ├── Ghidra/                # proyek/skrip Ghidra
│   ├── Reports/               # inventaris FV, JSON, log
│   ├── Firmware/              # partisi firmware asli (read-only)
│   ├── DeviceDump/            # dump runtime perangkat (DTB, dmesg, iomem, ...)
│   └── Extracted/             # hasil ekstraksi FV/PE32/konfigurasi
├── Documentation/             # laporan per tahap + logs/
├── Build/                     # output build (tidak di-commit)
├── Scripts/                   # skrip on-device, build, publikasi
└── README.md
```

`edk2/` **tidak** ada di repositori ini. EDK2 di-clone terpisah (di mesin ini:
`D:\taoyao-build\edk2`, tag `edk2-stable202611`) dan digabungkan lewat
`PACKAGES_PATH`. Jadi tidak ada satu byte pun kode upstream yang ikut
terdistribusi di sini.

## 3. Tool yang sudah tervalidasi di mesin ini

| Tool | Status | Catatan |
|---|---|---|
| REA (MCP `rea`, v6.7.0) | OK | 207 tool; provider Ghidra 12.1.4 aktif |
| Ghidra 12.1.4 + JDK 21 | OK | `D:\tools\ghidra_12.1.4_PUBLIC` |
| Python 3.15 | OK | tool parser FV/ELF/PE ditulis dengan stdlib saja |
| adb / fastboot | OK | `<home>\develop\platform-tools` |
| EDK2 | **OK** | `edk2-stable202611` @ `556dcfb`, BaseTools terbangun, 328 tes lulus |
| `aarch64-linux-gnu-gcc` | **OK** | GCC 15.2.0 di WSL2 Ubuntu |
| `iasl` (ACPICA) | **OK** | 20251212; dipakai mengompilasi DSDT |
| `dtc`, `cmake`, `ninja`, `make`, `qemu-system-aarch64` | **OK** | dipasang lewat apt di WSL2 |
| Ruang disk | **C: 3.8 GB, D: 8.4 GB** | masih ketat; `edk2/` dan `Build/` sengaja di D: |

Hasil toolchain diverifikasi: `HelloWorld.efi` = `PE32+ executable for EFI
(application), ARM64`, dan tabel ACPI taoyao berhasil dibangun serta divalidasi
(`Documentation/05-edk2-platform-and-acpi.md`).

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

Build paket platform (Tahap 3, butuh WSL2 + toolchain di §3):

```bash
# EDK2_DIR menunjuk checkout edk2-stable202611
EDK2_DIR=/mnt/d/taoyao-build/edk2 wsl -e bash Scripts/build-taoyao.sh
```

Skrip akan membangun `Platform/Xiaomi/Taoyao/TaoyaoPkg.dsc`, menyalin tabel ke
`Build/acpi/`, lalu menjalankan `Tools/acpiinfo.py` dan `Tools/fvparse.py`.
Validasi tanpa build ulang: `wsl -e bash Scripts/validate-acpi.sh`.

## 5. Status dan kendala

Sudah selesai: Tahap 1 (investigasi + inventaris), Tahap 2 (toolchain), Tahap 3
(paket platform + ACPI). Lihat `Documentation/05-edk2-platform-and-acpi.md`.

Belum selesai, berurutan:

1. **SEC/PrePi, `ArmPlatformLib`, PSCI, MMU** — image belum bisa dijalankan sama
   sekali. Data memori (25 region) sudah ada di `Platform/.../Include/Platform.h`.
2. **`DxeCore` + `AcpiTableDxe`** agar tabel ACPI punya konsumen nyata.
3. **Driver UFS** — syarat minimum agar Windows Setup dapat melihat disk.
4. **Isi DSDT** dan GOP panel 1080x2400.
5. **Ruang disk**: ISO Windows ARM64 ±5 GB belum bisa ditampung (C: 3.8 GB,
   D: 8.4 GB); perlu pembersihan sebelum Tahap 6.
6. **Submodule `CryptoPkg`/OpenSSL gagal di-init** (clone shallow di drvfs).
   Belum menghalangi; akan menjadi blokir saat Secure Boot/TLS ditambahkan.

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

