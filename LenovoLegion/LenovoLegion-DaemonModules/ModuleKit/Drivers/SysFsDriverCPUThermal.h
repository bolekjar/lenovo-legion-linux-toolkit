// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"

#include <map>
#include <vector>

namespace LenovoLegionDaemon::Kit {

/*
 * Thermal state of the CPU: the package temperature (hwmon coretemp "Package id N" or k10temp Tctl) and the thermal
 * throttling counters of Intel (cpuN/thermal_throttle: {package,core}_throttle_{count,total_time_ms}) of the first
 * thread of every package and of every core, the temperature of every core ("Core <core_id>") and its threads. Every
 * part optional (AMD: the package temperature only).
 */
class SysFsDriverCPUThermal : public SysFsDriver
{
public:

    /*
     * Core of the CPU (the first thread): its throttling counters, temperature (coretemp "Core <core_id>") and threads
     */
    struct Core {
        QString               id;               // "<package>:<core_id>"
        QString               coreId;           // core_id ("8")
        std::filesystem::path count;            // core_throttle_count
        std::filesystem::path time;             // core_throttle_total_time_ms
        std::filesystem::path temperature;      // temp*_input of the core (m°C), empty path without it
        std::filesystem::path threads;          // topology/thread_siblings_list ("4-5")
    };

    struct Thermal {

        Thermal(const SysFsDriver::DescriptorType& descriptor) :
            m_temperature(descriptor.value("temperature")),
            m_tjMax(descriptor.value("tjmax"))
        {
            for(auto it = descriptor.cbegin(); it != descriptor.cend(); ++it)
            {
                if(it.key().startsWith("thread_temp/"))       m_threadTemperatures.emplace(it.key().mid(12).toInt(),it.value());

                if(it.key().startsWith("package_count/"))     m_packageCount.push_back(it.value());
                else if(it.key().startsWith("package_time/")) m_packageTime.push_back(it.value());
                else if(it.key().startsWith("core_count/"))   m_coreCount.push_back(it.value());
                else if(it.key().startsWith("core_time/"))    m_coreTime.push_back(it.value());

                if(it.key().startsWith("core_count/"))
                {
                    const QString id = it.key().mid(11);

                    m_cores.push_back({ id, id.section(':',1), it.value(), descriptor.value("core_time/" + id),
                                        descriptor.value("core_temp/" + id), descriptor.value("core_threads/" + id) });
                }
            }
        }

        const std::filesystem::path        m_temperature;    // temp*_input of the package (m°C), empty path without it
        const std::filesystem::path        m_tjMax;          // temp*_crit of the package (m°C), empty path without it
        std::vector<std::filesystem::path> m_packageCount;   // package_throttle_count of every package
        std::vector<std::filesystem::path> m_packageTime;    // package_throttle_total_time_ms of every package
        std::vector<std::filesystem::path> m_coreCount;      // core_throttle_count of every core
        std::vector<std::filesystem::path> m_coreTime;       // core_throttle_total_time_ms of every core
        std::vector<Core>                  m_cores;          // every core with its counters, temperature and threads
        std::map<int,std::filesystem::path> m_threadTemperatures; // CPU number -> temp*_input of its core (coretemp, m°C),
                                                                  // online threads only
    };

public:

    explicit SysFsDriverCPUThermal();
    ~SysFsDriverCPUThermal() override = default;

    void init() override;

    /*
     * A CPU switched on / off (udev subsystem cpu, driver processor): the threads of the cores and their counters change,
     * the driver is initialized again (the same as SysFsDriverCPUXList)
     */
    void handleKernelEvent(const KernelEvent::Event& event) override;

public:

    static constexpr const char* DRIVER_NAME =  "__system_cpu_thermal__";

    static constexpr const char* CPU_DRIVER  =  "processor";       // udev driver of the CPUs
};

}
