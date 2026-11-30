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
 * Discrete GPU measured by the daemon (UiDesign.md 9.3): the time awake of POWER_STATISTICS (always, the GPU is not
 * woken) and the power of NVIDIA_NWML statistics (only while NVML is open anyway, e.g. with the GUI running)
 */

/*
 * Time the discrete GPU was awake in the last 10 minutes
 */
class MetricMeasuredDgpuAwake : public Metric
{
public:

    QString     id() const override       { return "measured-dgpu-awake"; }
    QString     group() const override    { return "Measured"; }
    QString     label() const override    { return "dGPU awake, 10 min"; }
    int         order() const override    { return 230; }
    QStringList dataTypes() const override { return { "POWER_STATISTICS" }; }
    QString     resetPart() const override { return "dgpu"; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const int  window  = statisticsWindow(snapshot,600);
        const auto samples = window >= 0 ? snapshot.number("POWER_STATISTICS",statisticsPath(window,"dgpu_samples")) : std::nullopt;

        if(!samples)
        {
            return std::nullopt;
        }

        const auto share = dgpuAwakeShare(snapshot,window);

        if(*samples <= 0 || !share)
        {
            return MetricValue { "collecting…", {}, "No samples yet, the daemon is collecting" };
        }

        return MetricValue { QString("%1 % of the time").arg(*share,0,'f',0), {},
                             *share < 1 ? QString("Powered down (runtime power management works)")
                                        : QString("Collected for %1 s").arg(statisticsSeconds(snapshot,*samples),0,'f',0) };
    }
};

/*
 * Power of the discrete GPU in the last minute and the most frequent reason of its clock limits (10 minutes)
 */
class MetricMeasuredDgpuPower : public Metric
{
public:

    QString     id() const override       { return "measured-dgpu-power"; }
    QString     group() const override    { return "Measured"; }
    QString     label() const override    { return "dGPU power, last minute"; }
    int         order() const override    { return 240; }
    QStringList dataTypes() const override { return { "NVIDIA_NWML" }; }
    QString     resetPart() const override { return "dgpu_power"; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const int  window  = gpuStatisticsWindow(snapshot,60);
        const auto samples = window >= 0 ? snapshot.number("NVIDIA_NWML",gpuStatisticsPath(window,"samples")) : std::nullopt;

        if(!samples)
        {
            return std::nullopt;
        }

        if(*samples <= 0)
        {
            return MetricValue { "not measured", {}, "Measured only while the GPU is awake and the application runs (NVML is "
                                                     "not opened for it, it would keep the GPU awake)" };
        }

        MetricValue value;

        value.text = "avg " + watts(snapshot.number("NVIDIA_NWML",gpuStatisticsPath(window,"power_avg")).value_or(0)) +
                     ", max " + watts(snapshot.number("NVIDIA_NWML",gpuStatisticsPath(window,"power_max")).value_or(0));

        /*
         * The most frequent limit of the clocks in 10 minutes
         */
        const int longWindow = gpuStatisticsWindow(snapshot,600);
        const int reasons    = longWindow >= 0 ? snapshot.count("NVIDIA_NWML",gpuStatisticsPath(longWindow,"reasons")) : 0;
        QString   name;
        double    share = 0;

        for(int i = 0; i < reasons; ++i)
        {
            const double value = snapshot.number("NVIDIA_NWML",gpuStatisticsPath(longWindow,QString("reasons[%1].share").arg(i))).value_or(0);

            if(value > share)
            {
                share = value;
                name  = snapshot.value("NVIDIA_NWML",gpuStatisticsPath(longWindow,QString("reasons[%1].name").arg(i))).toString();
            }
        }

        value.detail = share > 0 ? QString("Clocks limited by %1 for %2 % of the time").arg(name).arg(share,0,'f',0)
                                 : QString("Clocks not limited");

        return value;
    }
};

ADVISOR_METRIC(MetricMeasuredDgpuAwake)
ADVISOR_METRIC(MetricMeasuredDgpuPower)

}
