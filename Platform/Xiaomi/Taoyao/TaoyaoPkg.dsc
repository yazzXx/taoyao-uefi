## @file
#  Platform description for the Xiaomi 12 Lite (taoyao / Qualcomm SM7325).
#
#  Scope of this revision: the ACPI table set. The tables are the piece of a
#  UEFI platform that can be built and mechanically validated without having a
#  boot chain in place, so they come first; the SEC/PEI/DXE core and the device
#  drivers are added on top of this DSC as each one is ported.
#
#  Copyright (c) 2026, taoyao-uefi project. SPDX-License-Identifier: MIT
##

[Defines]
  PLATFORM_NAME                  = Taoyao
  PLATFORM_GUID                  = d647fd84-7510-44e5-afed-1b293d8cd055
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/Taoyao
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Platform/Xiaomi/Taoyao/TaoyaoPkg.fdf

#
# Library classes used by the ACPI table module and by the AutoGen glue the
# build tool generates for it. Nothing else is pulled in on purpose.
#
[LibraryClasses]
  BaseLib|MdePkg/Library/BaseLib/BaseLib.inf
  BaseMemoryLib|MdePkg/Library/BaseMemoryLib/BaseMemoryLib.inf
  DebugLib|MdePkg/Library/BaseDebugLibNull/BaseDebugLibNull.inf
  DebugPrintErrorLevelLib|MdePkg/Library/BaseDebugPrintErrorLevelLib/BaseDebugPrintErrorLevelLib.inf
  PcdLib|MdePkg/Library/BasePcdLibNull/BasePcdLibNull.inf
  PrintLib|MdePkg/Library/BasePrintLib/BasePrintLib.inf
  RegisterFilterLib|MdePkg/Library/RegisterFilterLibNull/RegisterFilterLibNull.inf

[Components]
  #
  # ACPI tables. Produces Facp.acpi, Gtdt.acpi, Madt.acpi and Dsdt.aml, which
  # the FDF (once there is one) installs as raw ACPI sections in an FV.
  #
  Platform/Xiaomi/Taoyao/AcpiTables/AcpiTables.inf
