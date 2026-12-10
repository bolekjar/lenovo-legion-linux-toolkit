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
 * Measured behaviour of the discrete GPU (the last 10 minutes, at least 2 minutes collected):
 *  - on the battery awake for more than 50 % of the time: something keeps it awake (an application on the dGPU, a
 *    monitoring tool, runtime power management off),
 *  - its clocks limited by the power cap for more than 50 % of the time it was measured: the TGP sets its performance.
 */
class RuleMeasuredGpu : public Rule
{
public:

    QString id() const override { return "measured-gpu"; }

    QStringList dataTypes() const override { return { "POWER_STATISTICS", "NVIDIA_NWML", "BATTERY", "GPU_POWER", "POWER_PROFILE" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        QList<Finding> findings;

        awake(snapshot,findings);
        powerCap(snapshot,findings);

        return findings;
    }

private:

    void awake(const Snapshot& snapshot,QList<Finding>& findings) const
    {
        const int window = statisticsWindow(snapshot,600);

        if(window < 0 || !onBattery(snapshot) ||
           statisticsSeconds(snapshot,snapshot.number("POWER_STATISTICS",statisticsPath(window,"dgpu_samples")).value_or(0)) < 120)
        {
            return;
        }

        const auto share = dgpuAwakeShare(snapshot,window);

        if(!share || *share <= 50)
        {
            return;
        }

        findings.append(makeFinding(QString(id()).append(":awake-on-battery"),Severity::Warning,
                                    "The discrete GPU is kept awake on the battery",
                                    QString("In the last 10 minutes the discrete GPU was awake for %1 % of the time on the battery, which "
                                            "costs 5 - 15 W. An application running on it (a browser, a game launcher, a monitoring "
                                            "tool) or switched off runtime power management keeps it awake.").arg(*share,0,'f',0),
                                    "Check which applications use the GPU (nvidia-smi) and close them, or start them on the "
                                    "integrated GPU; Power down when idle must be on.","gpu"));
    }

    void powerCap(const Snapshot& snapshot,QList<Finding>& findings) const
    {
        const int window = gpuStatisticsWindow(snapshot,600);

        if(window < 0 || snapshot.number("NVIDIA_NWML",gpuStatisticsPath(window,"samples")).value_or(0) < 120)
        {
            return;
        }

        const int count = snapshot.count("NVIDIA_NWML",gpuStatisticsPath(window,"reasons"));

        for(int i = 0; i < count; ++i)
        {
            if(snapshot.value("NVIDIA_NWML",gpuStatisticsPath(window,QString("reasons[%1].name").arg(i))).toString() != "sw_power_cap")
            {
                continue;
            }

            const double share = snapshot.number("NVIDIA_NWML",gpuStatisticsPath(window,QString("reasons[%1].share").arg(i))).value_or(0);

            if(share <= 50)
            {
                return;
            }

            const auto tgp = limitInMode(snapshot,"GPU_POWER","gpu_configurable_tgp");

            findings.append(makeFinding(QString(id()).append(":power-cap"),Severity::Info,
                                        "The discrete GPU runs at its power limit",
                                        QString("In the last 10 minutes the clocks of the GPU were limited by its power cap for %1 % of "
                                                "the measured time%2: the power limit, not the temperature, sets its performance.")
                                            .arg(share,0,'f',0).arg(tgp ? QString(" (TGP %1 W)").arg(*tgp,0,'f',0) : QString()),
                                        "For more GPU performance use a mode with a higher TGP, or raise the Configurable TGP in the "
                                        "Custom mode.","power"));
            return;
        }
    }
};

ADVISOR_RULE(RuleMeasuredGpu)

}
