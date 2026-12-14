/*
 * DSDT for taoyao / SM7325.
 *
 * Deliberately empty for now. An empty namespace is legal ACPI and is enough
 * for an OS to enumerate the CPUs and the generic timer from MADT/GTDT/FADT and
 * start the boot application.
 *
 * No device objects are invented here. Every device that needs one (UFS host,
 * USB xHCI, UART, PMIC, display) requires a _HID/_CID that a real driver
 * actually binds to. Those IDs have to come from Qualcomm's own firmware or
 * from the driver's INF, neither of which has been established yet; writing a
 * made-up ID would produce a platform that boots and then silently fails to
 * find its storage. They get added as each driver is reverse engineered.
 *
 * Copyright (c) 2026, taoyao-uefi project. SPDX-License-Identifier: MIT
 */

DefinitionBlock (
  "DSDT.aml",
  "DSDT",
  0x02,                     // DSDT revision: ACPI 5.0 or later
  "TAOYAO",                 // OEM ID
  "TAOYAODS",               // OEM table ID: 8 characters maximum
  0x00000001                // OEM revision
  )
{
  //
  // Intentionally empty. See the comment block above.
  //
}
