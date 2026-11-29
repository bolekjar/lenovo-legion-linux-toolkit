// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../Snapshot.h"

/*
 * Helpers shared by the metrics of the power assistant
 */
namespace LenovoLegionGui::Advisor::Metrics {

/*
 * Firmware limit of the power source (BATTERY power_adapter): empty when the full power is available
 */
inline QString powerSourceLimit(const Snapshot& snapshot)
{
    constexpr int POWER_ADAPTER_DISCONNECTED          = 1;
    constexpr int POWER_ADAPTER_CONNECTED_LOW_WATTAGE = 3;

    switch(snapshot.value("BATTERY","power_adapter").toInt())
    {
    case POWER_ADAPTER_DISCONNECTED:          return "the battery (the firmware lowers the power)";
    case POWER_ADAPTER_CONNECTED_LOW_WATTAGE: return "the low wattage power adapter (the firmware lowers the power)";
    default:                                  return {};
    }
}

inline QString watts(double value)
{
    return QString::number(value,'f',0).append(" W");
}

inline QString gigahertz(double kHz)
{
    return QString::number(kHz / 1000000.0,'f',1).append(" GHz");
}

}
