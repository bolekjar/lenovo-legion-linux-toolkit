// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDataProviderHWMon.h"
#include <Drivers/SysFsDriverLegionHWMon.h>
#include <Drivers/SysFsDriverIntelPowercapRapl.h>
#include <Drivers/SysFsDriverCPUXList.h>
#include <Drivers/SysFsDriverCPUCore.h>
#include <Drivers/SysFsDriverCPUAtom.h>
#include <Drivers/SysFsDriverIGpuFrequency.h>
#include <Drivers/SysFsDriverCPUThermal.h>

#include <HWMonitoring.pb.h>


#include <KitLog.h>

#include <QHash>

#include <algorithm>
#include <chrono>


namespace LenovoLegionDaemon::Kit {

SysFsDataProviderHWMon::SysFsDataProviderHWMon(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}



legion::messages::HardwareMonitor SysFsDataProviderHWMon::read(bool coreTemperatures)
{
    legion::messages::HardwareMonitor hardwareMonitoring;

    LOG_T(__PRETTY_FUNCTION__);

    try {
        SysFsDriverLegionHWMon::HWMon hwMon(m_sysFsDriverManager->getDriverDescriptorsInVector(SysFsDriverLegionHWMon::DRIVER_NAME));

        for(const auto& fanDesc : hwMon.m_legion.m_fans)
        {
            auto fan = hardwareMonitoring.mutable_legion()->add_fans();

            fan->set_fan_label(getData(fanDesc.m_label).toStdString());
            fan->set_fan_speed(getData(fanDesc.m_input).toUInt());
            fan->set_fan_speed_min(getData(fanDesc.m_min).toUInt());
            fan->set_fan_speed_max(getData(fanDesc.m_max).toUInt());
        }

        for(const auto& tempDes : hwMon.m_legion.m_temps)
        {
            auto temp = hardwareMonitoring.mutable_legion()->add_temps();

            temp->set_temp_label(getData(tempDes.m_label).toStdString());
            temp->set_temp_value(getData(tempDes.m_input).toUInt());
        }

    } catch(SysFsDriver::exception_T& ex)
    {
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Legion Driver not available");
            hardwareMonitoring.clear_legion();
        }
        else
        {
            throw;
        }
    }


    try {
        SysFsDriverIntelPowercapRapl::IntelPowercapRapl intelPowerapRapl(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIntelPowercapRapl::DRIVER_NAME));

        hardwareMonitoring.mutable_intel_power()->set_power_cap_cpu_energy(getData(intelPowerapRapl.m_powercapCPUEnergy).toULongLong());
        hardwareMonitoring.mutable_intel_power()->set_energy_read_at_ms(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                                            std::chrono::steady_clock::now().time_since_epoch()).count()));

    } catch(SysFsDriver::exception_T& ex)
    {
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- Intel Rapid Driver not available");
             hardwareMonitoring.clear_intel_power();
        }
        else
        {
            throw;
        }
    }

    try {

        SysFsDriverCPUXList::CPUXList cpus(m_sysFsDriverManager->getDriverDescriptorsInVector(SysFsDriverCPUXList::DRIVER_NAME));


        for(size_t i = 0; i < cpus.cpuList().size() ; ++i)
        {
           legion::messages::HardwareMonitor::CPUXFreq* cpFreq =  hardwareMonitoring.add_cpux_freq();



            cpFreq->set_cpu_online(cpus.cpuList().at(i).isOnlineAvailable() ? getData(cpus.cpuList().at(i).m_cpuOnline.value()).toUShort() == 1 : true);


            if(cpFreq->cpu_online())
            try
            {
                cpFreq->set_cpu_base_freq(cpus.cpuList().at(i).m_freq.m_cpuBaseFreq.has_value() ? getData(cpus.cpuList().at(i).m_freq.m_cpuBaseFreq.value()).toUInt() : 0);
                cpFreq->set_cpu_info_min_freq(getData(cpus.cpuList().at(i).m_freq.m_cpuInfoMinFreq).toUInt());
                cpFreq->set_cpu_info_max_freq(getData(cpus.cpuList().at(i).m_freq.m_cpuInfoMaxFreq).toUInt());
                cpFreq->set_cpu_scaling_cur_freq(getData(cpus.cpuList().at(i).m_freq.m_cpuScalingCurFreq).toUInt());
                cpFreq->set_cpu_scaling_min_freq(getData(cpus.cpuList().at(i).m_freq.m_cpuScalingMinFreq).toUInt());
                cpFreq->set_cpu_scaling_max_freq(getData(cpus.cpuList().at(i).m_freq.m_cpuScalingMaxFreq).toUInt());
            }
            catch(DataProvider::exception_T&)
            {
                /*
                 * The cpufreq files are re-created when the scaling driver changes: this sample without the thread
                 */
                LOG_T(QString("HWMon: CPU %1 cpufreq not readable now").arg(i));
            }
        }
    } catch(SysFsDriver::exception_T& ex)
    {
        if(ex.errcodeInfo().value() == SysFsDriver::ERROR_CODES::DRIVER_NOT_AVAILABLE)
        {
            LOG_D(QString(__PRETTY_FUNCTION__) + "- CPUX Driver not available");
            hardwareMonitoring.clear_cpux_freq();
        }
        else
        {
            throw;
        }
    }

    if(coreTemperatures && hardwareMonitoring.cpux_freq_size() > 0 && m_sysFsDriverManager->isLoaded(SysFsDriverCPUThermal::DRIVER_NAME))
    {
        const SysFsDriverCPUThermal::Thermal thermal(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverCPUThermal::DRIVER_NAME));

        /*
         * Every core read once, its threads share the value; a core not readable now (switched off) stays 0
         */
        QHash<QString,uint32_t> cores;

        for(const auto& [cpu,path] : thermal.m_threadTemperatures)
        {
            if(cpu >= hardwareMonitoring.cpux_freq_size() || !hardwareMonitoring.cpux_freq(cpu).cpu_online())
            {
                continue;
            }

            const QString key = QString::fromStdString(path.string());

            if(!cores.contains(key))
            {
                cores.insert(key,getOptionalData(path).value_or(QString()).trimmed().toUInt());
            }

            hardwareMonitoring.mutable_cpux_freq(cpu)->set_cpu_core_temp(cores.value(key));
        }
    }

    return hardwareMonitoring;
}

QByteArray SysFsDataProviderHWMon::serializeAndGetData()
{
    legion::messages::HardwareMonitor data = read(true);

    data.set_history_enabled(m_historyEnabled);
    data.set_history_minutes(m_historyMinutes);

    return serializeMessage(data);
}

QByteArray SysFsDataProviderHWMon::serializeAndGetData(const QByteArray &requestData)
{
    const auto request = parseMessage<legion::messages::HardwareMonitorRequest>(requestData);

    legion::messages::HardwareMonitor data = read(true);

    data.set_history_enabled(m_historyEnabled);
    data.set_history_minutes(m_historyMinutes);

    if(request.history())
    {
        history(data);
    }

    return serializeMessage(data);
}

QByteArray SysFsDataProviderHWMon::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::HardwareMonitor>(data,[this,origin](legion::messages::HardwareMonitor& monitor) {
        /*
         * Only the switch and the length of the history are written, the rest is read only
         */
        const bool     hasEnabled = monitor.has_history_enabled();
        const bool     enabled    = monitor.history_enabled();
        const bool     hasMinutes = monitor.has_history_minutes();
        const uint32_t minutes    = monitor.history_minutes();

        monitor.Clear();

        if(hasEnabled)
        {
            monitor.set_history_enabled(enabled);
        }

        if(hasMinutes && minutes != 10 && minutes != 30)
        {
            skipField(origin,QString("HW monitor history_minutes=%1").arg(minutes),"10 or 30");
        }
        else if(hasMinutes)
        {
            monitor.set_history_minutes(minutes);
        }
    });
}

QByteArray SysFsDataProviderHWMon::deserializeAndSetData(const QByteArray &data)
{
    const auto monitor = parseMessage<legion::messages::HardwareMonitor>(settableData(data,Origin::REQUEST));

    setHistory(monitor.has_history_enabled() ? monitor.history_enabled() : m_historyEnabled,
               monitor.has_history_minutes() ? monitor.history_minutes() : m_historyMinutes);

    return {};
}

void SysFsDataProviderHWMon::setHistory(bool enabled, uint32_t minutes)
{
    m_historyMinutes = minutes;
    m_historyEnabled = enabled;

    while(m_samples.size() > m_historyMinutes * 60)
    {
        m_samples.pop_front();
    }

    if(enabled && m_timerId == -1)
    {
        LOG_D("HW monitor: history collected");
        m_timerId = startTimer(std::chrono::milliseconds(HISTORY_INTERVAL_MS));
    }
    else if(!enabled && m_timerId != -1)
    {
        LOG_D("HW monitor: history stopped");
        killTimer(m_timerId);
        m_timerId = -1;
        m_samples.clear();
        m_lastEnergy.reset();
        m_lastIdle.reset();
    }
}

void SysFsDataProviderHWMon::init()
{
    clean();

    if(m_historyEnabled)
    {
        m_timerId = startTimer(std::chrono::milliseconds(HISTORY_INTERVAL_MS));
    }
}

void SysFsDataProviderHWMon::clean()
{
    if(m_timerId != -1)
    {
        killTimer(m_timerId);
        m_timerId = -1;
    }

    m_samples.clear();
    m_lastEnergy.reset();
}

void SysFsDataProviderHWMon::timerEvent(QTimerEvent *event)
{
    if(event->timerId() == m_timerId)
    {
        sample();
    }
}

std::vector<int> SysFsDataProviderHWMon::cpusOf(const char *driver) const
{
    std::vector<int> cpus;

    if(!m_sysFsDriverManager->isLoaded(driver))
    {
        return cpus;
    }

    const auto list = getOptionalData(SysFsDriverCPUCore::CPUCore(m_sysFsDriverManager->getDriverDesriptor(driver)).m_cpus);

    /*
     * "0-7,16-19"
     */
    for(const QString& range : list.value_or(QString()).trimmed().split(',',Qt::SkipEmptyParts))
    {
        const int first = range.section('-',0,0).toInt();
        const int last  = range.contains('-') ? range.section('-',1,1).toInt() : first;

        for(int cpu = first; cpu <= last; ++cpu)
        {
            cpus.push_back(cpu);
        }
    }

    return cpus;
}

float SysFsDataProviderHWMon::average(const legion::messages::HardwareMonitor &data, const std::vector<int> &cpus)
{
    double sum   = 0;
    int    count = 0;

    for(const int cpu : cpus)
    {
        if(cpu < data.cpux_freq_size() && data.cpux_freq(cpu).cpu_online() && data.cpux_freq(cpu).cpu_scaling_cur_freq() > 0)
        {
            sum += data.cpux_freq(cpu).cpu_scaling_cur_freq() / 1000.0;
            ++count;
        }
    }

    return count > 0 ? static_cast<float>(sum / count) : qQNaN();
}

void SysFsDataProviderHWMon::sample()
{
    legion::messages::HardwareMonitor data;

    try
    {
        data = read(false);
    }
    catch(const std::exception& ex)
    {
        LOG_D(QString("HW monitor: history sample not read: ").append(ex.what()));
        return;
    }

    Sample sample;

    /*
     * CPU power: the RAPL energy (uJ) per time
     */
    if(data.has_intel_power() && data.intel_power().power_cap_cpu_energy() > 0)
    {
        const quint64 energy = data.intel_power().power_cap_cpu_energy();
        const auto    now    = std::chrono::steady_clock::time_point(std::chrono::milliseconds(data.intel_power().energy_read_at_ms()));

        if(m_lastEnergy && energy >= *m_lastEnergy)
        {
            const double seconds = std::chrono::duration<double>(now - m_lastEnergyTime).count();

            if(seconds > 0.1)
            {
                sample.cpuPower = static_cast<float>((energy - *m_lastEnergy) / 1e6 / seconds);
            }
        }

        m_lastEnergy     = energy;
        m_lastEnergyTime = now;
    }

    std::vector<int> all;

    for(int cpu = 0; cpu < data.cpux_freq_size(); ++cpu)
    {
        all.push_back(cpu);
    }

    sample.freq = average(data,all);

    const std::vector<int> efficient = cpusOf(SysFsDriverCPUAtom::DRIVER_NAME);

    if(!efficient.empty())
    {
        sample.freqP = average(data,cpusOf(SysFsDriverCPUCore::DRIVER_NAME));
        sample.freqE = average(data,efficient);
    }

    sample.igpuLoad = igpuLoad();

    for(const auto& temp : data.legion().temps())
    {
        sample.temps.push_back(static_cast<float>(temp.temp_value() / 1000.0));
    }

    for(const auto& fan : data.legion().fans())
    {
        sample.fans.push_back(static_cast<float>(fan.fan_speed()));
    }

    m_samples.push_back(std::move(sample));

    while(m_samples.size() > m_historyMinutes * 60)
    {
        m_samples.pop_front();
    }
}

float SysFsDataProviderHWMon::igpuLoad()
{
    if(!m_sysFsDriverManager->isLoaded(SysFsDriverIGpuFrequency::DRIVER_NAME))
    {
        return qQNaN();
    }

    const SysFsDriverIGpuFrequency::Frequency igpu(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIGpuFrequency::DRIVER_NAME));

    if(!igpu.m_busy.empty())
    {
        bool       ok   = false;
        const uint busy = getOptionalData(igpu.m_busy).value_or(QString()).trimmed().toUInt(&ok);

        return ok ? static_cast<float>(busy) : qQNaN();
    }

    if(igpu.m_idle.empty())
    {
        return qQNaN();
    }

    bool          ok   = false;
    const quint64 idle = getOptionalData(igpu.m_idle).value_or(QString()).trimmed().toULongLong(&ok);
    const auto    now  = std::chrono::steady_clock::now();

    if(!ok)
    {
        return qQNaN();
    }

    float load = qQNaN();

    if(m_lastIdle && idle >= *m_lastIdle)
    {
        const double ms = std::chrono::duration<double,std::milli>(now - m_lastIdleTime).count();

        if(ms > 100)
        {
            load = static_cast<float>(std::clamp(100.0 - 100.0 * static_cast<double>(idle - *m_lastIdle) / ms,0.0,100.0));
        }
    }

    m_lastIdle     = idle;
    m_lastIdleTime = now;

    return load;
}

void SysFsDataProviderHWMon::history(legion::messages::HardwareMonitor &data) const
{
    auto* history = data.mutable_history();

    history->set_interval_ms(HISTORY_INTERVAL_MS);

    auto series = [&](const QString& name,auto value) {
        auto* item = history->add_series();

        item->set_name(name.toStdString());

        for(const Sample& sample : m_samples)
        {
            item->add_values(value(sample));
        }
    };

    if(m_samples.empty())
    {
        return;
    }

    series("cpu_power",[](const Sample& sample) { return sample.cpuPower; });

    if(std::any_of(m_samples.begin(),m_samples.end(),[](const Sample& sample) { return !qIsNaN(sample.igpuLoad); }))
    {
        series("igpu_load",[](const Sample& sample) { return sample.igpuLoad; });
    }
    series("cpu_freq",[](const Sample& sample) { return sample.freq; });

    if(std::any_of(m_samples.begin(),m_samples.end(),[](const Sample& sample) { return !qIsNaN(sample.freqE); }))
    {
        series("cpu_freq_p",[](const Sample& sample) { return sample.freqP; });
        series("cpu_freq_e",[](const Sample& sample) { return sample.freqE; });
    }

    const size_t temps = m_samples.back().temps.size();
    const size_t fans  = m_samples.back().fans.size();

    for(size_t i = 0; i < temps; ++i)
    {
        series(QString("temp%1").arg(i),[i](const Sample& sample) { return i < sample.temps.size() ? sample.temps[i] : qQNaN(); });
    }

    for(size_t i = 0; i < fans; ++i)
    {
        series(QString("fan%1").arg(i),[i](const Sample& sample) { return i < sample.fans.size() ? sample.fans[i] : qQNaN(); });
    }
}


}
