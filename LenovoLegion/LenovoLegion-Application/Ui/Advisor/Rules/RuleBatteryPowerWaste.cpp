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
 * Settings which waste the battery: PCIe ASPM off, the discrete GPU kept powered, the dGPU only mode, raised minimal
 * frequencies of the iGPU and of the uncore. Only on the battery (on the charger they are a choice of the user).
 */
class RuleBatteryPowerWaste : public Rule
{
public:

    QString id() const override { return "battery-waste"; }

    QStringList dataTypes() const override
    {
        return { "BATTERY", "PCIE_ASPM", "GPU_RUNTIME_PM", "OTHER_GPU_SWITCH", "IGPU_FREQUENCY", "CPU_UNCORE" };
    }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        if(!onBattery(snapshot))
        {
            return {};
        }

        QList<Finding> findings;

        if(snapshot.value("PCIE_ASPM","policy").toString() == "performance")
        {
            findings.append(makeFinding(key("aspm"),Severity::Warning,"PCIe power saving is off on the battery",
                                        "The PCIe ASPM policy is performance: the links of the GPU, the disk and the Wi-Fi never go to "
                                        "their low power states, which costs battery time.",
                                        "Use the default policy (the setting of the BIOS) or powersave on the battery.","system",
                                        { "Set the PCIe ASPM policy to default", { { "PCIE_ASPM", "policy", "default" } } }));
        }

        // iGPU only / Auto: kept on by the daemon (not settable)
        if(snapshot.present("GPU_RUNTIME_PM","auto_suspend") && !snapshot.value("GPU_RUNTIME_PM","auto_suspend").toBool() &&
           !(snapshot.present("GPU_RUNTIME_PM","kept_on") && snapshot.value("GPU_RUNTIME_PM","kept_on").toBool()))
        {
            findings.append(makeFinding(key("gpu-runtime-pm"),Severity::Warning,"The discrete GPU never powers down",
                                        "The runtime power management of the discrete GPU is off: the GPU stays powered also when no "
                                        "application uses it, which costs 5 - 15 W on the battery.",
                                        "Switch on Power down when idle.","gpu",
                                        { "Switch on Power down when idle", { { "GPU_RUNTIME_PM", "auto_suspend", true } } }));
        }

        constexpr int HYBRID_MODE_OFF = 3;

        if(snapshot.present("OTHER_GPU_SWITCH","current") && snapshot.value("OTHER_GPU_SWITCH","current").toInt() == HYBRID_MODE_OFF)
        {
            findings.append(makeFinding(key("dgpu-only"),Severity::Warning,"Only the discrete GPU is used on the battery",
                                        "In the dGPU only mode the discrete GPU drives the display all the time, the battery time is "
                                        "much shorter than in the hybrid mode.",
                                        "Use the Hybrid mode for the battery (the change needs a restart).","device"));
        }

        raisedMinimum(snapshot,findings,"IGPU_FREQUENCY","igpu-min","The minimal frequency of the integrated GPU is raised",
                      "integrated GPU","gpu",1.0);
        raisedMinimum(snapshot,findings,"CPU_UNCORE","uncore-min","The minimal uncore frequency is raised",
                      "uncore (ring bus, cache, memory controller)","cpu-power",0.001);

        return findings;
    }

private:

    QString key(const QString& name) const
    {
        return QString(id()).append(':').append(name);
    }

    /*
     * Minimal frequency above the lowest one of the hardware (scale: stored -> shown MHz)
     */
    void raisedMinimum(const Snapshot& snapshot,QList<Finding>& findings,const QString& dataType,const QString& name,
                       const QString& title,const QString& part,const QString& target,double scale) const
    {
        const auto minimum = snapshot.number(dataType,"min_freq");
        const auto lowest  = snapshot.number(dataType,"min_limit");

        if(!minimum || !lowest || *minimum <= *lowest)
        {
            return;
        }

        const double shownMinimum = *minimum * scale;
        const double shownLowest  = *lowest * scale;

        findings.append(makeFinding(key(name),Severity::Info,title,
                                    QString("The %1 does not go below %2 MHz (the hardware can %3 MHz), which costs some battery "
                                            "time in idle.").arg(part).arg(shownMinimum).arg(shownLowest),
                                    QString("Set the minimal frequency to %1 MHz on the battery.").arg(shownLowest),target,
                                    { QString("Set the minimal frequency to %1 MHz").arg(shownLowest), { { dataType, "min_freq", shownLowest } } }));
    }
};

ADVISOR_RULE(RuleBatteryPowerWaste)

}
