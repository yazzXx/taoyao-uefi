# 02 — Arsitektur Boot Qualcomm taoyao (SM7325 / Yupik)

Dokumen ini merekonstruksi rantai boot berdasarkan **byte firmware asli** yang ditarik dari
perangkat, bukan dari dokumentasi umum. Setiap tahap disertai bukti.

---

## 1. Rantai boot yang teramati

```
PBL (ROM, tidak dapat dibaca)
  └─> XBL  (xbl_a, ELF64 AArch64, 15 PT_LOAD)
        ├─ inisialisasi DDR, PMIC, clock
        ├─ load TZ / HYP / AOP / QUPfw / DEVCFG (via PIL)
        └─ berisi Firmware Volume UEFI 0x272000 byte @ vaddr 0x9FC00000
             ├─ SECURITY_CORE (TE, AARCH64)      ← PEI/early core
             ├─ uefiplat.cfg                     ← konfigurasi platform
             ├─ FV "core"  0x347000: DxeCore(AArch64) + 57 file
             └─ FV "drivers" 0x2CC000: 76 file (USB, display, panel XML, Ebl, ...)
                   └─> memuat & men-dispatch FV ABL (0x9FA00000)
                         └─ ABL FV 0x30000: APPLICATION "LinuxLoader" (PE32+ AArch64)
                               └─> fastboot / boot menu / boot kernel via FDT
```

## 2. Bukti per tahap

### 2.1 XBL (`xbl_a`, 8 MiB)

- ELF64, `e_machine = 0xB7` (AArch64), entry `0x1481d7a8`, 15 program header.
- Segmen 8: `vaddr 0x9FC00000`, `filesz 0x272000`, flags `RWE` → berisi FV UEFI utama.
- String build: `*XBLLoader*boot_images/Build/KodiakLAA/Dll/RELEASE/XBLLoader.dll`
  (offset `0x37c0`). Menandakan XBL dibangun dari `boot_images` Qualcomm.
- Segmen `0x80604000` dan `0x8062f000` → area shared memori dengan AOP/SMEM.

### 2.2 Firmware Volume di XBL

Dari `Tools/fvparse.py` (lihat `Reports/xbl_fv.txt`), total **3 FV, 138 FFS file, 342 section**:

**FV "core"** (`0x347000` byte, 57 file) — inti UEFI:

`DxeCore`, `ArmCpuDxe`, `ArmGicDxe`, `ArmTimerDxe`, `RuntimeDxe`, `VariableDxe`,
`CapsuleRuntimeDxe`, `ResetRuntimeDxe`, `RealTimeClock`, `MetronomeDxe`, `WatchdogTimer`,
`SecurityStubDxe`, `VerifiedBootDxe`, `ScmDxeLA`, `TzDxeLA`, `ShmBridgeDxeLA`, `MiTokenDxe`,
`UFSDxe`, `DiskIoDxe`, `PartitionDxe`, `Fat`, `DevicePathDxe`, `FvSimpleFileSystem`,
`QcomBds`, `RpmhDxe`, `NpaDxe`, `PmicDxe`, `DALTLMM`, `I2C`, `SPMI`, `ClockDxe`, `SdccDxe`,
`DALSys`, `HALIOMMU`, `ULogDxe`, `SmemDxe`, `CmdDbDxe`, `ChipInfo`, `PlatformInfoDxeDriver`,
`ProjectInfoDxeDriver`, `QcomWDogDxe`, `HiiDatabase`, `FontDxe`, `EnglishDxe`,
plus file konfigurasi: `BDS_Menu.cfg`, `SecParti.cfg`, `uefipil.cfg`.

**FV "drivers"** (`0x2CC000` byte, 76 file) — peripheral, display, USB, charging:

`DisplayDxe`, `GraphicsConsoleDxe`, `ConSplitterDxe`, `ConPlatformDxe`, `SimpleTextInOutSerial`,
`SerialPortDxe`, `PrintDxe`, `PILDxe`, `PILProxyDxe`, `RngDxe`, `SecRSADxe`, `ASN1X509Dxe`,
`XhciDxe`, `XhciPciEmulation`, `UsbBusDxe`, `UsbKbDxe`, `UsbMassStorageDxe`, `UsbMsdDxe`,
`UsbConfigDxe`, `UsbDeviceDxe`, `UsbInitDxe`, `UsbfnDwc3Dxe`, `UsbPwrCtrlDxe`,
`QcomChargerApp`, `QcomChargerDxeLA`, `ButtonsDxe`, `ChargerExDxe`, `GpiDxe`, `SPI`,
`IPCCDxe`, `GlinkDxe`, `PmicGlinkDxe`, `TsensDxe`, `LimitsDxe`, `DDRInfoDxe`,
`FeatureEnablerDxe`, `CPRDxe`, `UCDxe`, `ParserDxe`, `FvDxe`, `MinidumpTADxe`,
`Ebl` (EFI Boot Loader, aplikasi), dan **29 XML panel** termasuk
`Panel_L9_42_02_0a_amoled_dsc_cmd.xml` (panel perangkat ini).

**Temuan penting:** semua modul di atas adalah **AArch64** (TE `machine=0xaa64`,
PE32+ `machine=0xaa64`). Verifikasi: `Tools/peinfo.py`.

### 2.3 ABL (`abl_a`, 2 MiB)

- Header ELF **ELF32 / ARM** (entry `0x9fa00000`, 3 program header). Ini hanya *container*;
  isi segmen LOAD adalah FV UEFI.
- FV: `_FVH` @ `0x3000`, `FvLength 0x30000`, FFSv2, BlockMap 384×512.
- Satu FFS file: `FIRMWARE_VOLUME_IMAGE` → nested FV `0xe70c0` byte (LZMA) →
  satu `APPLICATION` **`LinuxLoader`**, GUID `f536d559-459f-48fa-8bbc-43b554ecae8d`,
  **PE32+ AARCH64**, 946176 byte.
- String build: `/home/work/mnt/miui_codes2/build_home_rom/out/target/product/taoyao/obj/ABL_OBJ/Build/DEBUG_CLANG35/AARCH64/QcomModulePkg/…`
  → ABL dibangun dari **EDK2 `QcomModulePkg`**, target `AARCH64`, mode `DEBUG`.

### 2.4 Peran ABL = aplikasi UEFI, bukan DXE core

`uefiplat.cfg` menyatakan secara eksplisit:

```
DefaultChargerApp = "QcomChargerApp"
DefaultBDSBootApp = "LinuxLoader"
```

Jadi XBL (yang memiliki `DxeCore`) men-dispatch `LinuxLoader` sebagai aplikasi UEFI.
ABL **tidak** menyediakan lingkungan UEFI sendiri; ia adalah *consumer* dari UEFI.

## 3. Peta memori UEFI platform (`uefiplat.cfg` §MemoryMap)

Ini adalah sumber otoritatif untuk setiap tabel memori yang harus kita hasilkan di platform
EDK2 kita. Ringkasan (74 region; hanya yang paling relevan):

| Base | Size | Label | Resource | Attribute | MemoryType |
|---|---|---|---|---|---|
| 0x80000000 | 0x00600000 | HYP | MEM_RES | SYS_MEM_CAP | Reserv |
| 0x80600000 | 0x00100000 | Axon DMA | SYS_MEM | SYS_MEM_CAP | Reserv |
| 0x80700000 | 0x00100000 | BOOT | MEM_RES | SYS_MEM_CAP | BsData |
| 0x80800000 | 0x00060000 | AOP CMD | MEM_RES | UNCACHEABLE | Reserv |
| 0x80900000 | 0x00200000 | SMEM | MEM_RES | UNCACHEABLE | Reserv |
| 0x83600000 | 0x00400000 | Sched Heap | SYS_MEM | SYS_MEM_CAP | BsData |
| 0x85800000 | 0x16F00000 | PIL Reserved | MEM_RES | UNCACHEABLE | Reserv |
| 0x9C700000 | 0x03100000 | **DXE Heap** | SYS_MEM | SYS_MEM_CAP | Conv |
| 0x9FA00000 | 0x00200000 | **ABOOT FV** | SYS_MEM | SYS_MEM_CAP | Reserv |
| 0x9FC00000 | 0x00300000 | **UEFI FD** | SYS_MEM | SYS_MEM_CAP | BsData |
| 0x9FF00000 | 0x0008C000 | SEC Heap | SYS_MEM | SYS_MEM_CAP | BsData |
| 0x9FF90000 | 0x00040000 | UEFI Stack | SYS_MEM | SYS_MEM_CAP | BsData |
| 0xA0000000 | 0x10000000 | **Kernel** | SYS_MEM | SYS_MEM_CAP | Reserv |
| 0xB0000000 | 0x10000000 | HYP RESERVED | SYS_MEM | SYS_MEM_CAP | Reserv |
| 0xC1800000 | 0x05000000 | TZApps Reserved | MEM_RES | UNCACHEABLE | Reserv |
| 0xD0000000 | 0x10000000 | Guest VM | SYS_MEM | SYS_MEM_CAP | Reserv |
| 0xE1000000 | 0x02400000 | Display Reserved | MEM_RES | SYS_MEM_CAP | Reserv |

Register map (MMIO) yang dideklarasikan platform: `IPC_ROUTER_TOP 0x00400000`,
`SECURITY CONTROL 0x00780000`, `QUP 0x00900000`, `PERIPH_SS_SDC1 0x007C0000`,
`PERIPH_SS 0x08800000`, `USB 0x0A600000`, `AOSS 0x0B000000`, `TLMM 0x0F100000`,
`SMMU 0x15000000`, `APSS_HM 0x17800000`.

## 4. Parameter platform lain yang relevan

| Parameter | Nilai | Arti |
|---|---|---|
| `EnableShell` | 0x1 | UEFI Shell tersedia di build produksi |
| `EnableACPIFallback` | 0x0 | ACPI tidak dipakai/di-generate |
| `EnableDisplayImageFv` | 0x1 | logo diambil dari partisi `imagefv` |
| `EnableDisplayThread` | 0x0 | init display berjalan inline |
| `EnableMultiThreading` | 1 | 8 core, `EarlyInitCoreCnt = 2` |
| `SecurityFlag` | 0xC4 | SecBoot + CommonMbnLoad + LoadSecApp + LoadKeymaster |
| `UEFIExitUfsSSURequired` | 1 | UFS di-exit dari state SSU sebelum handoff |
| `ShmBridgememSize` | 0xA00000 | TZ shared-memory bridge |
| `UartLogBufferSize` | (default) | UART debug @ 0x994000, 115200 8N1 |

## 5. Handoff ke OS

- **Android**: `LinuxLoader` membangun/memodifikasi FDT (`libfdt` terlihat dari string
  `FDT_ERR_*`), memilih DTBO berdasarkan `qcom,msm-id`/`qcom,board-id`, lalu boot kernel
  melalui protokol boot ARM64 standar (`BootLinux`, pseudocode 37 KB di REA session 01).
- **Ekspektasi Windows**: Windows **tidak** memakai FDT. Handoff harus berupa
  **UEFI + ACPI**. Karena ABL tidak menghasilkan ACPI, tabel ACPI harus dibuat oleh
  platform/DSDT yang kita bangun (lihat dokumen 04).

## 6. Pertanyaan yang belum terjawab

1. Mengapa header ELF `abl_a` bertipe ELF32/ARM padahal payload AArch64? Hipotesis:
   loader XBL hanya memakai `p_paddr`/`p_memsz` dan memperlakukan payload sebagai FV.
   Belum diverifikasi dari sisi XBL.
2. Apakah `SecurityFlag=0xC4` akan menolak ABL yang tidak ditandatangani ketika bootloader
   unlocked? Perlu uji pada partisi cadangan (bukan langsung ke perangkat).
3. Bagaimana `imagefv` (48 MiB) dipetakan? `EnableDisplayImageFv=1` menandakan logo BMP
   diambil dari sana; struktur persisnya belum dianalisis.
