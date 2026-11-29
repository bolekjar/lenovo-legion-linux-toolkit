// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "../Metric.h"
#include "Common.h"

namespace LenovoLegionGui::Advisor::Metrics {

/*
 * Highest frequency the CPU may reach: the Max frequency of the online threads, capped by the scaling driver (Intel
 * turbo off or MAX performance below 100 %, AMD boost off)
 */
class MetricCpuMaxFrequency : public Metric
{
public:

    QString     id() const override       { return "cpu-max-frequency"; }
    QString     group() const override    { return "CPU"; }
    QString     label() const override    { return "Highest frequency"; }
    int         order() const override    { return 30; }
    bool        headline() const override { return true; }
    QString     headlineText(const MetricValue& value) const override { return "up to " + value.text; }
    QStringList dataTypes() const override { return { "CPU_FREQUENCY", "CPU_PSTATE", "CPU_AMD_PSTATE" }; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const int cpus = snapshot.count("CPU_FREQUENCY","cpus");

        double maxScaling  = 0;     // kHz
        double maxHardware = 0;
        double maxBase     = 0;

        for(int cpu = 0; cpu < cpus; ++cpu)
        {
            const QString prefix = QString("cpus[%1].").arg(cpu);

            if(snapshot.present("CPU_FREQUENCY",prefix + "online") && !snapshot.value("CPU_FREQUENCY",prefix + "online").toBool())
            {
                continue;
            }

            maxScaling  = std::max(maxScaling,snapshot.number("CPU_FREQUENCY",prefix + "scaling_max_freq").value_or(0));
            maxHardware = std::max(maxHardware,snapshot.number("CPU_FREQUENCY",prefix + "max_freq").value_or(0));
            maxBase     = std::max(maxBase,snapshot.number("CPU_FREQUENCY",prefix + "base_freq").value_or(0));
        }

        if(maxScaling <= 0)
        {
            return std::nullopt;
        }

        MetricValue value;
        double      effective = maxScaling;
        QStringList limits;

        if(maxHardware > 0 && maxScaling < maxHardware)
        {
            limits.append("the Max frequency of the threads (CPU Freq Control)");
        }

        const bool turboOff = (snapshot.present("CPU_PSTATE","no_turbo") && snapshot.value("CPU_PSTATE","no_turbo").toBool()) ||
                              (snapshot.present("CPU_AMD_PSTATE","boost") && !snapshot.value("CPU_AMD_PSTATE","boost").toBool());

        if(turboOff && maxBase > 0 && maxBase < effective)
        {
            effective = maxBase;
            limits.append("the turbo / boost switched off");
        }

        if(const auto maxPerf = snapshot.number("CPU_PSTATE","max_perf_pct"); maxPerf && *maxPerf < 100 && maxHardware > 0 &&
           maxHardware * *maxPerf / 100.0 < effective)
        {
            effective = maxHardware * *maxPerf / 100.0;
            limits.append(QString("the MAX Performance limit (%1 %)").arg(*maxPerf));
        }

        value.text      = gigahertz(effective);
        value.limitedBy = limits.join(", ");

        if(maxHardware > 0 && effective < maxHardware)
        {
            value.detail = "The hardware can reach " + gigahertz(maxHardware);
        }

        return value;
    }
};

/*
 * Threads the system may use: online threads of all, SMT
 */
class MetricCpuThreads : public Metric
{
public:

    QString     id() const override       { return "cpu-threads"; }
    QString     group() const override    { return "CPU"; }
    QString     label() const override    { return "Threads"; }
    int         order() const override    { return 50; }
    QStringList dataTypes() const override { return { "CPU_OPTIONS", "CPU_SMT" }; }

    std::optional<MetricValue> evaluate(const Snapshot& snapshot) const override
    {
        const int cpus = snapshot.count("CPU_OPTIONS","cpus");

        if(cpus <= 0)
        {
            return std::nullopt;
        }

        int online = 0;

        for(int cpu = 0; cpu < cpus; ++cpu)
        {
            const QString path = QString("cpus[%1].cpu_online").arg(cpu);

            /*
             * CPU 0 has no online switch (always online)
             */
            if(!snapshot.present("CPU_OPTIONS",path) || snapshot.value("CPU_OPTIONS",path).toBool())
            {
                ++online;
            }
        }

        MetricValue value;

        value.text = online == cpus ? QString("all %1").arg(cpus) : QString("%1 of %2").arg(online).arg(cpus);

        if(online < cpus)
        {
            value.limitedBy = QString("%1 disabled threads (CPU Control)").arg(cpus - online);
        }

        if(snapshot.present("CPU_SMT","active") && !snapshot.value("CPU_SMT","active").toBool())
        {
            value.detail = "SMT (Hyper-Threading) is off";
        }

        return value;
    }
};

ADVISOR_METRIC(MetricCpuMaxFrequency)
ADVISOR_METRIC(MetricCpuThreads)

}
