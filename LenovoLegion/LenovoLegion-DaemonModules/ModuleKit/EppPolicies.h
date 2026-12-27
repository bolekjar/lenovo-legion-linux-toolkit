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
 * views of their policies (CpufreqEppPolicy): every policy (on the modern CPUs one per logical CPU) has its own values
 * (energy_performance_available_preferences, a policy with the governor performance offers only performance on
 * amd-pstate). The values offered are the union of all policies, a value is written to the policies which offer it,
 * the others keep their EPP and are skipped quietly (logged): a policy with the governor performance keeps EPP at
 * performance (the drivers refuse other values, -EBUSY), e.g. policy0 with performance and the other policies with
 * powersave (issue #6). A value no policy offers is refused (not offered at all).
 */
#include "SysFsDataProvider.h"
#include "KitLog.h"
#include "Drivers/CpufreqEppPolicy.h"

#include <QString>
#include <QStringList>

#include <algorithm>
#include <vector>

namespace LenovoLegionDaemon::Kit::EppPolicies {

using Policies = std::vector<CpufreqEppPolicy>;

/*
 * The values offered: the union of the values of all policies, in their order
 */
inline QStringList offered(const Policies& policies)
{
    QStringList result;

    for(const auto& policy : policies)
    {
        for(const QString& value : policy.available())
        {
            if(!result.contains(value))
            {
                result.append(value);
            }
        }
    }

    return result;
}

// All policies with the governor performance: the EPP is fixed to performance
inline bool fixed(const Policies& policies)
{
    return std::all_of(policies.begin(),policies.end(),[](const CpufreqEppPolicy& policy) { return policy.performanceGovernor(); });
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

inline Plan plan(const Policies& policies,const QString& value)
{
    Plan result;

    for(size_t i = 0; i < policies.size(); ++i)
    {
        if(policies[i].performanceGovernor())
        {
            ++result.performance;
        }
        else if(policies[i].available().contains(value))
        {
            result.write.push_back(i);
        }
        else
        {
            result.notOffered.append(policies[i].name());
        }
    }

    return result;
}

/*
 * The policy whose EPP is shown: the first one without the governor performance (it keeps performance), the first
 * readable policy when all have it; -1 without EPP
 */
inline int shown(const Policies& policies)
{
    int first = -1;

    for(size_t i = 0; i < policies.size(); ++i)
    {
        if(!policies[i].preference().has_value())
        {
            continue;
        }

        if(!policies[i].performanceGovernor())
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

/*
 * The value written to the policies of its plan (driver: "intel_pstate", "amd_pstate" for the names and the log), the
 * policies skipped logged; false when no policy offers it (not written, the caller skips the field)
 */
inline bool write(SysFsDataProvider::WriteBatch& batch,const Policies& policies,const std::string& value,const QString& driver)
{
    const QString epp = QString::fromStdString(value);

    if(!offered(policies).contains(epp))
    {
        return false;
    }

    const Plan plan = EppPolicies::plan(policies,epp);

    for(const size_t i : plan.write)
    {
        batch.run(QString("%1 energy_performance_preference (%2)").arg(driver,policies[i].name()),[&policies,i,&value] {
            policies[i].setPreference(value);
        });
    }

    if(plan.performance > 0)
    {
        LOG_D(QString("%1 energy_performance_preference=%2: %3 policies with the governor performance skipped (EPP fixed to performance)")
              .arg(driver,epp).arg(plan.performance));
    }

    if(!plan.notOffered.isEmpty())
    {
        LOG_D(QString("%1 energy_performance_preference=%2: policies without the value skipped (they keep their EPP): %3")
              .arg(driver,epp,plan.notOffered.join(',')));
    }

    return true;
}

}
