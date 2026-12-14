# REA Session 01 — Analisis `LinuxLoader` (ABL Qualcomm taoyao)

## Target

| Field | Nilai |
|---|---|
| File | `ReverseEngineering/Firmware/LinuxLoader.efi` |
| Asal | `abl_a` → FV(nested, LZMA) → FFS `APPLICATION` GUID `f536d559-459f-48fa-8bbc-43b554ecae8d` |
| Format | PE32+ (PE32+, `machine=0xaa64` AARCH64), executable role: application |
| Ukuran | 946 176 byte |
| SHA-256 | `6049182daf13638d6bdbf48b9eb449c21b3f0301e00f58172eeae55378307133` |
| PDB (dari evidence) | `LinuxLoader.dll`, GUID unknown, age 0, signature `00000000`, NB10 |
| Provider | REA MCP `rea` v6.7.0 → Ghidra 12.1.4, language `AARCH64:LE:64:v8A` |
| Mode impor | `ephemeral-source-immutable` (byte asli tidak diubah) |

## Ringkasan hasil

- **1215** procedure teranalisis.
- **2028** string terdefinisi.
- Fungsi `BootLinux` berhasil diidentifikasi dan didekompilasi.

## Bukti kunci

### 1. Build path asli (membuktikan asal EDK2 / QcomModulePkg)

```
0x47bb5  /home/work/mnt/miui_codes2/build_home_rom/out/target/product/taoyao/
         obj/ABL_OBJ/Build/DEBUG_CLANG35/AARCH64/QcomModulePkg/…
```

Menunjukkan: target `taoyao`, `AARCH64`, `DEBUG`, modul `QcomModulePkg` (EDK2).

### 2. Struktur boot yang terlihat dari string

```
0x47b88  LinuxLoader
0x47e5f  LinuxLoader Load Address to debug ABL: 0x%llx
0x47e8e  LinuxLoaderEntry Address: 0x%llx
0x47f07  LinuxLoader: Could not enumerate partitions: %r
0x4816c  Fastboot=%d, Recovery:%d
0x481a0  LoadImageAndAuth failed: %r
0xb8962  BootLinux: invalid parameter Info
0xb89ab  BootLinux: Get%aImage failed!
0xbd776  BootLinux: failed to get dtbo image
0xb9da0  model does not exist in device tree
0xb9de0  qcom,pmic-id (%d) or qcom,board-id(%d) in device tree is not a multiple of (%d %d)
0xbc208  androidboot.ufsid=0x%x
0xbb879  %x.ufshc
```

Alur: enumerasi partisi → verifikasi (`LoadImageAndAuth`) → pilih DTBO
(`qcom,board-id`/`qcom,msm-id`) → `BootLinux`.

### 3. Tidak ada ACPI

Pencarian pada seluruh 2028 string:

| Kata kunci | Jumlah |
|---|---|
| `ACPI` | **0** |
| `DSDT` | **0** |
| `RSDP` | **0** |
| `FDT_ERR_*` | 10+ (libfdt lengkap) |

**Kesimpulan (Observed):** ABL taoyao **hanya** menghasilkan FDT untuk Android, tidak
menyediakan ACPI. Platform Windows memerlukan ACPI yang ditulis sendiri.

### 4. Fungsi `BootLinux` @ `0x162F8`

Bukti penemuan:

```
REA xrefs(0xb8962 "BootLinux: invalid parameter Info") -> [0x164f4]
REA inspect_native_instruction(0x164f4) ->
    0x164f4: add x1,x1,#0x962     (AARCH64:LE:64:v8A)
    references: 0x164f4 -> 0xb8962 type=PARAM
    containing procedure: 0x162f8
REA procedure_pseudo_code(0x162f8) -> 36 990 karakter
REA procedure_assembly(0x162f8)   -> 1 643 baris
```

Potongan pseudocode (awal fungsi) — apa adanya dari Ghidra:

```c
longlong FUN_000162f8(char *param_1)
{
  ...
  plVar17 = FUN_0002ed70();          // ambil pointer konteks/stack global
  lVar28 = *plVar17;
  ...
  FUN_00040008((longlong)puVar29, 0, 0x98);   // zero struct 0x98 byte
  if (param_1 != (char *)0x0) {
    cVar10 = FUN_0002dc88();
    if ((cVar10 == '\0') || (lVar18 = FUN_0002def8((longlong)puVar29), lVar18 == 0)) {
      bVar3  = param_1[1];
      cVar10 = param_1[2];
      ...
      lVar19 = FUN_000061d0(param_1 + 4, L"boot", lVar19);   // cari partisi "boot"
      if ((lVar19 == 0) && (lVar19 = FUN_00023508(pcVar23, 8), lVar19 != 0)) {
        ...
      }
```

Interpretasi (Inferred, bukan klaim): struktur `0x98` byte adalah konteks boot; string
`L"boot"` menandakan pencarian partisi boot aktif; `FUN_000040008` adalah `memset`-like.

## Keterbatasan (dari provider, tidak dihilangkan)

- Program mereferensikan PDB `LinuxLoader.dll` yang tidak tersedia; nama fungsi asli hilang.
- Ghidra Windows P0: target dibatasi PE native (arm64 termasuk), tanpa repair no-return.
- Analisis bersifat statis; tidak ada eksekusi target.

## Reproduksi

```
1. python Tools/fvparse.py ReverseEngineering/Firmware/taoyao-fw/abl_a.img --extract ...
2. REA: open_binary(<abs path LinuxLoader.efi>)
3. REA: xrefs("0xb8962") -> 0x164f4
4. REA: inspect_native_instruction("0x164f4") -> procedure 0x162f8
5. REA: procedure_pseudo_code("0x162f8") / procedure_assembly("0x162f8")
```

Evidence bundle: `ReverseEngineering/REA/rea-evidence-session01.json`
(1 214 394 byte, 13 record, 0 unknown).
