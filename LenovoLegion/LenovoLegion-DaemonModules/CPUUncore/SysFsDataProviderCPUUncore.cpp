// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "SysFsDataProviderCPUUncore.h"

#include <Drivers/SysFsDriverCPUIntelUncore.h>

#include <KitLog.h>

namespace LenovoLegionDaemon::Kit {

SysFsDataProviderCPUUncore::SysFsDataProviderCPUUncore(SysFsDriverManager* sysFsDriverManager) : SysFsDataProvider(sysFsDriverManager,dataType) {}

legion::messages::CPUUncore SysFsDataProviderCPUUncore::read() const
{
    legion::messages::CPUUncore uncore;

    const auto driver = m_sysFsDriverManager->find<SysFsDriverCPUIntelUncore>();

    if(!driver || driver->domains().empty())
    {
        return uncore;
    }

    const auto& domain = driver->domains().front();

    uncore.set_min_freq(domain.minFreq());
    uncore.set_max_freq(domain.maxFreq());
    uncore.set_min_limit(domain.minLimit());
    uncore.set_max_limit(domain.maxLimit());

    if(domain.hasCurrentFreq())
    {
        uncore.set_current_freq(domain.currentFreq());
    }

    return uncore;
}

QByteArray SysFsDataProviderCPUUncore::serializeAndGetData()
{
    LOG_T(__PRETTY_FUNCTION__);

    return serializeMessage(read());
}

QByteArray SysFsDataProviderCPUUncore::deserializeAndSetData(const QByteArray &data)
{
    legion::messages::CPUUncore uncore = parseMessage<legion::messages::CPUUncore>(data);

    LOG_T(__PRETTY_FUNCTION__);

    settable(uncore,Origin::REQUEST);

    const auto driver = m_sysFsDriverManager->find<SysFsDriverCPUIntelUncore>();

    if(!driver || (!uncore.has_min_freq() && !uncore.has_max_freq()))
    {
        return {};
    }

    /*
     * The kernel keeps min <= max: max, min and max again (the order of the new values is not known, the first max may
     * be refused), all domains; a refused domain does not stop the others
     */
    WriteBatch batch(*this);

    for(const auto& domain : driver->domains())
    {
        const QString& name = domain.name();

        if(uncore.has_max_freq())
        {
            try
            {
                domain.setMaxFreq(uncore.max_freq());
            }
            catch(const exception_T& ex)
            {
                LOG_D(QString("Uncore ").append(name).append(" max frequency, the first pass: ").append(ex.what()));
            }
        }

        if(uncore.has_min_freq()) batch.run(QString("uncore ").append(name).append(" min frequency"),[&] { domain.setMinFreq(uncore.min_freq()); });
        if(uncore.has_max_freq()) batch.run(QString("uncore ").append(name).append(" max frequency"),[&] { domain.setMaxFreq(uncore.max_freq()); });
    }

    batch.finish();
    return {};
}

QByteArray SysFsDataProviderCPUUncore::settableData(const QByteArray &data, Origin origin)
{
    return settableMessage<legion::messages::CPUUncore>(data,[this,origin](legion::messages::CPUUncore& uncore) { settable(uncore,origin); });
}

void SysFsDataProviderCPUUncore::settable(legion::messages::CPUUncore &uncore, Origin origin) const
{
    /*
     * Read-only values; min and max in the limits of the hardware and min <= max
     */
    uncore.clear_current_freq();
    uncore.clear_min_limit();
    uncore.clear_max_limit();

    const legion::messages::CPUUncore current = read();

    if(!current.has_max_limit())
    {
        if(uncore.has_min_freq() || uncore.has_max_freq())
        {
            skipField(origin,"intel uncore frequency","driver not available");
        }

        uncore.Clear();
        return;
    }

    const uint32_t min = uncore.has_min_freq() ? uncore.min_freq() : current.min_freq();
    const uint32_t max = uncore.has_max_freq() ? uncore.max_freq() : current.max_freq();
    const QString  range = QString("range <%1,%2> kHz, min <= max").arg(current.min_limit()).arg(current.max_limit());

    if(min < current.min_limit() || min > current.max_limit() || max < current.min_limit() || max > current.max_limit() || min > max)
    {
        skipField(origin,QString("intel uncore frequency min=%1 max=%2").arg(min).arg(max),range);
        uncore.clear_min_freq();
        uncore.clear_max_freq();
    }
}

}
