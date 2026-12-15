# taoyao-uefi — Platform UEFI EDK2 untuk Xiaomi 12 Lite (taoyao / SM7325)

Repositori kerja untuk penelitian, reverse engineering, dan pengembangan firmware UEFI
berbasis EDK2 bagi Xiaomi 12 Lite (codename **taoyao**, model 2203129G, SoC Snapdragon 778G /
SM7325, platform Yupik).

> **Status saat ini: TAHAP 4 — harness ACPI runtime siap diuji di perangkat.**
> Paket platform EDK2, empat tabel ACPI, dan satu aplikasi UEFI (`TaoyaoLauncher`)
> sudah berhasil dibangun dan divalidasi secara mekanis. Yang belum terbukti
> adalah eksekusinya di handset. Semua klaim di bawah ini disertai bukti yang
> dapat direproduksi; lihat `Documentation/` dan `ReverseEngineering/`.

---

## 1. Ringkasan temuan terpenting

| # | Temuan | Bukti |
|---|---|---|
| 1 | Perangkat **sudah menjalankan stack UEFI AArch64 (EDK2)** di XBL: 3 FV / 138 FFS / 342 section, berisi `DxeCore` + 94 image PE32 (91 driver, 2 aplikasi, 1 core) | `ReverseEngineering/Reports/xbl_fv.txt` |
| 2 | Boot aplikasi utama adalah **`LinuxLoader` (PE32+ AARCH64)**, yaitu ABL Qualcomm | `Reports/abl_fv.txt`, `Tools/peinfo.py` |
| 3 | Firmware vendor **tidak punya produsen tabel ACPI**: tidak ada image yang mereferensikan `gEfiAcpiTableGuid`/`gEfiAcpiTableProtocolGuid`, tidak ada section `FACP`/`APIC`/`GTDT` | `Tools/acpi_scan_vendor.py` |
| 4 | Peta memori UEFI platform tersedia lengkap dan eksplisit (25 region DDR, diverifikasi ulang) | `Extracted/xbl/raw/raw_uefiplat.cfg.bin` |
| 5 | Panel teridentifikasi: `l9 42 02 0a`, 1080×2400 24bpp, 4 lane DSI, DSC | `Extracted/xbl/raw/raw_Panel_L9_42_02_0a_amoled_dsc_cmd.xml.bin` |
| 6 | **PCIe root port tidak diaktifkan** (`PCIeRPNumber` dikomentari) | `uefiplat.cfg` §PCIE |
| 7 | `QcomBds` memuat jalur removable `\EFI\BOOT\BOOTAA64.EFI` dan memvalidasi machine `0xAA64` + subsystem `10` sebelum menjalankannya | disassembly `QcomBds`, `Documentation/06` §2.2 |
| 8 | Menu BDS yang dideskripsikan `BDS_Menu.cfg` **tidak ada implementasinya** di build ini; `EnableShell = 0x1` juga tidak dapat dipenuhi karena tidak ada biner Shell di 10 partisi | `Documentation/06` §2.4 |
| 9 | Empat tabel ACPI taoyao + `TaoyaoLauncher.efi` berhasil dibangun dan divalidasi byte-level | `Documentation/logs/06-*` |

Implikasi strategis: proyek ini **bukan** pekerjaan "menulis UEFI dari nol".
Perangkat sudah memiliki UEFI 64-bit; yang belum ada adalah **ACPI**, **BDS yang kompatibel
Windows**, dan **driver storage/display berbasis AArch64 yang bisa dipakai Windows**.

---

## 2. Struktur repositori

```
taoyao-uefi/
├── Platform/Xiaomi/Taoyao/    # package platform: DSC/FDF + ACPI + aplikasi uji
├── Drivers/                   # driver AArch64 baru (belum diisi)
├── Tools/                     # tool analisis Python (fvparse, peinfo, acpiinfo, acpi_scan_vendor, redact)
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
(application), ARM64`, tabel ACPI taoyao berhasil dibangun serta divalidasi
(`Documentation/05-edk2-platform-and-acpi.md`), dan `TaoyaoLauncher.efi` =
`PE32+ executable for EFI (application), ARM64, 3 sections`, 32.768 byte
(`Documentation/06-runtime-acpi-harness.md`).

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
`Build/acpi/`, menyalin payload uji ke `Build/usb/`, lalu menjalankan
`Tools/acpiinfo.py`, `Tools/peinfo.py` dan `Tools/fvparse.py`.
Validasi tanpa build ulang: `wsl -e bash Scripts/validate-acpi.sh`.

Menyiapkan USB stick untuk uji di perangkat (Tahap 4, dari Windows):

```powershell
# volume FAT32 yang sudah diformat (pakai .cmd bila .ps1 diblokir execution policy)
.\Scripts\make-usb-stick.cmd -Target E:\
# atau: format dulu (minta konfirmasi huruf drive, menolak disk non-removable)
.\Scripts\make-usb-stick.cmd -Target E:\ -Format
# atau: hanya menyusun pohon file untuk diperiksa
.\Scripts\make-usb-stick.cmd -Target D:\usb-tree
```

Isi stick: `\EFI\BOOT\BOOTAA64.EFI`, `\EFI\taoyao\{Facp.acpi,Madt.acpi,Gtdt.acpi,Dsdt.aml}`.
Prosedur uji dan kriteria lulus/gagal ada di
`Documentation/06-runtime-acpi-harness.md` §5.

## 5. Status dan kendala

Sudah selesai: Tahap 1 (investigasi + inventaris), Tahap 2 (toolchain), Tahap 3
(paket platform + ACPI), Tahap 4 (harness ACPI runtime).
Lihat `Documentation/05-edk2-platform-and-acpi.md` dan
`Documentation/06-runtime-acpi-harness.md`.

Belum selesai, berurutan:

1. **Uji di handset** — sisipkan stick, nyalakan, catat empat layar sesuai
   `Documentation/06` §5. Ini satu-satunya langkah yang butuh Anda.
2. **Urutan boot USB** — `QcomBds` membaca variabel UEFI `AttemptUSBFirst`;
   mengisinya berarti operasi yang mempengaruhi boot, jadi menunggu keputusan
   eksplisit (tidak ada skrip yang melakukannya).
3. **Isi DSDT** — namespace masih kosong (36 byte); tanpa ini Windows tidak
   punya apa pun untuk di-enumerasi. Kandidat node ada di `Documentation/06` §7.
4. **SEC/PrePi, `ArmPlatformLib`, PSCI, MMU** — supaya image bisa menggantikan
   firmware vendor sepenuhnya. Data memori (25 region) sudah ada di
   `Platform/.../Include/Platform.h`.
5. **Driver UFS** — syarat minimum agar Windows Setup dapat melihat disk.
6. **Ruang disk**: ISO Windows ARM64 ±5 GB belum bisa ditampung (C: 3.8 GB,
   D: 8.4 GB); perlu pembersihan sebelum tahap Windows.
7. **Submodule `CryptoPkg`/OpenSSL gagal di-init** (clone shallow di drvfs).
   Belum menghalangi; akan menjadi blokir saat Secure Boot/TLS ditambahkan.

## 6. Aturan keselamatan

- Semua operasi ke perangkat sejauh ini **read-only** (`dd if=…`, tanpa `of=` ke partisi).
- Tidak ada partisi boot yang ditulis, di-flash, atau dihapus.
- Eksperimen tulis hanya boleh dilakukan setelah: backup terverifikasi, jalur recovery
  (fastboot/EDL) dipastikan, dan persetujuan eksplisit pemilik perangkat.
- Menulis variabel UEFI (`BootOrder`, `BootNext`, `AttemptUSBFirst`) juga termasuk
  operasi yang mempengaruhi boot: tidak dilakukan tanpa persetujuan, meskipun
  tidak menyentuh partisi apa pun.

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

