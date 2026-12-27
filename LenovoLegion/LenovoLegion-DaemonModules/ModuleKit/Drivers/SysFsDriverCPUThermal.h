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
#include <optional>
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
     * The view of the driver (ModulesDesign.md 2.7). The temperatures in m°C as the kernel gives them, the counters of
     * the kernel since its start; every value empty without its file or when it can not be read (a CPU switched off).
     */
    class Thermal {
    public:

        /*
         * The throttling counters of a package or of a core (the first thread of it)
         */
        class Throttle {
        public:
            Throttle(QString id,std::filesystem::path count,std::filesystem::path time) :
                m_id(std::move(id)),
                m_count(std::move(count)),
                m_time(std::move(time))
            {}

            const QString& id() const { return m_id; }      // package: "<package>", core: "<package>:<core_id>"

            std::optional<quint64> count() const;           // *_throttle_count
            std::optional<quint64> timeMs() const;          // *_throttle_total_time_ms

        private:
            QString               m_id;
            std::filesystem::path m_count;
            std::filesystem::path m_time;
        };

        /*
         * A core: its throttling counters, temperature (coretemp "Core <core_id>") and threads
         */
        class Core : public Throttle {
        public:
            Core(const QString& id,std::filesystem::path count,std::filesystem::path time,std::filesystem::path temperature,
                 std::filesystem::path threads) :
                Throttle(id,std::move(count),std::move(time)),
                m_temperature(std::move(temperature)),
                m_threads(std::move(threads))
            {}

            QString                coreId() const { return id().section(':',1); }     // core_id ("8")
            std::optional<quint64> temperature() const;
            std::optional<QString> threads() const;                                   // thread_siblings_list ("4-5")

        private:
            std::filesystem::path m_temperature;
            std::filesystem::path m_threads;
        };

        explicit Thermal(const SysFsDriver::DescriptorType& descriptor);

        // The package (hwmon coretemp "Package id N" or k10temp Tctl) and its critical temperature (TjMax)
        std::optional<quint64> temperature() const;
        std::optional<quint64> tjMax() const;

        const std::vector<Throttle>& packages() const { return m_packages; }
        const std::vector<Core>&     cores() const    { return m_cores; }

        bool hasThrottleCounters() const { return !m_packages.empty() || !m_cores.empty(); }

        // CPU number -> the temperature of its core (coretemp), online threads only; every core read once
        std::map<int,std::optional<quint64>> threadTemperatures() const;

    private:
        std::filesystem::path               m_temperature;        // temp*_input of the package, empty path without it
        std::filesystem::path               m_tjMax;              // temp*_crit of the package, empty path without it
        std::vector<Throttle>               m_packages;
        std::vector<Core>                   m_cores;
        std::map<int,std::filesystem::path> m_threadTemperatures; // CPU number -> temp*_input of its core
    };

    using View = Thermal;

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
