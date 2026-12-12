# Third-party notices

FrameLite's original code is distributed under the [MIT license](LICENSE). The following components retain their respective copyright notices and licenses.

## Intel PresentMon / PresentData

FrameLite incorporates [PresentMon v2.3.1](https://github.com/GameTechDev/PresentMon/tree/717c5bf14e80a4a06b70cd16415ae8d40a7ce201) by static linking. The upstream [MIT license](vendor/PresentMon/LICENSE.txt) and [source and change notes](vendor/PresentMon/UPSTREAM.md) accompany this distribution.

Copyright (C) 2017-2024 Intel Corporation  
Copyright (C) 2022 Intel Corporation  
Copyright (C) 2024 Intel Corporation  
Copyright (C) 2025 Intel Corporation  
Copyright (c) 2025 NVIDIA CORPORATION & AFFILIATES. All rights reserved

## PawnIO.Modules

[Upstream release 0.2.12](https://github.com/namazso/PawnIO.Modules/releases/tag/0.2.12). The three signed modules in `vendor/PawnIO/` are not modified. They are loaded only for supported sensor paths.

- AMDFamily17 and RyzenSMU · Copyright (C) 2025 namazso
- SmbusPIIX4 · Copyright (C) 2025 Steve-Tech
- Module license · LGPL-2.1-or-later. See [COPYING](vendor/PawnIO/COPYING).
- The associated source, build notes, inclusion files, and upstream notices are in [vendor/PawnIO](vendor/PawnIO/README.md). Included 0BSD headers retain their own terms.

The PawnIO driver and PawnIOLib DLL are not bundled. The proprietary signing keys are not included.

## External providers and implementation references

No NVIDIA driver components, HWiNFO, MSI Afterburner, RTSS or standalone PresentMon application are bundled. Those programs and drivers are provided separately by their respective vendors.

FrameLite consults documented interfaces and community hardware research, including [NVAPI](https://github.com/NVIDIA/nvapi), [LibreHardwareMonitor NVAPI definitions](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/master/LibreHardwareMonitorLib/Interop/NvApi.cs), [AMD sensor definitions](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/master/LibreHardwareMonitorLib/Hardware/Cpu/Amd17Cpu.cs), [Granite Ridge telemetry](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/pull/2653), [k10temp](https://github.com/torvalds/linux/blob/master/drivers/hwmon/k10temp.c) and [SPD5118](https://github.com/torvalds/linux/blob/master/drivers/hwmon/spd5118.c). These links identify reference material, not bundled executables or endorsements.
