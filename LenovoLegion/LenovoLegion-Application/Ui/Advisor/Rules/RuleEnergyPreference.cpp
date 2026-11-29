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
 * Energy performance preference (EPP, Intel and AMD P-State) against the mode: a saving preference in a high power mode
 * holds the CPU back, the performance preference on the battery drains it
 */
class RuleEnergyPreference : public Rule
{
public:

    QString id() const override { return "epp"; }

    QStringList dataTypes() const override { return { "CPU_PSTATE", "CPU_AMD_PSTATE", "POWER_PROFILE", "BATTERY" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        QList<Finding> findings;

        check(snapshot,findings,"CPU_PSTATE");
        check(snapshot,findings,"CPU_AMD_PSTATE");

        return findings;
    }

private:

    void check(const Snapshot& snapshot,QList<Finding>& findings,const QString& dataType) const
    {
        if(!snapshot.present(dataType,"energy_performance_preference"))
        {
            return;
        }

        const QString epp  = snapshot.value(dataType,"energy_performance_preference").toString();
        const int     mode = powerMode(snapshot);
        const QString key  = QString(id()).append(':').append(dataType.toLower());

        if(highPowerMode(mode) && !onBattery(snapshot) && (epp == "power" || epp == "balance_power"))
        {
            findings.append(makeFinding(key,Severity::Warning,"The energy preference saves power in a high power mode",
                                        QString("The energy performance preference is %1: the CPU raises its frequency slowly and "
                                                "stays lower, the %2 mode does not give its performance.").arg(epp,powerModeName(mode)),
                                        "Use balance_performance (or performance for the fastest response).","cpu-power",
                                        { "Set the energy performance preference to balance_performance",
                                          { { dataType, "energy_performance_preference", "balance_performance" } } }));
        }

        if(onBattery(snapshot) && epp == "performance")
        {
            findings.append(makeFinding(key,Severity::Warning,"The energy preference is performance on the battery",
                                        "The CPU runs at high frequencies also for light work, which shortens the battery time and "
                                        "warms the notebook.",
                                        "Use balance_power (or default) on the battery.","cpu-power",
                                        { "Set the energy performance preference to balance_power",
                                          { { dataType, "energy_performance_preference", "balance_power" } } }));
        }
    }
};

ADVISOR_RULE(RuleEnergyPreference)

}
