// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <DataProvider.h>
#include <KitException.h>

#include <MessageRegistry.pb.h>
#include <NvidiaNvml.pb.h>

#include <nvml.h>

#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <vector>
namespace LenovoLegionDaemon::Kit {

class DataProviderNvidiaNvml : public DataProvider
{

public:

    DEFINE_EXCEPTION(DataProviderNvidiaNvml)

    enum  : quint8 {
        ERROR_NVML_INIT_FAILED            = 1,
        ERROR_NVML_DEVICE_COUNT_FAILED    = 2
    };

public:

    DataProviderNvidiaNvml();
    virtual ~DataProviderNvidiaNvml() override;

    virtual QByteArray serializeAndGetData()                            override;
    virtual QByteArray serializeAndGetData(const QByteArray& request)   override;
    virtual QByteArray deserializeAndSetData(const QByteArray&)         override;

    QByteArray settableData(const QByteArray& data,Origin origin)       override;


    virtual void init() override;
    virtual void clean() override;

    /*
     * The GPU is released (iGPU only, Auto on the battery: DgpuPolicy): NVML is closed and not opened, the daemon removes
     * the dGPU from the system only when nothing holds it (/dev/nvidia0 of NVML too)
     */
    void setReleased(std::function<bool()> released) { m_released = std::move(released); }

    /*
     * The GPU is on the PCI bus (removed in iGPU only, Auto on the battery, by the firmware): without it the data are
     * those without a GPU (no name: the clients hide the NVIDIA parts, the same as a start without it), the static
     * data of the last open are kept for its return
     */
    void setPresent(std::function<bool()> present) { m_present = std::move(present); }

    /*
     * The GPU is powered down (runtime D3, SysFsDriverGPURuntimePM of the module): not queried, NVML would wake it
     */
    void setSuspended(std::function<bool()> suspended) { m_suspended = std::move(suspended); }

    /*
     * The GPU left the PCI bus: its next open is told as the first one (setOpened: the driver lost the clock offsets)
     */
    void gpuRemoved() { m_removedSinceOpen = m_hasGpu; }

    /*
     * Called when NVML was opened for the first time or the first time after the GPU left the PCI bus (the static data
     * known, a client reads the data again, the offsets are set again)
     */
    void setOpened(std::function<void()> opened) { m_opened = std::move(opened); }

    /*
     * NVML opened when the static data are not known yet and the GPU is not released (the dGPU back on the PCI bus,
     * nobody reads the data); true when they are known
     */
    bool probe();

protected:

    void timerEvent(QTimerEvent *event) override;

private:

    void cleanUp();

    /*
     * NVML is opened lazily by the first request and closed after idle time (idle client may prevent runtime D3 of the GPU),
     * returns false if NVML or the GPU is not available. Failed open is retried at most once per OPEN_RETRY.
     */
    bool open();
    void close();

    void settable(legion::messages::NvidiaNvml& nvml,Origin origin) const;

    /*
     * Data read from the running GPU (NVML queries wake up a suspended GPU)
     */
    void readDynamicData(legion::messages::NvidiaNvml& gpuData);

    /*
     * Video memory of the processes using the GPU (NVML open, the GPU awake)
     */
    void readProcessMemory(legion::messages::NvidiaNvml& gpuData);

    /*
     * GPU is in runtime D3 (or going to it), unknown status is not suspended
     */
    bool isSuspended() const;

    /*
     * Statistics of the power: a sample of the open NVML and the awake GPU, the windows of the samples
     */
    void sampleStatistics();
    void fillStatistics(legion::messages::NvidiaNvml& gpuData) const;

    /*
     * *************Static data*********************
     */
    quint32      m_maxGraphicsClock;
    quint32      m_maxSmClock;
    quint32      m_maxMemClock;
    quint32      m_shutdownTempThreshold;
    quint32      m_slowdownTempThreshold;
    quint32      m_powerLimitMax;
    quint32      m_powerLimitMin;
    quint32      m_pciGenerationMax;
    quint32      m_pciWidthMax;
    qint32       m_minGpuOffset;
    qint32       m_minMemOffset;
    qint32       m_maxGpuOffset;
    qint32       m_maxMemOffset;
    QString      m_GPUName;
    /*
     * *********************************************
     */


    nvmlDevice_t m_device;                          // not null while NVML is open
    bool         m_hasGpu;                          // static data were read (kept while NVML is closed)

    std::optional<int>      m_gpuOffset;            // last known clock offsets, reported while the GPU is suspended
    std::optional<int>      m_memOffset;
    std::optional<unsigned int> m_defaultPowerLimit;  // mW, static (the base TGP), reported while the GPU is suspended

    using clock_T = std::chrono::steady_clock;

    struct Sample {
        double             power   = 0;     // W
        unsigned long long reasons = 0;     // nvmlClocksEventReason* bits
    };

    static constexpr size_t STATISTICS_SAMPLES = 600;   // 10 minutes of samples every second

    std::deque<Sample>          m_samples;

    static constexpr size_t     HISTORY_SAMPLES = 1800;   // power history of the HW monitor: 30 minutes, every second
    std::deque<float>           m_powerHistory;
    bool                        m_statisticsEnabled = true;
    int                         m_statisticsTimerId = -1;

    std::function<bool()>       m_released;
    std::function<bool()>       m_present;
    std::function<bool()>       m_suspended;
    bool                        m_removedSinceOpen = false;   // gpuRemoved: the next open is told (setOpened)
    std::function<void()>       m_opened;

    int                         m_idleTimerId;
    clock_T::time_point         m_lastUse;          // last request which used NVML
    std::optional<clock_T::time_point> m_lastFailedOpen;
    bool                        m_openFailureLogged;

    static constexpr std::chrono::seconds IDLE_CLOSE{30};
    static constexpr std::chrono::seconds OPEN_RETRY{10};
    static constexpr std::chrono::seconds IDLE_CHECK{10};
public:

    static constexpr quint8  dataType = legion::messages::DataType::NVIDIA_NWML;
};


}
