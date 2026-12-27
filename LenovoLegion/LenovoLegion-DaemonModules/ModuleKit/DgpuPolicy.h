// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * The dGPU in the iGPU modes of the firmware (Legion WMI gamezone, igpu_mode), shared by the modules of the GPU.
 *
 * The firmware ejects a powered down dGPU (runtime D3, the ACPI power resource off: ACPI Eject Request of HTPL) in iGPU
 * only and in Auto on the battery: at the mode set, at the power adapter connected / disconnected (EC queries _Q37 /
 * _Q38, at once) and at the power down of the dGPU (DSDT of 16IAX10H). The NVIDIA driver with nvidia_drm loaded never
 * finishes that removal (nv_pci_remove waits for its own users, the PCI lock of the kernel stays held: Ubuntu), so:
 *  - kept powered (power/control "on"): iGPU only and Auto, also on the adapter (its disconnect would eject a dGPU
 *    powered down at that moment),
 *  - released (the NVIDIA services stopped, NVML closed, the dGPU removed by the daemon when no process holds it):
 *    iGPU only and Auto on the battery.
 * The module using it adds the drivers SysFsDriverLegionGameZone and (released) SysFsDriverPowerSuplyBattery0; the
 * rule reads nothing itself, it asks their views (ModulesDesign.md 2.7).
 */
#include "SysFsDriverManager.h"
#include "Drivers/SysFsDriverLegionGameZone.h"
#include "Drivers/SysFsDriverPowerSuplyBattery0.h"

#include <optional>

namespace LenovoLegionDaemon::Kit::DgpuPolicy {

enum IGPUMode : int {
    IGPU_MODE_DEFAULT  = 0,
    IGPU_MODE_IGPUONLY = 1,
    IGPU_MODE_AUTO     = 2
};

/*
 * The iGPU mode of the firmware (the view of the game zone), Default without it
 */
inline int iGpuMode(const SysFsDriverLegionGameZone::GameZone& gameZone)
{
    return gameZone.igpuMode().current().value_or(IGPU_MODE_DEFAULT);
}

inline int iGpuMode(const SysFsDriverManager& drivers)
{
    const auto gameZone = drivers.find<SysFsDriverLegionGameZone>();

    return gameZone ? iGpuMode(*gameZone) : IGPU_MODE_DEFAULT;
}

/*
 * The power adapter is connected (the view of the battery), empty when it is not known (no adapter of type Mains)
 */
inline std::optional<bool> acOnline(const SysFsDriverManager& drivers)
{
    const auto battery = drivers.find<SysFsDriverPowerSuplyBattery0>();

    return battery ? battery->acOnline() : std::nullopt;
}

inline bool keptPowered(int mode)
{
    return mode == IGPU_MODE_IGPUONLY || mode == IGPU_MODE_AUTO;
}

inline bool keptPowered(const SysFsDriverManager& drivers)
{
    return keptPowered(iGpuMode(drivers));
}

/*
 * Auto with the adapter not known is not released (the firmware decides by the adapter of the EC)
 */
inline bool released(int mode,std::optional<bool> acOnline)
{
    return mode == IGPU_MODE_IGPUONLY || (mode == IGPU_MODE_AUTO && acOnline.has_value() && !*acOnline);
}

inline bool released(const SysFsDriverManager& drivers)
{
    return released(iGpuMode(drivers),acOnline(drivers));
}

}
