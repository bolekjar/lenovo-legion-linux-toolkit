// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once


#include "../SysFsDriver.h"
#include "SysFsDriverLegion.h"
#include "LegionFirmwareSwitch.h"

#include <map>


namespace LenovoLegionDaemon::Kit {


class SysFsDriverLegionOther : public SysFsDriver
{
public:

    enum LegionVmiOtherEventType : int {
        LENOVO_WMI_OTHER_CPU_STP			= 1000,
        LENOVO_WMI_OTHER_CPU_LTP			= 1001,
        LENOVO_WMI_OTHER_CPU_PP				= 1002,
        LENOVO_WMI_OTHER_CPU_TMP			= 1003,
        LENOVO_WMI_OTHER_APU_PPT			= 1004,
        LENOVO_WMI_OTHER_CPU_CLP			= 1005,
        LENOVO_WMI_OTHER_CPU_PL1_TAU		= 1006,
        LENOVO_WMI_OTHER_GPU_PB				= 1007,
        LENOVO_WMI_OTHER_GPU_TGP			= 1008,
        LENOVO_WMI_OTHER_GPU_TMP			= 1009,
        LENOVO_WMI_OTHER_GPU_TAC			= 1010,
        LENOVO_WMI_OTHER_GC_DB				= 1011,
        LENOVO_WMI_OTHER_IGPU_M				= 1012,
        LENOVO_WMI_OTHER_IB_AC				= 1013,
        LENOVO_WMI_OTHER_IB_UPD				= 1014,
        LENOVO_WMI_OTHER_FF_S				= 1015,
        LENOVO_WMI_OTHER_OD					= 1016,
        LENOVO_WMI_OTHER_GM_FNQ				= 1017,
        LENOVO_WMI_OTHER_NG_DDS				= 1018,
        LENOVO_WMI_OTHER_FL_ST				= 1019,
        LENOVO_WMI_OTHER_AMD_STT			= 1020,
        LENOVO_WMI_OTHER_SS_M				= 1021
    };

public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): the limits (capability data 01) and the switches (capability
     * data 00) the kernel driver shows (it hides those the firmware does not have)
     */
    class Other {
    public:

        /*
         * A limit: the current value (of the current mode) and the values of the modes "<mode>=<value>,..." (default,
         * min, max, scalar increment, capability bits, steps "<mode>=<value>|<value>|...")
         */
        class Limit {
        public:
            template<class Value>
            using Modes = std::map<ThermalMode,Value>;

            Limit(const SysFsDriver::DescriptorType& descriptor,const QString& prefix) :
                m_current_value(descriptor.value(prefix + "current_value")),
                m_default_value(descriptor.value(prefix + "default_value")),
                m_min_value(descriptor.value(prefix + "min_value")),
                m_max_value(descriptor.value(prefix + "max_value")),
                m_scalar_increment(descriptor.value(prefix + "scalar_increment")),
                m_supported(descriptor.value(prefix + "supported")),
                m_steps(descriptor.value(prefix + "steps"))
            {}

            bool exists() const { return !m_current_value.empty(); }

            // Throws when it can not be read
            quint32 value() const;
            void    set(quint32 value) const;

            /*
             * Throw when they can not be read, INVALID_DATA for an empty file or another format; a mode without the
             * steps ("<mode>=") has none
             */
            Modes<quint32>        defaults() const;
            Modes<quint32>        minValues() const;
            Modes<quint32>        maxValues() const;
            Modes<quint32>        increments() const;
            Modes<quint32>        capabilities() const;
            Modes<QList<quint32>> steps() const;

        private:
            const std::filesystem::path m_current_value;
            const std::filesystem::path m_default_value;
            const std::filesystem::path m_min_value;
            const std::filesystem::path m_max_value;
            const std::filesystem::path m_scalar_increment;
            const std::filesystem::path m_supported;
            const std::filesystem::path m_steps;
        };

        explicit Other(const SysFsDriver::DescriptorType& descriptor) :
            m_apus_pptp_limit(descriptor,"apus_pptp_limit"),
            m_cpu_clp_limit(descriptor,"cpu_clp_limit"),
            m_cpu_ltp_limit(descriptor,"cpu_ltp_limit"),
            m_cpu_pl1_tau(descriptor,"cpu_pl1_tau"),
            m_cpu_pp_limit(descriptor,"cpu_pp_limit"),
            m_cpu_stp_limit(descriptor,"cpu_stp_limit"),
            m_cpu_tmp_limit(descriptor,"cpu_tmp_limit"),
            m_gpu_configurable_tgp(descriptor,"gpu_configurable_tgp"),
            m_gpu_power_boost(descriptor,"gpu_power_boost"),
            m_gpu_temperature_limit(descriptor,"gpu_temperature_limit"),
            m_gpu_to_cpu_dynamic_boost(descriptor,"gpu_to_cpu_dynamic_boost"),
            m_gpu_total_onac(descriptor,"gpu_total_onac"),
            m_fan_full_speed(descriptor,"fan_full_speed"),
            m_god_mode_fnq_switchable(descriptor,"god_mode_fnq_switchable"),
            m_instant_boot_ac(descriptor,"instant_boot_ac"),
            m_instant_boot_usb_power_delivery(descriptor,"instant_boot_usb_power_delivery"),
            m_flip_to_start(descriptor,"flip_to_start"),
            m_over_drive(descriptor,"over_drive"),
            m_igpu_mode(descriptor,"igpu_mode")
        {}

        // CPU
        const Limit& apusPptpLimit() const { return m_apus_pptp_limit; }
        const Limit& cpuClpLimit() const   { return m_cpu_clp_limit; }
        const Limit& cpuLtpLimit() const   { return m_cpu_ltp_limit; }
        const Limit& cpuPl1Tau() const     { return m_cpu_pl1_tau; }
        const Limit& cpuPpLimit() const    { return m_cpu_pp_limit; }
        const Limit& cpuStpLimit() const   { return m_cpu_stp_limit; }
        const Limit& cpuTmpLimit() const   { return m_cpu_tmp_limit; }

        // GPU
        const Limit& gpuConfigurableTgp() const   { return m_gpu_configurable_tgp; }
        const Limit& gpuPowerBoost() const        { return m_gpu_power_boost; }
        const Limit& gpuTemperatureLimit() const  { return m_gpu_temperature_limit; }
        const Limit& gpuToCpuDynamicBoost() const { return m_gpu_to_cpu_dynamic_boost; }
        const Limit& gpuTotalOnac() const         { return m_gpu_total_onac; }

        const LegionFirmwareSwitch& fanFullSpeed() const         { return m_fan_full_speed; }
        const LegionFirmwareSwitch& godModeFnqSwitchable() const { return m_god_mode_fnq_switchable; }

        // Features of the notebook (OtherSettings), optional
        const LegionFirmwareSwitch& instantBootAc() const               { return m_instant_boot_ac; }
        const LegionFirmwareSwitch& instantBootUsbPowerDelivery() const { return m_instant_boot_usb_power_delivery; }
        const LegionFirmwareSwitch& flipToStart() const                 { return m_flip_to_start; }
        const LegionFirmwareSwitch& overDrive() const                   { return m_over_drive; }

        /*
         * The iGPU mode in the capability data (CapData00 IGPUMode), only its capability (the value is an integer, read
         * and set through the game zone): settable (writable) only in the GPU Working Mode Dynamic of the BIOS, not in
         * Integrated / Dedicated (WQA9 of 16IAX10H by DSMF)
         */
        const LegionFirmwareSwitch& iGpuModeCapability() const { return m_igpu_mode; }

    private:
        const Limit m_apus_pptp_limit;
        const Limit m_cpu_clp_limit;
        const Limit m_cpu_ltp_limit;
        const Limit m_cpu_pl1_tau;
        const Limit m_cpu_pp_limit;
        const Limit m_cpu_stp_limit;
        const Limit m_cpu_tmp_limit;
        const Limit m_gpu_configurable_tgp;
        const Limit m_gpu_power_boost;
        const Limit m_gpu_temperature_limit;
        const Limit m_gpu_to_cpu_dynamic_boost;
        const Limit m_gpu_total_onac;

        const LegionFirmwareSwitch m_fan_full_speed;
        const LegionFirmwareSwitch m_god_mode_fnq_switchable;
        const LegionFirmwareSwitch m_instant_boot_ac;
        const LegionFirmwareSwitch m_instant_boot_usb_power_delivery;
        const LegionFirmwareSwitch m_flip_to_start;
        const LegionFirmwareSwitch m_over_drive;
        const LegionFirmwareSwitch m_igpu_mode;
    };

    using View = Other;

public:

    SysFsDriverLegionOther();

    ~SysFsDriverLegionOther() override = default;

    /*
     * Init Driver
     */
    virtual void init() override;

    void handleKernelEvent(const KernelEvent::Event &event) override;

public:

    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME   =  "legion_wmi_other";
    static constexpr const char* MODULE_NAME   =  LEGION_MODULE_NAME;
    static constexpr const char* DEPENDENCY[]  =  {"legion_wmi_cd01","legion_wmi_dd"};
};

}
