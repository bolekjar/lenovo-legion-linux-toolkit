// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderIGPUFrequency.h"

#include <Drivers/SysFsDriverIGpuFrequency.h>

#include <KitLog.h>

#include <algorithm>

#include <chrono>

namespace LenovoLegionDaemon::Kit {

SysFsDataProviderIGPUFrequency::SysFsDataProviderIGPUFrequency(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

legion::messages::IGpuFrequency SysFsDataProviderIGPUFrequency::read() const
{
    legion::messages::IGpuFrequency frequency;

    const auto driver = m_sysFsDriverManager->find<SysFsDriverIGpuFrequency>();

    if(!driver)
    {
        return frequency;
    }

    /*
     * amdgpu (APU): the soft limits of OD_SCLK in OD_RANGE, no boost and no efficient frequency
     */
    if(driver->driver() == "amdgpu")
    {
        const auto overdrive = driver->overdrive();

        if(!overdrive)
        {
            LOG_D("amdgpu: pp_od_clk_voltage can not be parsed");
            return frequency;
        }

        frequency.set_driver("amdgpu");
        frequency.set_min_freq(overdrive->min);
        frequency.set_max_freq(overdrive->max);
        frequency.set_min_limit(overdrive->minLimit);
        frequency.set_max_limit(overdrive->maxLimit);
        frequency.set_boost_supported(false);

        if(const auto current = driver->current()) frequency.set_current_freq(*current);
        if(const auto busy = driver->busyPercent()) frequency.set_busy_percent(*busy);

        return frequency;
    }

    const uint32_t min = driver->min();

    frequency.set_driver(driver->driver().toStdString());
    frequency.set_min_freq(min);
    frequency.set_max_freq(driver->max());
    frequency.set_max_limit(driver->rp0());

    /*
     * The lower limit is RPn, the driver may allow less (i915 with SLPC: the minimum below RPn)
     */
    frequency.set_min_limit(std::min(min,driver->rpn()));

    frequency.set_boost_supported(driver->hasBoost());

    if(const auto boost = driver->boost())         frequency.set_boost_freq(*boost);
    if(const auto efficient = driver->efficient()) frequency.set_efficient_freq(*efficient);
    if(const auto current = driver->current())     frequency.set_current_freq(*current);

    if(const auto idle = driver->idleResidencyMs())
    {
        frequency.set_idle_residency_ms(*idle);
        frequency.set_idle_read_at_ms(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch()).count()));
    }

    return frequency;
}

QByteArray SysFsDataProviderIGPUFrequency::serializeAndGetData()
{
    LOG_T(__PRETTY_FUNCTION__);

    return serializeMessage(read());
}

QByteArray SysFsDataProviderIGPUFrequency::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::IGpuFrequency frequency = parseMessage<legion::messages::IGpuFrequency>(data);

    LOG_T(__PRETTY_FUNCTION__);

    settable(frequency,Origin::REQUEST);

    if(!frequency.has_min_freq() && !frequency.has_max_freq() && !frequency.has_boost_freq())
    {
        return {};
    }

    const auto driver = m_sysFsDriverManager->view<SysFsDriverIGpuFrequency>();

    /*
     * A refused write is reported like a skipped setting while a profile is applied
     */
    WriteBatch batch(*this);

    if(driver.driver() == "amdgpu")
    {
        batch.run("iGPU frequency (amdgpu)",[this,&driver,&frequency] { setAmd(driver,frequency); });
        batch.finish();
        return {};
    }

    /*
     * The driver keeps min <= boost <= max: max, min, boost and max again (the order of the new values is not known,
     * the first max may be refused)
     */
    if(frequency.has_max_freq())
    {
        try
        {
            driver.setMax(frequency.max_freq());
        }
        catch(const exception_T& ex)
        {
            LOG_D(QString("iGPU max frequency, the first pass: ").append(ex.what()));
        }
    }

    if(frequency.has_min_freq())                            batch.run("iGPU min frequency",[&] { driver.setMin(frequency.min_freq()); });
    if(frequency.has_boost_freq() && driver.hasBoost())     batch.run("iGPU boost frequency",[&] { driver.setBoost(frequency.boost_freq()); });
    if(frequency.has_max_freq())                            batch.run("iGPU max frequency",[&] { driver.setMax(frequency.max_freq()); });

    batch.finish();
    return {};
}

void SysFsDataProviderIGPUFrequency::setAmd(const SysFsDriverIGpuFrequency::Frequency &driver, const legion::messages::IGpuFrequency &frequency) const
{
    const legion::messages::IGpuFrequency current = read();

    const uint32_t min = frequency.has_min_freq() ? frequency.min_freq() : current.min_freq();
    const uint32_t max = frequency.has_max_freq() ? frequency.max_freq() : current.max_freq();

    /*
     * The soft limits are accepted only in the manual performance level. The whole range is the default: the table
     * restored ("r") and the level back to auto (the driver selects the frequency, other tools see "auto").
     */
    driver.setPerformanceLevel("manual");

    if(min <= current.min_limit() && max >= current.max_limit())
    {
        LOG_D("amdgpu: iGPU frequency the whole range, performance level auto");

        driver.overdriveCommand("r");
        driver.overdriveCommand("c");
        driver.setPerformanceLevel("auto");
        return;
    }

    LOG_D(QString("amdgpu: iGPU frequency %1 - %2 MHz, performance level manual").arg(min).arg(max));

    driver.overdriveCommand(QString("s 0 %1").arg(min).toStdString());
    driver.overdriveCommand(QString("s 1 %1").arg(max).toStdString());
    driver.overdriveCommand("c");
}

QByteArray SysFsDataProviderIGPUFrequency::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::IGpuFrequency>(data,[this,origin](legion::messages::IGpuFrequency& frequency) { settable(frequency,origin); });
}

void SysFsDataProviderIGPUFrequency::settable(legion::messages::IGpuFrequency &frequency, Origin origin) const
{
    frequency.clear_efficient_freq();
    frequency.clear_current_freq();
    frequency.clear_driver();
    frequency.clear_min_limit();
    frequency.clear_max_limit();
    frequency.clear_boost_supported();
    frequency.clear_idle_residency_ms();
    frequency.clear_busy_percent();
    frequency.clear_idle_read_at_ms();

    const legion::messages::IGpuFrequency current = read();

    if(!current.has_max_limit())
    {
        if(frequency.has_min_freq() || frequency.has_max_freq() || frequency.has_boost_freq())
        {
            skipField(origin,"iGPU frequency","no integrated GPU with a frequency control");
        }

        frequency.Clear();
        return;
    }

    if(!current.boost_supported())
    {
        frequency.clear_boost_freq();
    }

    const uint32_t min   = frequency.has_min_freq() ? frequency.min_freq() : current.min_freq();
    const uint32_t max   = frequency.has_max_freq() ? frequency.max_freq() : current.max_freq();
    const QString  range = QString("range <%1,%2> MHz, min <= max").arg(current.min_limit()).arg(current.max_limit());

    if(min < current.min_limit() || max > current.max_limit() || min > max)
    {
        skipField(origin,QString("iGPU frequency min=%1 max=%2").arg(min).arg(max),range);
        frequency.clear_min_freq();
        frequency.clear_max_freq();
        frequency.clear_boost_freq();
        return;
    }

    if(frequency.has_boost_freq() && (frequency.boost_freq() < min || frequency.boost_freq() > max))
    {
        skipField(origin,QString("iGPU boost frequency=%1").arg(frequency.boost_freq()),QString("range <%1,%2> MHz").arg(min).arg(max));
        frequency.clear_boost_freq();
    }
}

}
