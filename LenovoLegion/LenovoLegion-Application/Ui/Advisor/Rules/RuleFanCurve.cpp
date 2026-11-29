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
 * Fan curve of the Custom mode (levels 1..10 of the points, the default curve is 1..10):
 *  - a point below the minimum of the firmware: the EC does not check it, the fans stay at the minimal speed under load
 *    (measured on Legion Pro 7 16IAX10H),
 *  - a lowered upper part of the curve with the power limits of the Performance mode or higher: the fans react late,
 *    the CPU reaches its temperature limit and throttles,
 *  - fans at the full speed (any mode): the most noise.
 */
class RuleFanCurve : public Rule
{
public:

    QString id() const override { return "fan-curve"; }

    QStringList dataTypes() const override { return { "FAN_CURVE", "FAN_OPTION", "CPU_POWER", "POWER_PROFILE" }; }

    QList<Finding> evaluate(const Snapshot& snapshot) const override
    {
        QList<Finding> findings;

        if(snapshot.present("FAN_OPTION","full_speed.current_value") && snapshot.value("FAN_OPTION","full_speed.current_value").toBool())
        {
            findings.append(makeFinding(key("full-speed"),Severity::Info,"The fans run at the full speed",
                                        "Fan full speed is on: the best cooling, but the most noise all the time.",
                                        "Switch it off when you do not need the maximal cooling, the fan curve then controls the fans.",
                                        "fan-curve",
                                        { "Switch off Fan full speed", { { "FAN_OPTION", "full_speed.current_value", false } } }));

            return findings;
        }

        /*
         * The custom curve is used in the Custom mode only
         */
        if(powerMode(snapshot) != MODE_CUSTOM || !snapshot.present("FAN_CURVE","current_value.point1"))
        {
            return findings;
        }

        const QVariantList minimum = snapshot.repeatedValues("FAN_CURVE","min_value");
        int                points[POINTS];

        for(int i = 0; i < POINTS; ++i)
        {
            points[i] = snapshot.value("FAN_CURVE",point(i)).toInt();
        }

        belowMinimum(findings,points,minimum);
        lowForLimits(snapshot,findings,points);

        return findings;
    }

private:

    static constexpr int POINTS = 10;

    QString key(const QString& name) const
    {
        return QString(id()).append(':').append(name);
    }

    static QString point(int index)
    {
        return QString("current_value.point%1").arg(index + 1);
    }

    void belowMinimum(QList<Finding>& findings,const int* points,const QVariantList& minimum) const
    {
        QStringList      below;
        QList<FixChange> changes;

        for(int i = 0; i < POINTS && i < minimum.size(); ++i)
        {
            const int lowest = minimum.at(i).toInt();

            if(points[i] < lowest)
            {
                below.append(QString("point %1 (%2, minimum %3)").arg(i + 1).arg(points[i]).arg(lowest));
                changes.append({ "FAN_CURVE", point(i), lowest });
            }
        }

        if(below.isEmpty())
        {
            return;
        }

        findings.append(makeFinding(key("below-minimum"),Severity::Conflict,"The fan curve is below the minimum of the firmware",
                                    "Some points are lower than the firmware allows: " + below.join(", ") + ". The embedded "
                                    "controller does not check it, the fans then stay at the minimal speed also under a high load.",
                                    "Raise the points at least to the minimum of the firmware.","fan-curve",
                                    { "Raise the points to the minimum of the firmware", changes }));
    }

    void lowForLimits(const Snapshot& snapshot,QList<Finding>& findings,const int* points) const
    {
        const auto longTerm    = snapshot.number("CPU_POWER","cpu_ltp_limit.current_value");
        const auto performance = snapshot.number("CPU_POWER",QString("cpu_ltp_limit.mode_descriptor_map[%1].default_value").arg(MODE_PERFORMANCE));

        if(!longTerm || !performance || *longTerm < *performance)
        {
            return;
        }

        /*
         * Upper part of the curve (points 6..10) against the default curve (point n = level n)
         */
        int              missing = 0;
        QList<FixChange> changes;

        for(int i = 5; i < POINTS; ++i)
        {
            if(points[i] < i + 1)
            {
                missing += i + 1 - points[i];
                changes.append({ "FAN_CURVE", point(i), i + 1 });
            }
        }

        if(missing < 3)
        {
            return;
        }

        findings.append(makeFinding(key("low-for-limits"),Severity::Warning,"The fan curve is too low for the power limits",
                                    QString("The CPU may take %1 W for a long time (the Performance mode has %2 W), but the upper part of "
                                            "the fan curve is lowered. The fans react late, the CPU reaches its temperature limit and "
                                            "throttles, so the high limits do not give more performance.").arg(*longTerm).arg(*performance),
                                    "Raise the points 6 - 10 at least to the default curve, or lower the power limits.","fan-curve",
                                    { "Raise the points 6 - 10 to the default curve", changes }));
    }
};

ADVISOR_RULE(RuleFanCurve)

}
