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
 * The module using it adds the drivers SysFsDriverLegionGameZone and (released) SysFsDriverPowerSuplyBattery0, for
 * absence() also SysFsDriverLegionOther.
 */
#include "SysFsDataProvider.h"
#include "SysFsDriverManager.h"
#include "Drivers/SysFsDriverLegionGameZone.h"
#include "Drivers/SysFsDriverLegionOther.h"
#include "Drivers/SysFsDriverPowerSuplyBattery0.h"

#include <optional>

namespace LenovoLegionDaemon::Kit::DgpuPolicy {

enum IGPUMode : int {
    IGPU_MODE_DEFAULT  = 0,
    IGPU_MODE_IGPUONLY = 1,
    IGPU_MODE_AUTO     = 2
};

/*
 * The iGPU mode of the firmware, Default without the Lenovo driver (no other notebook)
 */
inline int iGpuMode(const SysFsDriverManager& drivers)
{
    if(!drivers.isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
    {
        return IGPU_MODE_DEFAULT;
    }

    const SysFsDriverLegionGameZone::GameZone gameZone(drivers.getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

    return gameZone.m_igpuMode.m_current_value.empty() ? IGPU_MODE_DEFAULT
                                                       : SysFsDataProvider::getOptionalData(gameZone.m_igpuMode.m_current_value).value_or("0").trimmed().toInt();
}

/*
 * The power adapter is connected, empty when it is not known (no adapter of type Mains)
 */
inline std::optional<bool> acOnline(const SysFsDriverManager& drivers)
{
    if(!drivers.isLoaded(SysFsDriverPowerSuplyBattery0::DRIVER_NAME))
    {
        return {};
    }

    const SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0 battery(drivers.getDriverDesriptor(SysFsDriverPowerSuplyBattery0::DRIVER_NAME));

    if(battery.m_acOnline.empty())
    {
        return {};
    }

    const std::optional<QString> online = SysFsDataProvider::getOptionalData(battery.m_acOnline);

    return online.has_value() ? std::optional<bool>(online->trimmed() == "1") : std::nullopt;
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

inline Absence absence(const SysFsDriverManager& drivers)
{
    if(!drivers.isLoaded(SysFsDriverLegionGameZone::DRIVER_NAME))
    {
        return Absence::NONE;
    }

    const SysFsDriverLegionGameZone::GameZone gameZone(drivers.getDriverDesriptor(SysFsDriverLegionGameZone::DRIVER_NAME));

    if(gameZone.m_dgpu.m_hwid.empty() || !gameZone.m_dgpu.m_device.empty())
    {
        return Absence::NONE;
    }

    std::optional<bool> dynamic;

    if(drivers.isLoaded(SysFsDriverLegionOther::DRIVER_NAME))
    {
        const SysFsDriverLegionOther::Other other(drivers.getDriverDesriptor(SysFsDriverLegionOther::DRIVER_NAME));

        if(!other.m_igpu_mode.m_supported.empty())
        {
            if(const auto bits = SysFsDataProvider::getOptionalData(other.m_igpu_mode.m_supported); bits.has_value())
            {
                constexpr int VALID = 1;
                constexpr int SET   = 4;

                const int value = bits->trimmed().toInt();

                dynamic = (value & VALID) && (value & SET);
            }
        }
    }

    if(!dynamic.has_value())
    {
        dynamic = !SysFsDataProvider::getOptionalData(gameZone.m_dgpu.m_hwid).value_or("").toUpper().contains("SUBSYS_FFFFFFFF");
    }

    if(!*dynamic)
    {
        return Absence::BIOS_INTEGRATED;
    }

    return released(drivers) ? Absence::NONE : Absence::NOT_BACK;
}

}
