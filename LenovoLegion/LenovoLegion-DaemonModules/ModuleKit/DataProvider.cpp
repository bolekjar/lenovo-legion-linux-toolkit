// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DataProvider.h"
#include "KitLog.h"

namespace LenovoLegionDaemon::Kit {

void DataProvider::skipField(Origin origin, const QString &field, const QString &reason) const
{
    const QString message = QString(field).append(" is not settable (").append(reason).append("), skipped");

    if(origin == Origin::CHECK)
    {
        if(m_host != nullptr)
        {
            m_host->reportSkipped(field,reason);
        }

        LOG_D(QString(field).append(" would not be set (").append(reason).append(')'));
    }
    else if(origin == Origin::REQUEST && (m_host == nullptr || !m_host->reportSkipped(field,reason)))
    {
        LOG_W(message);
    }
    else
    {
        LOG_D(message);
    }
}

bool DataProvider::reportSkipped(const QString &field, const QString &reason) const
{
    return m_host != nullptr && m_host->reportSkipped(field,reason);
}

DataProvider::DataProvider(quint8 dataType) :
    m_dataType(dataType)
{}

DataProvider::~DataProvider()
{
    while(!m_timers.empty())
    {
        killTimer(m_timers.begin()->first);
    }
}

void DataProvider::attach(Module::IModuleHost *host, EventSink sink)
{
    m_host = host;
    m_sink = std::move(sink);
}

void DataProvider::dataProviderEvent(const SubsystemEvent &event)
{
    if(m_sink)
    {
        m_sink(event);
    }
}

int DataProvider::startTimer(std::chrono::milliseconds interval)
{
    const int id = m_nextTimerId;

    return addTimer(interval,[this,id] {
        QTimerEvent event(id);
        timerEvent(&event);
    });
}

int DataProvider::addTimer(std::chrono::milliseconds interval,std::function<void()> callback)
{
    if(m_host == nullptr)
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::INVALID_DATA,"Timers are not available, provider is not attached !");
    }

    const int id = m_nextTimerId++;

    m_timers[id] = m_host->addTimer(interval,std::move(callback));

    return id;
}

void DataProvider::watchChanges(std::chrono::milliseconds interval,WatchRead read,const std::vector<const google::protobuf::FieldDescriptor*>& ignored)
{
    stopWatching();

    m_watchRead        = std::move(read);
    m_watchDifferencer = std::make_unique<google::protobuf::util::MessageDifferencer>();

    for(const auto* field : ignored)
    {
        m_watchDifferencer->IgnoreField(field);
    }

    rememberWatched();

    m_watchTimer = addTimer(interval,[this] { checkWatched(); });
}

void DataProvider::rememberWatched()
{
    if(!m_watchRead)
    {
        return;
    }

    try
    {
        if(auto current = m_watchRead())
        {
            m_watched = std::move(current);
        }
    }
    catch(const std::exception& ex)
    {
        LOG_D(QString("Watched state not read: ").append(ex.what()));
    }
}

void DataProvider::stopWatching()
{
    if(m_watchTimer != -1)
    {
        killTimer(m_watchTimer);
        m_watchTimer = -1;
    }

    m_watchRead = {};
    m_watched.reset();
}

void DataProvider::checkWatched()
{
    std::unique_ptr<google::protobuf::Message> current;

    try
    {
        current = m_watchRead();
    }
    catch(const std::exception& ex)
    {
        LOG_D(QString("Watched state not read: ").append(ex.what()));
        return;
    }

    if(current == nullptr)
    {
        return;
    }

    // The first state (not readable at the start)
    if(m_watched == nullptr)
    {
        m_watched = std::move(current);
        return;
    }

    if(m_watchDifferencer->Compare(*current,*m_watched))
    {
        return;
    }

    m_watched = std::move(current);

    LOG_D(QString("Data type %1: the state changed").arg(m_dataType));

    dataProviderEvent(SubsystemEvent {
        .m_dataType                         = m_dataType,
        .m_action                           = SubsystemEvent::Action::CHANGED,
        .m_DataProviderSpecificEventType    = {},
        .m_DataProviderSpecificEventValue   = {}
    });
}

void DataProvider::killTimer(int timerId)
{
    const auto it = m_timers.find(timerId);

    if(it == m_timers.end())
    {
        return;
    }

    if(m_host != nullptr)
    {
        m_host->removeTimer(it->second);
    }

    m_timers.erase(it);
}

}
