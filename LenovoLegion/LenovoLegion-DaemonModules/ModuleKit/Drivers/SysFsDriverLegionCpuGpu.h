// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once


#include "../SysFsDriver.h"
#include "SysFsDriverLegion.h"

#include <map>
#include <optional>

namespace LenovoLegionDaemon::Kit {

/*
 * CPU and GPU power limits of the older Legion firmware (lenovo_legion legion-wmi-cpu-gpu.c, SmartFan 4 / 5 or
 * LegionZone 1 / 2): firmware attributes legion-wmi-cpu-0 / legion-wmi-gpu-0 instead of the other mode. A limit is
 * present only when the firmware supports it, its values are single values of the custom mode (not per mode).
 */
class SysFsDriverLegionCpuGpu : public SysFsDriver
{
public:

    class CpuGpu {
    public:

        /*
         * A limit (<name>_current_value, ...): single values of the custom mode, the default values of the modes
         */
        class Limit {
        public:
            Limit(const SysFsDriver::DescriptorType& descriptor,const QString& name) :
                m_current_value(descriptor.value(name + "_current_value")),
                m_default_value(descriptor.value(name + "_default_value")),
                m_min_value(descriptor.value(name + "_min_value")),
                m_max_value(descriptor.value(name + "_max_value")),
                m_scalar_increment(descriptor.value(name + "_scalar_increment")),
                m_supported(descriptor.value(name + "_supported"))
            {}

            // The firmware supports the limit (the kernel driver registers only those)
            bool exists() const { return !m_current_value.empty() && !m_supported.empty(); }

            // Throw when they can not be read; the optional ones are empty then
            quint32                value() const;
            std::optional<quint32> optionalValue() const;
            quint32                minValue() const;
            quint32                maxValue() const;
            quint32                step() const;
            std::optional<quint32> optionalStep() const;
            quint32                capability() const;      // the capability bits of the firmware (valid 1, get 2, set 4)

            void set(quint32 value) const;

            /*
             * The default values of the modes, empty when the firmware has none: "<mode>=<value>,..." (the power modes
             * of the firmware and the custom mode, the same as the other mode), a single value (older kernel module)
             * is the default of the custom mode; throws when it can not be read
             */
            bool                             hasDefaults() const { return !m_default_value.empty(); }
            std::map<ThermalMode,quint32>    defaults() const;

        private:
            const std::filesystem::path m_current_value;
            const std::filesystem::path m_default_value;        // empty: the firmware has no default value
            const std::filesystem::path m_min_value;
            const std::filesystem::path m_max_value;
            const std::filesystem::path m_scalar_increment;
            const std::filesystem::path m_supported;
        };

        class CPU {
        public:
            explicit CPU(const SysFsDriver::DescriptorType& descriptor) :
                m_cpu_ltp_limit(descriptor,"cpu_ltp_limit"),
                m_cpu_stp_limit(descriptor,"cpu_stp_limit"),
                m_cpu_pp_limit(descriptor,"cpu_pp_limit"),
                m_cpu_clp_limit(descriptor,"cpu_clp_limit"),
                m_apus_pptp_limit(descriptor,"apus_pptp_limit"),
                m_cpu_tmp_limit(descriptor,"cpu_tmp_limit")
            {}

            const Limit& cpuLtpLimit() const   { return m_cpu_ltp_limit; }
            const Limit& cpuStpLimit() const   { return m_cpu_stp_limit; }
            const Limit& cpuPpLimit() const    { return m_cpu_pp_limit; }
            const Limit& cpuClpLimit() const   { return m_cpu_clp_limit; }
            const Limit& apusPptpLimit() const { return m_apus_pptp_limit; }
            const Limit& cpuTmpLimit() const   { return m_cpu_tmp_limit; }

        private:
            const Limit m_cpu_ltp_limit;
            const Limit m_cpu_stp_limit;
            const Limit m_cpu_pp_limit;
            const Limit m_cpu_clp_limit;
            const Limit m_apus_pptp_limit;
            const Limit m_cpu_tmp_limit;
        };

        class GPU {
        public:
            explicit GPU(const SysFsDriver::DescriptorType& descriptor) :
                m_gpu_power_boost(descriptor,"gpu_power_boost"),
                m_gpu_configurable_tgp(descriptor,"gpu_configurable_tgp"),
                m_gpu_temperature_limit(descriptor,"gpu_temperature_limit")
            {}

            const Limit& gpuPowerBoost() const       { return m_gpu_power_boost; }
            const Limit& gpuConfigurableTgp() const  { return m_gpu_configurable_tgp; }
            const Limit& gpuTemperatureLimit() const { return m_gpu_temperature_limit; }

        private:
            const Limit m_gpu_power_boost;
            const Limit m_gpu_configurable_tgp;
            const Limit m_gpu_temperature_limit;
        };
    };

    /*
     * EVENT_TYPE of the uevents of the class devices (legion-common.h)
     */
    enum EventType : int {
        LEGACY_CPU_LTP      = 4000,
        LEGACY_CPU_STP      = 4001,
        LEGACY_CPU_PP       = 4002,
        LEGACY_CPU_CLP      = 4003,
        LEGACY_CPU_TMP      = 4004,
        LEGACY_APU_SPPT     = 4005,
        LEGACY_GPU_PB       = 4010,
        LEGACY_GPU_TGP      = 4011,
        LEGACY_GPU_TMP      = 4012
    };

public:

    ~SysFsDriverLegionCpuGpu() override = default;

    virtual void init() override;

    void handleKernelEvent(const KernelEvent::Event &event) override;

public:

    static constexpr const char* MODULE_NAME =  LEGION_MODULE_NAME;

    /*
     * Class device of the limits (uevents add, remove, change)
     */
    static constexpr const char* SUBSYSTEM   =  "legion-firmware-attributes";

protected:

    SysFsDriverLegionCpuGpu(const char* driverName,const char* sysName);

private:

    const QString m_sysName;
};

class SysFsDriverLegionCpu : public SysFsDriverLegionCpuGpu
{
public:
    SysFsDriverLegionCpu() : SysFsDriverLegionCpuGpu(DRIVER_NAME,SYS_NAME) {}

    using View = CpuGpu::CPU;

    static constexpr const char* DRIVER_NAME =  "legion_wmi_cpu";
    static constexpr const char* SYS_NAME    =  "legion-wmi-cpu-0";
};

class SysFsDriverLegionGpu : public SysFsDriverLegionCpuGpu
{
public:
    SysFsDriverLegionGpu() : SysFsDriverLegionCpuGpu(DRIVER_NAME,SYS_NAME) {}

    using View = CpuGpu::GPU;

    static constexpr const char* DRIVER_NAME =  "legion_wmi_gpu";
    static constexpr const char* SYS_NAME    =  "legion-wmi-gpu-0";
};

}
