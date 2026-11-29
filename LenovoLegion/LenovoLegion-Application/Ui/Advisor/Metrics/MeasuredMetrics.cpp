// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "../Metric.h"
#include "../Rules/Common.h"
#include "Common.h"

namespace LenovoLegionGui::Advisor::Metrics {

using namespace Rules;

/*
 * Measured by the daemon (POWER_STATISTICS, UiDesign.md 9.3): what really happened, not what the settings allow. A part
 * without samples yet (just started, reset) shows "collecting...", so the metric and its reset stay in the panel.
 */

namespace {

/*
 * Samples of a part in the window: nothing without the part (no source, statistics off)
 */
std::optional<double> partSamples(const Snapshot& snapshot,int window,const char* field)
{
    return window >= 0 ? snapshot.number("POWER_STATISTICS",statisticsPath(window,field)) : std::nullopt;
}

MetricValue collecting()
{
    return { "collecting…", {}, "No samples yet, the daemon collects every second" };
}

}

/*
 * CPU package power of the last minute against the sustained limit
 */
class MetricMeasuredCpuPower : public Metric
{
public:

    QString     id() const override       { return "measured-cpu-power"; }
    QString     group() const override    { return "Measured"; }
    QString     label() const override    { return "CPU power, last minute"; }
    int         order() const override    { return 200; }
    QStringList dataTypes() const override { return { "POWER_STATISTICS", "CPU_POWER" }; }
    QString     resetPart() const override { return "cpu_power"; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const int  window  = statisticsWindow(snapshot,60);
        const auto samples = partSamples(snapshot,window,"cpu_power_samples");
        const auto avg     = window >= 0 ? snapshot.number("POWER_STATISTICS",statisticsPath(window,"cpu_power_avg")) : std::nullopt;

        if(!samples)
        {
            return std::nullopt;
        }

        if(*samples <= 0 || !avg)
        {
            return collecting();
        }

        MetricValue value;

        value.text = "avg " + watts(*avg);

        if(const auto max = snapshot.number("POWER_STATISTICS",statisticsPath(window,"cpu_power_max")))
        {
            value.text.append(", max " + watts(*max));
        }

        if(const auto limit = snapshot.number("CPU_POWER","cpu_ltp_limit.current_value"))
        {
            value.detail = "Sustained limit " + watts(*limit);
        }

        return value;
    }
};

/*
 * Thermal throttling of the CPU and its temperature in the last 10 minutes
 */
class MetricMeasuredThrottling : public Metric
{
public:

    QString     id() const override       { return "measured-cpu-throttling"; }
    QString     group() const override    { return "Measured"; }
    QString     label() const override    { return "CPU thermal throttling, 10 min"; }
    int         order() const override    { return 210; }
    QStringList dataTypes() const override { return { "POWER_STATISTICS" }; }
    QString     resetPart() const override { return "cpu_thermal"; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const int  window  = statisticsWindow(snapshot,600);
        const auto samples = partSamples(snapshot,window,"cpu_thermal_samples");

        if(!samples)
        {
            return std::nullopt;
        }

        if(*samples <= 0)
        {
            return collecting();
        }

        const auto share = throttledShare(snapshot,window);
        const auto max   = snapshot.number("POWER_STATISTICS",statisticsPath(window,"cpu_temp_max"));

        if(!share && !max)
        {
            return std::nullopt;
        }

        MetricValue value;

        /*
         * Without the throttling counters (AMD, older kernel) only the temperature is known
         */
        value.text = share ? QString::number(*share,'f',*share < 10 ? 1 : 0).append(" % of the time") : QString("not reported");

        if(!share)
        {
            value.detail = "The CPU has no throttling counters (e.g. AMD). ";
        }

        if(max)
        {
            value.detail.append(QString("Temperature up to %1 °C").arg(*max,0,'f',0));

            if(const auto avg = snapshot.number("POWER_STATISTICS",statisticsPath(window,"cpu_temp_avg")))
            {
                value.detail.append(QString(", average %1 °C").arg(*avg,0,'f',0));
            }
        }

        if(const auto limit = snapshot.number("POWER_STATISTICS","cpu_throttle_temperature"))
        {
            value.detail.append(value.detail.isEmpty() ? "" : " · ").append(QString("throttles at %1 °C").arg(*limit,0,'f',0));
        }

        if(*samples < 600)
        {
            value.detail.append(value.detail.isEmpty() ? "" : " · ").append(QString("collected for %1 s").arg(*samples));
        }

        return value;
    }
};

/*
 * The most frequent throttling reason of the integrated GPU in the last 10 minutes
 */
class MetricMeasuredIgpuThrottling : public Metric
{
public:

    QString     id() const override       { return "measured-igpu-throttling"; }
    QString     group() const override    { return "Measured"; }
    QString     label() const override    { return "iGPU throttling, 10 min"; }
    int         order() const override    { return 220; }
    QStringList dataTypes() const override { return { "POWER_STATISTICS" }; }

    QString     resetPart() const override { return "igpu"; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const int  window  = statisticsWindow(snapshot,600);
        const auto samples = partSamples(snapshot,window,"igpu_samples");
        const int  count   = window >= 0 ? snapshot.count("POWER_STATISTICS",statisticsPath(window,"igpu_reasons")) : 0;

        if(!samples)
        {
            return std::nullopt;
        }

        /*
         * The daemon counts only the seconds with the iGPU working
         */
        if(*samples <= 0 || count <= 0)
        {
            return MetricValue { "iGPU idle", {}, "Measured only while the integrated GPU works (graphics, video on the iGPU)" };
        }

        QString name;
        double  share = 0;

        for(int i = 0; i < count; ++i)
        {
            const double value = snapshot.number("POWER_STATISTICS",statisticsPath(window,QString("igpu_reasons[%1].share").arg(i))).value_or(0);

            if(value > share)
            {
                share = value;
                name  = snapshot.value("POWER_STATISTICS",statisticsPath(window,QString("igpu_reasons[%1].name").arg(i))).toString();
            }
        }

        if(share <= 0)
        {
            return MetricValue { "none", {}, QString("The iGPU worked %1 s").arg(*samples) };
        }

        return MetricValue { QString("%1 % of its work").arg(share,0,'f',0), {},
                             QString("Most often by %1 · the iGPU worked %2 s").arg(name.toUpper()).arg(*samples) };
    }
};

ADVISOR_METRIC(MetricMeasuredCpuPower)
ADVISOR_METRIC(MetricMeasuredThrottling)
ADVISOR_METRIC(MetricMeasuredIgpuThrottling)

}
