// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <vector>

namespace LenovoLegionDaemon::Kit {

/*
 * Thermal state of the CPU: the package temperature (hwmon coretemp "Package id N" or k10temp Tctl) and the thermal
 * throttling counters of Intel (cpuN/thermal_throttle: {package,core}_throttle_{count,total_time_ms}) of the first
 * thread of every package and of every core. Every part optional (AMD: the temperature only).
 */
class SysFsDriverCPUThermal : public SysFsDriver
{
public:

    struct Thermal {

        Thermal(const SysFsDriver::DescriptorType& descriptor) :
            m_temperature(descriptor.value("temperature")),
            m_tjMax(descriptor.value("tjmax"))
        {
            for(auto it = descriptor.cbegin(); it != descriptor.cend(); ++it)
            {
                if(it.key().startsWith("package_count/"))     m_packageCount.push_back(it.value());
                else if(it.key().startsWith("package_time/")) m_packageTime.push_back(it.value());
                else if(it.key().startsWith("core_count/"))   m_coreCount.push_back(it.value());
                else if(it.key().startsWith("core_time/"))    m_coreTime.push_back(it.value());
            }
        }

        const std::filesystem::path        m_temperature;    // temp*_input of the package (m°C), empty path without it
        const std::filesystem::path        m_tjMax;          // temp*_crit of the package (m°C), empty path without it
        std::vector<std::filesystem::path> m_packageCount;   // package_throttle_count of every package
        std::vector<std::filesystem::path> m_packageTime;    // package_throttle_total_time_ms of every package
        std::vector<std::filesystem::path> m_coreCount;      // core_throttle_count of every core
        std::vector<std::filesystem::path> m_coreTime;       // core_throttle_total_time_ms of every core
    };

public:

    explicit SysFsDriverCPUThermal();
    ~SysFsDriverCPUThermal() override = default;

    void init() override;

public:

    static constexpr const char* DRIVER_NAME =  "__system_cpu_thermal__";
};

}
