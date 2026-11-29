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
 * Battery conservation mode: the battery charges to about 80 % only (a note, it is a good choice on the charger)
 */
class RuleConservationMode : public Rule
{
public:

    QString id() const override { return "conservation-mode"; }

    QStringList dataTypes() const override { return { "OTHER" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        if(!snapshot.present("OTHER","conservation_mode.current") || !snapshot.value("OTHER","conservation_mode.current").toBool())
        {
            return {};
        }

        return { makeFinding(id(),Severity::Info,"The battery charges to about 80 % only",
                             "The battery conservation mode is on: it extends the life of the battery when the notebook is mostly "
                             "on the charger, but the battery is never full.",
                             "Switch it off before you need the full battery (a trip), then on again.","device",
                             { "Switch off the battery conservation mode", { { "OTHER", "conservation_mode.current", false } } }) };
    }
};

ADVISOR_RULE(RuleConservationMode)

}
