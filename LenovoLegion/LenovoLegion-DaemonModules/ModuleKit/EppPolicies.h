// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * Energy performance preference (EPP) of the cpufreq policies (amd-pstate, intel_pstate in the active mode), by the
 * paths of their sysfs drivers (the same index for a policy): every policy (on the modern CPUs one per logical CPU)
 * has its own values (energy_performance_available_preferences, a policy with the governor performance offers only
 * performance on amd-pstate). The values offered are the union of all policies, a value is written to the policies
 * which offer it, the others keep their EPP and are skipped quietly (logged): a policy with the governor performance
 * keeps EPP at performance (the drivers refuse other values, -EBUSY), e.g. policy0 with performance and the other
 * policies with powersave (issue #6). A value no policy offers is refused (not offered at all).
 */
#include "SysFsDataProvider.h"

#include <QString>
#include <QStringList>

#include <filesystem>
#include <optional>
#include <vector>

namespace LenovoLegionDaemon::Kit::EppPolicies {

/*
 * The values of a policy (its energy_performance_available_preferences of the driver, empty path: none), "custom"
 * removed (it only marks a raw EPP number, the kernel rejects it)
 */
inline QStringList available(const std::filesystem::path& path)
{
    const auto values = path.empty() ? std::nullopt : SysFsDataProvider::getOptionalData(path);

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

/*
 * The values offered: the union of the values of all policies, in their order
 */
inline QStringList offered(const std::vector<std::filesystem::path>& available)
{
    QStringList result;

    for(const auto& path : available)
    {
        for(const QString& value : EppPolicies::available(path))
        {
            if(!result.contains(value))
            {
                result.append(value);
            }
        }
    }

    return result;
}

inline bool performanceGovernor(const std::vector<std::filesystem::path>& governors,size_t policy)
{
    return policy < governors.size() &&
           SysFsDataProvider::getOptionalData(governors[policy]).value_or(QString()).trimmed() == "performance";
}

/*
 * Policies of a write of the value: written (offer it), skipped quietly (the governor performance; another policy
 * which does not offer it, the names of the policies for the log)
 */
struct Plan {
    std::vector<size_t> write;
    int                 performance = 0;
    QStringList         notOffered;
};

inline Plan plan(const std::vector<std::filesystem::path>& epp,const std::vector<std::filesystem::path>& governors,
                 const std::vector<std::filesystem::path>& available,const QString& value)
{
    Plan result;

    for(size_t i = 0; i < epp.size(); ++i)
    {
        if(performanceGovernor(governors,i))
        {
            ++result.performance;
        }
        else if(i < available.size() && EppPolicies::available(available[i]).contains(value))
        {
            result.write.push_back(i);
        }
        else
        {
            result.notOffered.append(QString::fromStdString(epp[i].parent_path().filename().string()));
        }
    }

    return result;
}

/*
 * The policy whose EPP is shown: the first one without the governor performance (it keeps performance), the first
 * readable policy when all have it; -1 without EPP
 */
inline int shown(const std::vector<std::filesystem::path>& epp,const std::vector<std::filesystem::path>& governors)
{
    int first = -1;

    for(size_t i = 0; i < epp.size(); ++i)
    {
        if(!SysFsDataProvider::getOptionalData(epp[i]).has_value())
        {
            continue;
        }

        if(!performanceGovernor(governors,i))
        {
            return static_cast<int>(i);
        }

        if(first < 0)
        {
            first = static_cast<int>(i);
        }
    }

    return first;
}

}
