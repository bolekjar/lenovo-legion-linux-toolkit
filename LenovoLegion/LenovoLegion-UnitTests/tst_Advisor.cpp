// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "MapSnapshot.h"

#include <Assessment.h>
#include <Metric.h>
#include <Rule.h>

#include <QtTest>

using namespace LenovoLegionGui::Advisor;

namespace {

constexpr int QUIET       = 1;
constexpr int BALANCED    = 2;
constexpr int PERFORMANCE = 3;
constexpr int CUSTOM      = 255;

constexpr int ADAPTER_DISCONNECTED  = 1;
constexpr int ADAPTER_CONNECTED     = 2;
constexpr int ADAPTER_LOW_WATTAGE   = 3;

QList<Finding> findings(const QString& rule,const Snapshot& snapshot)
{
    for(const auto& item : RuleRegistry::items())
    {
        if(item->id() == rule)
        {
            return item->evaluate(snapshot);
        }
    }

    qFatal("Rule %s is not registered",qPrintable(rule));
}

const Finding* find(const QList<Finding>& list,const QString& id)
{
    for(const Finding& finding : list)
    {
        if(finding.id == id)
        {
            return &finding;
        }
    }

    return nullptr;
}

std::optional<MetricValue> metric(const QString& id,const Snapshot& snapshot)
{
    for(const auto& item : MetricRegistry::items())
    {
        if(item->id() == id)
        {
            return item->evaluate(snapshot);
        }
    }

    qFatal("Metric %s is not registered",qPrintable(id));
}

/*
 * Notebook on the charger in a mode, with the long term limits of the modes of Legion Pro 7 16IAX10H
 */
MapSnapshot notebook(int mode,int adapter = ADAPTER_CONNECTED)
{
    MapSnapshot snapshot;

    snapshot.set("POWER_PROFILE","thermal_mode",mode)
            .set("BATTERY","power_adapter",adapter);

    const QList<std::pair<int,int>> ltp = { { QUIET, 55 }, { BALANCED, 90 }, { PERFORMANCE, 145 }, { 224, 160 } };

    for(const auto& [profile,value] : ltp)
    {
        snapshot.set("CPU_POWER",QString("cpu_ltp_limit.mode_descriptor_map[%1].default_value").arg(profile),value);
    }

    return snapshot;
}

int severity(const Finding* finding)
{
    return finding != nullptr ? static_cast<int>(finding->severity) : -1;
}

}

class AdvisorTest : public QObject
{
    Q_OBJECT

private slots:

    /*
     * Order of the CPU power limits: only in the Custom mode, the fix sets the shorter limit to the longer one
     */
    void cpuLimitsOrder()
    {
        MapSnapshot custom = notebook(CUSTOM);
        custom.set("CPU_POWER","cpu_ltp_limit.current_value",90).set("CPU_POWER","cpu_stp_limit.current_value",50);

        const auto list    = findings("cpu-limits-order",custom);
        const auto finding = find(list,"cpu-limits-order:cpu_stp_limit");

        QVERIFY(finding != nullptr);
        QCOMPARE(severity(finding),static_cast<int>(Severity::Conflict));
        QCOMPARE(finding->fix.changes.size(),1);
        QCOMPARE(finding->fix.changes.first().path,QString("cpu_stp_limit.current_value"));
        QCOMPARE(finding->fix.changes.first().value.toDouble(),90.0);

        MapSnapshot balanced = notebook(BALANCED);
        balanced.set("CPU_POWER","cpu_ltp_limit.current_value",90).set("CPU_POWER","cpu_stp_limit.current_value",50);

        QVERIFY(findings("cpu-limits-order",balanced).isEmpty());
    }

    /*
     * A profile chosen by the user and not applied yet counts as the mode
     */
    void pendingPowerMode()
    {
        MapSnapshot snapshot = notebook(BALANCED);
        snapshot.change("POWER_PROFILE","current_value",CUSTOM)
                .set("CPU_POWER","cpu_ltp_limit.current_value",90).set("CPU_POWER","cpu_stp_limit.current_value",50);

        QCOMPARE(findings("cpu-limits-order",snapshot).size(),1);
    }

    /*
     * Turbo off: a warning in a high power mode, a note otherwise
     */
    void cpuFrequencyCapped()
    {
        MapSnapshot performance = notebook(PERFORMANCE);
        performance.set("CPU_PSTATE","no_turbo",true).set("CPU_PSTATE","max_perf_pct",80);

        const auto list = findings("cpu-frequency-capped",performance);

        QCOMPARE(severity(find(list,"cpu-frequency-capped:no_turbo")),static_cast<int>(Severity::Warning));
        QCOMPARE(severity(find(list,"cpu-frequency-capped:max_perf_pct")),static_cast<int>(Severity::Warning));

        MapSnapshot quiet = notebook(QUIET);
        quiet.set("CPU_PSTATE","no_turbo",true);

        QCOMPARE(severity(find(findings("cpu-frequency-capped",quiet),"cpu-frequency-capped:no_turbo")),static_cast<int>(Severity::Info));

        MapSnapshot amd = notebook(PERFORMANCE);
        amd.set("CPU_AMD_PSTATE","boost",false);

        QVERIFY(find(findings("cpu-frequency-capped",amd),"cpu-frequency-capped:boost") != nullptr);
    }

    void lowWattageAdapter()
    {
        QCOMPARE(findings("low-wattage-adapter",notebook(PERFORMANCE,ADAPTER_LOW_WATTAGE)).size(),1);
        QVERIFY(findings("low-wattage-adapter",notebook(BALANCED,ADAPTER_LOW_WATTAGE)).isEmpty());
        QVERIFY(findings("low-wattage-adapter",notebook(PERFORMANCE,ADAPTER_CONNECTED)).isEmpty());
    }

    /*
     * Battery waste on the battery only; the fix of the uncore minimum is in the shown units (MHz)
     */
    void batteryWaste()
    {
        MapSnapshot battery = notebook(BALANCED,ADAPTER_DISCONNECTED);
        battery.set("PCIE_ASPM","policy","performance")
               .set("GPU_RUNTIME_PM","auto_suspend",false)
               .set("OTHER_GPU_SWITCH","current",3)
               .set("CPU_UNCORE","min_freq",2000000).set("CPU_UNCORE","min_limit",800000);

        const auto list = findings("battery-waste",battery);

        QVERIFY(find(list,"battery-waste:aspm") != nullptr);
        QVERIFY(find(list,"battery-waste:gpu-runtime-pm") != nullptr);
        QVERIFY(find(list,"battery-waste:dgpu-only") != nullptr);
        QVERIFY(find(list,"battery-waste:dgpu-only")->fix.empty());

        const auto uncore = find(list,"battery-waste:uncore-min");

        QVERIFY(uncore != nullptr);
        QCOMPARE(uncore->fix.changes.first().value.toDouble(),800.0);

        // iGPU only / Auto: kept on by the daemon, no finding
        MapSnapshot keptOn = battery;
        keptOn.set("GPU_RUNTIME_PM","kept_on",true);

        QVERIFY(find(findings("battery-waste",keptOn),"battery-waste:gpu-runtime-pm") == nullptr);

        MapSnapshot charger = battery;
        charger.set("BATTERY","power_adapter",ADAPTER_CONNECTED);

        QVERIFY(findings("battery-waste",charger).isEmpty());
    }

    void energyPreference()
    {
        MapSnapshot performance = notebook(PERFORMANCE);
        performance.set("CPU_PSTATE","energy_performance_preference","power");

        const auto saving = find(findings("epp",performance),"epp:cpu_pstate");

        QVERIFY(saving != nullptr);
        QCOMPARE(saving->fix.changes.first().value.toString(),QString("balance_performance"));

        MapSnapshot battery = notebook(BALANCED,ADAPTER_DISCONNECTED);
        battery.set("CPU_AMD_PSTATE","energy_performance_preference","performance");

        QVERIFY(find(findings("epp",battery),"epp:cpu_amd_pstate") != nullptr);

        MapSnapshot balanced = notebook(BALANCED);
        balanced.set("CPU_PSTATE","energy_performance_preference","balance_performance");

        QVERIFY(findings("epp",balanced).isEmpty());
    }

    /*
     * Fan curve: points below the minimum of the firmware, the upper part lowered with high limits, full speed
     */
    void fanCurve()
    {
        MapSnapshot custom = notebook(CUSTOM);
        custom.set("CPU_POWER","cpu_ltp_limit.current_value",150)
              .setList("FAN_CURVE","min_value",{ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 });

        const QList<int> low = { 1, 2, 3, 4, 5, 5, 5, 6, 7, 8 };

        for(int i = 0; i < low.size(); ++i)
        {
            custom.set("FAN_CURVE",QString("current_value.point%1").arg(i + 1),low.at(i));
        }

        const auto list = findings("fan-curve",custom);

        QCOMPARE(severity(find(list,"fan-curve:below-minimum")),static_cast<int>(Severity::Conflict));
        QCOMPARE(severity(find(list,"fan-curve:low-for-limits")),static_cast<int>(Severity::Warning));
        QCOMPARE(find(list,"fan-curve:low-for-limits")->fix.changes.size(),5);

        MapSnapshot balanced = custom;
        balanced.set("POWER_PROFILE","thermal_mode",BALANCED);

        QVERIFY(findings("fan-curve",balanced).isEmpty());

        MapSnapshot fullSpeed = custom;
        fullSpeed.set("FAN_OPTION","full_speed.current_value",true);

        const auto full = findings("fan-curve",fullSpeed);

        QCOMPARE(full.size(),1);
        QVERIFY(find(full,"fan-curve:full-speed") != nullptr);
    }

    void conservationMode()
    {
        MapSnapshot snapshot = notebook(BALANCED);
        snapshot.set("OTHER","conservation_mode.current",true);

        QCOMPARE(findings("conservation-mode",snapshot).size(),1);

        snapshot.set("OTHER","conservation_mode.current",false);

        QVERIFY(findings("conservation-mode",snapshot).isEmpty());
    }

    /*
     * Check of the GPU configuration: a finding for every check which is not OK, its severity by the state
     */
    void gpuConfig()
    {
        MapSnapshot snapshot = notebook(BALANCED);

        snapshot.set("GPU_CONFIG","checks[0].id","managers").set("GPU_CONFIG","checks[0].state",0)
                .set("GPU_CONFIG","checks[1].id","vulkan-icd").set("GPU_CONFIG","checks[1].state",2).set("GPU_CONFIG","checks[1].title","Vulkan on the NVIDIA GPU is off")
                .set("GPU_CONFIG","checks[2].id","runtime-pm").set("GPU_CONFIG","checks[2].state",1);

        const auto found = findings("gpu-config",snapshot);

        QCOMPARE(found.size(),2);
        QCOMPARE(found[0].title,QString("Vulkan on the NVIDIA GPU is off"));
        QVERIFY(found[0].severity == Severity::Conflict);
        QVERIFY(found[1].severity == Severity::Warning);
    }

    /*
     * Sustained power: the lower short term limit and the power source limit it
     */
    void sustainedPower()
    {
        MapSnapshot snapshot = notebook(CUSTOM,ADAPTER_DISCONNECTED);
        snapshot.set("CPU_POWER","cpu_ltp_limit.current_value",90).set("CPU_POWER","cpu_stp_limit.current_value",60);

        const auto value = metric("cpu-sustained-power",snapshot);

        QVERIFY(value.has_value());
        QCOMPARE(value->text,QString("60 W"));
        QVERIFY(value->limitedBy.contains("Short Term"));
        QVERIFY(value->limitedBy.contains("battery"));
    }

    /*
     * Highest frequency: the Max of the online threads, turbo off caps it to the base frequency
     */
    void maxFrequency()
    {
        MapSnapshot snapshot = notebook(PERFORMANCE);
        snapshot.set("CPU_FREQUENCY","cpus[0].scaling_max_freq",5400000).set("CPU_FREQUENCY","cpus[0].max_freq",5400000)
                .set("CPU_FREQUENCY","cpus[0].base_freq",2700000).set("CPU_FREQUENCY","cpus[0].online",true)
                .set("CPU_FREQUENCY","cpus[1].scaling_max_freq",5700000).set("CPU_FREQUENCY","cpus[1].max_freq",5700000)
                .set("CPU_FREQUENCY","cpus[1].online",false);

        QCOMPARE(metric("cpu-max-frequency",snapshot)->text,QString("5.4 GHz"));

        snapshot.set("CPU_PSTATE","no_turbo",true);

        const auto capped = metric("cpu-max-frequency",snapshot);

        QCOMPARE(capped->text,QString("2.7 GHz"));
        QVERIFY(capped->limitedBy.contains("turbo"));
    }

    /*
     * Measured by the daemon: thermal throttling below the sustained limit (10 minutes, at least 2 minutes collected),
     * the iGPU at PL1
     */
    void measuredThrottling()
    {
        MapSnapshot snapshot = notebook(CUSTOM);
        snapshot.set("CPU_POWER","cpu_ltp_limit.current_value",120)
                .set("POWER_STATISTICS","windows[0].seconds",10)
                .set("POWER_STATISTICS","windows[1].seconds",60)
                .set("POWER_STATISTICS","windows[2].seconds",600)
                .set("POWER_STATISTICS","windows[2].samples",600)
                .set("POWER_STATISTICS","windows[2].cpu_thermal_samples",600)
                .set("POWER_STATISTICS","windows[2].igpu_samples",600)
                .set("POWER_STATISTICS","windows[2].cpu_power_avg",80.0)
                .set("POWER_STATISTICS","windows[2].package_throttled_ms",120000)      // 20 %
                .set("POWER_STATISTICS","windows[2].core_throttled_ms",60000)
                .set("POWER_STATISTICS","windows[2].igpu_reasons[0].name","pl1")
                .set("POWER_STATISTICS","windows[2].igpu_reasons[0].share",35.0);

        const auto list    = findings("measured",snapshot);
        const auto thermal = find(list,"measured:cpu-thermal");

        QCOMPARE(severity(thermal),static_cast<int>(Severity::Warning));
        QCOMPARE(thermal->target,QString("fan-curve"));
        QVERIFY(find(list,"measured:igpu-pl1") != nullptr);

        QCOMPARE(metric("measured-cpu-throttling",snapshot)->text,QString("20 % at the limit"));

        // The kernel counts the events only (the time stays 0): the seconds with an event
        snapshot.set("POWER_STATISTICS","windows[2].package_throttled_ms",0)
                .set("POWER_STATISTICS","windows[2].core_throttled_ms",0)
                .set("POWER_STATISTICS","windows[2].cpu_throttled_samples",150);      // 25 %

        QCOMPARE(metric("measured-cpu-throttling",snapshot)->text,QString("25 % at the limit"));

        // Short throttles are informative, the cores in the details table (the most throttled first)
        snapshot.set("POWER_STATISTICS","windows[2].core_throttle_events",105)
                .set("POWER_STATISTICS","windows[2].package_throttle_events",81)
                .set("POWER_STATISTICS","windows[2].cores[0].name","Core 0").set("POWER_STATISTICS","windows[2].cores[0].events",0)
                .set("POWER_STATISTICS","windows[2].cores[1].name","Core 28").set("POWER_STATISTICS","windows[2].cores[1].events",105)
                .set("POWER_STATISTICS","windows[2].cores[1].temp_max",104.0);

        const auto withCores = metric("measured-cpu-throttling",snapshot);

        QVERIFY(withCores->detail.contains("81× the whole CPU"));
        QVERIFY(withCores->detail.contains("105× single cores"));
        QCOMPARE(withCores->rows.size(),2);
        QCOMPARE(withCores->rows.first().first(),QString("Core 28"));
        QCOMPARE(withCores->columns.size(),withCores->rows.first().size());
        QVERIFY(find(findings("measured",snapshot),"measured:cpu-thermal") != nullptr);

        // A TCC offset is the reason: the finding names it and offers the offset 0
        MapSnapshot tcc = snapshot;
        tcc.set("CPU_TCC","offset",55).set("CPU_TCC","tjmax",105);

        const auto byTcc = find(findings("measured",tcc),"measured:cpu-thermal");

        QVERIFY(byTcc != nullptr);
        QVERIFY(byTcc->text.contains("50 °C"));
        QCOMPARE(byTcc->fix.changes.first().path,QString("offset"));

        // The power at the limit: the limit, not the cooling, sets the performance
        snapshot.set("POWER_STATISTICS","windows[2].cpu_power_avg",115.0);
        QVERIFY(find(findings("measured",snapshot),"measured:cpu-thermal") == nullptr);

        // The sample interval of the daemon: 240 samples of 0.5 s are 2 minutes, 200 are not enough
        MapSnapshot halfSecond = snapshot;
        halfSecond.set("POWER_STATISTICS","sample_interval_ms",500).set("POWER_STATISTICS","windows[2].cpu_power_avg",80.0)
                  .set("POWER_STATISTICS","windows[2].cpu_thermal_samples",240)
                  .set("POWER_STATISTICS","windows[2].cpu_throttled_samples",60);

        QVERIFY(find(findings("measured",halfSecond),"measured:cpu-thermal") != nullptr);

        halfSecond.set("POWER_STATISTICS","windows[2].cpu_thermal_samples",200);
        QVERIFY(find(findings("measured",halfSecond),"measured:cpu-thermal") == nullptr);

        // Collected shortly: no judgement yet
        snapshot.set("POWER_STATISTICS","windows[2].cpu_power_avg",80.0)
                .set("POWER_STATISTICS","windows[2].cpu_thermal_samples",60).set("POWER_STATISTICS","windows[2].igpu_samples",60);
        QVERIFY(findings("measured",snapshot).isEmpty());

        // Reset of a part: the metric stays with "collecting"
        snapshot.set("POWER_STATISTICS","windows[2].cpu_thermal_samples",0);
        QVERIFY(metric("measured-cpu-throttling",snapshot)->text.startsWith("collecting"));
        QVERIFY(!metric("measured-cpu-throttling",MapSnapshot()).has_value());
    }

    /*
     * Discrete GPU: awake on the battery (runtime PM counters), at its power cap (NVML statistics)
     */
    void measuredGpu()
    {
        MapSnapshot battery = notebook(BALANCED,ADAPTER_DISCONNECTED);
        battery.set("POWER_STATISTICS","windows[0].seconds",600)
               .set("POWER_STATISTICS","windows[0].dgpu_samples",600)
               .set("POWER_STATISTICS","windows[0].dgpu_active_ms",480000)
               .set("POWER_STATISTICS","windows[0].dgpu_suspended_ms",120000);      // 80 % awake

        QVERIFY(find(findings("measured-gpu",battery),"measured-gpu:awake-on-battery") != nullptr);
        QCOMPARE(metric("measured-dgpu-awake",battery)->text,QString("80 % of the time"));

        // iGPU only / Auto: kept on by the daemon, no finding
        MapSnapshot keptOn = battery;
        keptOn.set("GPU_RUNTIME_PM","kept_on",true);

        QVERIFY(find(findings("battery-waste",keptOn),"battery-waste:gpu-runtime-pm") == nullptr);

        MapSnapshot charger = battery;
        charger.set("BATTERY","power_adapter",ADAPTER_CONNECTED);

        QVERIFY(findings("measured-gpu",charger).isEmpty());

        MapSnapshot gaming = notebook(PERFORMANCE);
        gaming.set("NVIDIA_NWML","statistics.windows[0].seconds",60)
              .set("NVIDIA_NWML","statistics.windows[0].samples",60)
              .set("NVIDIA_NWML","statistics.windows[0].power_avg",120.0)
              .set("NVIDIA_NWML","statistics.windows[0].power_max",140.0)
              .set("NVIDIA_NWML","statistics.windows[1].seconds",600)
              .set("NVIDIA_NWML","statistics.windows[1].samples",600)
              .set("NVIDIA_NWML","statistics.windows[1].reasons[0].name","sw_power_cap")
              .set("NVIDIA_NWML","statistics.windows[1].reasons[0].share",70.0);

        QVERIFY(find(findings("measured-gpu",gaming),"measured-gpu:power-cap") != nullptr);

        const auto power = metric("measured-dgpu-power",gaming);

        QCOMPARE(power->text,QString("avg 120 W, max 140 W"));
        QVERIFY(power->detail.contains("sw_power_cap"));

        // Not measured (NVML closed): the metric says it
        gaming.set("NVIDIA_NWML","statistics.windows[0].samples",0);
        QCOMPARE(metric("measured-dgpu-power",gaming)->text,QString("not measured"));
    }

    /*
     * Nothing available (another notebook, no Lenovo driver, no GPU, the daemon not answering): no rule finds
     * anything and no metric is shown
     */
    void nothingAvailable()
    {
        const MapSnapshot empty;

        for(const auto& rule : RuleRegistry::items())
        {
            QVERIFY2(rule->evaluate(empty).isEmpty(),qPrintable(rule->id()));
        }

        for(const auto& metric : MetricRegistry::items())
        {
            QVERIFY2(!metric->evaluate(empty).has_value(),qPrintable(metric->id()));
        }
    }

    /*
     * AMD: the temperature without the throttling counters, no iGPU and no dGPU statistics
     */
    void amdWithoutCounters()
    {
        MapSnapshot amd = notebook(BALANCED);
        amd.set("POWER_STATISTICS","windows[0].seconds",600)
           .set("POWER_STATISTICS","windows[0].samples",600)
           .set("POWER_STATISTICS","windows[0].cpu_thermal_samples",600)
           .set("POWER_STATISTICS","windows[0].cpu_temp_max",95.0);

        const auto throttling = metric("measured-cpu-throttling",amd);

        QCOMPARE(throttling->text,QString("not reported"));
        QVERIFY(throttling->detail.contains("95 °C"));
        QVERIFY(!metric("measured-igpu-throttling",amd).has_value());
        QVERIFY(!metric("measured-dgpu-awake",amd).has_value());
        QVERIFY(!metric("measured-dgpu-power",amd).has_value());
        QVERIFY(findings("measured",amd).isEmpty());
    }

    /*
     * Levels by the defaults of the modes of the firmware
     */
    void assessment()
    {
        MapSnapshot snapshot = notebook(CUSTOM);
        snapshot.set("CPU_POWER","cpu_ltp_limit.current_value",145);

        auto result = assess(snapshot);

        QVERIFY(result.has_value());
        QCOMPARE(result->cpuLevel,QString("Performance"));
        QVERIFY(result->gpuLevel.isEmpty());

        snapshot.set("CPU_POWER","cpu_ltp_limit.current_value",200);
        QCOMPARE(assess(snapshot)->cpuLevel,QString("above Extreme"));

        snapshot.set("CPU_POWER","cpu_ltp_limit.current_value",40);
        QCOMPARE(assess(snapshot)->cpuLevel,QString("below Quiet"));

        QVERIFY(!assess(MapSnapshot()).has_value());
    }
};

QTEST_GUILESS_MAIN(AdvisorTest)

#include "tst_Advisor.moc"
