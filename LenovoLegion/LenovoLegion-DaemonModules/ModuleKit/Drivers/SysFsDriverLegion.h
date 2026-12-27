// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

namespace LenovoLegionDaemon::Kit {
    constexpr const char* LEGION_MODULE_NAME = "lenovo_legion";

    /*
     * The thermal mode (power mode) of the firmware: the values of WMI GameZone (SetSmartFanMode / GetSmartFanMode),
     * the same on all notebooks, a copy of enum thermal_mode of the kernel module (legion-wmi-gamezone.h; the kernel
     * reports the custom mode of the older firmware as custom too) and of PowerProfile.Profiles. Extreme only with
     * smart_fan extreme_supported (version 6+), the others always. Not a sysfs list: the meaning is needed anyway.
     */
    enum class ThermalMode : int {
        Quiet       = 1,
        Balanced    = 2,
        Performance = 3,
        Extreme     = 224,
        Custom      = 255
    };
}
