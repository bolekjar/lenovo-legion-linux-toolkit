// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>

#include <MessageRegistry.pb.h>
#include <PowerStatistics.pb.h>

#include <QHash>
#include <QString>

#include <chrono>
#include <algorithm>
#include <deque>
#include <optional>
#include <vector>

namespace LenovoLegionDaemon::Kit {

/*
 * Statistics of the power behaviour (UiDesign.md 9.3): a sample every second in memory (the last 10 minutes), the
 * windows of 10 s, 1 min and 10 min are computed on a request. Sources by the drivers, every one optional: RAPL energy
 * of the package (SysFsDriverIntelPowercapRapl), the package temperature and the thermal throttling counters
 * (SysFsDriverCPUThermal), the throttling reasons of the integrated GPU (SysFsDriverIGpuFrequency), the time the
 * discrete GPU is awake / suspended (SysFsDriverGPURuntimePM counters). NVML is not used: it would keep the discrete
 * GPU awake (runtime power management), its power is collected by the module NvidiaNvml while NVML is open anyway.
 */
class SysFsDataProviderPowerStatistics : public SysFsDataProvider
{
public:

    explicit SysFsDataProviderPowerStatistics(SysFsDriverManager* sysFsDriverManager);

    QByteArray serializeAndGetData() override;
    QByteArray deserializeAndSetData(const QByteArray& data) override;
    QByteArray settableData(const QByteArray& data,Origin origin) override;

    void init() override;
    void clean() override;

    static constexpr quint8 dataType = legion::messages::DataType::POWER_STATISTICS;

protected:

    void timerEvent(QTimerEvent* event) override;

private:

    /*
     * Temperature and throttling of the CPU in a sample
     */
    struct CoreSample {
        quint16               core   = 0;   // index of the id of the core in m_coreIds (not a string in every sample)
        quint32               events = 0;
        quint32               ms     = 0;
        std::optional<double> temperature;  // °C
    };

    struct Thermal {
        std::optional<double> temperature;  // °C
        quint32               events     = 0;   // package and cores
        quint32               packageEvents = 0;
        quint32               packageMs  = 0;
        quint32               coreMs     = 0;
        bool                  atLimit    = false;   // at the throttling temperature
        std::vector<CoreSample> cores;      // the cores online in the sample
    };

    /*
     * Sample of a second, a part is empty without its source or after a reset of the part
     */
    struct Sample {
        std::optional<double>      power;   // W
        std::optional<Thermal>     thermal;
        std::optional<QStringList> igpu;    // throttling reasons of the iGPU active in the sample
        std::optional<std::pair<quint32,quint32>> dgpu;   // ms of the discrete GPU awake, suspended
    };

    void   sample();
    void   setEnabled(bool enabled);
    void   reset();
    void   reset(const QString& part);

    std::optional<double> power();
    std::optional<Thermal> thermal();

    /*
     * TjMax - TCC offset (the offset 0 without the Intel TCC driver), nothing without TjMax
     */
    std::optional<double> throttleTemperature() const;
    std::optional<QStringList> igpuReasons() const;
    std::optional<std::pair<quint32,quint32>> dgpuTime();

    /*
     * Increase of a monotonic counter since the previous reading (0 for the first one)
     */
    quint64 delta(const std::filesystem::path& path);
    quint64 delta(const QString& key,std::optional<quint64> value);   // a counter read by a driver view

    legion::messages::PowerStatistics::Window window(uint32_t seconds) const;

private:

    static constexpr uint32_t DEFAULT_INTERVAL_MS = 1000;
    static constexpr uint32_t MIN_INTERVAL_MS     = 250;
    static constexpr uint32_t MAX_INTERVAL_MS     = 10000;
    static constexpr uint32_t HISTORY_MS          = 600000;   // 10 minutes kept

    /*
     * Samples of a time (the history, a window)
     */
    size_t samplesOf(uint32_t milliseconds) const { return std::max<size_t>(1,milliseconds / m_intervalMs); }

    void   setInterval(uint32_t intervalMs);

    uint32_t m_intervalMs = DEFAULT_INTERVAL_MS;

    bool                   m_enabled = true;
    int                    m_timerId = -1;
    std::deque<Sample>     m_samples;
    qint64                 m_since   = 0;

    std::optional<quint64> m_lastEnergy;
    std::chrono::steady_clock::time_point m_lastEnergyTime;
    QHash<QString,quint64> m_counters;          // last values of the throttling counters by the path

    /*
     * Ids of the cores ("<package>:<core_id>") of the samples: the cores change with CPUs switched on / off, a sample
     * keeps only the index; grows only with new cores
     */
    QStringList            m_coreIds;

    quint16 coreIndex(const QString& id);
};

}
