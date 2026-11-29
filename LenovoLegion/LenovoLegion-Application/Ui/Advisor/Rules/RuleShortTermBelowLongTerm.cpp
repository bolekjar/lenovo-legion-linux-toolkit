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
 * Custom power limits of the CPU in a wrong order: a lower limit of a shorter period hides the higher one (Intel: short
 * term PL2 below long term PL1; AMD: slow PPT below SPL, fast PPT below slow PPT)
 */
class RuleShortTermBelowLongTerm : public Rule
{
public:

    QString id() const override { return "cpu-limits-order"; }

    QStringList dataTypes() const override { return { "CPU_POWER", "POWER_PROFILE" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        /*
         * The limits are set by the user in the Custom mode only, the other modes use the values of the firmware
         */
        if(powerMode(snapshot) != MODE_CUSTOM)
        {
            return {};
        }

        QList<Finding> findings;

        check(snapshot,findings,"cpu_stp_limit","Short Term","cpu_ltp_limit","Long Term");
        check(snapshot,findings,"cpu_pp_limit","Peak","cpu_stp_limit","Short Term");

        return findings;
    }

private:

    void check(const Snapshot& snapshot,QList<Finding>& findings,const QString& shorter,const QString& shorterName,
               const QString& longer,const QString& longerName) const
    {
        const auto shortLimit = snapshot.number("CPU_POWER",shorter + ".current_value");
        const auto longLimit  = snapshot.number("CPU_POWER",longer + ".current_value");

        if(!shortLimit || !longLimit || *shortLimit >= *longLimit)
        {
            return;
        }

        Finding finding;

        finding.id             = QString(id()).append(':').append(shorter);
        finding.severity       = Severity::Conflict;
        finding.title          = QString("%1 power limit is below the %2 power limit").arg(shorterName,longerName);
        finding.text           = QString("The %1 power limit (%2 W) is lower than the %3 power limit (%4 W). The CPU never goes above "
                                         "%2 W, so the %3 limit is effectively %2 W.")
                                     .arg(shorterName).arg(*shortLimit).arg(longerName).arg(*longLimit);
        finding.recommendation = QString("Set the %1 power limit at least to %2 W, or lower the %3 power limit if %4 W is what you want.")
                                     .arg(shorterName).arg(*longLimit).arg(longerName).arg(*shortLimit);
        finding.target         = "power";
        finding.fix            = { QString("Set the %1 power limit to %2 W").arg(shorterName).arg(*longLimit),
                                   { { "CPU_POWER", shorter + ".current_value", *longLimit } } };

        findings.append(finding);
    }
};

ADVISOR_RULE(RuleShortTermBelowLongTerm)

}
