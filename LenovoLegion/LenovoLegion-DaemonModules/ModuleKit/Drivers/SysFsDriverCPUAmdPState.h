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
 * AMD P-State driver (amd-pstate): /sys/devices/system/cpu/amd_pstate (status, prefcore) and the files of the cpufreq
 * policies it handles: boost (global cpufreq/boost, or of every policy) and the energy performance preference (EPP,
 * only in the active mode). Loaded only with amd-pstate (amd_pstate/status exists).
 */
class SysFsDriverCPUAmdPState : public SysFsDriver
{
public:

    struct AmdPState {

        AmdPState(const SysFsDriver::DescriptorType& descriptor) :
            m_status(descriptor.value("status")),
            m_prefcore(descriptor.value("prefcore"))
        {
            for(auto it = descriptor.cbegin(); it != descriptor.cend(); ++it)
            {
                if(it.key().startsWith("boost"))
                {
                    m_boost.push_back(it.value());
                }
                else if(it.key().startsWith("epp/"))
                {
                    m_epp.push_back(it.value());
                    m_eppGovernor.push_back(descriptor.value(QString("governor/").append(it.key().mid(4))));
                    m_eppAvailable.push_back(descriptor.value(QString("epp_available/").append(it.key().mid(4))));
                }
            }
        }

        const std::filesystem::path        m_status;         // active, passive, guided, disable
        const std::filesystem::path        m_prefcore;       // enabled, disabled (read only), empty path without it
        std::vector<std::filesystem::path> m_boost;          // global cpufreq/boost, or boost of every policy
        std::vector<std::filesystem::path> m_epp;            // energy_performance_preference of every policy
        std::vector<std::filesystem::path> m_eppGovernor;    // scaling_governor of the same policy (the same index)
        std::vector<std::filesystem::path> m_eppAvailable;   // its energy_performance_available_preferences (the same index, empty path without it)
    };

public:

    explicit SysFsDriverCPUAmdPState();
    ~SysFsDriverCPUAmdPState() override = default;

    void init() override;

    void handleKernelEvent(const KernelEvent::Event &event) override;

public:

    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "__system_amd_pstate__";
};

}
