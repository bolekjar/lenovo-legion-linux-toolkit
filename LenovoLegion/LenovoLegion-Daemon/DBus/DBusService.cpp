// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DBusService.h"

#include "../Authorization.h"
#include "../DaemonSettingsManager.h"
#include "../DataProviderManager.h"
#include "../Modules/ModuleDataProviderAdapter.h"

#include "../LenovoLegion-PrepareBuild/Battery.pb.h"
#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"
#include "../LenovoLegion-PrepareBuild/PowerProfile.pb.h"
#include "../LenovoLegion-PrepareBuild/Profiles.pb.h"

#include <Core/LoggerHolder.h>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>

#include <algorithm>

namespace LenovoLegionDaemon {

namespace {

/*
 * Name of a power profile on D-Bus: the value without its prefix, lower case (POWER_PROFILE_QUIET -> "quiet")
 */
QString powerProfileName(int value)
{
    const auto* descriptor = legion::messages::PowerProfile::Profiles_descriptor()->FindValueByNumber(value);

    return descriptor != nullptr ? QString::fromStdString(std::string(descriptor->name())).remove("POWER_PROFILE_").toLower() : QString("unknown");
}

int powerProfileValue(const QString& name)
{
    const auto* descriptor = legion::messages::PowerProfile::Profiles_descriptor()->FindValueByName(QString("POWER_PROFILE_").append(name.toUpper()).toStdString());

    return descriptor != nullptr ? descriptor->number() : -1;
}

template<class Message>
bool read(DataProviderManager* manager,quint8 dataType,Message& message)
{
    try
    {
        const QByteArray data = manager->getDataProvider(dataType).serializeAndGetData();

        return message.ParseFromArray(data.data(),static_cast<int>(data.size()));
    }
    catch(...)
    {
        return false;
    }
}

/*
 * The message of an exception of the daemon or of a module for the error reply
 */
QString errorText(const std::exception_ptr& error)
{
    try
    {
        std::rethrow_exception(error);
    }
    catch(const bj::framework::exception::Exception& ex)
    {
        const QString text = QString::fromStdString(ex.descriptionInfo().value());
        return text.isEmpty() ? QString("Unknown error") : text;
    }
    catch(const std::exception& ex)
    {
        return QString::fromUtf8(ex.what());
    }
    catch(...)
    {
        return "Unknown error";
    }
}

}

DBusService::DBusService(DataProviderManager *dataProviderManager, QObject *parent) :
    QObject(parent),
    m_dataProviderManager(dataProviderManager)
{
    new DBusProfilesAdaptor(this);
    new DBusPowerAdaptor(this);
    new DBusNotificationsAdaptor(this);

    connect(m_dataProviderManager,&DataProviderManager::providerNotification,this,&DBusService::providerNotification);
}

DBusService::~DBusService()
{
    if(m_registered)
    {
        QDBusConnection::systemBus().unregisterObject(PATH);
        QDBusConnection::systemBus().unregisterService(SERVICE);
    }
}

bool DBusService::start()
{
    QDBusConnection bus = QDBusConnection::systemBus();

    if(!bus.isConnected())
    {
        LOG_W(QString("D-Bus: the system bus is not available, the daemon runs without D-Bus: ").append(bus.lastError().message()));
        return false;
    }

    if(!bus.registerObject(PATH,this))
    {
        LOG_W(QString("D-Bus: the object ").append(PATH).append(" can not be registered: ").append(bus.lastError().message()));
        return false;
    }

    if(!bus.registerService(SERVICE))
    {
        LOG_W(QString("D-Bus: the name ").append(SERVICE).append(" can not be owned (the policy io.github.bolekjar.LenovoLegion.conf missing?): ")
              .append(bus.lastError().message()));
        bus.unregisterObject(PATH);
        return false;
    }

    m_registered = true;
    m_onBattery  = onBattery();
    m_lowWattage = lowWattageAdapter();

    LOG_I(QString("D-Bus: ").append(SERVICE).append(" on the system bus"));
    return true;
}

bool DBusService::authorize(const QDBusContext &context)
{
    if(!context.calledFromDBus())
    {
        return true;
    }

    const QDBusReply<uint> uid = context.connection().interface()->serviceUid(context.message().service());

    if(uid.isValid() && Authorization::isAuthorized(uid.value()))
    {
        return true;
    }

    context.sendErrorReply(QDBusError::AccessDenied,QString("Only root and the members of the group ").append(Authorization::GROUP).append(" may change the settings"));
    return false;
}

void DBusService::broadcast(legion::messages::Notification_Action action)
{
    legion::messages::Notification notification;

    notification.set_action(action);

    QByteArray payload;

    payload.resize(notification.ByteSizeLong());

    if(notification.SerializeToArray(payload.data(),payload.size()))
    {
        emit m_dataProviderManager->providerNotification(payload);
    }
}

QString DBusService::activeProfile() const
{
    return DaemonSettingsManager::getInstance().activeProfile();
}

QStringList DBusService::profiles() const
{
    QStringList names;

    for(const auto& profile : DaemonSettingsManager::getInstance().profiles())
    {
        names.append(profile.name);
    }

    names.sort(Qt::CaseInsensitive);

    return names;
}

QString DBusService::powerProfile() const
{
    legion::messages::PowerProfile profile;

    if(!read(m_dataProviderManager,legion::messages::DataType::POWER_PROFILE,profile))
    {
        return "unknown";
    }

    // The effective mode (Custom shown as Custom also on the older firmware), as the GUI shows it
    return powerProfileName(profile.has_thermal_mode() ? profile.thermal_mode() : profile.current_value());
}

QStringList DBusService::supportedPowerProfiles() const
{
    legion::messages::PowerProfile profile;
    QStringList                    names;

    if(read(m_dataProviderManager,legion::messages::DataType::POWER_PROFILE,profile))
    {
        for(const auto value : profile.supported_profiles())
        {
            names.append(powerProfileName(value));
        }
    }

    return names;
}

bool DBusService::onBattery() const
{
    legion::messages::Battery battery;

    return read(m_dataProviderManager,legion::messages::DataType::BATTERY,battery) && battery.supported() && !battery.ac_online();
}

bool DBusService::lowWattageAdapter() const
{
    legion::messages::Battery battery;

    return read(m_dataProviderManager,legion::messages::DataType::BATTERY,battery) &&
           battery.power_adapter() == legion::messages::Battery::POWER_ADAPTER_CONNECTED_LOW_WATTAGE;
}

void DBusService::providerNotification(const QByteArray &payload)
{
    legion::messages::Notification notification;

    if(!m_registered || !notification.ParseFromArray(payload.data(),payload.size()))
    {
        return;
    }

    const QString profile = QString::fromStdString(std::string(notification.profile()));

    switch(notification.action())
    {
    case legion::messages::Notification::PROFILE_LOADED_AUTOMATICALLY:
    {
        const QString     reason  = QString::fromStdString(std::string(notification.reason()));
        const QStringList skipped = DaemonSettingsManager::getInstance().lastSkipped(profile);

        emit profileLoaded(profile,reason,skipped);
        emit notify(skipped.isEmpty() ? "info" : "warning",QString("Profile ").append(profile),QString("Loaded: ").append(reason));
        break;
    }
    case legion::messages::Notification::PROFILE_LOADED:
        emit profileLoaded(profile,"loaded by a client",DaemonSettingsManager::getInstance().lastSkipped(profile));
        break;
    case legion::messages::Notification::PROFILE_ACTIVE_CHANGED:
        emit activeProfileChanged(activeProfile());
        propertiesChanged(INTERFACE_PROFILES,{ { "ActiveProfile", activeProfile() } });
        break;
    case legion::messages::Notification::PROFILES_CHANGED:
        propertiesChanged(INTERFACE_PROFILES,{ { "Profiles", profiles() } });
        break;
    case legion::messages::Notification::THERMAL_MODE_CHANGE:
        emit powerProfileChanged(powerProfile());
        propertiesChanged(INTERFACE_POWER,{ { "PowerProfile", powerProfile() } });
        break;
    case legion::messages::Notification::POWER_SUPPLY_BATTERY0_CHANGE:
    case legion::messages::Notification::POWER_ADAPTER_LOW_WATTAGE:
    {
        const bool battery    = onBattery();
        const bool lowWattage = lowWattageAdapter();

        QVariantMap changed;

        if(battery != m_onBattery)
        {
            changed.insert("OnBattery",battery);
        }

        if(lowWattage != m_lowWattage)
        {
            changed.insert("LowWattageAdapter",lowWattage);
        }

        if(notification.action() == legion::messages::Notification::POWER_ADAPTER_LOW_WATTAGE)
        {
            emit notify("warning","Low wattage power adapter","The performance of the notebook is limited");
        }

        m_onBattery  = battery;
        m_lowWattage = lowWattage;

        if(!changed.isEmpty())
        {
            propertiesChanged(INTERFACE_POWER,changed);
        }
        break;
    }
    default:
        break;
    }
}

void DBusService::propertiesChanged(const QString &interface, const QVariantMap &properties)
{
    QDBusMessage signal = QDBusMessage::createSignal(PATH,"org.freedesktop.DBus.Properties","PropertiesChanged");

    signal << interface << properties << QStringList();

    QDBusConnection::systemBus().send(signal);
}


/*
 * Profiles
 */
DBusProfilesAdaptor::DBusProfilesAdaptor(DBusService *service) :
    QDBusAbstractAdaptor(service),
    m_service(service)
{
    setAutoRelaySignals(false);

    connect(service,&DBusService::profileLoaded,this,&DBusProfilesAdaptor::ProfileLoaded);
    connect(service,&DBusService::activeProfileChanged,this,&DBusProfilesAdaptor::ActiveProfileChanged);
}

QString DBusProfilesAdaptor::activeProfile() const
{
    return m_service->activeProfile();
}

QStringList DBusProfilesAdaptor::profiles() const
{
    return m_service->profiles();
}

void DBusProfilesAdaptor::Load(const QString &name)
{
    if(!DBusService::authorize(*this))
    {
        return;
    }

    LOG_I(QString("D-Bus: loading profile \"").append(name).append('"'));

    /*
     * The same request as the one of the socket (DataProviderProfiles): it sends PROFILE_LOADED, the GUI reads the
     * data again
     */
    legion::messages::ProfileCommand command;

    command.set_action(legion::messages::ProfileCommand::LOAD);
    command.set_name(name.toStdString());

    try
    {
        const std::string data = command.SerializeAsString();

        m_service->dataProviderManager()->getDataProvider(legion::messages::DataType::PROFILES).deserializeAndSetData(QByteArray::fromStdString(data));
    }
    catch(...)
    {
        sendErrorReply(QDBusError::Failed,errorText(std::current_exception()));
    }
}

void DBusProfilesAdaptor::Save(const QString &name, const QString &description)
{
    if(!DBusService::authorize(*this))
    {
        return;
    }

    LOG_I(QString("D-Bus: saving profile \"").append(name).append('"'));

    legion::messages::ProfileCommand command;

    command.set_action(legion::messages::ProfileCommand::SAVE);
    command.set_name(name.toStdString());
    command.set_description(description.toStdString());

    try
    {
        const std::string data = command.SerializeAsString();

        m_service->dataProviderManager()->getDataProvider(legion::messages::DataType::PROFILES).deserializeAndSetData(QByteArray::fromStdString(data));
    }
    catch(...)
    {
        sendErrorReply(QDBusError::Failed,errorText(std::current_exception()));
    }
}


/*
 * Power
 */
DBusPowerAdaptor::DBusPowerAdaptor(DBusService *service) :
    QDBusAbstractAdaptor(service),
    m_service(service)
{
    setAutoRelaySignals(false);

    connect(service,&DBusService::powerProfileChanged,this,&DBusPowerAdaptor::PowerProfileChanged);
}

QString DBusPowerAdaptor::powerProfile() const
{
    return m_service->powerProfile();
}

QStringList DBusPowerAdaptor::supportedPowerProfiles() const
{
    return m_service->supportedPowerProfiles();
}

bool DBusPowerAdaptor::onBattery() const
{
    return m_service->onBattery();
}

bool DBusPowerAdaptor::lowWattageAdapter() const
{
    return m_service->lowWattageAdapter();
}

void DBusPowerAdaptor::SetPowerProfile(const QString &name)
{
    if(!DBusService::authorize(*this))
    {
        return;
    }

    const int value = powerProfileValue(name);

    legion::messages::PowerProfile current;

    if(!read(m_service->dataProviderManager(),legion::messages::DataType::POWER_PROFILE,current))
    {
        sendErrorReply(QDBusError::NotSupported,"The power profile is not available (no Lenovo Legion driver)");
        return;
    }

    if(value < 0 || std::find(current.supported_profiles().begin(),current.supported_profiles().end(),value) == current.supported_profiles().end())
    {
        sendErrorReply(QDBusError::InvalidArgs,QString("Power profile ").append(name).append(" is not supported, supported: ").append(m_service->supportedPowerProfiles().join(", ")));
        return;
    }

    if(std::find(current.ac_required_profiles().begin(),current.ac_required_profiles().end(),value) != current.ac_required_profiles().end())
    {
        sendErrorReply(QDBusError::Failed,QString("Power profile ").append(name).append(" needs the charger"));
        return;
    }

    LOG_I(QString("D-Bus: power profile ").append(name));

    try
    {
        legion::messages::PowerProfile request;

        request.set_current_value(static_cast<legion::messages::PowerProfile::Profiles>(value));

        DataProvider& provider = m_service->dataProviderManager()->getDataProvider(legion::messages::DataType::POWER_PROFILE);

        provider.deserializeAndSetData(QByteArray::fromStdString(request.SerializeAsString()));

        /*
         * The same as a change by the GUI: the active profile is checked, the clients read the data again (the own
         * write of the module sends no event)
         */
        if(auto* module = dynamic_cast<ModuleDataProviderAdapter*>(&provider))
        {
            DaemonSettingsManager::getInstance().moduleChanged(m_service->dataProviderManager(),*module);
        }

        m_service->broadcast(legion::messages::Notification::THERMAL_MODE_CHANGE);
    }
    catch(...)
    {
        sendErrorReply(QDBusError::Failed,errorText(std::current_exception()));
    }
}


/*
 * Notifications
 */
DBusNotificationsAdaptor::DBusNotificationsAdaptor(DBusService *service) :
    QDBusAbstractAdaptor(service)
{
    setAutoRelaySignals(false);

    connect(service,&DBusService::notify,this,&DBusNotificationsAdaptor::Notify);
}

}
