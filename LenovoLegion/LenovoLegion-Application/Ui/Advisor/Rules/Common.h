// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../Finding.h"
#include "../Snapshot.h"

/*
 * Helpers shared by the rules of the power assistant
 */
namespace LenovoLegionGui::Advisor::Rules {

/*
 * Power profiles of the firmware (PowerProfile.Profiles)
 */
enum PowerMode : int {
    MODE_UNKNOWN     = -1,
    MODE_QUIET       = 1,
    MODE_BALANCED    = 2,
    MODE_PERFORMANCE = 3,
    MODE_EXTREME     = 224,
    MODE_CUSTOM      = 255
};

/*
 * Mode the notebook runs: the profile chosen by the user and not applied yet, otherwise the thermal mode
 */
inline int powerMode(const Snapshot& snapshot)
{
    if(snapshot.changed("POWER_PROFILE","current_value"))
    {
        return snapshot.value("POWER_PROFILE","current_value").toInt();
    }

    return snapshot.present("POWER_PROFILE","thermal_mode") ? snapshot.value("POWER_PROFILE","thermal_mode").toInt() : MODE_UNKNOWN;
}

inline QString powerModeName(int mode)
{
    switch(mode)
    {
    case MODE_QUIET:       return "Quiet";
    case MODE_BALANCED:    return "Balanced";
    case MODE_PERFORMANCE: return "Performance";
    case MODE_EXTREME:     return "Extreme";
    case MODE_CUSTOM:      return "Custom";
    default:               return "Unknown";
    }
}

/*
 * The notebook runs on the battery (power adapter disconnected, BATTERY power_adapter)
 */
inline bool onBattery(const Snapshot& snapshot)
{
    constexpr int POWER_ADAPTER_DISCONNECTED = 1;

    return snapshot.value("BATTERY","power_adapter").toInt() == POWER_ADAPTER_DISCONNECTED;
}

/*
 * Modes in which the notebook should give the highest power
 */
inline bool highPowerMode(int mode)
{
    return mode == MODE_PERFORMANCE || mode == MODE_EXTREME || mode == MODE_CUSTOM;
}

/*
 * Finding of a rule (id "<rule>:<key>" with a key)
 */
inline Finding makeFinding(const QString& id,Severity severity,const QString& title,const QString& text,
                           const QString& recommendation,const QString& target,const Fix& fix = {})
{
    Finding finding;

    finding.id             = id;
    finding.severity       = severity;
    finding.title          = title;
    finding.text           = text;
    finding.recommendation = recommendation;
    finding.target         = target;
    finding.fix            = fix;

    return finding;
}

}
