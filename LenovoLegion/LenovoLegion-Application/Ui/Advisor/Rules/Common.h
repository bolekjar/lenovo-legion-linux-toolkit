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

#include <algorithm>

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

/*
 * Power limit in the mode the notebook runs: the default of the mode of the firmware, the value set by the user only
 * in the Custom mode (the other modes do not use it, the same as the daemon writes RAPL); the set value when the mode
 * or its default is not known
 */
inline std::optional<double> limitInMode(const Snapshot& snapshot,const QString& dataType,const QString& limit)
{
    if(const int mode = powerMode(snapshot); mode != MODE_CUSTOM && mode != MODE_UNKNOWN)
    {
        if(const auto value = snapshot.number(dataType,QString("%1.mode_descriptor_map[%2].default_value").arg(limit).arg(mode)))
        {
            return value;
        }
    }

    return snapshot.number(dataType,limit + ".current_value");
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

/*
 * Window of the power statistics of the daemon (POWER_STATISTICS windows: 10, 60, 600 s), -1 without it; the path
 * prefix "windows[n]."
 */
inline int statisticsWindow(const Snapshot& snapshot,int seconds,const QString& dataType = "POWER_STATISTICS",const QString& prefix = {})
{
    const int count = snapshot.count(dataType,prefix + "windows");

    for(int i = 0; i < count; ++i)
    {
        if(snapshot.value(dataType,prefix + QString("windows[%1].seconds").arg(i)).toInt() == seconds)
        {
            return i;
        }
    }

    return -1;
}

/*
 * Window of the statistics of the discrete GPU of the module NvidiaNvml (NVIDIA_NWML statistics.windows), the path
 * prefix "statistics.windows[n]."
 */
inline int gpuStatisticsWindow(const Snapshot& snapshot,int seconds)
{
    return statisticsWindow(snapshot,seconds,"NVIDIA_NWML","statistics.");
}

inline QString gpuStatisticsPath(int window,const QString& field)
{
    return QString("statistics.windows[%1].").arg(window) + field;
}

inline QString statisticsPath(int window,const QString& field)
{
    return QString("windows[%1].").arg(window) + field;
}

/*
 * Seconds of a number of samples of POWER_STATISTICS (the sample interval of the daemon, 1 s without it)
 */
inline double statisticsSeconds(const Snapshot& snapshot,double samples)
{
    return samples * snapshot.number("POWER_STATISTICS","sample_interval_ms").value_or(1000) / 1000.0;
}

/*
 * Share (%) of the window the discrete GPU was awake (PCI runtime PM counters of POWER_STATISTICS)
 */
inline std::optional<double> dgpuAwakeShare(const Snapshot& snapshot,int window)
{
    const auto active    = snapshot.number("POWER_STATISTICS",statisticsPath(window,"dgpu_active_ms"));
    const auto suspended = snapshot.number("POWER_STATISTICS",statisticsPath(window,"dgpu_suspended_ms"));

    if(!active || !suspended || *active + *suspended <= 0)
    {
        return std::nullopt;
    }

    return 100.0 * *active / (*active + *suspended);
}

/*
 * Share (%) of the window the CPU was throttled by the temperature: the seconds with a throttling event, or the
 * throttled time (the longer of the package and the cores) when the kernel counts it, the higher of both
 */
inline std::optional<double> throttledShare(const Snapshot& snapshot,int window)
{
    const auto samples   = snapshot.number("POWER_STATISTICS",statisticsPath(window,"cpu_thermal_samples"));
    const auto throttled = snapshot.number("POWER_STATISTICS",statisticsPath(window,"cpu_throttled_samples"));
    const auto package   = snapshot.number("POWER_STATISTICS",statisticsPath(window,"package_throttled_ms"));
    const auto core      = snapshot.number("POWER_STATISTICS",statisticsPath(window,"core_throttled_ms"));

    if(!samples || *samples <= 0 || (!throttled && !package && !core))
    {
        return std::nullopt;
    }

    const double bySeconds = 100.0 * throttled.value_or(0) / *samples;
    const double byTime    = 100.0 * std::max(package.value_or(0),core.value_or(0)) / (statisticsSeconds(snapshot,*samples) * 1000.0);

    return std::min(100.0,std::max(bySeconds,byTime));
}

}
