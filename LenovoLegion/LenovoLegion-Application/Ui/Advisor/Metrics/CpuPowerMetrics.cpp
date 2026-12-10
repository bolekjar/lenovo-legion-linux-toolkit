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
 * Sustained power of the CPU: the long term limit (Intel PL1, AMD SPL) of the mode the notebook runs. The value of the
 * daemon is the one of the current mode (the firmware gives the values of the active mode).
 */
class MetricCpuSustainedPower : public Metric
{
public:

    QString     id() const override       { return "cpu-sustained-power"; }
    QString     group() const override    { return "CPU"; }
    QString     label() const override    { return "Sustained power"; }
    int         order() const override    { return 10; }
    bool        headline() const override { return true; }
    QString     headlineText(const MetricValue& value) const override { return "CPU " + value.text + " sustained"; }
    QStringList dataTypes() const override { return { "CPU_POWER", "BATTERY", "POWER_PROFILE" }; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const auto longTerm = limitInMode(snapshot,"CPU_POWER","cpu_ltp_limit");

        if(!longTerm)
        {
            return std::nullopt;
        }

        MetricValue value;
        double      effective = *longTerm;
        QStringList limits;

        if(const auto shortTerm = limitInMode(snapshot,"CPU_POWER","cpu_stp_limit"); shortTerm && *shortTerm < effective)
        {
            effective = *shortTerm;
            limits.append("the Short Term power limit");
        }

        if(const QString source = powerSourceLimit(snapshot); !source.isEmpty())
        {
            limits.append(source);
        }

        value.text      = watts(effective);
        value.limitedBy = limits.join(", ");

        if(const auto crossLoading = limitInMode(snapshot,"CPU_POWER","cpu_clp_limit"); crossLoading && *crossLoading < effective)
        {
            value.detail = "While the GPU is loaded as well: " + watts(*crossLoading) + " (Cross Loading limit)";
        }

        return value;
    }
};

/*
 * Short term power of the CPU (Intel PL2, AMD slow PPT): the power of bursts (seconds to a minute)
 */
class MetricCpuShortTermPower : public Metric
{
public:

    QString     id() const override       { return "cpu-short-term-power"; }
    QString     group() const override    { return "CPU"; }
    QString     label() const override    { return "Short term power"; }
    int         order() const override    { return 20; }
    QStringList dataTypes() const override { return { "CPU_POWER", "BATTERY", "POWER_PROFILE" }; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const auto shortTerm = limitInMode(snapshot,"CPU_POWER","cpu_stp_limit");

        if(!shortTerm)
        {
            return std::nullopt;
        }

        MetricValue value;
        double      effective = *shortTerm;
        QStringList limits;

        if(const auto peak = limitInMode(snapshot,"CPU_POWER","cpu_pp_limit"); peak && *peak < effective)
        {
            effective = *peak;
            limits.append("the Peak power limit");
        }

        if(const QString source = powerSourceLimit(snapshot); !source.isEmpty())
        {
            limits.append(source);
        }

        value.text      = watts(effective);
        value.limitedBy = limits.join(", ");

        return value;
    }
};

/*
 * Temperature at which the CPU throttles: the temperature limit of the mode and the TCC offset (TjMax - offset)
 */
class MetricCpuThrottleTemperature : public Metric
{
public:

    QString     id() const override       { return "cpu-throttle-temperature"; }
    QString     group() const override    { return "CPU"; }
    QString     label() const override    { return "Throttling temperature"; }
    int         order() const override    { return 40; }
    QStringList dataTypes() const override { return { "CPU_POWER", "CPU_TCC", "POWER_PROFILE" }; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const auto limit  = limitInMode(snapshot,"CPU_POWER","cpu_tmp_limit");
        const auto tjmax  = snapshot.number("CPU_TCC","tjmax");
        const auto offset = snapshot.number("CPU_TCC","offset");

        std::optional<double> tcc;

        if(tjmax && offset)
        {
            tcc = *tjmax - *offset;
        }

        if(!limit && !tcc)
        {
            return std::nullopt;
        }

        MetricValue value;
        double      effective = limit ? *limit : *tcc;

        if(tcc && *offset > 0 && (!limit || *tcc < *limit))
        {
            effective       = *tcc;
            value.limitedBy = QString("the TCC offset (TjMax %1 °C - %2 °C)").arg(*tjmax).arg(*offset);
        }

        value.text = QString::number(effective,'f',0).append(" °C");

        return value;
    }
};

ADVISOR_METRIC(MetricCpuSustainedPower)
ADVISOR_METRIC(MetricCpuShortTermPower)
ADVISOR_METRIC(MetricCpuThrottleTemperature)

}
