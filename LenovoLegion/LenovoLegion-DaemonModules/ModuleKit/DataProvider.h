// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

/*
 * Data provider of a daemon module. Same interface as the daemon DataProvider, without QObject:
 *  - dataProviderEvent() is a plain method ("emit dataProviderEvent(...)" still works) delivered to the module,
 *  - startTimer()/killTimer()/timerEvent() use timers of the framework (IModuleHost::addTimer),
 *  - watchChanges() reads a state periodically and tells its changes (the kernel does not, e.g. cpufreq).
 *
 * Settable data: rules which fields of the message can be written to the hardware are only in
 * settableData(). deserializeAndSetData() writes only settableData(request,REQUEST) and saving of
 * the settings stores only settableData(current state,STATE), so a read-only or invalid value
 * (e.g. SMT control "notsupported") is neither written nor saved.
 */

#include "SysFsDriver.h"
#include "KitMessage.h"
#include "LimitFields.h"

#include <IModuleHost.h>

#include <QByteArray>
#include <QStringList>
#include <QTimerEvent>
#include <QtTypes>

#include <google/protobuf/message.h>
#include <google/protobuf/util/message_differencer.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace LenovoLegionDaemon::Kit {

class DataProvider
{
public:

    using exception_T = ProviderException;

    enum ERROR_CODES : int {
        INVALID_DATA                        = -1,
        SERIALIZE_ERROR                     = -2
    };

    struct SubsystemEvent
    {
        enum Action : int
        {
            CHANGED         = 0,
        };

        quint8  m_dataType;
        Action  m_action;
        QString m_DataProviderSpecificEventType;
        QString m_DataProviderSpecificEventValue;
    };

    using EventSink = std::function<void(const SubsystemEvent& event)>;

    /*
     * Origin of the message checked by settableData()
     */
    enum class Origin
    {
        REQUEST,    // set request (client, saved settings, profile), skipped field is a warning
        STATE,      // current state read from the hardware (saving of the settings)
        CHECK       // saved settings checked without applying them (IModule::checkSettings), skipped field is reported;
                    // conditions changed by the settings themselves (a CPU switched on by them) are not checked
    };

public:

    explicit DataProvider(quint8 dataType);
    virtual ~DataProvider();

    DataProvider(const DataProvider&)            = delete;
    DataProvider& operator=(const DataProvider&) = delete;

    virtual QByteArray serializeAndGetData()                            { return {}; }
    virtual QByteArray serializeAndGetData(const QByteArray&)           { return {}; }
    virtual QByteArray deserializeAndSetData(const QByteArray&)         { return {}; }

    /*
     * Only the fields of the message which can be set in the current hardware state,
     * read-only fields are removed silently, invalid values are removed and logged (skipField)
     */
    virtual QByteArray settableData(const QByteArray& data,Origin)      { return data; }

    virtual void init()                                                 {}
    virtual void clean()                                                {}

    virtual void kernelEventHandler(const SysFsDriver::SubsystemEvent&) {}

    /*
     * Connection to the framework (set by ProviderModule before init)
     */
    void attach(Module::IModuleHost* host,EventSink sink);

protected:

    /*
     * Field removed by settableData(): warning for a request, debug for the current state; a request of the saved
     * settings or of a profile and a check are reported to the framework (one summary, IModuleHost::reportSkipped) and
     * logged as debug
     */
    void skipField(Origin origin,const QString& field,const QString& reason) const;

    /*
     * A value which was not set reported to the framework (IModuleHost::reportSkipped): true while the saved settings or
     * a profile are applied (collected for the summary and the user), false otherwise
     */
    bool reportSkipped(const QString& field,const QString& reason) const;

    /*
     * Limit with descriptors per power mode (CPUPower::Limit, GPUPower::Limit): descriptors are read-only and removed,
     * value must be supported in the mode and must be one of its steps (if any) or within <min_value,max_value>.
     * Descriptors are taken from the current state (request contains only the value).
     * Returns false if the limit has no settable value (caller clears the limit).
     */
    template<class Limit>
    bool settableLimit(Limit& limit,const Limit& current,int mode,Origin origin,const QString& field) const
    {
        const auto& descriptors = current.mode_descriptor_map();

        limit.clear_mode_descriptor_map();

        if(!limit.has_current_value())
        {
            return false;
        }

        const auto    value = limit.current_value();
        const QString name  = QString(field).append('=').append(QString::number(value));
        const auto    it    = descriptors.find(mode);

        if(it == descriptors.end() || it->second.supported() == 0)
        {
            skipField(origin,name,QString("not supported in power mode ").append(QString::number(mode)));
            return false;
        }

        const auto& descriptor = it->second;

        if(descriptor.steps_size() > 0)
        {
            if(std::find(descriptor.steps().begin(),descriptor.steps().end(),value) == descriptor.steps().end())
            {
                QStringList steps;

                for(const auto step : descriptor.steps())
                {
                    steps.append(QString::number(step));
                }

                skipField(origin,name,QString("allowed values: ").append(steps.join(',')));
                return false;
            }
        }
        else if(value < descriptor.min_value() || value > descriptor.max_value())
        {
            skipField(origin,name,QString("range <").append(QString::number(descriptor.min_value())).append(',').append(QString::number(descriptor.max_value())).append('>'));
            return false;
        }

        return true;
    }

    /*
     * settableLimit() of all limits of the message (the fields of the type Message::Limit, in the order of the field
     * numbers), a limit without a settable value is removed
     */
    template<class Message>
    void settableLimits(Message& message,const Message& current,int mode,Origin origin) const
    {
        LimitFields::forEach<Message>([&](int number) {
            if(!LimitFields::limit(message,number))
            {
                return;
            }

            const auto* hardware = LimitFields::limit(current,number);

            if(!settableLimit(*LimitFields::mutableLimit(message,number),hardware ? *hardware : Message::Limit::default_instance(),mode,origin,
                              QString::fromStdString(LimitFields::name<Message>(number))))
            {
                message.GetReflection()->ClearField(&message,LimitFields::requiredField<Message>(number));
            }
        });
    }

    /*
     * settableData() of a typed message: parse, filter(message), serialize
     */
    template<class Message,class Filter>
    static QByteArray settableMessage(const QByteArray& data,Filter&& filter)
    {
        Message message = parseMessage<Message>(data);

        filter(message);

        return serializeMessage(message);
    }

    /*
     * Provider event, delivered to the module
     */
    void dataProviderEvent(const SubsystemEvent& event);

    /*
     * Timers of the framework, timerEvent() is called from the daemon event loop
     */
    int  startTimer(std::chrono::milliseconds interval);
    void killTimer(int timerId);

    virtual void timerEvent(QTimerEvent*)                               {}

    /*
     * Watch of a state which the kernel does not tell (no uevent, no sysfs_notify: cpufreq, intel_pstate, amd-pstate),
     * changed also by another program (tuned, power-profiles-daemon) or by the kernel (the turbo limits the frequencies):
     * read every interval, compared with the last state (without the ignored fields), a difference is the event CHANGED
     * (the notification of the module). read: the state (may do its steps first, e.g. refresh the driver; nothing or
     * an exception: not compared this time). rememberWatched() after an own write: its state is not a change.
     */
    using WatchRead = std::function<std::unique_ptr<google::protobuf::Message>()>;

    void watchChanges(std::chrono::milliseconds interval,WatchRead read,const std::vector<const google::protobuf::FieldDescriptor*>& ignored = {});
    void rememberWatched();
    void stopWatching();

public:

    const quint8  m_dataType;

private:

    Module::IModuleHost*                m_host = nullptr;
    EventSink                           m_sink;
    std::map<int,Module::TimerId>       m_timers;
    int                                 m_nextTimerId = 1;

    // A timer of the framework with its own callback (not timerEvent)
    int addTimer(std::chrono::milliseconds interval,std::function<void()> callback);

    // The watch of the state (watchChanges)
    void checkWatched();

    WatchRead                                                   m_watchRead;
    std::unique_ptr<google::protobuf::Message>                  m_watched;
    std::unique_ptr<google::protobuf::util::MessageDifferencer> m_watchDifferencer;
    int                                                         m_watchTimer = -1;
};

}
