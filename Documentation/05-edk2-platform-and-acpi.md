# 05 - Toolchain EDK2, paket platform, dan implementasi ACPI

Dokumen ini mencatat Tahap 3: menyiapkan toolchain, membangun paket platform
`Platform/Xiaomi/Taoyao`, dan menghasilkan tabel ACPI pertama yang dapat
diverifikasi byte-per-byte.

**Yang benar-benar terbukti pada dokumen ini:**

| Klaim | Bukti |
|---|---|
| Toolchain AArch64 EDK2 bekerja di mesin ini | `HelloWorld.efi` dan tabel ACPI berhasil dibangun (bagian 6) |
| Paket platform taoyao dapat dibangun tanpa error/warning | log build bersih, `Documentation/logs/05-acpi-build.log` |
| MADT/GTDT/FADT/DSDT dihasilkan dengan nilai dari perangkat nyata | `Tools/acpiinfo.py` cocok 100% dengan `Platform.h` (bagian 7) |
| Tabel dapat dikemas menjadi FV/FD 3 MiB sesuai region vendor | `TAOYAO.fd` = 0x300000, diparse ulang dengan `Tools/fvparse.py` |

**Yang TIDAK dibuktikan dan tidak boleh diklaim:** firmware ini belum bisa
boot. Belum ada SEC, PEI, DXE Core, BDS, maupun driver perangkat. Tabel ACPI
belum pernah dijalankan di perangkat, dan Windows belum pernah dicoba
(bagian 8).

---

## 1. Lingkungan build

| Komponen | Versi | Catatan |
|---|---|---|
| Host | Windows, WSL2 Ubuntu 26.04 | Linux `6.18.58.1-microsoft-standard-WSL2` |
| EDK2 | `edk2-stable202611`, commit `556dcfb466e9f05affeaff881d738807f8156d3c` (2026-11-17) | di `/mnt/d/taoyao-build/edk2` |
| Compiler silang | `aarch64-linux-gnu-gcc` 15.2.0 | `gcc-aarch64-linux-gnu` dari apt |
| ACPI compiler | `iasl` ACPICA 20251212 | `acpica-tools` |
| Python | 3.14.4 | untuk `Tools/acpiinfo.py`, `Tools/fvparse.py` |
| BaseTools | dibangun dari source EDK2 | 328 unit test lulus (Tahap 2) |

Catatan penting: tag `edk2-stable202611` memakai nama toolchain `GCC`, bukan
`GCC5`. Semua perintah di bawah memakai `-t GCC`.

Kendala yang ditemukan dan diatasi:

1. **`PACKAGES_PATH` tidak boleh mengandung spasi.** Repositori berada di
   `<home>\Documents\Default Project\...`, sedangkan EDK2 menolak path
   tersebut (`error 3001: No space is allowed in PACKAGES_PATH`).
   `Scripts/build-taoyao.sh` mendeteksi spasi pada path sumber, lalu membuat
   symlink bebas spasi (`<dir-edk2>/../taoyao-src`) dan membangun lewat symlink
   itu. Tidak ada file yang disalin; isi repositori tetap satu-satunya sumber.
2. **`edksetup.sh` memakai variabel yang tidak di-set.** Skrip build mematikan
   `set -u` selama `edksetup.sh` di-source.
3. **Submodule `CryptoPkg` (OpenSSL) gagal di-init** karena kesalahan filesystem
   saat clone shallow. Saat ini tidak berpengaruh: paket taoyao belum memakai
   CryptoPkg. Ini akan menjadi penghalang saat Secure Boot/TLS ditambahkan.

---

## 2. Struktur paket platform

```
Platform/Xiaomi/Taoyao/
├── TaoyaoPkg.dec              deklarasi package (GUID ee4d3ef7-...)
├── TaoyaoPkg.dsc              platform description
├── TaoyaoPkg.fdf              flash description (FD 3 MiB @ 0x9FC00000)
├── Include/
│   └── Platform.h             peta memori + register + IRQ + identitas ACPI
└── AcpiTables/
    ├── AcpiTables.inf         modul USER_DEFINED berisi 4 tabel
    ├── Madt.aslc              MADT sebagai struktur C
    ├── Gtdt.aslc              GTDT sebagai struktur C
    ├── Facp.aslc              FADT sebagai struktur C
    └── Dsdt.asl               DSDT (ASL, saat ini kosong)
```

Alasan `.aslc` untuk MADT/GTDT/FADT: ketiganya bukan AML. EDK2 mengompilasi
`.aslc` dengan compiler C, lalu `GenFw -c` mengubah hasil link menjadi blob
mentah. Ini pola yang sama dengan `OvmfPkg/Bhyve/AcpiTables`.

`Dsdt.asl` adalah ASL sungguhan yang dikompilasi `iasl`, dan diverifikasi
kembali dengan `iasl -d` (bagian 6).

---

## 3. Sumber angka: `Include/Platform.h`

Tidak ada satu pun angka di `Platform.h` yang berasal dari perangkat Qualcomm
lain atau dari dokumentasi generik. Setiap nilai menyebut sumbernya:

| Kelompok | Sumber |
|---|---|
| 25 region DDR UEFI | `ReverseEngineering/Extracted/xbl/raw/raw_uefiplat.cfg.bin`, bagian `[MemoryMap]` |
| Aperture MMIO | file yang sama, bagian `[RegisterMap]` |
| GIC (distributor, redistributor, stride) | `device-tree.dtb` node `interrupt-controller@17a00000` |
| PPI timer 13/14/11/12 | node `timer` (`arm,armv8-timer`) |
| MPIDR 0x000..0x700, 8 core | node `cpu@0` .. `cpu@700`, `reg = <0x00 0xNNN>` |
| UART 0x994000 / SPI 606 | node `qcom,qup_uart@994000` |
| UFS 0x1D84000 / SPI 265, PHY 0x1D87000 | node `ufshc@1d84000`, `ufsphy_mem@1d87000` |
| USB3 0xA600000 / SPI 133 | node `dwc3@a600000` |
| PDC 0xB220000 | node `interrupt-controller@b220000` |

Verifikasi ulang yang dilakukan saat menulis dokumen ini (kutipan langsung dari
`/mnt/d/taoyao-build/taoyao.dts`):

```
interrupt-controller@17a00000 {
    compatible = "arm,gic-v3";
    #redistributor-regions = <0x01>;
    redistributor-stride = <0x00 0x20000>;
    reg = <0x17a00000 0x10000 0x17a60000 0x100000>;
};
timer {
    compatible = "arm,armv8-timer";
    interrupts = <0x01 0x0d 0xff08 0x01 0x0e 0xff08 0x01 0x0b 0xff08 0x01 0x0c 0xff08>;
    clock-frequency = <0x124f800>;
};
cpu@0 {  reg = <0x00 0x00>;  enable-method = "psci"; };
cpu@700{ reg = <0x00 0x700>; enable-method = "psci"; };
qcom,qup_uart@994000 { reg = <0x994000 0x4000>; interrupts = <0x00 0x25e 0x04>; };
ufshc@1d84000 { reg = <0x1d84000 0x3000 0x1d88000 0x8000 0x1d90000 0x9000>;
                interrupts = <0x00 0x109 0x04>; };
dwc3@a600000 { reg = <0xa600000 0xe000>; interrupts = <0x00 0x85 0x04>; };
```

Perhatikan alamat MPIDR: tiap core berada di cluster affinity-1 sendiri
(`0x000`, `0x100`, ... `0x700`), bukan `0x00..0x07`. MADT harus mengikuti ini,
kalau tidak Windows akan menemukan 8 CPU dengan MPIDR yang salah dan GIC akan
menolak inisialisasi CPU interface.

`TAOYAO_MEM_*` menyalin 25 region dari `uefiplat.cfg` apa adanya, termasuk
labelnya, supaya tabel di header bisa dibandingkan mekanis dengan file vendor.
Label penting yang membatasi desain kita:

| Region | Base | Size | Arti |
|---|---|---|---|
| `HYP` | 0x80000000 | 0x600000 | hypervisor menempati 6 MiB pertama DRAM - tidak boleh dipakai UEFI |
| `DXE Heap` | 0x9C700000 | 0x3100000 | heap DXE yang disiapkan vendor |
| `ABOOT FV` | 0x9FA00000 | 0x200000 | FV bootloader Android (LinuxLoader) |
| `UEFI FD` | 0x9FC00000 | 0x300000 | tempat image UEFI dimuat |
| `Kernel` | 0xA0000000 | 0x10000000 | region kernel Android |

---

## 4. Desain ACPI

### 4.1 Header dan revisi

Semua tabel memakai header ACPI 6.0 (`MdePkg/Include/IndustryStandard/Acpi60.h`)
dengan OEM ID `TAOYAO` dan creator `TYOU`. Revisi yang dihasilkan:

| Tabel | Signature | Revisi | Panjang |
|---|---|---|---|
| MADT | `APIC` | 4 (nilai ACPI 6.0 di header EDK2) | 708 B |
| GTDT | `GTDT` | 2 | 96 B |
| FADT | `FACP` | 6 | 276 B |
| DSDT | `DSDT` | 2 | 36 B |

Catatan: revisi MADT 4 adalah yang didefinisikan `Acpi60.h`
(`EFI_ACPI_6_0_MULTIPLE_APIC_DESCRIPTION_TABLE_REVISION = 0x04`); revisi 5 baru
muncul pada ACPI 6.3. GICC dengan `GICRBaseAddress` sudah ada sejak revisi 3,
jadi nilai ini cukup untuk GICv3.

### 4.2 MADT

8 entri GICC + 1 entri GICD.

* Setiap GICC memuat `GICRBaseAddress = 0x17A60000 + n * 0x20000` dan
  `MPIDR = n << 8`.
* `PhysicalBaseAddress`, `GICV`, `GICH`, `ParkingProtocolVersion`,
  `ParkedAddress` semuanya nol. Untuk GICv3, CPU interface diakses lewat system
  register (`ICC_*`), bukan MMIO, jadi field MMIO harus nol. Menyalin nilai GICv2
  di sini adalah kesalahan yang umum dan membuat Windows gagal membawa up CPU
  sekunder.
* Struktur GICR (tipe 0x0E) **tidak** dipakai karena device tree menyatakan
  `#redistributor-regions = <1>` dengan satu frame per core; setiap GICC sudah
  memiliki frame-nya sendiri.
* GICD: `PhysicalBaseAddress = 0x17A00000`, `GicVersion = 3`,
  `SystemVectorBase = 0` (wajib nol untuk GICv3).
* `LocalApicAddress = 0` dan `Flags = 0` (tidak ada 8259, tidak ada model PC-AT).

### 4.3 GTDT

Timer `arm,armv8-timer` dengan PPI 13/14/11/12, flag `0x2`
(level, active-low sesuai `0xff08` di device tree). `CntControlBase` dan
`CntReadBase` nol karena SoC ini tidak mengekspos frame counter memory-mapped
ke non-secure. `PlatformTimerCount = 0` karena tidak ada GT block.

### 4.4 FADT

Platform *hardware reduced*:

* `Flags = HW_REDUCED_ACPI` (bit 20).
* `ArmBootArch = ARM_PSCI_COMPLIANT` (bit 0) - semua core memakai
  `enable-method = "psci"`, dan reset/shutdown lewat `PSCI SYSTEM_RESET`.
* Semua field PM (`Pm1aEvtBlk`, `Pm1CntBlk`, `Gpe0Blk`, ...), `SciInt`,
  `SmiCmd`, `AcpiEnable`/`AcpiDisable`, dan `ResetReg` nol. Tidak ada register
  PM ACPI di perangkat ini; mengisinya dengan alamat karangan akan membuat
  Windows menulis ke MMIO acak saat shutdown.
* `Dsdt`/`XDsdt` nol di sumber. `AcpiTableDxe` menambal field ini saat DSDT
  diinstal (`InstallAcpiTable` dengan `Checksum = TRUE`).

### 4.5 DSDT

Sengaja kosong (hanya header, 36 byte). Namespace kosong adalah ACPI yang sah,
dan cukup agar OS membaca MADT/GTDT/FADT lalu menjalankan aplikasi boot.

Device object **tidak** dikarang. Setiap perangkat yang butuh `_HID`/`_CID`
(UFS, xHCI, UART, PMIC, panel) harus memakai ID yang benar-benar di-bind oleh
driver. ID itu belum diketahui; menulis ID karangan menghasilkan platform yang
boot lalu diam-diam tidak menemukan storage-nya. Objek akan ditambahkan saat
driver terkait selesai direverse engineering.

### 4.6 Tabel yang sengaja **tidak** dibuat

| Tabel | Alasan tidak ada |
|---|---|
| `SPCR` | UART taoyao adalah GENI (`qcom,msm-geni-console`) @0x994000, bukan PL011/16550. `SPCR` hanya mendefinisikan kedua tipe itu; memaksakan alamat GENI ke `SPCR` adalah klaim palsu. |
| `DBG2` | Sama: butuh port type yang sesuai, dan Windows belum tentu mendukung GENI. |
| `MCFG` | PCIe root port dinonaktifkan di `uefiplat.cfg` (`PCIeRPNumber` dikomentari). |
| `IORT` / `PPTT` | Belum ada SMMU/CPU topology yang diverifikasi untuk ACPI; menambahkannya tanpa data hanya menambah klaim. |
| `SSDT`, `FACS` | Belum ada isi yang sah untuk ditambahkan. |

---

## 5. Pipeline build dan satu masalah khusus AArch64

Alur untuk setiap tabel `.aslc`:

```
.aslc --(aarch64-linux-gnu-gcc -x c)--> .obj
      --(ld --entry ReferenceAcpiTable)--> .dll
      --(GenFw -c)----------------------> .acpi
```

`.asl` (DSDT) memakai jalur lain: `Trim` -> preprocess C -> `iasl` -> `.aml`.

### Masalah: GenFw menolak relokasi antar-section di AArch64

Versi pertama `Madt.aslc` mendefinisikan fungsi seperti contoh Bhyve:

```c
VOID *ReferenceAcpiTable (VOID) { return (VOID *)&Madt; }
```

Build gagal:

```
GenFw: ERROR 3000: Invalid
  WriteSections64(): ... AARCH64 small code model requires identical ELF and PE/COFF section offsets modulo 4 KB.
  WriteSections64(): ... AARCH64 relative relocations require identical ELF and PE/COFF section offsets
```

Penyebabnya ada di `BaseTools/Source/C/GenFw/Elf64Convert.c:1765-1799`: untuk
`R_AARCH64_ADR_PREL_PG_HI21` / `ADD_ABS_LO12_NC`, GenFw mensyaratkan offset
section di ELF dan di PE/COFF identik. Fungsi `ReferenceAcpiTable` berada di
`.text` sementara tabel berada di `.data`, sehingga syarat itu tidak terpenuhi.
Pada X64 (Bhyve) pengecekan ini tidak ada, jadi pola tersebut tidak pernah
bermasalah di sana.

Percobaan pertama - memindahkan tabel ke `.text` lewat
`__attribute__((section(".text")))` - **gagal**: GCC menolak dan hanya
mengeluarkan `warning: ignoring changed section attributes for .text`.

Solusi yang dipakai: **tidak ada kode sama sekali**. Simbol entry dibuat
sebagai alias dari tabel itu sendiri:

```c
typedef EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE  TAOYAO_FACP_TABLE;
TAOYAO_FACP_TABLE  Facp = { ... };
extern TAOYAO_FACP_TABLE  ReferenceAcpiTable __attribute__ ((alias ("Facp")));
```

Modul jadi tidak punya relokasi, sehingga `GenFw -c` hanya menyalin data.
`extern` wajib ada; tanpa itu GCC menganggapnya definisi biasa dan menolak
atribut `alias`. Perilaku ini berlaku untuk ketiga `.aslc`.

### Checksum

Tabel `.aslc` ditulis dengan checksum `0`. Ini bukan kelalaian: `AcpiTableDxe`
menghitung ulang checksum saat `InstallAcpiTable(..., Checksum = TRUE)`, dan
`Tools/acpiinfo.py` mencetak byte yang akan ditulis (lihat bagian 6). DSDT
berbeda - `iasl` sudah menulis checksum yang benar (`0xD9`), dan itu
diverifikasi.

---

## 6. Hasil build

Perintah:

```bash
wsl -e bash "/mnt/c/Users/User/Documents/Default Project/taoyao-uefi/Scripts/build-taoyao.sh"
```

Isi skrip: set `WORKSPACE`/`PACKAGES_PATH`/`GCC_AARCH64_PREFIX`, source
`edksetup.sh`, jalankan `build -a AARCH64 -t GCC -b DEBUG -p
Platform/Xiaomi/Taoyao/TaoyaoPkg.dsc`, salin blob ke `Build/acpi/`, lalu
menjalankan kedua validator. Log lengkap: `Documentation/logs/05-acpi-build.log`.
Transkrip validasi: `Documentation/logs/05-acpi-validation.log`
(`Scripts/validate-acpi.sh`).

Hasil (DEBUG, build bersih):

| Artefak | Ukuran di disk | `Length` di header | SHA-256 |
|---|---|---|---|
| `Facp.acpi` | 608 B | 276 | `a557176a8114688238a14c0d1ab43c6f38261fa5bf01084e388593bda765b198` |
| `Gtdt.acpi` | 416 B | 96 | `1dce6b892ae67d27a9290e007cbd6befd2ac11300aebf69e0b63551b8835ea88` |
| `Madt.acpi` | 1024 B | 708 | `d952f1366814d6a3d4fbb8698675ffdc870d883613b5ba657c98c59fb2b75ac1` |
| `Dsdt.aml` | 36 B | 36 | `459ae17fec233b0af4de7463b4f2a0cf938fe616b05d5ed7506b07d6dc9c327c` |
| `TAOYAO.fd` | 3,145,728 B | - | `a24575483dbf503ac7d36abcdea87e73bb2208962f947f78290a298a10fd3ab6` |

Ukuran `.acpi` di disk lebih besar dari `Length` karena `GenFw` mem-pad section.
Field `Length` di header adalah yang otoritatif; `AcpiTableDxe` hanya menyalin
sebanyak `Length` byte.

Checksum yang akan ditulis saat instalasi: FADT `0x8D`, GTDT `0x04`, MADT `0xBA`.

### Flash image

`TAOYAO.fd` persis 0x300000 byte, sama dengan region `UEFI FD` di
`uefiplat.cfg`. Struktur internalnya (dibaca ulang dengan `Tools/fvparse.py`):

```
FV @0x00000000  FFSv2  len=0x300000
  FFS_PAD   ffffffff-ffff-ffff-ffff-ffffffffffff  size=0x2c
  FREEFORM  3718f334-80ae-4839-94b2-67dc4bcef996  size=0x872  UI=TaoyaoAcpiTables
     RAW section 612 B  -> FACP (608 + 4 header section)
     RAW section 420 B  -> GTDT (416 + 4)
     RAW section 1028 B -> APIC (1024 + 4)
     RAW section  40 B  -> DSDT (36 + 4)
     UI  section  38 B  -> "TaoyaoAcpiTables"
```

`EFI_FV_TAKEN_SIZE = 0x8f0`, sisa 0x2ff710 kosong. Ini **bukan** firmware yang
bisa dijalankan: FV hanya berisi tabel ACPI, tidak ada `DxeCore`.

### Verifikasi DSDT bolak-balik

```bash
iasl -d Dsdt.aml
```

Keluarannya `Dsdt.dsl`, 639 byte, berisi header yang sama
(`TAOYAO` / `TAOYAODS` / revisi 2 / checksum 0xD9) dan `DefinitionBlock` kosong
tanpa opcode. Artinya AML yang dihasilkan `iasl` sah dan dapat dibaca kembali.

---

## 7. Metode validasi (`Tools/acpiinfo.py`)

Alat ini tidak membandingkan dengan konstanta yang ditulis ulang di Python.
Ia mem-parse `Include/Platform.h` untuk mendapatkan `TAOYAO_*`, lalu
membandingkannya dengan byte hasil kompilasi. Pemeriksaan yang membuatnya
keluar dengan kode non-nol:

| Pemeriksaan | Contoh kegagalan yang tertangkap |
|---|---|
| `Length` <= ukuran file, dan jumlah entri MADT cocok dengan `Length` | entri terpotong / header salah |
| Signature dan OEM ID sesuai | tabel tertukar |
| Checksum yang sudah terisi (non-nol) harus benar | DSDT rusak |
| MADT: jumlah GICC = `TAOYAO_CPU_COUNT`, GICD = 1 | CPU kurang/berlebih |
| MADT: `MPIDR == n << 8`, `GICRBase == BASE + n*STRIDE` | salah menyalin MPIDR |
| MADT: field MMIO CPU interface harus nol (GICv3) | salah pola GICv2 |
| MADT: GICD base/versi/`SystemVectorBase` | GICv3 salah deskripsi |
| GTDT: GSIV = `TAOYAO_PPI_TIMER_*` dan harus 0..15 (PPI) | timer ditulis sebagai SPI |
| GTDT: `CntControlBase`/`CntReadBase` nol | klaim counter MMIO yang tidak ada |
| FADT: `HW_REDUCED_ACPI` dan `ARM_PSCI_COMPLIANT` ter-set | platform tidak bisa shutdown via PSCI |
| FADT: `SciInt`/`SmiCmd`/`ResetReg` nol | PM ACPI karangan |
| Semua signature wajib ada (APIC/GTDT/FACP/DSDT) | tabel hilang dari build |

Keluaran terakhir:

```
== PASSED ==
  4 table(s) checked against Platform.h
```

Nilai GICC yang diverifikasi (dari byte, bukan dari sumber):

```
MADT: GICC[0] uid=0 mpidr=0x0    gicr=0x17A60000
MADT: GICC[1] uid=1 mpidr=0x100  gicr=0x17A80000
MADT: GICC[2] uid=2 mpidr=0x200  gicr=0x17AA0000
MADT: GICC[3] uid=3 mpidr=0x300  gicr=0x17AC0000
MADT: GICC[4] uid=4 mpidr=0x400  gicr=0x17AE0000
MADT: GICC[5] uid=5 mpidr=0x500  gicr=0x17B00000
MADT: GICC[6] uid=6 mpidr=0x600  gicr=0x17B20000
MADT: GICC[7] uid=7 mpidr=0x700  gicr=0x17B40000
MADT: GICD id=0 base=0x17A00000 version=3
GTDT: secure PL1 GSIV=13, non-secure PL1 GSIV=14, virtual GSIV=11, non-secure PL2 GSIV=12
FACP: Flags=0x100000 HW_REDUCED_ACPI=True, ArmBootArch=0x1 ARM_PSCI_COMPLIANT=True
```

---

## 8. Batasan dan daftar fitur yang belum didukung

**Tidak dapat dijalankan di perangkat.** Tidak ada jalur boot yang
menghasilkan image ini. Belum ada SEC/PEI, `ArmPlatformLib`, PSCI init, MMU
setup, `DxeCore`, maupun BDS. FV 3 MiB di atas hanya membuktikan tabel dapat
dikemas dengan benar.

| Komponen | Status |
|---|---|
| SEC / PEI / PrePi | belum ada |
| Inisialisasi memori & MMU (25 region) | data sudah ada di `Platform.h`, kode belum |
| PSCI (init per core, reset, shutdown) | belum ada |
| `DxeCore` + dispatcher | belum ada |
| `AcpiTableDxe` / `AcpiPlatformDxe` | belum ada di FV |
| GOP / panel 1080x2400 | belum ada |
| UFS (storage boot) | belum ada |
| USB xHCI (DWC3) | belum ada |
| Serial GENI | belum ada (dan tidak akan lewat SPCR) |
| Isi DSDT (device, power, thermal) | kosong |
| Tabel ACPI lain (IORT, PPTT, MCFG, DBG2, SPCR, SSDT) | tidak dibuat, alasan di 4.6 |
| Uji di perangkat | belum |
| Uji Windows 11 ARM64 | belum |

Validasi di QEMU juga **tidak** mungkin untuk tabel ini: QEMU `virt` memakai
GIC dan UART di alamat berbeda, jadi MADT/GTDT taoyao tidak akan cocok dengan
model mesin QEMU mana pun. Yang bisa dan sudah diuji adalah *jalur pembuatan
tabelnya* (kompilasi, GenFw, packing FV, parsing ulang).

---

## 9. Langkah berikutnya

1. **SEC/PrePi + `ArmPlatformLib` untuk taoyao.** Sumber data sudah lengkap di
   `Platform.h`; yang perlu ditulis adalah pemetaan MMU untuk 25 region,
   pelepasan DRAM setelah 6 MiB `HYP`, dan stack.
2. **PSCI.** Init per core lewat `PSCI_CPU_ON`, `SYSTEM_RESET` untuk reset.
   FADT sudah menyatakan kompatibel PSCI, jadi jalur ini yang harus ada.
3. **`DxeCore` + `AcpiTableDxe`.** Setelah ini tabel di FV punya konsumen nyata
   dan RSDP/XSDT dapat diverifikasi di runtime (mis. lewat serial atau memori).
4. **Driver UFS** - syarat minimum agar Windows Setup bisa melihat disk.
5. **Isi DSDT** seiring tiap driver selesai (butuh `_HID` yang benar).
6. **GOP** untuk panel 1080x2400.

Urutan ini sengaja menaruh ACPI lebih dulu: tabel adalah satu-satunya bagian
yang dapat dibuktikan benar tanpa perangkat, sehingga kesalahan desain terdeteksi
sebelum ada image yang dicoba di ponsel.

---

## 10. Reproduksi

```bash
# 1. siapkan edk2 (sekali saja)
wsl -e bash -c "git clone --depth 1 --branch edk2-stable202611 \
  --recurse-submodules --shallow-submodules \
  https://github.com/tianocore/edk2 /mnt/d/taoyao-build/edk2"

# 2. build + validasi
EDK2_DIR=/mnt/d/taoyao-build/edk2 \
  wsl -e bash "/mnt/c/Users/User/Documents/Default Project/taoyao-uefi/Scripts/build-taoyao.sh"

# 3. validasi terpisah (tanpa build ulang)
python Tools/acpiinfo.py --dir Build/acpi
python Tools/fvparse.py Build/acpi/TAOYAO.fd
```

Semua jalur dapat di-override lewat environment: `TAOYAO_SRC`, `EDK2_DIR`,
`TARGET`, `CROSS_PREFIX`.
