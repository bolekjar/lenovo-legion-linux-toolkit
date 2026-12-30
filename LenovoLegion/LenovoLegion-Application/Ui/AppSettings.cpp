// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "AppSettings.h"

#include "../Settings.h"

#include <Core/LoggerHolder.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QProcessEnvironment>
#include <QUrl>

namespace LenovoLegionGui {

namespace {

// The agent of the user on the session bus (AgentApplication::AGENT_SERVICE)
constexpr const char* AGENT_SERVICE   = "io.github.bolekjar.LenovoLegion.Agent";
constexpr const char* AGENT_PATH      = "/io/github/bolekjar/LenovoLegion/Agent";
constexpr const char* AGENT_INTERFACE = "io.github.bolekjar.LenovoLegion.Agent";

}

std::function<void ()> AppSettings::s_reconnect;

AppSettings::AppSettings(QObject *parent) :
    QObject(parent)
{
    /*
     * Changes from other places (reset, another page) are shown too
     */
    connect(ApplicationSettings::instance(),&ApplicationSettings::settingChanged,this,&AppSettings::changed);
    connect(ApplicationSettings::instance(),&ApplicationSettings::themeChanged,this,&AppSettings::changed);

    /*
     * The agent on the session bus: started, stopped
     */
    auto* agent = new QDBusServiceWatcher(AGENT_SERVICE,QDBusConnection::sessionBus(),
                                          QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration,this);

    connect(agent,&QDBusServiceWatcher::serviceRegistered,this,&AppSettings::agentRunningChanged);
    connect(agent,&QDBusServiceWatcher::serviceUnregistered,this,&AppSettings::agentRunningChanged);
}

bool AppSettings::agentRunning() const
{
    const QDBusConnection bus = QDBusConnection::sessionBus();

    return bus.isConnected() && bus.interface()->isServiceRegistered(AGENT_SERVICE);
}

bool AppSettings::startMinimized() const
{
    bool value = false;
    ApplicationSettings::instance()->loadStartMinimized(value);
    return value;
}

bool AppSettings::minimizeToTray() const
{
    bool value = false;
    ApplicationSettings::instance()->loadMinimizeToTray(value);
    return value;
}

bool AppSettings::debugLogging() const
{
    bool value = false;
    ApplicationSettings::instance()->loadAppDebugLogging(value);
    return value;
}

bool AppSettings::traceLogging() const
{
    bool value = false;
    ApplicationSettings::instance()->loadAppTraceLogging(value);
    return value;
}

int AppSettings::theme() const
{
    ApplicationSettings::ThemeType value = ApplicationSettings::ThemeType::NoTheme;
    ApplicationSettings::instance()->loadStylesheetTheme(value);
    return static_cast<int>(value);
}

namespace {

const char* const AGENT_AUTOSTART = "lenovo-legion-agent.desktop";

QString agentOverride()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).filePath(QString("autostart/").append(AGENT_AUTOSTART));
}

}

namespace {

QString profileCommands()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).filePath("LenovoLegion/profile-commands.conf");
}

// The name of the profile percent encoded (the same as the agent): "/" would be a group of QSettings
QString profileCommandKey(const QString& profile)
{
    return QString("Commands/").append(QString::fromLatin1(QUrl::toPercentEncoding(profile)));
}

QString notificationSettings()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).filePath("LenovoLegion/notifications.conf");
}

}

bool AppSettings::notificationEnabled(const QString &category) const
{
    const QSettings settings(notificationSettings(),QSettings::IniFormat);

    return settings.value(QString("Categories/").append(category),category != "charger").toBool();
}

void AppSettings::setNotificationEnabled(const QString &category, bool value)
{
    if(value == notificationEnabled(category))
    {
        return;
    }

    QSettings settings(notificationSettings(),QSettings::IniFormat);

    settings.setValue(QString("Categories/").append(category),value);
    settings.sync();

    emit changed();
}

QString AppSettings::profileCommand(const QString &profile) const
{
    const QSettings settings(profileCommands(),QSettings::IniFormat);

    return settings.value(profileCommandKey(profile)).toString();
}

void AppSettings::setProfileCommand(const QString &profile, const QString &command)
{
    if(profile.isEmpty() || command.trimmed() == profileCommand(profile).trimmed())
    {
        return;
    }

    QSettings settings(profileCommands(),QSettings::IniFormat);

    if(command.trimmed().isEmpty())
    {
        settings.remove(profileCommandKey(profile));
    }
    else
    {
        settings.setValue(profileCommandKey(profile),command.trimmed());
    }

    settings.sync();

    emit changed();
}

void AppSettings::runProfileCommand(const QString &profile, const QString &command)
{
    if(!agentRunning())
    {
        emit profileCommandStarted(profile,"the agent is not running (Settings, desktop notifications), the commands do not run");
        return;
    }

    QDBusMessage call = QDBusMessage::createMethodCall(AGENT_SERVICE,AGENT_PATH,AGENT_INTERFACE,"RunCommand");

    call << profile << command;

    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call),this);

    connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,profile](QDBusPendingCallWatcher* pending) {
        const QDBusPendingReply<QString> reply = *pending;

        emit profileCommandStarted(profile,reply.isError() ? reply.error().message() : reply.value());
        pending->deleteLater();
    });
}

void AppSettings::pruneProfileCommands(const QStringList &profiles)
{
    QSettings settings(profileCommands(),QSettings::IniFormat);

    settings.beginGroup("Commands");

    const QStringList keys = settings.childKeys();
    bool              removed = false;

    for(const QString& key : keys)
    {
        const QString profile = QUrl::fromPercentEncoding(key.toLatin1());

        if(!profiles.contains(profile))
        {
            LOG_I(QString("The command of the profile ").append(profile).append(" removed, the profile does not exist any more"));
            settings.remove(key);
            removed = true;
        }
    }

    settings.endGroup();

    if(removed)
    {
        settings.sync();
        emit changed();
    }
}

bool AppSettings::desktopNotifications() const
{
    if(!QFileInfo::exists(agentOverride()))
    {
        return true;
    }

    QSettings entry(agentOverride(),QSettings::IniFormat);

    return !entry.value("Desktop Entry/Hidden",false).toBool() && entry.value("Desktop Entry/X-GNOME-Autostart-enabled",true).toBool();
}

void AppSettings::setDesktopNotifications(bool value)
{
    if(value == desktopNotifications())
    {
        return;
    }

    if(value)
    {
        /*
         * The system entry applies again; the agent is started now (otherwise at the next login)
         */
        QFile::remove(agentOverride());
        startAgent();
    }
    else
    {
        /*
         * The standard override of an XDG autostart entry: the running agent shows nothing more, it is not started
         * at the next login
         */
        QDir().mkpath(QFileInfo(agentOverride()).absolutePath());

        QFile file(agentOverride());

        if(file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            file.write("[Desktop Entry]\nType=Application\nName=Lenovo Legion Notifications\nHidden=true\n");
        }
        else
        {
            LOG_W(QString("Unable to write ").append(agentOverride()));
        }
    }

    emit changed();
}

void AppSettings::setStartMinimized(bool value)
{
    if(value != startMinimized())
    {
        ApplicationSettings::instance()->saveStartMinimized(value);
    }
}

void AppSettings::setMinimizeToTray(bool value)
{
    if(value != minimizeToTray())
    {
        ApplicationSettings::instance()->saveMinimizeToTray(value);
    }
}

void AppSettings::setDebugLogging(bool value)
{
    if(value != debugLogging())
    {
        ApplicationSettings::instance()->saveAppDebugLogging(value);
    }
}

void AppSettings::setTraceLogging(bool value)
{
    if(value != traceLogging())
    {
        ApplicationSettings::instance()->saveAppTraceLogging(value);
    }
}

void AppSettings::setTheme(int value)
{
    if(value < static_cast<int>(ApplicationSettings::ThemeType::NoTheme) || value > static_cast<int>(ApplicationSettings::ThemeType::DarkTheme))
    {
        LOG_W(QString("Invalid theme ").append(QString::number(value)).append(", ignored"));
        return;
    }

    if(value != theme())
    {
        ApplicationSettings::instance()->saveStylesheetTheme(static_cast<ApplicationSettings::ThemeType>(value));
    }
}

void AppSettings::startAgent()
{
    QProcess::startDetached(QDir(QCoreApplication::applicationDirPath()).filePath("LenovoLegion-Agent"),{});
}

void AppSettings::resetToDefaults()
{
    ApplicationSettings::instance()->resetToDefaults();
}

void AppSettings::reconnectDaemon()
{
    if(!s_reconnect)
    {
        LOG_W("Reconnect to the daemon is not available");
        return;
    }

    s_reconnect();
}

void AppSettings::setReconnect(const std::function<void ()> &reconnect)
{
    s_reconnect = reconnect;
}

}
