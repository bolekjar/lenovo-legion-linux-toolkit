// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include <Settings.h>
#include "Paths.h"
#include <Core/Application.h>

namespace LenovoLegionDaemon {

Settings::Settings(const QString &group) :
    m_settings(Paths::settingsFile(), QSettings::IniFormat)
{
    /*
     * The mark of the file only when it is missing: a written value makes QSettings write the whole file again when
     * it is destroyed (~3 ms on the disk), also for the instances which only read (every module of a profile check)
     */
    if (!m_settings.contains("LenovoLegion")) {
        m_settings.setValue("LenovoLegion", "LenovoLegion-Daemon");
    }

    m_settings.beginGroup(group);
}

Settings::~Settings()
{
    m_settings.endGroup();
}

SettingsLoaderPowerProfiles::SettingsLoaderPowerProfiles(const QString& prefix) :
    Settings(QString(prefix).append("PowerProfileData"))
{
}

SettingsLoaderPowerProfiles& SettingsLoaderPowerProfiles::loadPowerProfile(legion::messages::PowerProfile &profile)
{
    if (m_settings.contains("PowerProfile")) {
        profile.set_current_value(static_cast<legion::messages::PowerProfile::Profiles>(
            m_settings.value("PowerProfile").toUInt()));
    }

    if(m_settings.contains("custom_fnq_enabled")) {
        profile.mutable_custom_fnq_enabled()->set_current_value(m_settings.value("custom_fnq_enabled").toBool());
    }

    return *this;
}

// Daemon Settings
SettingsLoaderDaemonSettings::SettingsLoaderDaemonSettings() :
    Settings("DaemonSettings")
{
}

SettingsLoaderDaemonSettings& SettingsLoaderDaemonSettings::loadDaemonSettings(legion::messages::DaemonSettings &daemonSettings)
{
    daemonSettings.set_apply_settings_on_start(m_settings.value("apply_settings_on_start", true).toBool());
    daemonSettings.set_save_settings_on_exit(m_settings.value("save_settings_on_exit", true).toBool());
    daemonSettings.set_debug_logging(m_settings.value("debug_logging", false).toBool());
    daemonSettings.set_trace_logging(m_settings.value("trace_logging", false).toBool());
    daemonSettings.set_exclusive_power_mode(m_settings.value("exclusive_power_mode", true).toBool());
    daemonSettings.set_desktop_power_profile(m_settings.value("desktop_power_profile", false).toBool());
    // Note: save_now is not loaded - it's a command flag, not a persistent setting
    return *this;
}

SettingsSaverDaemonSettings::SettingsSaverDaemonSettings() :
    Settings("DaemonSettings")
{
}

SettingsSaverDaemonSettings& SettingsSaverDaemonSettings::saveDaemonSettings(const legion::messages::DaemonSettings &daemonSettings)
{
    m_settings.setValue("apply_settings_on_start", daemonSettings.apply_settings_on_start());
    m_settings.setValue("save_settings_on_exit", daemonSettings.save_settings_on_exit());
    m_settings.setValue("debug_logging", daemonSettings.debug_logging());
    m_settings.setValue("trace_logging", daemonSettings.trace_logging());
    m_settings.setValue("exclusive_power_mode", daemonSettings.exclusive_power_mode());
    m_settings.setValue("desktop_power_profile", daemonSettings.desktop_power_profile());
    // Note: save_now is not saved - it's a command flag, not a persistent setting
    return *this;
}

// Profiles
SettingsAutomation::SettingsAutomation() :
    Settings("Automation")
{
}

void SettingsAutomation::load(legion::messages::Automation &automation)
{
    automation.set_enabled(m_settings.value("enabled",false).toBool());
    automation.set_on_ac(m_settings.value("on_ac").toString().toStdString());
    automation.set_on_battery(m_settings.value("on_battery").toString().toStdString());
    automation.set_low_battery_percent(m_settings.value("low_battery_percent",0).toUInt());
    automation.set_on_low_battery(m_settings.value("on_low_battery").toString().toStdString());
    automation.set_on_usb_c(m_settings.value("on_usb_c").toString().toStdString());

    const int apps = m_settings.beginReadArray("apps");

    for(int i = 0; i < apps; ++i)
    {
        m_settings.setArrayIndex(i);

        auto* app = automation.add_apps();

        app->set_kind(static_cast<legion::messages::Automation::AppRule::Kind>(m_settings.value("kind",0).toInt()));
        app->set_process(m_settings.value("process").toString().toStdString());
        app->set_profile(m_settings.value("profile").toString().toStdString());
    }

    m_settings.endArray();
}

void SettingsAutomation::save(const legion::messages::Automation &automation)
{
    m_settings.setValue("enabled",automation.enabled());
    m_settings.setValue("on_ac",QString::fromStdString(std::string(automation.on_ac())));
    m_settings.setValue("on_battery",QString::fromStdString(std::string(automation.on_battery())));
    m_settings.setValue("low_battery_percent",automation.low_battery_percent());
    m_settings.setValue("on_low_battery",QString::fromStdString(std::string(automation.on_low_battery())));
    m_settings.setValue("on_usb_c",QString::fromStdString(std::string(automation.on_usb_c())));

    m_settings.remove("apps");
    m_settings.beginWriteArray("apps",automation.apps_size());

    for(int i = 0; i < automation.apps_size(); ++i)
    {
        m_settings.setArrayIndex(i);
        m_settings.setValue("kind",static_cast<int>(automation.apps(i).kind()));
        m_settings.setValue("process",QString::fromStdString(std::string(automation.apps(i).process())));
        m_settings.setValue("profile",QString::fromStdString(std::string(automation.apps(i).profile())));
    }

    m_settings.endArray();
    m_settings.sync();
}

SettingsProfiles::SettingsProfiles() :
    Settings("Profiles")
{
}

QString SettingsProfiles::prefix(const QString &name)
{
    return QString("Profiles/").append(name).append('/');
}

QStringList SettingsProfiles::names()
{
    return m_settings.childGroups();
}

bool SettingsProfiles::exists(const QString &name)
{
    return names().contains(name);
}

QString SettingsProfiles::description(const QString &name)
{
    return m_settings.value(QString(name).append("/description")).toString();
}

void SettingsProfiles::setDescription(const QString &name, const QString &description)
{
    m_settings.setValue(QString(name).append("/description"),description);
}

quint64 SettingsProfiles::savedAt(const QString &name)
{
    return m_settings.value(QString(name).append("/saved_at"),0).toULongLong();
}

void SettingsProfiles::setSavedAt(const QString &name, quint64 savedAt)
{
    m_settings.setValue(QString(name).append("/saved_at"),savedAt);
}

bool SettingsProfiles::keep(const QString &name)
{
    return m_settings.value(QString(name).append("/keep"),false).toBool();
}

void SettingsProfiles::setKeep(const QString &name, bool keep)
{
    m_settings.setValue(QString(name).append("/keep"),keep);
}

QStringList SettingsProfiles::contents(const QString &name)
{
    m_settings.beginGroup(name);
    const QStringList groups = m_settings.childGroups();
    m_settings.endGroup();

    return groups;
}

void SettingsProfiles::remove(const QString &name)
{
    m_settings.remove(name);
}

QString SettingsProfiles::active()
{
    return m_settings.value("active_profile").toString();
}

void SettingsProfiles::setActive(const QString &name)
{
    if(name.isEmpty())
    {
        m_settings.remove("active_profile");
    }
    else
    {
        m_settings.setValue("active_profile",name);
    }
}

}
