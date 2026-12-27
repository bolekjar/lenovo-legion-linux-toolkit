// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"
#include "CpufreqEppPolicy.h"

#include <optional>
#include <string_view>
#include <vector>

#include <vector>


namespace LenovoLegionDaemon::Kit {

class SysFsDriverCPUIntelPState : public SysFsDriver
{
public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): the global attributes of intel_pstate (each optional: the
     * presence depends on the status and the CPU) and the EPP of its policies (the active mode); the values throw when
     * they can not be read
     */
    class IntelPState {
    public:

        class Switch {
        public:
            explicit Switch(std::filesystem::path path) : m_path(std::move(path)) {}

            bool                exists() const { return !m_path.empty(); }
            bool                enabled() const;
            std::optional<bool> optionalEnabled() const;
            void                setEnabled(bool enabled) const;

        private:
            std::filesystem::path m_path;
        };

        class Percent {
        public:
            explicit Percent(std::filesystem::path path) : m_path(std::move(path)) {}

            bool                   exists() const { return !m_path.empty(); }
            quint32                value() const;
            std::optional<quint32> optionalValue() const;
            void                   set(quint32 percent) const;

        private:
            std::filesystem::path m_path;
        };

        explicit IntelPState(const SysFsDriver::DescriptorType& descriptor) :
            m_status(descriptor.value("status")),
            m_hwpDynamicBoost(descriptor.value("hwp_dynamic_boost")),
            m_noTurbo(descriptor.value("no_turbo")),
            m_maxPerfPct(descriptor.value("max_perf_pct")),
            m_minPerfPct(descriptor.value("min_perf_pct")),
            m_eppPolicies(CpufreqEppPolicy::of(descriptor))
        {}

        // active, passive, off
        bool    hasStatus() const { return !m_status.empty(); }
        QString status() const;
        void    setStatus(std::string_view status) const;

        const Switch&  hwpDynamicBoost() const { return m_hwpDynamicBoost; }
        const Switch&  noTurbo() const         { return m_noTurbo; }
        const Percent& maxPerfPct() const      { return m_maxPerfPct; }
        const Percent& minPerfPct() const      { return m_minPerfPct; }

        const std::vector<CpufreqEppPolicy>& eppPolicies() const { return m_eppPolicies; }

    private:
        std::filesystem::path         m_status;
        Switch                        m_hwpDynamicBoost;
        Switch                        m_noTurbo;
        Percent                       m_maxPerfPct;
        Percent                       m_minPerfPct;
        std::vector<CpufreqEppPolicy> m_eppPolicies;
    };

    using View = IntelPState;

public:

    explicit SysFsDriverCPUIntelPState();
    ~SysFsDriverCPUIntelPState() override = default;


    void init() override;

    void handleKernelEvent(const KernelEvent::Event &event) override;

public:

    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "__system_intel_pstate__";
};

}

