// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"
#include "CpufreqEppPolicy.h"

#include <string_view>
#include <vector>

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

    /*
     * The view of the driver (ModulesDesign.md 2.7): the mode, the preferred cores, the boost and the EPP of the
     * policies; the values throw when they can not be read
     */
    class AmdPState {
    public:

        // The global cpufreq/boost or the boost of a policy
        class Boost {
        public:
            explicit Boost(std::filesystem::path path) :
                m_name(QString::fromStdString(path.parent_path().filename().string())),
                m_path(std::move(path))
            {}

            const QString& name() const { return m_name; }     // "cpufreq", "policy0"
            bool           enabled() const;
            void           setEnabled(bool enabled) const;

        private:
            QString               m_name;
            std::filesystem::path m_path;
        };

        explicit AmdPState(const SysFsDriver::DescriptorType& descriptor);

        // active, passive, guided, disable
        QString status() const;
        void    setStatus(std::string_view status) const;

        // enabled, disabled (read only), without it on the CPU or the kernel
        bool    hasPrefcore() const { return !m_prefcore.empty(); }
        QString prefcore() const;

        const std::vector<Boost>&            boosts() const      { return m_boosts; }
        const std::vector<CpufreqEppPolicy>& eppPolicies() const { return m_eppPolicies; }

    private:
        std::filesystem::path         m_status;
        std::filesystem::path         m_prefcore;
        std::vector<Boost>            m_boosts;
        std::vector<CpufreqEppPolicy> m_eppPolicies;
    };

    using View = AmdPState;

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
