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
 * Highest power of the discrete GPU: the configurable TGP and the Dynamic Boost (power moved from the CPU)
 */
class MetricGpuPower : public Metric
{
public:

    QString     id() const override       { return "gpu-power"; }
    QString     group() const override    { return "GPU"; }
    QString     label() const override    { return "Highest power"; }
    int         order() const override    { return 110; }
    bool        headline() const override { return true; }
    QString     headlineText(const MetricValue& value) const override { return "GPU " + value.text; }
    QStringList dataTypes() const override { return { "GPU_POWER", "BATTERY", "POWER_PROFILE" }; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const auto tgp = limitInMode(snapshot,"GPU_POWER","gpu_configurable_tgp");

        if(!tgp)
        {
            return std::nullopt;
        }

        MetricValue value;
        const auto  boost = limitInMode(snapshot,"GPU_POWER","gpu_power_boost");

        value.text      = watts(*tgp + boost.value_or(0));
        value.limitedBy = powerSourceLimit(snapshot);

        if(boost && *boost > 0)
        {
            value.detail = "TGP " + watts(*tgp) + " + Dynamic Boost " + watts(*boost) + " (when the CPU does not need it)";
        }

        return value;
    }
};

/*
 * Temperature limit of the GPU of the mode
 */
class MetricGpuTemperatureLimit : public Metric
{
public:

    QString     id() const override       { return "gpu-temperature-limit"; }
    QString     group() const override    { return "GPU"; }
    QString     label() const override    { return "Temperature limit"; }
    int         order() const override    { return 120; }
    QStringList dataTypes() const override { return { "GPU_POWER", "POWER_PROFILE" }; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const auto limit = limitInMode(snapshot,"GPU_POWER","gpu_temperature_limit");

        if(!limit)
        {
            return std::nullopt;
        }

        return MetricValue { QString::number(*limit,'f',0).append(" °C"), {}, {} };
    }
};

ADVISOR_METRIC(MetricGpuPower)
ADVISOR_METRIC(MetricGpuTemperatureLimit)

}
