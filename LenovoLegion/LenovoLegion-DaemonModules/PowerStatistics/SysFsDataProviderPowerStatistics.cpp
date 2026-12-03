// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderPowerStatistics.h"

#include <Drivers/SysFsDriverCPUIntelTcc.h>
#include <Drivers/SysFsDriverCPUThermal.h>
#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverIGpuFrequency.h>
#include <Drivers/SysFsDriverIntelPowercapRapl.h>

#include <KitLog.h>

#include <QDateTime>
#include <QMap>

#include <algorithm>

namespace LenovoLegionDaemon::Kit {

namespace {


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

std::optional<SysFsDataProviderPowerStatistics::Thermal> SysFsDataProviderPowerStatistics::thermal()
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUThermal::DRIVER_NAME))
    {
        return std::nullopt;
    }

    const SysFsDriverCPUThermal::Thermal driver(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUThermal::DRIVER_NAME));
    Thermal                              thermal;

    if(!driver.m_temperature.empty())
    {
        if(const auto value = number(getOptionalData(driver.m_temperature)))
        {
            thermal.temperature = static_cast<double>(*value) / 1000.0;
        }
    }

    /*
     * At the throttling temperature: the kernel does not count the throttling by the TCC offset on every CPU
     */
    if(const auto limit = throttleTemperature(); limit && thermal.temperature && *thermal.temperature >= *limit - 2.0)
    {
        thermal.atLimit = true;
    }

    for(const auto& path : driver.m_packageCount) thermal.packageEvents += static_cast<quint32>(delta(path));
    for(const auto& path : driver.m_packageTime)  thermal.packageMs = std::max(thermal.packageMs,static_cast<quint32>(delta(path)));

    thermal.events = thermal.packageEvents;

    for(const auto& core : driver.m_cores)
    {
        CoreSample sample;

        sample.core   = coreIndex(core.id);
        sample.events = static_cast<quint32>(delta(core.count));
        sample.ms     = core.time.empty() ? 0 : static_cast<quint32>(delta(core.time));

        if(!core.temperature.empty())
        {
            if(const auto value = number(getOptionalData(core.temperature)))
            {
                sample.temperature = static_cast<double>(*value) / 1000.0;
            }
        }

        thermal.events += sample.events;
        thermal.coreMs  = std::max(thermal.coreMs,sample.ms);
        thermal.cores.push_back(sample);
    }

    return thermal;
}

quint16 SysFsDataProviderPowerStatistics::coreIndex(const QString &id)
{
    qsizetype index = m_coreIds.indexOf(id);

    if(index < 0)
    {
        m_coreIds.append(id);
        index = m_coreIds.size() - 1;
    }

    return static_cast<quint16>(index);
}

std::optional<double> SysFsDataProviderPowerStatistics::throttleTemperature() const
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverCPUThermal::DRIVER_NAME))
    {
        return std::nullopt;
    }

    const SysFsDriverCPUThermal::Thermal thermal(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUThermal::DRIVER_NAME));
    const auto                           tjMax = thermal.m_tjMax.empty() ? std::nullopt : number(getOptionalData(thermal.m_tjMax));

    if(!tjMax)
    {
        return std::nullopt;
    }

    quint64 offset = 0;

    if(m_sysFsDriverManager->isLoaded(SysFsDriverCPUIntelTcc::DRIVER_NAME))
    {
        const SysFsDriverCPUIntelTcc::Tcc tcc(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUIntelTcc::DRIVER_NAME));

        offset = tcc.m_offset.empty() ? 0 : number(getOptionalData(tcc.m_offset)).value_or(0);
    }

    return static_cast<double>(*tjMax) / 1000.0 - static_cast<double>(offset);
}

std::optional<QStringList> SysFsDataProviderPowerStatistics::igpuReasons() const
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverIGpuFrequency::DRIVER_NAME))
    {
        return std::nullopt;
    }

    const SysFsDriverIGpuFrequency::Frequency igpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIGpuFrequency::DRIVER_NAME));

    if(igpu.m_throttleReasons.empty())
    {
        return std::nullopt;
    }

    /*
     * Only while the GT works: the reasons pl1, pl2, thermal, prochot are of the whole package and are set also for an
     * idle GT (RC6, actual frequency 0) when the CPU cores reach the limit, they would measure the CPU
     */
    if(igpu.m_current.empty() || number(getOptionalData(igpu.m_current)).value_or(0) == 0)
    {
        return std::nullopt;
    }

    QStringList reasons;

    for(const auto& [name,path] : igpu.m_throttleReasons)
    {
        if(number(getOptionalData(path)).value_or(0) != 0)
        {
            reasons.append(name);
        }
    }

    return reasons;
}

std::optional<std::pair<quint32,quint32>> SysFsDataProviderPowerStatistics::dgpuTime()
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverGPURuntimePM::DRIVER_NAME))
    {
        return std::nullopt;
    }

    const SysFsDriverGPURuntimePM::RuntimePM pm(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverGPURuntimePM::DRIVER_NAME));

    /*
     * The device may be gone (removed from the bus, e.g. the iGPU only mode after a restart of the driver)
     */
    if(pm.m_activeTime.empty() || pm.m_suspendedTime.empty() || !getOptionalData(pm.m_activeTime) || !getOptionalData(pm.m_suspendedTime))
    {
        return std::nullopt;
    }

    return std::pair<quint32,quint32> { static_cast<quint32>(delta(pm.m_activeTime)),static_cast<quint32>(delta(pm.m_suspendedTime)) };
}

void SysFsDataProviderPowerStatistics::sample()
{
    Sample sample;

    sample.power   = power();
    sample.thermal = thermal();
    sample.igpu    = igpuReasons();
    sample.dgpu    = dgpuTime();

    if(m_since == 0)
    {
        m_since = QDateTime::currentSecsSinceEpoch();
    }

    m_samples.push_back(std::move(sample));

    while(m_samples.size() > samplesOf(HISTORY_MS))
    {
        m_samples.pop_front();
    }
}

legion::messages::PowerStatistics::Window SysFsDataProviderPowerStatistics::window(uint32_t seconds) const
{
    legion::messages::PowerStatistics::Window window;

    const size_t count = std::min<size_t>(samplesOf(seconds * 1000),m_samples.size());

    window.set_seconds(seconds);
    window.set_samples(static_cast<uint32_t>(count));

    double  powerSum = 0, powerMax = 0, temperatureSum = 0, temperatureMax = 0;
    int     temperatureCount = 0;
    quint32 powerSamples = 0, thermalSamples = 0, igpuSamples = 0, dgpuSamples = 0, dgpuActive = 0, dgpuSuspended = 0;
    quint32 events = 0, packageEvents = 0, packageMs = 0, coreMs = 0, throttledSamples = 0;

    /*
     * Per core: events, throttled time, temperature sum / count / maximum
     */
    struct CoreWindow {
        quint32 events = 0;
        quint32 ms     = 0;
        double  sum    = 0;
        int     count  = 0;
        double  max    = 0;
    };

    QMap<quint16,CoreWindow> cores;     // by the index of the id of the core

    QHash<QString,int> reasons;

    for(auto it = m_samples.end() - static_cast<std::ptrdiff_t>(count); it != m_samples.end(); ++it)
    {
        if(it->power)
        {
            powerSum += *it->power;
            powerMax  = std::max(powerMax,*it->power);
            ++powerSamples;
        }

        if(it->thermal)
        {
            const Thermal& thermal = *it->thermal;

            ++thermalSamples;

            if(thermal.temperature)
            {
                temperatureSum += *thermal.temperature;
                temperatureMax  = std::max(temperatureMax,*thermal.temperature);
                ++temperatureCount;
            }

            events        += thermal.events;
            packageEvents += thermal.packageEvents;
            packageMs     += thermal.packageMs;
            coreMs        += thermal.coreMs;

            /*
             * A sustained limit only: at the throttling temperature (the events are short throttles of a few ms, the
             * throttled time is counted separately where the kernel has it)
             */
            if(thermal.atLimit)
            {
                ++throttledSamples;
            }

            for(const CoreSample& core : thermal.cores)
            {
                CoreWindow& window = cores[core.core];

                window.events += core.events;
                window.ms     += core.ms;

                if(core.temperature)
                {
                    window.sum += *core.temperature;
                    window.max  = std::max(window.max,*core.temperature);
                    ++window.count;
                }
            }
        }

        if(it->dgpu)
        {
            ++dgpuSamples;
            dgpuActive    += it->dgpu->first;
            dgpuSuspended += it->dgpu->second;
        }

        if(it->igpu)
        {
            ++igpuSamples;

            for(const QString& reason : *it->igpu)
            {
                ++reasons[reason];
            }
        }
    }

    /*
     * A part with a source: its sample count (0 after a reset of the part), the values with samples only
     */
    if(m_sysFsDriverManager->isLoaded(SysFsDriverIntelPowercapRapl::DRIVER_NAME))
    {
        window.set_cpu_power_samples(powerSamples);
    }

    if(powerSamples > 0)
    {
        window.set_cpu_power_avg(powerSum / powerSamples);
        window.set_cpu_power_max(powerMax);
    }

    if(m_sysFsDriverManager->isLoaded(SysFsDriverCPUThermal::DRIVER_NAME))
    {
        const SysFsDriverCPUThermal::Thermal driver(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUThermal::DRIVER_NAME));

        window.set_cpu_thermal_samples(thermalSamples);

        if(temperatureCount > 0)
        {
            window.set_cpu_temp_avg(temperatureSum / temperatureCount);
            window.set_cpu_temp_max(temperatureMax);
        }

        if(!driver.m_packageCount.empty() || !driver.m_coreCount.empty() || throttleTemperature())
        {
            window.set_cpu_throttle_events(events);
            window.set_package_throttled_ms(packageMs);
            window.set_core_throttled_ms(coreMs);
            window.set_cpu_throttled_samples(throttledSamples);
            window.set_package_throttle_events(packageEvents);
            window.set_core_throttle_events(events - packageEvents);
        }

        /*
         * Every core of the window, also one switched off since (its threads are of the driver when it is online)
         */
        for(auto it = cores.cbegin(); it != cores.cend(); ++it)
        {
            auto* core = window.add_cores();

            const QString id     = m_coreIds.value(it.key());
            const auto    online = std::find_if(driver.m_cores.begin(),driver.m_cores.end(),[&id](const SysFsDriverCPUThermal::Core& core) {
                return core.id == id;
            });

            core->set_name(QString("Core %1").arg(id.section(':',1)).toStdString());
            core->set_threads(online != driver.m_cores.end() ? getOptionalData(online->threads).value_or(QString()).toStdString()
                                                              : std::string("off"));
            core->set_events(it->events);
            core->set_throttled_ms(it->ms);

            if(it->count > 0)
            {
                core->set_temp_avg(it->sum / it->count);
                core->set_temp_max(it->max);
            }
        }
    }

    if(m_sysFsDriverManager->isLoaded(SysFsDriverGPURuntimePM::DRIVER_NAME) &&
       std::filesystem::exists(SysFsDriverGPURuntimePM::RuntimePM(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverGPURuntimePM::DRIVER_NAME)).m_activeTime))
    {
        window.set_dgpu_samples(dgpuSamples);
        window.set_dgpu_active_ms(dgpuActive);
        window.set_dgpu_suspended_ms(dgpuSuspended);
    }

    /*
     * Every reason the GT has, also with 0 %
     */
    if(m_sysFsDriverManager->isLoaded(SysFsDriverIGpuFrequency::DRIVER_NAME))
    {
        const SysFsDriverIGpuFrequency::Frequency igpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIGpuFrequency::DRIVER_NAME));

        if(!igpu.m_throttleReasons.empty())
        {
            window.set_igpu_samples(igpuSamples);

            for(const auto& [name,path] : igpu.m_throttleReasons)
            {
                auto* reason = window.add_igpu_reasons();

                reason->set_name(name.toStdString());
                reason->set_share(igpuSamples > 0 ? 100.0 * reasons.value(name) / igpuSamples : 0.0);
            }
        }
    }

    return window;
}

QByteArray SysFsDataProviderPowerStatistics::serializeAndGetData()
{
    legion::messages::PowerStatistics statistics;

    statistics.set_enabled(m_enabled);
    statistics.set_sample_interval_ms(m_intervalMs);
    statistics.set_collecting_since(static_cast<uint64_t>(m_since));
    statistics.set_sample_count(static_cast<uint32_t>(m_samples.size()));

    if(const auto limit = throttleTemperature())
    {
        statistics.set_cpu_throttle_temperature(*limit);
    }

    /*
     * Also without samples while collecting (just started or reset): the client shows that the values are coming
     */
    if(m_enabled)
    {
        for(const uint32_t seconds : { 10u, 60u, 600u })
        {
            *statistics.add_windows() = window(seconds);
        }
    }

    return serializeMessage(statistics);
}

QByteArray SysFsDataProviderPowerStatistics::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::PowerStatistics>(data,[this,origin](legion::messages::PowerStatistics& statistics) {
        /*
         * Only the switch and the reset are written, the statistics are read only
         */
        const bool has     = statistics.has_enabled();
        const bool enabled = statistics.enabled();
        const std::string reset(statistics.has_reset() ? std::string(statistics.reset()) : std::string());

        statistics.Clear();

        const bool     hasInterval = statistics.has_sample_interval_ms();
        const uint32_t interval    = statistics.sample_interval_ms();

        if(has)
        {
            statistics.set_enabled(enabled);
        }

        if(hasInterval && (interval < MIN_INTERVAL_MS || interval > MAX_INTERVAL_MS))
        {
            skipField(origin,QString("power statistics sample_interval_ms=").append(QString::number(interval)),
                      QString("range <%1,%2>").arg(MIN_INTERVAL_MS).arg(MAX_INTERVAL_MS));
        }
        else if(hasInterval)
        {
            statistics.set_sample_interval_ms(interval);
        }

        if(reset == "all" || reset == "cpu_power" || reset == "cpu_thermal" || reset == "igpu" || reset == "dgpu")
        {
            statistics.set_reset(reset);
        }
        else if(!reset.empty())
        {
            skipField(origin,QString("power statistics reset=").append(QString::fromStdString(reset)),"parts: all, cpu_power, cpu_thermal, igpu, dgpu");
        }
    });
}

QByteArray SysFsDataProviderPowerStatistics::deserializeAndSetData(const QByteArray &data)
{
    const auto statistics = parseMessage<legion::messages::PowerStatistics>(data);

    if(statistics.has_sample_interval_ms())
    {
        setInterval(statistics.sample_interval_ms());
    }

    if(statistics.has_enabled())
    {
        setEnabled(statistics.enabled());
    }

    if(statistics.has_reset())
    {
        reset(QString::fromStdString(std::string(statistics.reset())));
    }

    return {};
}

void SysFsDataProviderPowerStatistics::reset()
{
    m_samples.clear();
    m_since = 0;
    m_lastEnergy.reset();
    m_counters.clear();
    m_coreIds.clear();
}

void SysFsDataProviderPowerStatistics::reset(const QString &part)
{
    LOG_D(QString("Power statistics: reset of ").append(part));

    if(part == "all")
    {
        reset();
        return;
    }

    /*
     * The other parts of the samples stay
     */
    for(Sample& sample : m_samples)
    {
        if(part == "cpu_power")   sample.power.reset();
        if(part == "cpu_thermal") sample.thermal.reset();
        if(part == "igpu")        sample.igpu.reset();
        if(part == "dgpu")        sample.dgpu.reset();
    }
}

void SysFsDataProviderPowerStatistics::setInterval(uint32_t intervalMs)
{
    if(intervalMs == m_intervalMs)
    {
        return;
    }

    LOG_D(QString("Power statistics: sample interval ").append(QString::number(intervalMs)).append(" ms"));

    /*
     * The samples of the old interval are dropped (a window counts the samples of one interval)
     */
    m_intervalMs = intervalMs;
    reset();

    if(m_timerId != -1)
    {
        killTimer(m_timerId);
        m_timerId = startTimer(std::chrono::milliseconds(m_intervalMs));
    }
}

void SysFsDataProviderPowerStatistics::setEnabled(bool enabled)
{
    m_enabled = enabled;

    if(enabled && m_timerId == -1)
    {
        LOG_D("Power statistics: collecting");
        m_timerId = startTimer(std::chrono::milliseconds(m_intervalMs));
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
        m_timerId = startTimer(std::chrono::milliseconds(m_intervalMs));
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
