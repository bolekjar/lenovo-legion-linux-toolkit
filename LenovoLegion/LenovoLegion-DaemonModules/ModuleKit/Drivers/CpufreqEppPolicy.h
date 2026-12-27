// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * The energy performance preference (EPP) of a cpufreq policy (amd-pstate, intel_pstate in the active mode), shared
 * by the views of their drivers (ModulesDesign.md 2.7). The keys of the descriptor: "epp/<policy>" (its
 * energy_performance_preference), "governor/<policy>" (scaling_governor), "epp_available/<policy>"
 * (energy_performance_available_preferences, optional).
 */
#include "../SysFsDriver.h"
#include "../FileIO.h"

#include <QStringList>

#include <optional>
#include <string_view>
#include <vector>

namespace LenovoLegionDaemon::Kit {

class CpufreqEppPolicy
{
public:

    CpufreqEppPolicy(const SysFsDriver::DescriptorType& descriptor,const QString& policy) :
        m_name(policy),
        m_epp(descriptor.value("epp/" + policy)),
        m_governor(descriptor.value("governor/" + policy)),
        m_available(descriptor.value("epp_available/" + policy))
    {}

    // The policies of the descriptor in the order of their keys
    static std::vector<CpufreqEppPolicy> of(const SysFsDriver::DescriptorType& descriptor)
    {
        std::vector<CpufreqEppPolicy> policies;

        for(auto it = descriptor.cbegin(); it != descriptor.cend(); ++it)
        {
            if(it.key().startsWith("epp/"))
            {
                policies.emplace_back(descriptor,it.key().mid(4));
            }
        }

        return policies;
    }

    const QString& name() const { return m_name; }      // "policy0"

    // Empty when it can not be read (a CPU going offline makes its policy inactive)
    std::optional<QString> preference() const
    {
        const auto value = FileIO::readOptional(m_epp);

        return value ? std::optional<QString>(value->trimmed()) : std::nullopt;
    }

    void setPreference(std::string_view value) const { FileIO::write(m_epp,value); }

    // Its values, "custom" removed (it only marks a raw EPP number, the kernel rejects it); none without the file
    QStringList available() const
    {
        const auto values = m_available.empty() ? std::nullopt : FileIO::readOptional(m_available);

        if(!values.has_value())
        {
            return {};
        }

        QStringList result = values->split(' ',Qt::SkipEmptyParts);

        for(QString& value : result)
        {
            value = value.trimmed();
        }

        result.removeAll("custom");

        return result;
    }

    // The governor performance keeps EPP at performance (the drivers refuse other values, -EBUSY)
    bool performanceGovernor() const
    {
        return !m_governor.empty() && FileIO::readOptional(m_governor).value_or(QString()).trimmed() == "performance";
    }

private:
    QString               m_name;
    std::filesystem::path m_epp;
    std::filesystem::path m_governor;
    std::filesystem::path m_available;
};

}
