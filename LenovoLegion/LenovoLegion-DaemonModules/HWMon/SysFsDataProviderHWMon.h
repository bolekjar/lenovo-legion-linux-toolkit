// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <SysFsDataProvider.h>

#include <MessageRegistry.pb.h>
#include <HWMonitoring.pb.h>

#include <QTimerEvent>

#include <chrono>
#include <deque>
#include <optional>
#include <vector>

namespace LenovoLegionDaemon::Kit {

/*
 * Hardware monitoring: temperatures and fans of the Legion driver, RAPL energy, CPU frequencies and the temperatures of
 * the cores (coretemp, Intel) of the threads (read on every GET).
 *
 * History of the charts of the HW monitor: while history_enabled (the switch "Collect power statistics" of the GUI) a
 * sample every second in memory (history_minutes: 10 or 30): the CPU power from the RAPL energy, the average frequency
 * of the online threads (all, P-cores, E-cores on a hybrid CPU), the load of the integrated GPU, the temperatures and
 * the fan speeds (the power of the NVIDIA GPU is kept by the module NvidiaNvml). Sent only for a
 * request with history (HardwareMonitorRequest), the GUI fills its charts with it when the page opens.
 */
class SysFsDataProviderHWMon : public SysFsDataProvider
{
public:

    SysFsDataProviderHWMon(SysFsDriverManager* sysFsDriverManager);

    virtual QByteArray serializeAndGetData()                         override;
    virtual QByteArray serializeAndGetData(const QByteArray& request) override;
    virtual QByteArray deserializeAndSetData(const QByteArray&)      override;
    QByteArray settableData(const QByteArray& data,Origin origin)    override;

    void init()  override;
    void clean() override;

public:

    static constexpr quint8  dataType = legion::messages::DataType::HW_MONITORING;

    static constexpr int      HISTORY_INTERVAL_MS     = 1000;
    static constexpr uint32_t DEFAULT_HISTORY_MINUTES = 10;

protected:

    void timerEvent(QTimerEvent* event) override;

private:

    struct Sample
    {
        float              cpuPower = qQNaN();
        float              freq     = qQNaN();
        float              freqP    = qQNaN();
        float              freqE    = qQNaN();
        float              igpuLoad = qQNaN();      // %
        std::vector<float> temps;
        std::vector<float> fans;
    };

    /*
     * coreTemperatures: also the temperature of the core of every thread (the GET; the history does not keep them)
     */
    legion::messages::HardwareMonitor read(bool coreTemperatures);

    void sample();
    void setHistory(bool enabled,uint32_t minutes);

    /*
     * Average of the current frequencies of the online threads of the list (MHz), NaN without them
     */
    static float average(const legion::messages::HardwareMonitor& data,const std::vector<int>& cpus);

    /*
     * Threads of a core type on a hybrid CPU (/sys/devices/cpu_core/cpus, cpu_atom/cpus), empty otherwise
     */
    template<class Driver>
    std::vector<int> cpusOf() const;

    void history(legion::messages::HardwareMonitor& data) const;

private:
    bool                   m_historyEnabled = true;
    uint32_t               m_historyMinutes = DEFAULT_HISTORY_MINUTES;
    int                    m_timerId = -1;
    std::deque<Sample>     m_samples;

    std::optional<quint64> m_lastEnergy;
    std::chrono::steady_clock::time_point m_lastEnergyTime;

    std::optional<quint64> m_lastIdle;          // Intel iGPU: RC6 time of the previous sample, ms
    std::chrono::steady_clock::time_point m_lastIdleTime;

    /*
     * Load of the integrated GPU (%): amdgpu gpu_busy_percent, Intel the time out of RC6 per time; NaN without an iGPU
     */
    float igpuLoad();
};

}
