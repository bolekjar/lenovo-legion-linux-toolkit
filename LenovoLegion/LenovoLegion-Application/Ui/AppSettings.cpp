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
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>

namespace LenovoLegionGui {

std::function<void ()> AppSettings::s_reconnect;

AppSettings::AppSettings(QObject *parent) :
    QObject(parent)
{
    /*
     * Changes from other places (reset, another page) are shown too
     */
    connect(ApplicationSettings::instance(),&ApplicationSettings::settingChanged,this,&AppSettings::changed);
    connect(ApplicationSettings::instance(),&ApplicationSettings::themeChanged,this,&AppSettings::changed);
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
        QProcess::startDetached(QDir(QCoreApplication::applicationDirPath()).filePath("LenovoLegion-Agent"),{});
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
