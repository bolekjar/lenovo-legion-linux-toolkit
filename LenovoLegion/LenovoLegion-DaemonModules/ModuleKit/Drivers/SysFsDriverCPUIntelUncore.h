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
 * Intel uncore frequency (intel_uncore_frequency, intel_uncore_frequency_tpmi): the frequency of the ring, the last level
 * cache and the memory controller, one directory per package / die (package_XX_die_YY) or per domain of the newer CPUs
 * (uncoreNN). Loaded only with the driver (Intel CPUs).
 */
class SysFsDriverCPUIntelUncore : public SysFsDriver
{
public:

    /*
     * The view of the driver (ModulesDesign.md 2.7): the uncore domains (kHz, the values throw when they can not be
     * read)
     */
    class Uncore {
    public:

        class Domain {
        public:
            Domain(const SysFsDriver::DescriptorType& descriptor,const QString& domain) :
                m_name(domain.chopped(1)),
                m_minFreq(descriptor.value(domain + "min_freq_khz")),
                m_maxFreq(descriptor.value(domain + "max_freq_khz")),
                m_initialMinFreq(descriptor.value(domain + "initial_min_freq_khz")),
                m_initialMaxFreq(descriptor.value(domain + "initial_max_freq_khz")),
                m_currentFreq(descriptor.value(domain + "current_freq_khz"))
            {}

            const QString& name() const { return m_name; }      // "package_00_die_00", "uncore00"

            quint32 minFreq() const;
            quint32 maxFreq() const;
            quint32 minLimit() const;                             // initial_min_freq_khz: the lowest limit of the hardware
            quint32 maxLimit() const;                             // initial_max_freq_khz: the highest limit of the hardware

            bool    hasCurrentFreq() const { return !m_currentFreq.empty(); }
            quint32 currentFreq() const;

            void setMinFreq(quint32 khz) const;
            void setMaxFreq(quint32 khz) const;

        private:
            QString               m_name;
            std::filesystem::path m_minFreq;
            std::filesystem::path m_maxFreq;
            std::filesystem::path m_initialMinFreq;
            std::filesystem::path m_initialMaxFreq;
            std::filesystem::path m_currentFreq;
        };

        explicit Uncore(const SysFsDriver::DescriptorType& descriptor);

        const std::vector<Domain>& domains() const { return m_domains; }

    private:
        std::vector<Domain> m_domains;
    };

    using View = Uncore;

public:

    explicit SysFsDriverCPUIntelUncore();
    ~SysFsDriverCPUIntelUncore() override = default;

    void init() override;

public:

    static constexpr const char* DRIVER_NAME =  "__system_intel_uncore_frequency__";
};

}
