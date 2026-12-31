// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include <Settings.h>

#include <Core/Application.h>
#include <Core/LoggerHolder.h>


#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QStandardPaths>

namespace  LenovoLegionGui {

Settings::Settings(const QString &group):
    m_settings(filePath(), QSettings::IniFormat)
{
    /*
     * The mark of the file only when it is missing: a written value makes QSettings write the whole file again when
     * it is destroyed, also for the instances which only read
     */
    if(!m_settings.contains("LenovoLegion"))
    {
        m_settings.setValue("LenovoLegion","LenovoLegionGui");
    }

    m_settings.beginGroup(group);
}

Settings::~Settings()
{
    m_settings.endGroup();
}

const QString Settings::CONFIG_NAME = "LenovoLegionGui.ini";

QString Settings::filePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).filePath(QString("LenovoLegion/").append(CONFIG_NAME));
}

QString Settings::logPath()
{
    const QDir state(QDir(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)).filePath("LenovoLegion"));

    state.mkpath(".");

    return state.filePath(QString(bj::framework::Application::apps_names[0]).append(".log"));
}

QString Settings::importLegacy()
{
    if(QFileInfo::exists(filePath()))
    {
        return {};
    }

    QDir().mkpath(QFileInfo(filePath()).absolutePath());

    /*
     * The directories of the installed versions and the development build: the newest settings (readable by the group
     * legion)
     */
    QFileInfoList candidates;

    const QDir opt("/opt");

    for(const QString& version : opt.entryList({ "lenovo-legion-linux-toolkit-*" },QDir::Dirs | QDir::NoDotAndDotDot))
    {
        candidates.append(QFileInfo(opt.filePath(version).append("/data/").append(CONFIG_NAME)));
    }

    candidates.append(QFileInfo(QDir(QCoreApplication::applicationDirPath()).filePath(QString("data/").append(CONFIG_NAME))));

    const QFileInfo* newest = nullptr;

    for(const QFileInfo& candidate : std::as_const(candidates))
    {
        if(candidate.isFile() && candidate.isReadable() && (newest == nullptr || candidate.lastModified() > newest->lastModified()))
        {
            newest = &candidate;
        }
    }

    if(newest == nullptr || !QFile::copy(newest->absoluteFilePath(),filePath()))
    {
        return {};
    }

    QFile::setPermissions(filePath(),QFile::ReadOwner | QFile::WriteOwner);

    LOG_I(QString("Settings of the application taken over from ").append(newest->absoluteFilePath()));

    return newest->absoluteFilePath();
}


ApplicationSettings::ApplicationSettings(QObject* parent)
    : QObject(parent)
    , Settings("Application")
{}

ApplicationSettings* ApplicationSettings::instance()
{
    static ApplicationSettings s_instance;
    return &s_instance;
}

ApplicationSettings& ApplicationSettings::loadStartMinimized(bool& value)
{
    value = m_settings.value("StartMinimized", false).toBool();
    return *this;
}

ApplicationSettings& ApplicationSettings::loadMinimizeToTray(bool& value)
{
    value = m_settings.value("MinimizeToTray", false).toBool();
    return *this;
}

ApplicationSettings& ApplicationSettings::loadAppDebugLogging(bool& value)
{
    value = m_settings.value("AppDebugLogging", false).toBool();
    return *this;
}

ApplicationSettings& ApplicationSettings::loadAppTraceLogging(bool& value)
{
    value = m_settings.value("AppTraceLogging", false).toBool();
    return *this;
}

ApplicationSettings& ApplicationSettings::loadSaveSettingsOnDaemonExit(bool& value)
{
    value = m_settings.value("SaveSettingsOnDaemonExit", true).toBool();
    return *this;
}

ApplicationSettings& ApplicationSettings::loadDaemonDebugLogging(bool& value)
{
    value = m_settings.value("DaemonDebugLogging", false).toBool();
    return *this;
}

ApplicationSettings& ApplicationSettings::loadStylesheetTheme(ThemeType& value)
{
    value = static_cast<ThemeType>(m_settings.value("StylesheetTheme", static_cast<int>(ThemeType::NoTheme)).toInt());
    return *this;
}

ApplicationSettings& ApplicationSettings::saveStartMinimized(bool value)
{
    m_settings.setValue("StartMinimized", value);
    emit settingChanged(SettingType::StartMinimized, value);
    return *this;
}

ApplicationSettings& ApplicationSettings::saveMinimizeToTray(bool value)
{
    m_settings.setValue("MinimizeToTray", value);
    emit settingChanged(SettingType::MinimizeToTray, value);
    return *this;
}

ApplicationSettings& ApplicationSettings::saveAppDebugLogging(bool value)
{
    m_settings.setValue("AppDebugLogging", value);
    emit settingChanged(SettingType::AppDebugLogging, value);
    return *this;
}

ApplicationSettings& ApplicationSettings::saveAppTraceLogging(bool value)
{
    m_settings.setValue("AppTraceLogging", value);
    emit settingChanged(SettingType::AppTraceLogging, value);
    return *this;
}

ApplicationSettings& ApplicationSettings::saveSaveSettingsOnDaemonExit(bool value)
{
    m_settings.setValue("SaveSettingsOnDaemonExit", value);
    emit settingChanged(SettingType::SaveSettingsOnDaemonExit, value);
    return *this;
}

ApplicationSettings& ApplicationSettings::saveDaemonDebugLogging(bool value)
{
    m_settings.setValue("DaemonDebugLogging", value);
    emit settingChanged(SettingType::DaemonDebugLogging, value);
    return *this;
}

ApplicationSettings& ApplicationSettings::saveStylesheetTheme(ThemeType value)
{
    m_settings.setValue("StylesheetTheme", static_cast<int>(value));
    emit themeChanged(value);
    return *this;
}

void ApplicationSettings::resetToDefaults()
{
    saveStartMinimized(false)
        .saveMinimizeToTray(false)
        .saveAppDebugLogging(false)
        .saveAppTraceLogging(false)
        .saveSaveSettingsOnDaemonExit(true)
        .saveDaemonDebugLogging(false)
        .saveStylesheetTheme(ThemeType::NoTheme);
}

}
