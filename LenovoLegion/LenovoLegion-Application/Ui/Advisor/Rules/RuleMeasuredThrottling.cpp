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
 * Measured behaviour (POWER_STATISTICS of the daemon, the last 10 minutes, at least 2 minutes collected, by the
 * sample interval of the daemon):
 *  - the CPU throttled by the temperature for more than 10 % of the time while its average power stayed below 90 % of
 *    the sustained limit: the cooling, not the limit, sets the performance,
 *  - the integrated GPU limited by PL1 for more than 20 % of the time it worked (at least 2 minutes of its work): it
 *    shares the power budget with the CPU.
 */
class RuleMeasuredThrottling : public Rule
{
public:

    QString id() const override { return "measured"; }

    QStringList dataTypes() const override { return { "POWER_STATISTICS", "CPU_POWER", "POWER_PROFILE", "CPU_TCC" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        const int window = statisticsWindow(snapshot,600);

        if(window < 0)
        {
            return {};
        }

        /*
         * Every part judged with at least 2 minutes of its samples (a part may be reset alone)
         */
        QList<Finding> findings;

        if(statisticsSeconds(snapshot,snapshot.number("POWER_STATISTICS",statisticsPath(window,"cpu_thermal_samples")).value_or(0)) >= 120)
        {
            thermal(snapshot,findings,window);
        }

        if(statisticsSeconds(snapshot,snapshot.number("POWER_STATISTICS",statisticsPath(window,"igpu_samples")).value_or(0)) >= 120)
        {
            igpu(snapshot,findings,window);
        }

        return findings;
    }

private:

    void thermal(const Snapshot& snapshot,QList<Finding>& findings,int window) const
    {
        const auto share = throttledShare(snapshot,window);
        const auto power = snapshot.number("POWER_STATISTICS",statisticsPath(window,"cpu_power_avg"));
        const auto limit = snapshot.number("CPU_POWER","cpu_ltp_limit.current_value");

        if(!share || *share <= 10 || !power || !limit || *power >= *limit * 0.9)
        {
            return;
        }

        const bool custom = powerMode(snapshot) == MODE_CUSTOM;

        /*
         * A TCC offset lowers the throttling temperature on purpose: it is the reason, not the cooling
         */
        const auto offset = snapshot.number("CPU_TCC","offset");
        const auto tjmax  = snapshot.number("CPU_TCC","tjmax");

        if(offset && *offset > 0 && tjmax)
        {
            findings.append(makeFinding(QString(id()).append(":cpu-thermal"),Severity::Warning,
                                        "The CPU throttles at the temperature lowered by the TCC offset",
                                        QString("In the last 10 minutes the CPU was throttled for %1 % of the time, its average power was "
                                                "%2 W of the sustained limit %3 W. The TCC offset %4 °C makes it throttle already at "
                                                "%5 °C (TjMax %6 °C).")
                                            .arg(*share,0,'f',0).arg(*power,0,'f',0).arg(*limit,0,'f',0)
                                            .arg(*offset,0,'f',0).arg(*tjmax - *offset,0,'f',0).arg(*tjmax,0,'f',0),
                                        "If you want a cooler notebook, this is the expected result (a lower sustained limit gives the "
                                        "same with steadier clocks). For the full performance lower the TCC offset.","cpu-power",
                                        { "Set the TCC offset to 0 °C", { { "CPU_TCC", "offset", 0 } } }));
            return;
        }

        findings.append(makeFinding(QString(id()).append(":cpu-thermal"),Severity::Warning,
                                    "The CPU throttles by the temperature below its power limit",
                                    QString("In the last 10 minutes the CPU was throttled by the temperature for %1 % of the time, its "
                                            "average power was %2 W of the sustained limit %3 W. The cooling, not the limit, sets "
                                            "the performance: the higher limit only gives more heat.")
                                        .arg(*share,0,'f',0).arg(*power,0,'f',0).arg(*limit,0,'f',0),
                                    custom ? "Raise the upper part of the fan curve, or lower the sustained limit near the measured "
                                             "power (less heat and noise for the same performance). Check also the cooler (dust, a "
                                             "hard surface under the notebook)."
                                           : "Use a mode with a higher fan speed, or the Custom mode with a higher fan curve. Check also "
                                             "the cooler (dust, a hard surface under the notebook).",
                                    custom ? "fan-curve" : "power"));
    }

    void igpu(const Snapshot& snapshot,QList<Finding>& findings,int window) const
    {
        const int count = snapshot.count("POWER_STATISTICS",statisticsPath(window,"igpu_reasons"));

        for(int i = 0; i < count; ++i)
        {
            const QString name  = snapshot.value("POWER_STATISTICS",statisticsPath(window,QString("igpu_reasons[%1].name").arg(i))).toString();
            const double  share = snapshot.number("POWER_STATISTICS",statisticsPath(window,QString("igpu_reasons[%1].share").arg(i))).value_or(0);

            if(name == "pl1" && share > 20)
            {
                findings.append(makeFinding(QString(id()).append(":igpu-pl1"),Severity::Info,
                                            "The integrated GPU is limited by the power budget",
                                            QString("In the last 10 minutes the integrated GPU was limited by PL1 for %1 % of the time it "
                                                    "worked: it shares the power limit of the package with the CPU cores.").arg(share,0,'f',0),
                                            "For graphics on the integrated GPU a higher sustained limit or a lower maximal frequency "
                                            "of the CPU leaves it more power; with the discrete GPU this does not matter.","power"));
            }
        }
    }
};

ADVISOR_RULE(RuleMeasuredThrottling)

}
