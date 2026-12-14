# 04 — Analisis Kompatibilitas Windows 11 ARM64 (Preliminary)

Dokumen ini menilai apa yang **dibutuhkan** Windows 11 ARM64 dan apa yang **sudah dimiliki**
taoyao, berdasarkan bukti dari dokumen 01-03. Ini bukan klaim bahwa Windows akan boot.
Tidak ada satu pun pengujian Windows yang telah dilakukan.

> **Pembaruan Tahap 3.** Analisis di dokumen ini ditulis sebelum paket platform
> ada. Status ACPI pada tabel di bawah ("belum ada") sudah tidak berlaku:
> MADT, GTDT, FADT dan DSDT kini dibangun dan divalidasi byte-per-byte, lihat
> `05-edk2-platform-and-acpi.md`. Sisa analisis (GOP, UFS, USB, kompatibilitas
> driver) tidak berubah.

---

## 1. Persyaratan minimum Windows 11 ARM64 (platform firmware)

| Persyaratan | Detail | Status pada taoyao |
|---|---|---|
| UEFI 2.7+ AArch64 | PE32+ ARM64 `bootmgfw.efi` harus dapat dieksekusi | **Ada** — DxeCore AArch64 + `LinuxLoader` AArch64 |
| ACPI | MADT, GTDT, FADT, DSDT wajib; SSDT/DBG2 opsional | **Tidak ada** — 0 string ACPI di ABL |
| GOP / framebuffer | `EFI_GRAPHICS_OUTPUT_PROTOCOL` dengan mode linier | **Berpotensi ada** — `DisplayDxe` + `GraphicsConsoleDxe` |
| Storage boot | Block I/O + GPT + FAT untuk ESP | **Mungkin ada** — `UFSDxe`, `PartitionDxe`, `Fat` |
| Timer | ARM generic timer + GTDT | **Ada HW**, tabel ACPI belum |
| Interrupt | GICv3 + MADT (GICC/GICR) | **Ada HW** (0x17A00000), tabel belum |
| USB (untuk instalasi) | xHCI host | **Ada SW** — `XhciDxe` (DWC3 @0xA600000) |
| Secure boot | Opsional; HVCI/TPM tidak wajib untuk booting dasar | bootloader unlocked |
| RAM | ≥ 2 GB untuk boot | 8 GiB (unit ini) |

## 2. Tabel kompatibilitas (diminta pada spesifikasi proyek)

| Komponen | Prioritas | Status | Implementasi |
|---|---|---|---|
| ARM64 UEFI | Wajib | **Terverifikasi ada** (DxeCore 0xaa64) | gunakan/ekstensi platform |
| ACPI | Wajib | **Belum ada** | harus ditulis baru (MADT/GTDT/FADT/DSDT) |
| CPU | Wajib | HW terverifikasi (8 core, Cortex-A55 boot) | `ArmCpuDxe` ada, perlu AArch64 platform |
| Memory | Wajib | Peta memori lengkap dari `uefiplat.cfg` | perlu direplikasi di platform kita |
| GIC | Wajib | GICv3 @0x17A00000 | `ArmGicDxe` ada + MADT baru |
| Timer | Wajib | arch timer @0x17C21000 | `ArmTimerDxe` ada + GTDT baru |
| UFS | Wajib untuk boot dari UFS | `UFSDxe` ada; dukungan Windows **belum diketahui** | uji/port driver |
| GOP | Penting | `DisplayDxe` ada (panel 1080×2400) | perlu mode linier + GOP |
| USB | Penting | `XhciDxe` ada | uji xHCI di Windows |
| PCIe | Tidak dipakai | root port **dinonaktifkan** (`PCIeRPNumber` dikomentari) | tidak perlu |
| Touchscreen | Opsional awal | belum dianalisis | driver baru |
| Wi-Fi | Opsional awal | WCN6750 terdeteksi (`17a10040.qcom,wcn6750`), belum dianalisis | driver baru |
| Audio | Opsional awal | belum dianalisis | driver baru |
| GPU acceleration | Opsional awal | Adreno 642L, driver Windows tidak ada | tidak realistis jangka pendek |

## 3. Hambatan nyata (jujur)

1. **ACPI harus ditulis dari nol.** ABL tidak menghasilkan ACPI, dan tidak ada sumber DSDT
   yang bisa disalin. DSDT perlu mendeskripsikan: GICv3, ARM timer, UFS controller (MMIO),
   DWC3 xHCI, dan PMIC. Ini pekerjaan besar tetapi terukur, karena register map sudah
   tersedia (dokumen 01).
2. **Driver storage Windows untuk Qualcomm UFS.** Windows memiliki driver UFS inbox pada
   sebagian build ARM64, tetapi dukungan untuk host controller Qualcomm (UFSHCD versi
   Yupik) **belum diverifikasi**. Jika tidak ada, boot dari UFS tidak mungkin tanpa driver
   tambahan.
3. **Driver display Windows.** GOP cukup untuk boot UI, tetapi tanpa driver GPU, Windows
   akan memakai framebuffer dasar.
4. **Verifikasi secure boot.** `SecurityFlag=0xC4` berarti ABL diverifikasi. Mengganti ABL
   dengan build sendiri kemungkinan memerlukan bootloader state tertentu; ini **belum diuji**
   dan berisiko bricking.
5. **Ruang disk & toolchain** di mesin kerja belum siap untuk build (lihat README §5).

## 4. Strategi yang direkomendasikan (berbasis bukti, bukan asumsi)

### Opsi A — "UEFI payload" di slot ABL (paling masuk akal)
Bangun **aplikasi UEFI AArch64** (bukan firmware penuh) yang di-dispatch menggantikan
`LinuxLoader`, dengan tanggung jawab:
- menghasilkan ACPI (MADT/GTDT/FADT/DSDT),
- menyediakan GOP,
- memanggil `LoadImage`/`StartImage` pada `\EFI\Microsoft\Boot\bootmgfw.efi`.

Kelebihan: memanfaatkan DxeCore + driver yang sudah ada (UFS, USB, display).
Kekurangan: secure boot ABL harus menerima image kita; karena bootloader unlocked
(`verifiedbootstate=orange`), ini mungkin tetapi **belum diuji**.

### Opsi B — EDK2 platform mandiri di slot ABL
Bangun FV EDK2 penuh (DxeCore + driver kita sendiri) dan tulis ke `abl_a`.
Kelebihan: kendali penuh, tidak bergantung driver proprietary.
Kekurangan: harus mengimplementasikan UFS, display, USB dari nol; risiko tinggi.

### Opsi C — Validasi di emulator dulu (wajib, sebelum menyentuh perangkat)
Jalankan image UEFI di **QEMU aarch64 (virt)** dengan `-M virt,gic-version=3` untuk
memvalidasi: entry point, memory map, ACPI, dan boot Windows. Ini yang harus dikerjakan
di Tahap 5 sebelum ada flashing.

## 5. Rencana bertahap (Tahap 3–6)

1. Siapkan toolchain (Clang/LLVM aarch64, iasl, cmake, ninja) + clone EDK2.
2. Buat package `Platform/Xiaomi/Taoyao` dengan `TaoyaoPkg.dec/dsc/fdf`.
3. Implementasikan memory map dari `uefiplat.cfg` (bukti langsung).
4. Implementasikan ACPI: MADT (GICv3, 8 CPU), GTDT, FADT, DSDT minimal.
5. Bangun ke `TaoyaoPkg.fd`, validasi PE/COFF + FV dengan `Tools/` yang sudah ada.
6. Uji di QEMU aarch64 virt; hanya setelah lulus, pertimbangkan perangkat nyata
   (**butuh persetujuan eksplisit**).
7. Untuk hardware: mulai dari uji **RAM-only**/emulator, bukan flashing partisi boot.

## 6. Kesimpulan

Target "Windows 11 ARM64 native" pada taoyao **tidak mustahil**, tetapi jalurnya adalah:
**tulis ACPI + BDS yang kompatibel Windows di atas UEFI AArch64 yang sudah ada**, lalu
selesaikan driver storage/display. Estimasi realistis: pekerjaan bertahap berbulan-bulan,
dengan dua risiko utama (ACPI/DSDT dan driver UFS Windows) yang harus dibuktikan lebih dulu.
