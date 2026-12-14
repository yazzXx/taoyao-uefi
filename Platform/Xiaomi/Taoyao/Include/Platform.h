/** @file
  Platform constants for Xiaomi 12 Lite (codename "taoyao"), Qualcomm SM7325
  (platform "Yupik").

  Every value in this file is taken from evidence captured on the physical
  device. No value is copied from another Qualcomm device or from generic
  documentation:

    [1] ReverseEngineering/Extracted/xbl/raw/raw_uefiplat.cfg.bin
        - [MemoryMap]    : the 25 DDR regions UEFI builds its memory map from
                           (MaxMemoryRegions = 74 in that file is the size of
                           the vendor's array, not the number of regions used)
        - [RegisterMap]  : the MMIO apertures the platform declares
    [2] ReverseEngineering/DeviceDump/device-tree.dtb, decompiled with dtc
        - interrupt-controller@17a00000 : GICv3 distributor + redistributor
        - timer                          : arm,armv8-timer, PPI 13/14/11/12
        - qcom,qup_uart@994000           : debug UART, SPI 606
        - ufshc@1d84000                  : UFS host, SPI 265
        - dwc3@a600000                   : USB3 core, SPI 133
        - cpu@0 .. cpu@700               : MPIDR 0x000 .. 0x700
    [3] ReverseEngineering/DeviceDump/iomem.txt   : sanity check of [2]
    [4] ReverseEngineering/DeviceDump/reserved-memory.txt

  Copyright (c) 2026, taoyao-uefi project. SPDX-License-Identifier: MIT
**/

#ifndef TAOYAO_PLATFORM_H_
#define TAOYAO_PLATFORM_H_

//
// ---------------------------------------------------------------------------
// DRAM
// ---------------------------------------------------------------------------
// Base from [1] UnusableDDRMemoryStartAddr; the first 6 MiB are unusable
// because the hypervisor image lives at the very bottom of DRAM.
//
#define TAOYAO_DDR_BASE                       0x80000000ULL
#define TAOYAO_DDR_UNUSABLE_LOW_SIZE          0x00600000ULL
#define TAOYAO_DDR_TOP                        0x27FFFFFFFULL   // [3] last System RAM address
#define TAOYAO_DDR_SIZE                       0x200000000ULL   // 8 GiB on this unit

//
// ---------------------------------------------------------------------------
// UEFI memory map, as declared by the vendor firmware itself ([1] [MemoryMap])
// ---------------------------------------------------------------------------
// The original table has a "MemLabel" column of at most 32 characters; the
// labels are reproduced verbatim so the two can be diffed mechanically.
//
//   Base         Size         Label              EFI memory type
//   ----------   ----------   ----------------   -----------------------------
#define TAOYAO_MEM_HYP_BASE                   0x80000000ULL  // HYP           Reserved
#define TAOYAO_MEM_HYP_SIZE                   0x00600000ULL
#define TAOYAO_MEM_AXON_DMA_BASE              0x80600000ULL  // Axon DMA      Reserved
#define TAOYAO_MEM_AXON_DMA_SIZE              0x00100000ULL
#define TAOYAO_MEM_BOOT_BASE                  0x80700000ULL  // BOOT          BootServicesData
#define TAOYAO_MEM_BOOT_SIZE                  0x00100000ULL
#define TAOYAO_MEM_AOP_CMD_BASE               0x80800000ULL  // AOP CMD       Reserved (uncached)
#define TAOYAO_MEM_AOP_CMD_SIZE               0x00060000ULL
#define TAOYAO_MEM_AOP_CMD_DB_BASE            0x80860000ULL  // AOP CMD DB    Reserved (uncached)
#define TAOYAO_MEM_AOP_CMD_DB_SIZE            0x00020000ULL
#define TAOYAO_MEM_XBL_LOG_BASE               0x80884000ULL  // XBL Log Buffer  Reserved
#define TAOYAO_MEM_XBL_LOG_SIZE               0x00010000ULL
#define TAOYAO_MEM_SMEM_BASE                  0x80900000ULL  // SMEM          Reserved (uncached)
#define TAOYAO_MEM_SMEM_SIZE                  0x00200000ULL
#define TAOYAO_MEM_SCHED_HEAP_BASE            0x83600000ULL  // Sched Heap    BootServicesData
#define TAOYAO_MEM_SCHED_HEAP_SIZE            0x00400000ULL
#define TAOYAO_MEM_PIL_BASE                   0x85800000ULL  // PIL Reserved  Reserved (uncached)
#define TAOYAO_MEM_PIL_SIZE                   0x16F00000ULL
#define TAOYAO_MEM_DXE_HEAP_BASE              0x9C700000ULL  // DXE Heap      Conventional
#define TAOYAO_MEM_DXE_HEAP_SIZE              0x03100000ULL
#define TAOYAO_MEM_FV_REGION_BASE             0x9F800000ULL  // FV Region     BootServicesData
#define TAOYAO_MEM_FV_REGION_SIZE             0x00200000ULL
#define TAOYAO_MEM_ABOOT_FV_BASE              0x9FA00000ULL  // ABOOT FV      Reserved
#define TAOYAO_MEM_ABOOT_FV_SIZE              0x00200000ULL
#define TAOYAO_MEM_UEFI_FD_BASE               0x9FC00000ULL  // UEFI FD       BootServicesData
#define TAOYAO_MEM_UEFI_FD_SIZE               0x00300000ULL
#define TAOYAO_MEM_SEC_HEAP_BASE              0x9FF00000ULL  // SEC Heap      BootServicesData
#define TAOYAO_MEM_SEC_HEAP_SIZE              0x0008C000ULL
#define TAOYAO_MEM_CPU_VECTORS_BASE           0x9FF8C000ULL  // CPU Vectors   BootServicesData
#define TAOYAO_MEM_CPU_VECTORS_SIZE           0x00001000ULL
#define TAOYAO_MEM_MMU_TABLES_BASE            0x9FF8D000ULL  // MMU PageTables  BootServicesData
#define TAOYAO_MEM_MMU_TABLES_SIZE            0x00003000ULL
#define TAOYAO_MEM_UEFI_STACK_BASE            0x9FF90000ULL  // UEFI Stack    BootServicesData
#define TAOYAO_MEM_UEFI_STACK_SIZE            0x00040000ULL
#define TAOYAO_MEM_LOG_BUFFER_BASE            0x9FFF7000ULL  // Log Buffer    RuntimeServicesData
#define TAOYAO_MEM_LOG_BUFFER_SIZE            0x00008000ULL
#define TAOYAO_MEM_INFO_BLK_BASE              0x9FFFF000ULL  // Info Blk      RuntimeServicesData
#define TAOYAO_MEM_INFO_BLK_SIZE              0x00001000ULL
#define TAOYAO_MEM_KERNEL_BASE                0xA0000000ULL  // Kernel        Reserved
#define TAOYAO_MEM_KERNEL_SIZE                0x10000000ULL
#define TAOYAO_MEM_HYP_RESERVED_BASE          0xB0000000ULL  // HYP RESERVED  Reserved
#define TAOYAO_MEM_HYP_RESERVED_SIZE          0x10000000ULL
#define TAOYAO_MEM_TZAPPS_BASE                0xC1800000ULL  // TZApps Reserved Reserved (uncached)
#define TAOYAO_MEM_TZAPPS_SIZE                0x05000000ULL
#define TAOYAO_MEM_GUEST_VM_BASE              0xD0000000ULL  // Guest VM      Reserved
#define TAOYAO_MEM_GUEST_VM_SIZE              0x10000000ULL
#define TAOYAO_MEM_DBI_DUMP_BASE              0xE0000000ULL  // DBI Dump      MMIO, no HOB
#define TAOYAO_MEM_DBI_DUMP_SIZE              0x00F00000ULL
#define TAOYAO_MEM_DISPLAY_BASE               0xE1000000ULL  // Display Reserved Reserved (write-through)
#define TAOYAO_MEM_DISPLAY_SIZE               0x02400000ULL

//
// Entry point the vendor firmware relocates itself to; used by our PrePi when
// the payload is chain-loaded instead of replacing the whole FD.
//
#define TAOYAO_UEFI_FD_BASE                   TAOYAO_MEM_UEFI_FD_BASE

//
// ---------------------------------------------------------------------------
// MMIO register apertures ([1] [RegisterMap])
// ---------------------------------------------------------------------------
// The vendor file lists 13 apertures marked "Register" plus 2 marked "Other".
// Names in the trailing comment are the vendor labels, verbatim.
//
#define TAOYAO_IPC_ROUTER_BASE                0x00400000ULL   // IPC_ROUTER_TOP, 0x00100000
#define TAOYAO_SDC1_BASE                      0x007C0000ULL   // PERIPH_SS_SDC1,  0x00100000
#define TAOYAO_SECURITY_CONTROL_BASE          0x00780000ULL   // SECURITY CONTROL, 0x00010000
#define TAOYAO_QUP_BASE                       0x00900000ULL   // QUP,             0x00200000
#define TAOYAO_PRNG_BASE                      0x010D0000ULL   // PRNG_CFG_PRNG,   0x00010000
#define TAOYAO_CRYPTO0_BASE                   0x01DC0000ULL   // CRYPTO0 CRYPTO,  0x00040000
#define TAOYAO_TCSR_BASE                      0x01FC0000ULL   // TCSR_TCSR_REGS,  0x00030000
#define TAOYAO_PERIPH_SS_BASE                 0x08800000ULL   // PERIPH_SS,       0x00200000
#define TAOYAO_USB_BASE                       0x0A600000ULL   // USB,             0x04000000
#define TAOYAO_AOSS_BASE                      0x0B000000ULL   // AOSS,            0x04000000
#define TAOYAO_TLMM_BASE                      0x0F100000ULL   // TLMM,            0x00300000
#define TAOYAO_SMMU_BASE                      0x15000000ULL   // SMMU,            0x00200000
#define TAOYAO_APSS_HM_BASE                   0x17800000ULL   // APSS_HM,         0x00E00000

//
// The two "Other" entries. IMEM is the internal SRAM; the cookie area inside it
// is how XBL and ABL hand information to each other, so a replacement firmware
// must not reuse it as scratch.
//
#define TAOYAO_IMEM_BASE                      0x14680000ULL   // IMEM Base,        0x0002B000
#define TAOYAO_IMEM_SIZE                      0x0002B000ULL
#define TAOYAO_IMEM_COOKIE_BASE               0x146AA000ULL   // IMEM Cookie Base, 0x00001000
#define TAOYAO_IMEM_COOKIE_SIZE               0x00001000ULL

//
// Individual peripherals inside the apertures above ([2]).
//
#define TAOYAO_UART_BASE                      0x00994000ULL   // qcom,qup_uart@994000, 0x4000
#define TAOYAO_UART_SIZE                      0x00004000ULL
#define TAOYAO_UART_CLOCK_HZ                  19200000ULL     // XO board clock

#define TAOYAO_UFS_HC_BASE                    0x01D84000ULL   // ufshc@1d84000, 0x3000
#define TAOYAO_UFS_HC_SIZE                    0x00003000ULL
#define TAOYAO_UFS_PHY_BASE                   0x01D87000ULL   // ufsphy_mem
#define TAOYAO_UFS_PHY_SIZE                   0x00000E00ULL
#define TAOYAO_UFS_ICE_BASE                   0x01D88000ULL   // ufs_ice, 0x8000
#define TAOYAO_UFS_ICE_HWKM_BASE              0x01D90000ULL   // ufs_ice_hwkm, 0x9000

#define TAOYAO_USB_DWC3_BASE                  0x0A600000ULL   // dwc3@a600000, 0xe000
#define TAOYAO_USB_DWC3_SIZE                  0x0000E000ULL
#define TAOYAO_USB_HS_PHY_BASE                0x088E3000ULL   // hsphy@88e3000
#define TAOYAO_USB_SS_PHY_BASE                0x088E8000ULL   // ssphy@88e8000
#define TAOYAO_USB_EUD_BASE                   0x088E0000ULL   // qcom,msm-eud@88e0000

//
// ---------------------------------------------------------------------------
// Interrupts. Qualcomm wires most peripherals to SPIs; the architecture timer
// uses PPIs. Values are the <type number flags> cells from the device tree.
// SPI number = DT cell 1 - 32 (GIC SPI base is 32).
// ---------------------------------------------------------------------------
#define TAOYAO_SPI_UART                       606            // [2] 0x25E
#define TAOYAO_SPI_UFS                        265            // [2] 0x109
#define TAOYAO_SPI_USB_DWC3                   133            // [2] 0x85
#define TAOYAO_SPI_USB_PWR_EVENT              130            // [2] 0x82

#define TAOYAO_PPI_TIMER_SECURE               13             // [2] timer cell 0
#define TAOYAO_PPI_TIMER_NONSECURE            14             // [2] timer cell 1
#define TAOYAO_PPI_TIMER_VIRTUAL              11             // [2] timer cell 2
#define TAOYAO_PPI_TIMER_HYPERVISOR           12             // [2] timer cell 3

//
// ---------------------------------------------------------------------------
// GICv3 ([2] interrupt-controller@17a00000)
//   reg = <0x17a00000 0x10000 0x17a60000 0x100000>
//   redistributor-stride = <0x20000>, #redistributor-regions = <1>
// ---------------------------------------------------------------------------
#define TAOYAO_GICD_BASE                      0x17A00000ULL
#define TAOYAO_GICD_SIZE                      0x00010000ULL
#define TAOYAO_GICR_BASE                      0x17A60000ULL
#define TAOYAO_GICR_SIZE                      0x00100000ULL
#define TAOYAO_GICR_STRIDE                    0x00020000ULL

//
// Wake-up interrupt controller (PDC). Not described in ACPI; recorded because
// the GIC does not see these lines directly.
//
#define TAOYAO_PDC_BASE                       0x0B220000ULL
#define TAOYAO_PDC_SIZE                       0x00030000ULL

//
// ---------------------------------------------------------------------------
// CPUs ([2] /cpus). Qualcomm puts every core in its own affinity-1 cluster:
// MPIDR = Aff1 << 8, Aff0 = 0.
// ---------------------------------------------------------------------------
#define TAOYAO_CPU_COUNT                      8
#define TAOYAO_CPU_MPIDR(n)                   ((UINT64)((n) << 8))

//
// ACPI identity
//
#define TAOYAO_ACPI_OEM_ID                    "TAOYAO"
#define TAOYAO_ACPI_OEM_TABLE_ID              SIGNATURE_64 ('T','A','O','Y','A','O',' ',' ')
#define TAOYAO_ACPI_OEM_REVISION              0x00000001
#define TAOYAO_ACPI_CREATOR_ID                SIGNATURE_32 ('T','Y','O','U')
#define TAOYAO_ACPI_CREATOR_REVISION          0x00000001

#endif // TAOYAO_PLATFORM_H_
