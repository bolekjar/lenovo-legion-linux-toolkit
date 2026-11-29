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
 * A low wattage power adapter (USB-C, a smaller adapter) in a high power mode: the firmware limits the power, the
 * limits of the mode are not reached
 */
class RuleLowWattageAdapter : public Rule
{
public:

    QString id() const override { return "low-wattage-adapter"; }

    QStringList dataTypes() const override { return { "BATTERY", "POWER_PROFILE" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        constexpr int POWER_ADAPTER_CONNECTED_LOW_WATTAGE = 3;

        const int mode = powerMode(snapshot);

        if(snapshot.value("BATTERY","power_adapter").toInt() != POWER_ADAPTER_CONNECTED_LOW_WATTAGE || !highPowerMode(mode))
        {
            return {};
        }

        Finding finding;

        finding.id             = id();
        finding.severity       = Severity::Warning;
        finding.title          = "The power adapter limits the performance";
        finding.text           = QString("A low wattage power adapter is connected (e.g. USB-C or a smaller adapter). The firmware limits the "
                                         "power of the CPU and GPU, so the %1 mode does not reach its power limits.").arg(powerModeName(mode));
        finding.recommendation = "Connect the original power adapter of the notebook for the full performance. With this adapter the "
                                 "Balanced mode gives about the same performance with less heat.";
        finding.target         = "power";

        return { finding };
    }
};

ADVISOR_RULE(RuleLowWattageAdapter)

}
