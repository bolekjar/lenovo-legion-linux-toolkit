// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DesktopPowerProfile.h"

#include "DaemonSettingsManager.h"
#include "DataProviderManager.h"
#include "DBus/DBusService.h"
#include "Modules/ModuleDataProviderAdapter.h"

#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"
#include "../LenovoLegion-PrepareBuild/Notification.pb.h"
#include "../LenovoLegion-PrepareBuild/PowerProfile.pb.h"

#include <Core/LoggerHolder.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QTimer>

#include <algorithm>

namespace LenovoLegionDaemon {

namespace {

using legion::messages::PowerProfile;

// The D-Bus API of the power profiles: the current one first, the older one of power-profiles-daemon before 0.20
struct Api {
    const char* service;
    const char* path;
    const char* interface;
};

constexpr Api APIS[] = {
    { "org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles" },
    { "net.hadess.PowerProfiles",             "/net/hadess/PowerProfiles",             "net.hadess.PowerProfiles" },
};

constexpr const char* PROPERTIES = "org.freedesktop.DBus.Properties";
constexpr int         TIMEOUT_MS = 2000;

// The power profiles of the desktop and the power modes they set
constexpr std::pair<const char*,PowerProfile::Profiles> PROFILES[] = {
    { "power-saver", PowerProfile::POWER_PROFILE_QUIET },
    { "balanced",    PowerProfile::POWER_PROFILE_BALANCED },
    { "performance", PowerProfile::POWER_PROFILE_PERFORMANCE },
};

// The power modes of performance besides Performance
constexpr PowerProfile::Profiles PERFORMANCE_MODES[] = { PowerProfile::POWER_PROFILE_EXTREME, PowerProfile::POWER_PROFILE_CUSTOM };

// The programs which provide the API and write the power mode themselves (process names of smart_fan/last_writer)
constexpr const char* API_PROGRAMS[] = { "power-profiles-daemon", "tuned", "tuned-ppd", "tlp-pd", "tlp" };

DesktopPowerProfile* s_instance = nullptr;

QString modeName(int mode)
{
    const auto* value = legion::messages::PowerProfile_Profiles_descriptor()->FindValueByNumber(mode);

    return value != nullptr ? QString::fromStdString(std::string(value->name())).remove("POWER_PROFILE_").toLower() : QString::number(mode);
}

bool readPowerProfile(DataProviderManager* dataProviderManager,PowerProfile& profile)
{
    try {
        const QByteArray data = dataProviderManager->getDataProvider(legion::messages::DataType::POWER_PROFILE).serializeAndGetData();

        return profile.ParseFromArray(data.data(),data.size());
    } catch (...) {
        return false;
    }
}

}

DesktopPowerProfile::DesktopPowerProfile(DataProviderManager* dataProviderManager,DBusService* dbusService,QObject* parent) :
    QObject(parent),
    m_dataProviderManager(dataProviderManager),
    m_dbusService(dbusService),
    m_settle(new QTimer(this))
{
    s_instance = this;

    m_settle->setSingleShot(true);
    m_settle->setInterval(SETTLE);

    connect(m_settle,&QTimer::timeout,this,&DesktopPowerProfile::syncDesktop);
    connect(m_dataProviderManager,&DataProviderManager::providerNotification,this,&DesktopPowerProfile::providerNotification);
}

DesktopPowerProfile::~DesktopPowerProfile()
{
    if(s_instance == this)
    {
        s_instance = nullptr;
    }
}

DesktopPowerProfile* DesktopPowerProfile::instance()
{
    return s_instance;
}

bool DesktopPowerProfile::apiProgram(const QString& name)
{
    return std::any_of(std::begin(API_PROGRAMS),std::end(API_PROGRAMS),[&name](const char* program) { return name == program; });
}

QString DesktopPowerProfile::desktopProfile(int powerMode)
{
    for(const auto& [profile,mode] : PROFILES)
    {
        if(mode == powerMode)
        {
            return profile;
        }
    }

    return std::find(std::begin(PERFORMANCE_MODES),std::end(PERFORMANCE_MODES),powerMode) != std::end(PERFORMANCE_MODES) ? QString("performance") : QString();
}

void DesktopPowerProfile::update()
{
    const bool enabled = DaemonSettingsManager::getInstance().getDaemonSettings().desktop_power_profile();

    if(enabled == m_enabled)
    {
        return;
    }

    m_enabled      = enabled;
    m_failedLogged = false;

    LOG_I(QString("Desktop power profile: ").append(enabled ? "follows the power mode and sets it" : "not followed"));

    connectApi(enabled);

    // The desktop set to the power mode at once
    if(enabled)
    {
        m_settle->start();
    }
    else
    {
        m_settle->stop();
    }
}

void DesktopPowerProfile::connectApi(bool connect)
{
    QDBusConnection bus = QDBusConnection::systemBus();

    if(connect == m_connected || !bus.isConnected())
    {
        return;
    }

    for(const Api& api : APIS)
    {
        if(connect)
        {
            bus.connect(api.service,api.path,PROPERTIES,"PropertiesChanged",this,SLOT(propertiesChanged(QString,QVariantMap,QStringList)));
        }
        else
        {
            bus.disconnect(api.service,api.path,PROPERTIES,"PropertiesChanged",this,SLOT(propertiesChanged(QString,QVariantMap,QStringList)));
        }
    }

    m_connected = connect;
}

void DesktopPowerProfile::propertiesChanged(const QString& interface,const QVariantMap& changed,const QStringList&)
{
    if(!m_enabled || !changed.contains("ActiveProfile") ||
       std::none_of(std::begin(APIS),std::end(APIS),[&interface](const Api& api) { return interface == api.interface; }))
    {
        return;
    }

    desktopChanged(changed.value("ActiveProfile").toString());
}

void DesktopPowerProfile::providerNotification(const QByteArray& payload)
{
    legion::messages::Notification notification;

    if(!m_enabled || !notification.ParseFromArray(payload.data(),payload.size()))
    {
        return;
    }

    if(notification.action() == legion::messages::Notification::THERMAL_MODE_CHANGE)
    {
        m_settle->start();
    }
    else if(notification.action() == legion::messages::Notification::POWER_MODE_REFUSED &&
            apiProgram(QString::fromStdString(notification.power_mode_writer())))
    {
        // The widget of the desktop (the program keeps its profile), or its start: the desktop set to the power mode
        if(notification.power_mode_writer_starting())
        {
            LOG_I(QString("Desktop power profile: %1 starting restores its profile, the desktop set to the power mode")
                      .arg(QString::fromStdString(notification.power_mode_writer())));
            m_settle->start();
        }
        else
        {
            setPowerMode(static_cast<int>(notification.power_mode()),QString("the desktop by %1").arg(QString::fromStdString(notification.power_mode_writer())));
        }
    }
}

void DesktopPowerProfile::desktopChanged(const QString& profile)
{
    const auto found = std::find_if(std::begin(PROFILES),std::end(PROFILES),[&profile](const auto& entry) { return profile == entry.first; });

    if(found != std::end(PROFILES))
    {
        setPowerMode(found->second,QString("desktop power profile %1").arg(profile));
    }
}

void DesktopPowerProfile::setPowerMode(int mode,const QString& why)
{
    PowerProfile current;

    // The power mode is of that profile already (also the echo of syncDesktop)
    if(!readPowerProfile(m_dataProviderManager,current) || current.current_value() == mode ||
       (desktopProfile(current.current_value()) == desktopProfile(mode) && !desktopProfile(mode).isEmpty()))
    {
        return;
    }

    if(std::find(current.supported_profiles().begin(),current.supported_profiles().end(),mode) == current.supported_profiles().end() ||
       std::find(current.ac_required_profiles().begin(),current.ac_required_profiles().end(),mode) != current.ac_required_profiles().end())
    {
        LOG_I(QString("Desktop power profile: the power mode %1 of %2 is not available now, the desktop set back").arg(modeName(mode),why));
        m_settle->start();
        return;
    }

    LOG_I(QString("Desktop power profile: power mode %1 (%2)").arg(modeName(mode),why));

    try
    {
        PowerProfile request;

        request.set_current_value(static_cast<PowerProfile::Profiles>(mode));

        DataProvider& provider = m_dataProviderManager->getDataProvider(legion::messages::DataType::POWER_PROFILE);

        provider.deserializeAndSetData(QByteArray::fromStdString(request.SerializeAsString()));

        // The same as a change by a client: the active profile is checked, the clients read the data again
        if(auto* module = dynamic_cast<ModuleDataProviderAdapter*>(&provider))
        {
            DaemonSettingsManager::getInstance().moduleChanged(m_dataProviderManager,*module);
        }

        legion::messages::Notification notification;

        notification.set_action(legion::messages::Notification::THERMAL_MODE_CHANGE);
        notification.set_power_mode_source(legion::messages::Notification::POWER_MODE_SOURCE_DAEMON);

        m_dbusService->broadcast(notification);
    }
    catch(const std::exception& exception)
    {
        LOG_W(QString("Desktop power profile: the power mode %1 (%2) can not be set: %3").arg(modeName(mode),why,exception.what()));
    }
    catch(...)
    {
        LOG_W(QString("Desktop power profile: the power mode %1 (%2) can not be set").arg(modeName(mode),why));
    }
}

void DesktopPowerProfile::syncDesktop()
{
    PowerProfile current;

    if(!m_enabled || !readPowerProfile(m_dataProviderManager,current))
    {
        return;
    }

    const QString desired = desktopProfile(current.current_value());

    // Extreme, Custom: the program would write performance (another mode: refused), the desktop stays
    if(desired.isEmpty() || std::find(std::begin(PERFORMANCE_MODES),std::end(PERFORMANCE_MODES),current.current_value()) != std::end(PERFORMANCE_MODES))
    {
        return;
    }

    QStringList  available;
    const auto   active = activeProfile(&available);

    if(!active.has_value())
    {
        failed("the power profiles of the desktop are not available (power-profiles-daemon, tuned-ppd or tlp-pd not running)");
        return;
    }

    if(*active == desired || (!available.isEmpty() && !available.contains(desired)))
    {
        m_failedLogged = false;
        return;
    }

    if(QString error; !setActiveProfile(desired,error))
    {
        failed(QString("the power profile of the desktop can not be set to %1: %2").arg(desired,error));
        return;
    }

    m_failedLogged = false;

    LOG_I(QString("Desktop power profile: set to %1 (power mode %2, was %3)").arg(desired,modeName(current.current_value()),*active));
}

std::optional<QString> DesktopPowerProfile::activeProfile(QStringList* available)
{
    QDBusConnection bus = QDBusConnection::systemBus();

    for(const Api& api : APIS)
    {
        QDBusMessage get = QDBusMessage::createMethodCall(api.service,api.path,PROPERTIES,"Get");

        get << QString(api.interface) << QString("ActiveProfile");

        const QDBusMessage reply = bus.call(get,QDBus::Block,TIMEOUT_MS);

        if(reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        {
            continue;
        }

        if(available != nullptr)
        {
            QDBusMessage profiles = QDBusMessage::createMethodCall(api.service,api.path,PROPERTIES,"Get");

            profiles << QString(api.interface) << QString("Profiles");

            // aa{sv}: the dictionaries of the profiles, their names in "Profile"
            if(const QDBusMessage list = bus.call(profiles,QDBus::Block,TIMEOUT_MS); list.type() == QDBusMessage::ReplyMessage && !list.arguments().isEmpty())
            {
                const QDBusArgument argument = list.arguments().at(0).value<QDBusVariant>().variant().value<QDBusArgument>();

                argument.beginArray();

                while(!argument.atEnd())
                {
                    QVariantMap profile;

                    argument >> profile;
                    *available << profile.value("Profile").toString();
                }

                argument.endArray();
            }
        }

        return reply.arguments().at(0).value<QDBusVariant>().variant().toString();
    }

    return std::nullopt;
}

bool DesktopPowerProfile::setActiveProfile(const QString& profile,QString& error)
{
    QDBusConnection bus = QDBusConnection::systemBus();

    for(const Api& api : APIS)
    {
        QDBusMessage set = QDBusMessage::createMethodCall(api.service,api.path,PROPERTIES,"Set");

        set << QString(api.interface) << QString("ActiveProfile") << QVariant::fromValue(QDBusVariant(profile));

        const QDBusMessage reply = bus.call(set,QDBus::Block,TIMEOUT_MS);

        if(reply.type() == QDBusMessage::ReplyMessage)
        {
            return true;
        }

        error = reply.errorMessage();
    }

    return false;
}

void DesktopPowerProfile::failed(const QString& what)
{
    if(!m_failedLogged)
    {
        LOG_W(QString("Desktop power profile: ").append(what));
        m_failedLogged = true;
    }
}

}
