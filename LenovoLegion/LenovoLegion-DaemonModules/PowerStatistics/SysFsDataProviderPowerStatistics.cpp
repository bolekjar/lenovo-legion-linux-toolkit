// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerStatistics.h"

#include <Drivers/SysFsDriverCPUThermal.h>
#include <Drivers/SysFsDriverIGpuFrequency.h>
#include <Drivers/SysFsDriverIntelPowercapRapl.h>

#include <KitLog.h>

#include <QDateTime>

#include <algorithm>

namespace LenovoLegionDaemon::Kit {

namespace {

constexpr std::chrono::milliseconds SAMPLE_INTERVAL(1000);

std::optional<quint64> number(const std::optional<QString>& text)
{
    bool          ok    = false;
    const quint64 value = text.value_or(QString()).toULongLong(&ok);

    return ok ? std::optional<quint64>(value) : std::nullopt;
}

}

SysFsDataProviderPowerStatistics::SysFsDataProviderPowerStatistics(SysFsDriverManager* sysFsDriverManager) :
    SysFsDataProvider(sysFsDriverManager,dataType)
{}

std::optional<double> SysFsDataProviderPowerStatistics::power()
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverIntelPowercapRapl::DRIVER_NAME))
    {
        return std::nullopt;
    }

    const SysFsDriverIntelPowercapRapl::IntelPowercapRapl rapl(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIntelPowercapRapl::DRIVER_NAME));

    const auto energy = rapl.m_powercapCPUEnergy.empty() ? std::nullopt : number(getOptionalData(rapl.m_powercapCPUEnergy));
    const auto now    = std::chrono::steady_clock::now();

    if(!energy)
    {
        return std::nullopt;
    }

    std::optional<double> result;

    if(m_lastEnergy)
    {
        double       delta   = static_cast<double>(*energy) - static_cast<double>(*m_lastEnergy);
        const double seconds = std::chrono::duration<double>(now - m_lastEnergyTime).count();

        /*
         * Wrap of the counter at max_energy_range_uj
         */
        if(delta < 0)
        {
            delta += static_cast<double>(number(getOptionalData(rapl.m_max_energy_range)).value_or(0));
        }

        if(delta >= 0 && seconds > 0.1)
        {
            result = delta / 1e6 / seconds;
        }
    }

    m_lastEnergy     = energy;
    m_lastEnergyTime = now;

    return result;
}

std::optional<double> SysFsDataProviderPowerStatistics::temperature() const
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUThermal::DRIVER_NAME))
    {
        return std::nullopt;
    }

    const SysFsDriverCPUThermal::Thermal thermal(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUThermal::DRIVER_NAME));
    const auto                           value = thermal.m_temperature.empty() ? std::nullopt : number(getOptionalData(thermal.m_temperature));

    return value ? std::optional<double>(static_cast<double>(*value) / 1000.0) : std::nullopt;
}

quint64 SysFsDataProviderPowerStatistics::delta(const std::filesystem::path &path)
{
    const auto value = number(getOptionalData(path));

    if(!value)
    {
        return 0;
    }

    const QString key    = QString::fromStdString(path.string());
    const auto    last   = m_counters.constFind(key);
    const quint64 result = last != m_counters.constEnd() && *value >= last.value() ? *value - last.value() : 0;

    m_counters.insert(key,*value);

    return result;
}

void SysFsDataProviderPowerStatistics::throttling(Sample &sample)
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUThermal::DRIVER_NAME))
    {
        return;
    }

    const SysFsDriverCPUThermal::Thermal thermal(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUThermal::DRIVER_NAME));

    for(const auto& path : thermal.m_packageCount) sample.events += static_cast<quint32>(delta(path));
    for(const auto& path : thermal.m_coreCount)    sample.events += static_cast<quint32>(delta(path));
    for(const auto& path : thermal.m_packageTime)  sample.packageMs = std::max(sample.packageMs,static_cast<quint32>(delta(path)));
    for(const auto& path : thermal.m_coreTime)     sample.coreMs    = std::max(sample.coreMs,static_cast<quint32>(delta(path)));
}

QStringList SysFsDataProviderPowerStatistics::igpuReasons() const
{
    QStringList reasons;

    if(!m_sysFsDriverManager->isLoaded(SysFsDriverIGpuFrequency::DRIVER_NAME))
    {
        return reasons;
    }

    const SysFsDriverIGpuFrequency::Frequency igpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIGpuFrequency::DRIVER_NAME));

    for(const auto& [name,path] : igpu.m_throttleReasons)
    {
        if(number(getOptionalData(path)).value_or(0) != 0)
        {
            reasons.append(name);
        }
    }

    return reasons;
}

void SysFsDataProviderPowerStatistics::sample()
{
    Sample sample;

    sample.power       = power();
    sample.temperature = temperature();
    sample.igpu        = igpuReasons();
    throttling(sample);

    if(m_since == 0)
    {
        m_since = QDateTime::currentSecsSinceEpoch();
    }

    m_samples.push_back(std::move(sample));

    while(m_samples.size() > SAMPLES)
    {
        m_samples.pop_front();
    }
}

legion::messages::PowerStatistics::Window SysFsDataProviderPowerStatistics::window(uint32_t seconds) const
{
    legion::messages::PowerStatistics::Window window;

    const size_t count = std::min<size_t>(seconds,m_samples.size());

    window.set_seconds(seconds);
    window.set_samples(static_cast<uint32_t>(count));

    double  powerSum = 0, powerMax = 0, temperatureSum = 0, temperatureMax = 0;
    int     powerCount = 0, temperatureCount = 0;
    quint32 events = 0, packageMs = 0, coreMs = 0, throttledSamples = 0;

    QHash<QString,int> reasons;

    for(auto it = m_samples.end() - static_cast<std::ptrdiff_t>(count); it != m_samples.end(); ++it)
    {
        if(it->power)
        {
            powerSum += *it->power;
            powerMax  = std::max(powerMax,*it->power);
            ++powerCount;
        }

        if(it->temperature)
        {
            temperatureSum += *it->temperature;
            temperatureMax  = std::max(temperatureMax,*it->temperature);
            ++temperatureCount;
        }

        events    += it->events;

        if(it->events > 0 || it->packageMs > 0 || it->coreMs > 0)
        {
            ++throttledSamples;
        }
        packageMs += it->packageMs;
        coreMs    += it->coreMs;

        for(const QString& reason : it->igpu)
        {
            ++reasons[reason];
        }
    }

    if(powerCount > 0)
    {
        window.set_cpu_power_avg(powerSum / powerCount);
        window.set_cpu_power_max(powerMax);
    }

    if(temperatureCount > 0)
    {
        window.set_cpu_temp_avg(temperatureSum / temperatureCount);
        window.set_cpu_temp_max(temperatureMax);
    }

    if(m_sysFsDriverManager->isLoaded(SysFsDriverCPUThermal::DRIVER_NAME) &&
       !SysFsDriverCPUThermal::Thermal(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUThermal::DRIVER_NAME)).m_packageCount.empty())
    {
        window.set_cpu_throttle_events(events);
        window.set_package_throttled_ms(packageMs);
        window.set_core_throttled_ms(coreMs);
        window.set_cpu_throttled_samples(throttledSamples);
    }

    /*
     * Every reason the GT has, also with 0 %
     */
    if(count > 0 && m_sysFsDriverManager->isLoaded(SysFsDriverIGpuFrequency::DRIVER_NAME))
    {
        const SysFsDriverIGpuFrequency::Frequency igpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIGpuFrequency::DRIVER_NAME));

        for(const auto& [name,path] : igpu.m_throttleReasons)
        {
            auto* reason = window.add_igpu_reasons();

            reason->set_name(name.toStdString());
            reason->set_share(100.0 * reasons.value(name) / static_cast<double>(count));
        }
    }

    return window;
}

QByteArray SysFsDataProviderPowerStatistics::serializeAndGetData()
{
    legion::messages::PowerStatistics statistics;

    statistics.set_enabled(m_enabled);
    statistics.set_collecting_since(static_cast<uint64_t>(m_since));
    statistics.set_sample_count(static_cast<uint32_t>(m_samples.size()));

    if(!m_samples.empty())
    {
        for(const uint32_t seconds : { 10u, 60u, 600u })
        {
            *statistics.add_windows() = window(seconds);
        }
    }

    return serializeMessage(statistics);
}

QByteArray SysFsDataProviderPowerStatistics::settableData(const QByteArray &data, Origin)
{
    return settableMessage<legion::messages::PowerStatistics>(data,[](legion::messages::PowerStatistics& statistics) {
        /*
         * Only the switch and the reset are written, the statistics are read only
         */
        const bool has     = statistics.has_enabled();
        const bool enabled = statistics.enabled();
        const bool reset   = statistics.has_reset() && statistics.reset();

        statistics.Clear();

        if(has)
        {
            statistics.set_enabled(enabled);
        }

        if(reset)
        {
            statistics.set_reset(true);
        }
    });
}

QByteArray SysFsDataProviderPowerStatistics::deserializeAndSetData(const QByteArray &data)
{
    const auto statistics = parseMessage<legion::messages::PowerStatistics>(data);

    if(statistics.has_enabled())
    {
        setEnabled(statistics.enabled());
    }

    if(statistics.has_reset() && statistics.reset())
    {
        LOG_D("Power statistics: reset");
        reset();
    }

    return {};
}

void SysFsDataProviderPowerStatistics::reset()
{
    m_samples.clear();
    m_since = 0;
    m_lastEnergy.reset();
    m_counters.clear();
}

void SysFsDataProviderPowerStatistics::setEnabled(bool enabled)
{
    m_enabled = enabled;

    if(enabled && m_timerId == -1)
    {
        LOG_D("Power statistics: collecting");
        m_timerId = startTimer(SAMPLE_INTERVAL);
    }
    else if(!enabled && m_timerId != -1)
    {
        /*
         * Off: the collected samples are dropped, they would describe an old state
         */
        LOG_D("Power statistics: stopped");
        killTimer(m_timerId);
        m_timerId = -1;
        reset();
    }
}

void SysFsDataProviderPowerStatistics::init()
{
    clean();

    if(m_enabled)
    {
        m_timerId = startTimer(SAMPLE_INTERVAL);
    }
}

void SysFsDataProviderPowerStatistics::clean()
{
    if(m_timerId != -1)
    {
        killTimer(m_timerId);
        m_timerId = -1;
    }

    reset();
}

void SysFsDataProviderPowerStatistics::timerEvent(QTimerEvent *event)
{
    if(event->timerId() == m_timerId)
    {
        sample();
    }
}

}
