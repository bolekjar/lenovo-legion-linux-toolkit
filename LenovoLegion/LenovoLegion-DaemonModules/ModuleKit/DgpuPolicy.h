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
 *    iGPU only and Auto without the full power adapter (PowerSource: the firmware ejects it in Auto when ACTY() is not
 *    the full adapter, HTPL; also on USB-C and a low wattage adapter).
 * The module using it adds the drivers SysFsDriverLegionGameZone and (released) SysFsDriverPowerSuplyBattery0, for
 * absence() also SysFsDriverLegionOther; the rule reads nothing itself, it asks their views (ModulesDesign.md 2.7).
 */
#include "SysFsDriverManager.h"
#include "Drivers/SysFsDriverLegionGameZone.h"
#include "Drivers/SysFsDriverLegionOther.h"
#include "Drivers/SysFsDriverPowerSuplyBattery0.h"
#include "PowerSource.h"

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
 * On the full power adapter (PowerSource): the firmware keeps the dGPU in Auto only then; nothing known is the full
 * adapter (the firmware decides by the adapter of the EC)
 */
inline bool fullAdapter(const SysFsDriverManager& drivers)
{
    return PowerSource::fullAdapter(drivers);
}

inline bool keptPowered(int mode)
{
    return mode == IGPU_MODE_IGPUONLY || mode == IGPU_MODE_AUTO;
}

inline bool keptPowered(const SysFsDriverManager& drivers)
{
    return keptPowered(iGpuMode(drivers));
}

inline bool released(int mode,bool fullAdapter)
{
    return mode == IGPU_MODE_IGPUONLY || (mode == IGPU_MODE_AUTO && !fullAdapter);
}

inline bool released(const SysFsDriverManager& drivers)
{
    return released(iGpuMode(drivers),fullAdapter(drivers));
}

/*
 * The dGPU of the firmware (the game zone knows it) not on the PCI bus:
 *  - BIOS_INTEGRATED: switched off in the BIOS (GPU Working Mode: Integrated). The capability data of the iGPU mode
 *    (CapData00 IGPUMode) has the set bit only in Dynamic (16IAX10H: 7 in Dynamic, 1 in Integrated / Dedicated, the
 *    dGPU on the bus in Dedicated); without it (an older driver) the id of the dGPU without the subsystem
 *    ("...&SUBSYS_FFFFFFFF", 16IAX10H) tells it, a dGPU removed in iGPU only keeps its subsystem.
 *  - NOT_BACK: Dynamic and not released (Default, Auto on the adapter), so expected on the bus. The firmware does not
 *    power it in Default while a display is connected to an output wired to it (HDMI, often also USB-C / DisplayPort;
 *    16IAX10H: HTPL has no power on for an external display (EDGP, two outputs) in Default, the EC keeps the dGPU unplugged also over a power off); disconnected, the firmware brings it
 *    back at once. Also for a moment after the switch to Default, until the firmware or the rescan brought it back.
 *  - NONE: on the bus, released (iGPU only, Auto on the battery: removed on purpose) or no dGPU of the firmware.
 */
enum class Absence {
    NONE,
    BIOS_INTEGRATED,
    NOT_BACK
};

// By the views: the other mode (the capability data) may be missing, released by DgpuPolicy::released
inline Absence absence(const SysFsDriverLegionGameZone::GameZone& gameZone,const SysFsDriverLegionOther::Other* other,bool released)
{
    if(!gameZone.dgpu().known() || gameZone.dgpu().present())
    {
        return Absence::NONE;
    }

    std::optional<bool> dynamic;

    if(other != nullptr && other->iGpuModeCapability().exists())
    {
        try {
            dynamic = other->iGpuModeCapability().writable();
        }
        catch(const std::exception&)
        {
            // not readable: the hardware ID tells it
        }
    }

    if(!dynamic.has_value())
    {
        dynamic = !gameZone.dgpu().withoutSubsystem();
    }

    if(!*dynamic)
    {
        return Absence::BIOS_INTEGRATED;
    }

    return released ? Absence::NONE : Absence::NOT_BACK;
}

inline Absence absence(const SysFsDriverManager& drivers)
{
    const auto gameZone = drivers.find<SysFsDriverLegionGameZone>();

    if(!gameZone)
    {
        return Absence::NONE;
    }

    const auto other = drivers.find<SysFsDriverLegionOther>();

    return absence(*gameZone,other ? &*other : nullptr,released(drivers));
}

}
