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

#include <QRegularExpression>

#include <algorithm>

#include <chrono>

namespace LenovoLegionDaemon::Kit {

SysFsDataProviderIGPUFrequency::SysFsDataProviderIGPUFrequency(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

namespace {

/*
 * pp_od_clk_voltage of an APU:
 *   OD_SCLK:
 *   0:        800Mhz
 *   1:       2599Mhz
 *   OD_RANGE:
 *   SCLK:     800Mhz       2599Mhz
 */
struct AmdOverdrive
{
    uint32_t min      = 0;
    uint32_t max      = 0;
    uint32_t minLimit = 0;
    uint32_t maxLimit = 0;
};

std::optional<AmdOverdrive> parseOverdrive(const QString& text)
{
    static const QRegularExpression level(R"(^\s*([01]):\s*(\d+)\s*Mhz)",QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression range(R"(^\s*SCLK:\s*(\d+)\s*Mhz\s+(\d+)\s*Mhz)",QRegularExpression::CaseInsensitiveOption);

    AmdOverdrive overdrive;
    QString      section;
    int          found = 0;

    for(const QString& line : text.split('\n'))
    {
        if(line.trimmed().endsWith(':') && line.trimmed().startsWith("OD_"))
        {
            section = line.trimmed();
            continue;
        }

        if(section == "OD_SCLK:")
        {
            if(const auto match = level.match(line); match.hasMatch())
            {
                (match.captured(1) == "0" ? overdrive.min : overdrive.max) = match.captured(2).toUInt();
                ++found;
            }
        }
        else if(section == "OD_RANGE:")
        {
            if(const auto match = range.match(line); match.hasMatch())
            {
                overdrive.minLimit = match.captured(1).toUInt();
                overdrive.maxLimit = match.captured(2).toUInt();
                ++found;
            }
        }
    }

    if(found < 3 || overdrive.maxLimit == 0)
    {
        return std::nullopt;
    }

    return overdrive;
}

}

legion::messages::IGpuFrequency SysFsDataProviderIGPUFrequency::read() const
{
    legion::messages::IGpuFrequency frequency;

    if(!m_sysFsDriverManager->isLoaded(SysFsDriverIGpuFrequency::DRIVER_NAME))
    {
        return frequency;
    }

    const SysFsDriverIGpuFrequency::Frequency driver(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIGpuFrequency::DRIVER_NAME));

    /*
     * amdgpu (APU): the soft limits of OD_SCLK in OD_RANGE, no boost and no efficient frequency
     */
    if(driver.m_driver == "amdgpu")
    {
        const auto overdrive = parseOverdrive(getOptionalData(driver.m_overdrive).value_or(QString()));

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

        if(!driver.m_current.empty())
        {
            frequency.set_current_freq(static_cast<uint32_t>(getData(driver.m_current).trimmed().toULongLong() / 1000000));
        }

        if(const auto busy = driver.m_busy.empty() ? std::nullopt : getOptionalData(driver.m_busy); busy.has_value())
        {
            frequency.set_busy_percent(busy->trimmed().toUInt());
        }

        return frequency;
    }

    const uint32_t min = getData(driver.m_min).trimmed().toUInt();

    frequency.set_driver(driver.m_driver.toStdString());
    frequency.set_min_freq(min);
    frequency.set_max_freq(getData(driver.m_max).trimmed().toUInt());
    frequency.set_max_limit(getData(driver.m_rp0).trimmed().toUInt());

    /*
     * The lower limit is RPn, the driver may allow less (i915 with SLPC: the minimum below RPn)
     */
    frequency.set_min_limit(std::min(min,getData(driver.m_rpn).trimmed().toUInt()));

    frequency.set_boost_supported(!driver.m_boost.empty());

    if(!driver.m_boost.empty())     frequency.set_boost_freq(getData(driver.m_boost).trimmed().toUInt());
    if(!driver.m_efficient.empty()) frequency.set_efficient_freq(getData(driver.m_efficient).trimmed().toUInt());
    if(!driver.m_current.empty())   frequency.set_current_freq(getData(driver.m_current).trimmed().toUInt());

    if(const auto idle = driver.m_idle.empty() ? std::nullopt : getOptionalData(driver.m_idle); idle.has_value())
    {
        frequency.set_idle_residency_ms(idle->trimmed().toULongLong());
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

    const SysFsDriverIGpuFrequency::Frequency driver(m_sysFsDriverManager->getDriverDesriptor(SysFsDriverIGpuFrequency::DRIVER_NAME));

    /*
     * A refused write is reported like a skipped setting while a profile is applied
     */
    WriteBatch batch(*this);

    if(driver.m_driver == "amdgpu")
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
            setData(driver.m_max,frequency.max_freq());
        }
        catch(const exception_T& ex)
        {
            LOG_D(QString("iGPU max frequency, the first pass: ").append(ex.what()));
        }
    }

    if(frequency.has_min_freq())                              batch.set(driver.m_min,frequency.min_freq(),"iGPU min frequency");
    if(frequency.has_boost_freq() && !driver.m_boost.empty()) batch.set(driver.m_boost,frequency.boost_freq(),"iGPU boost frequency");
    if(frequency.has_max_freq())                              batch.set(driver.m_max,frequency.max_freq(),"iGPU max frequency");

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
    setData(driver.m_level,std::string_view("manual"));

    if(min <= current.min_limit() && max >= current.max_limit())
    {
        LOG_D("amdgpu: iGPU frequency the whole range, performance level auto");

        setData(driver.m_overdrive,std::string_view("r"));
        setData(driver.m_overdrive,std::string_view("c"));
        setData(driver.m_level,std::string_view("auto"));
        return;
    }

    LOG_D(QString("amdgpu: iGPU frequency %1 - %2 MHz, performance level manual").arg(min).arg(max));

    setData(driver.m_overdrive,QString("s 0 %1").arg(min).toStdString());
    setData(driver.m_overdrive,QString("s 1 %1").arg(max).toStdString());
    setData(driver.m_overdrive,std::string_view("c"));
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
