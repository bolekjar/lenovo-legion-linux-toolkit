// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "../Rule.h"
#include "Common.h"

namespace LenovoLegionGui::Advisor::Rules {

/*
 * Frequency of the CPU capped by the scaling driver (Intel turbo off or the maximal performance below 100 %, AMD boost
 * off): in a high power mode the power limits are not used, otherwise only a note
 */
class RuleCpuFrequencyCapped : public Rule
{
public:

    QString id() const override { return "cpu-frequency-capped"; }

    QStringList dataTypes() const override { return { "CPU_PSTATE", "CPU_AMD_PSTATE", "POWER_PROFILE" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        const int      mode     = powerMode(snapshot);
        const Severity severity = highPowerMode(mode) ? Severity::Warning : Severity::Info;
        const QString  wasted   = highPowerMode(mode) ? QString(" In the %1 mode the power limits are not used, the notebook gives less "
                                                                "performance than it could.").arg(powerModeName(mode))
                                                      : QString(" It saves power and heat.");
        QList<Finding> findings;

        if(snapshot.present("CPU_PSTATE","no_turbo") && snapshot.value("CPU_PSTATE","no_turbo").toBool())
        {
            findings.append(finding("no_turbo",severity,"Turbo Boost is disabled",
                                    "The CPU runs at most at its base frequency." + wasted,
                                    "Enable the turbo (Disable Turbo off) for the full performance.",
                                    { "Enable the turbo", { { "CPU_PSTATE", "no_turbo", false } } }));
        }

        if(const auto maxPerf = snapshot.number("CPU_PSTATE","max_perf_pct"); maxPerf && *maxPerf < 100)
        {
            findings.append(finding("max_perf_pct",severity,"Maximal CPU performance is limited",
                                    QString("The maximal performance of the CPU is limited to %1 % of its highest frequency.").arg(*maxPerf) + wasted,
                                    "Set the MAX Performance limit to 100 % for the full performance.",
                                    { "Set the MAX Performance limit to 100 %", { { "CPU_PSTATE", "max_perf_pct", 100 } } }));
        }

        if(snapshot.present("CPU_AMD_PSTATE","boost") && !snapshot.value("CPU_AMD_PSTATE","boost").toBool())
        {
            findings.append(finding("boost",severity,"Precision Boost is disabled",
                                    "The CPU runs at most at its base frequency." + wasted,
                                    "Enable the Boost for the full performance.",
                                    { "Enable the Boost", { { "CPU_AMD_PSTATE", "boost", true } } }));
        }

        return findings;
    }

private:

    Finding finding(const QString& key,Severity severity,const QString& title,const QString& text,const QString& recommendation,const Fix& fix) const
    {
        Finding finding;

        finding.id             = QString(id()).append(':').append(key);
        finding.severity       = severity;
        finding.title          = title;
        finding.text           = text;
        finding.recommendation = recommendation;
        finding.target         = "cpu-power";
        finding.fix            = fix;

        return finding;
    }
};

ADVISOR_RULE(RuleCpuFrequencyCapped)

}
