// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "DataProviderAutomation.h"
#include "DaemonSettingsManager.h"
#include "DataProviderManager.h"
#include "Settings.h"

#include "../LenovoLegion-PrepareBuild/Battery.pb.h"
#include "../LenovoLegion-PrepareBuild/Notification.pb.h"
#include "../LenovoLegion-PrepareBuild/PowerProfile.pb.h"

#include <Core/LoggerHolder.h>

namespace LenovoLegionDaemon {

namespace {

QString toQString(std::string_view value)
{
    return QString::fromUtf8(value.data(),static_cast<qsizetype>(value.size()));
}

/*
 * The saved power mode of the profile needs the full power adapter (Performance, Extreme, Custom, the same as the
 * PowerProfile module: the firmware sets Balanced without it): such a profile is used by the adapter rule only
 */
bool needsCharger(const QString& profile)
{
    const int mode = DaemonSettingsManager::savedPowerProfile(profile);

    return mode == legion::messages::PowerProfile_Profiles_POWER_PROFILE_PERFORMANCE ||
           mode == legion::messages::PowerProfile_Profiles_POWER_PROFILE_EXTREME ||
           mode == legion::messages::PowerProfile_Profiles_POWER_PROFILE_CUSTOM;
}

}

DataProviderAutomation::DataProviderAutomation(DataProviderManager* dataProviderManager) :
    DataProvider(dataProviderManager, dataType),
    m_dataProviderManager(dataProviderManager)
{
    m_settleTimer.setSingleShot(true);
    m_settleTimer.setInterval(SETTLE_TIME_MS);
    m_checkTimer.setInterval(CHECK_INTERVAL_MS);

    m_appTimer.setInterval(APP_SCAN_MS);

    connect(&m_settleTimer,&QTimer::timeout,this,&DataProviderAutomation::apply);
    connect(&m_checkTimer,&QTimer::timeout,this,&DataProviderAutomation::evaluate);
    connect(&m_appTimer,&QTimer::timeout,this,&DataProviderAutomation::scanApplications);
}

QByteArray DataProviderAutomation::serializeAndGetData()
{
    legion::messages::Automation automation = m_rules;
    QByteArray                   byteArray;

    LOG_T(__PRETTY_FUNCTION__);

    const QString rule = currentRule();

    automation.set_active_rule(rule.toStdString());
    automation.set_last_profile(m_lastProfile.toStdString());

    if(rule.startsWith("app:"))
    {
        automation.set_active_app(m_app.application.toStdString());
    }

    for(const QString& name : AutomationProcesses::running())
    {
        automation.add_running(name.toStdString());
    }

    byteArray.resize(automation.ByteSizeLong());
    if(!automation.SerializeToArray(byteArray.data(), byteArray.size()))
    {
        THROW_EXCEPTION(exception_T, ERROR_CODES::SERIALIZE_ERROR, "Serialize of data message error !");
    }

    return byteArray;
}

QByteArray DataProviderAutomation::deserializeAndSetData(const QByteArray& data)
{
    legion::messages::Automation automation;

    LOG_T(__PRETTY_FUNCTION__);

    if(!automation.ParseFromArray(data.data(), data.size()))
    {
        THROW_EXCEPTION(exception_T, DataProvider::ERROR_CODES::INVALID_DATA, "Parse of data message error !");
    }

    /*
     * The rule of the current state before the change: its profile is loaded again only when it changes
     */
    const QString rule       = currentRule();
    const bool    wasEnabled = m_rules.enabled();
    const QString wasProfile = profileOf(rule);

    /*
     * The changed fields only (the GUI sends the changes); the read only state is not taken
     */
    if(automation.has_enabled())             m_rules.set_enabled(automation.enabled());
    if(automation.has_on_ac())               m_rules.set_on_ac(automation.on_ac());

    /*
     * The battery rules only with a profile usable on the battery (its power mode does not need the charger)
     */
    const auto battery = [](const std::string& rule,const std::string& name) {
        if(!name.empty() && needsCharger(QString::fromStdString(name)))
        {
            LOG_W(QString("Automation: profile \"").append(QString::fromStdString(name)).append("\" for ").append(QString::fromStdString(rule)).append(" needs the full power adapter (its power mode), skipped"));
            return false;
        }

        return true;
    };

    if(automation.has_on_battery() && battery("on_battery",std::string(automation.on_battery())))                 m_rules.set_on_battery(automation.on_battery());
    if(automation.has_on_low_battery() && battery("on_low_battery",std::string(automation.on_low_battery())))     m_rules.set_on_low_battery(automation.on_low_battery());
    if(automation.has_on_usb_c() && battery("on_usb_c",std::string(automation.on_usb_c())))                       m_rules.set_on_usb_c(automation.on_usb_c());

    /*
     * The rules of the applications as a whole (the GUI sends the list), also an empty one
     */
    if(automation.has_replace_apps() && automation.replace_apps())
    {
        m_rules.mutable_apps()->CopyFrom(automation.apps());

        scanApplications();
    }

    if(automation.has_low_battery_percent())
    {
        if(automation.low_battery_percent() < LOW_BATTERY_MIN || automation.low_battery_percent() > LOW_BATTERY_MAX)
        {
            LOG_W(QString("Automation: low battery ").append(QString::number(automation.low_battery_percent())).append(QString(" % out of range <%1,%2>, skipped").arg(LOW_BATTERY_MIN).arg(LOW_BATTERY_MAX)));
        }
        else
        {
            m_rules.set_low_battery_percent(automation.low_battery_percent());
        }
    }

    SettingsAutomation().save(m_rules);

    LOG_D(QString("Automation: enabled=%1 ac=\"%2\" usb-c=\"%3\" battery=\"%4\" low=%5 % \"%6\" applications=%7")
              .arg(m_rules.enabled())
              .arg(toQString(m_rules.on_ac()),toQString(m_rules.on_usb_c()),toQString(m_rules.on_battery()))
              .arg(m_rules.low_battery_percent())
              .arg(toQString(m_rules.on_low_battery()))
              .arg(m_rules.apps_size()));

    /*
     * New rules: the rule of the current state is applied when the automation was switched on, the profile of the
     * current state changed or another rule applies now (a profile for USB-C set while it is connected: the battery
     * rule before); a change of another rule, e.g. the battery one on the charger, loads nothing
     */
    const QString now = currentRule();

    if(m_rules.enabled() && (!wasEnabled || now != rule || profileOf(now) != wasProfile))
    {
        m_appliedRule.clear();
        evaluate();
    }
    else if(m_rules.enabled() && m_appliedRule.isEmpty())
    {
        m_appliedRule = now;
    }

    return serializeAndGetData();
}

void DataProviderAutomation::profileDeleted(const QString &name)
{
    const std::string profile = name.toStdString();
    bool              changed = false;

    /*
     * A deleted profile is removed from the rules (the rule does nothing then)
     */
    if(m_rules.on_ac() == profile)          { m_rules.clear_on_ac();          changed = true; }
    if(m_rules.on_battery() == profile)     { m_rules.clear_on_battery();     changed = true; }
    if(m_rules.on_low_battery() == profile) { m_rules.clear_on_low_battery(); changed = true; }
    if(m_rules.on_usb_c() == profile)       { m_rules.clear_on_usb_c();       changed = true; }

    for(int i = m_rules.apps_size() - 1; i >= 0; --i)
    {
        if(m_rules.apps(i).profile() == profile)
        {
            m_rules.mutable_apps()->DeleteSubrange(i,1);
            changed = true;
        }
    }

    if(changed)
    {
        LOG_I(QString("Automation: profile \"").append(name).append("\" deleted, removed from the rules"));
        SettingsAutomation().save(m_rules);
    }
}

void DataProviderAutomation::init()
{
    SettingsAutomation().load(m_rules);
}

void DataProviderAutomation::clean()
{
    m_settleTimer.stop();
    m_checkTimer.stop();
    m_appTimer.stop();
}

void DataProviderAutomation::start()
{
    m_started = true;
    m_checkTimer.start();
    m_appTimer.start();

    scanApplications();
    evaluate();
}

void DataProviderAutomation::scanApplications()
{
    const AutomationProcesses::Match found = m_rules.enabled() ? AutomationProcesses::match(m_rules.apps()) : AutomationProcesses::Match();
    const bool                       changed = found.rule != m_app.rule;

    m_app = found;

    if(changed)
    {
        LOG_D(found.rule >= 0 ? QString("Automation: application rule %1 matches (%2)").arg(found.rule).arg(found.application)
                              : QString("Automation: no application rule matches"));
        evaluate();
    }
}

void DataProviderAutomation::providerNotification(const QByteArray &payload)
{
    legion::messages::Notification notification;

    if(!m_started || !notification.ParseFromArray(payload.data(),payload.size()))
    {
        return;
    }

    if(notification.action() == legion::messages::Notification::POWER_SUPPLY_BATTERY0_CHANGE ||
       notification.action() == legion::messages::Notification::POWER_ADAPTER_LOW_WATTAGE)
    {
        evaluate();
    }
}

QString DataProviderAutomation::currentRule() const
{
    const QString power = powerRule();

    /*
     * The low battery takes precedence over the applications (a protective rule)
     */
    if(power == "low_battery")
    {
        return power;
    }

    /*
     * An application rule with a usable profile: not missing, without the full power adapter not one which needs it
     */
    if(m_app.rule >= 0 && m_app.rule < m_rules.apps_size())
    {
        const QString profile = toQString(m_rules.apps(m_app.rule).profile());

        if(!profile.isEmpty() && DaemonSettingsManager::getInstance().profileExists(profile) && (power == "ac" || power.isEmpty() || !needsCharger(profile)))
        {
            return QString("app:%1").arg(m_app.rule);
        }
    }

    return power;
}

QString DataProviderAutomation::powerRule() const
{
    legion::messages::Battery battery;

    try
    {
        const QByteArray data = m_dataProviderManager->getDataProvider(legion::messages::DataType::BATTERY).serializeAndGetData();

        if(!battery.ParseFromArray(data.data(),data.size()) || !battery.supported())
        {
            return {};
        }
    }
    catch(...)
    {
        /*
         * The Battery module is not loaded or failed: no rule
         */
        return {};
    }

    /*
     * The power source of the daemon (PowerSource, the same as the firmware decides it); an older Battery module
     * without it: the adapter of type Mains
     */
    using Battery = legion::messages::Battery;

    const Battery::PowerSource source = battery.has_power_source() && battery.power_source() != Battery::POWER_SOURCE_UNKNOWN
                                        ? battery.power_source()
                                        : battery.ac_online() ? Battery::POWER_SOURCE_FULL_ADAPTER : Battery::POWER_SOURCE_BATTERY;

    /*
     * The full power adapter: the adapter rule, no low battery
     */
    if(source == Battery::POWER_SOURCE_FULL_ADAPTER)
    {
        return "ac";
    }

    /*
     * The low battery rule only with its profile, the level 0 (not set) is the default: on the battery, on USB-C and on a
     * low wattage adapter while the battery discharges (a charger which does not cover the power)
     */
    const uint32_t lowBattery = m_rules.low_battery_percent() > 0 ? m_rules.low_battery_percent() : LOW_BATTERY_DEFAULT;
    const bool     draining   = source == Battery::POWER_SOURCE_BATTERY || battery.baterry_status() == "Discharging";

    if(!m_rules.on_low_battery().empty() && battery.capacity() <= lowBattery && draining)
    {
        return "low_battery";
    }

    /*
     * USB-C power: its own rule when it has a profile; without it, and a low wattage adapter, the battery rules (the
     * firmware runs in the battery mode)
     */
    if(source == Battery::POWER_SOURCE_USB_C && !m_rules.on_usb_c().empty())
    {
        return "usb_c";
    }

    return "battery";
}

QString DataProviderAutomation::profileOf(const QString &rule) const
{
    if(rule.startsWith("app:"))
    {
        const int index = rule.mid(4).toInt();

        return index >= 0 && index < m_rules.apps_size() ? toQString(m_rules.apps(index).profile()) : QString();
    }

    if(rule == "ac")          return toQString(m_rules.on_ac());
    if(rule == "usb_c")       return toQString(m_rules.on_usb_c());
    if(rule == "battery")     return toQString(m_rules.on_battery());

    /*
     * Low battery without its own profile: the battery one
     */
    if(rule == "low_battery") return toQString(m_rules.on_low_battery());

    return {};
}

void DataProviderAutomation::evaluate()
{
    if(!m_started || !m_rules.enabled())
    {
        m_settleTimer.stop();
        return;
    }

    const QString rule = currentRule();

    if(rule.isEmpty() || rule == m_appliedRule)
    {
        m_settleTimer.stop();
        m_pendingRule.clear();
        return;
    }

    /*
     * A new state: applied when it lasts SETTLE_TIME, APP_EXIT_MS after an application exited (the timer is not
     * restarted by more events of the same state)
     */
    if(rule != m_pendingRule || !m_settleTimer.isActive())
    {
        m_pendingRule = rule;
        m_settleTimer.setInterval(m_appliedRule.startsWith("app:") && !rule.startsWith("app:") ? APP_EXIT_MS : SETTLE_TIME_MS);
        m_settleTimer.start();
    }
}

void DataProviderAutomation::hold(const QString &module, bool hold)
{
    if(hold ? !m_holds.contains(module) : m_holds.contains(module))
    {
        LOG_D(QString("Automation: ").append(module).append(hold ? " holds the profiles" : " releases the profiles"));
    }

    if(hold)
    {
        m_holds.insert(module);
        return;
    }

    m_holds.remove(module);

    // The rule which waited
    if(m_holds.isEmpty())
    {
        evaluate();
    }
}

void DataProviderAutomation::apply()
{
    const QString rule = currentRule();

    if(!m_rules.enabled() || rule.isEmpty() || rule != m_pendingRule)
    {
        m_pendingRule.clear();
        return;
    }

    /*
     * A module sets the hardware now (e.g. the power mode after the start of power-profiles-daemon): the rule waits,
     * evaluated again when it is released
     */
    if(!m_holds.isEmpty())
    {
        LOG_D(QString("Automation: the rule ").append(rule).append(" waits for ").append(QStringList(m_holds.cbegin(),m_holds.cend()).join(", ")));
        return;
    }

    const QString previous    = m_appliedRule;
    const QString previousApp = m_appliedApp;
    const bool    application = rule.startsWith("app:");
    const bool    leaving     = previous.startsWith("app:") && !application;

    m_appliedRule = rule;
    m_appliedApp  = application ? m_app.application : QString();
    m_pendingRule.clear();

    QString       profile = profileOf(rule);
    /*
     * An application rule also changes with the power source: the application runs on, its profile needs the charger
     */
    const bool    stillRuns   = leaving && m_app.rule >= 0;
    const bool    backOnAc    = application && (previous == "battery" || previous == "low_battery" || previous == "usb_c") && powerRule() == "ac";
    const QString reason  = backOnAc    ? QString("power adapter connected, ").append(m_app.application).append(" runs")
                          : application ? QString(m_app.application).append(" started")
                          : stillRuns   ? QString("without the full power adapter, the profile of ").append(previousApp).append(" needs it")
                          : leaving     ? QString(previousApp).append(" exited")
                          : rule == "ac" ? QString("power adapter connected") : rule == "usb_c" ? QString("USB-C power connected")
                          : rule == "battery" ? QString("on the battery") : QString("low battery");

    const bool snapshot = DaemonSettingsManager::getInstance().profileExists(SNAPSHOT_PROFILE);

    /*
     * An application without a profile of the power source before it: the state before it is saved to come back to it
     */
    if(application && !previous.startsWith("app:") && profileOf(previous).isEmpty())
    {
        try
        {
            DaemonSettingsManager::getInstance().saveProfile(m_dataProviderManager,SNAPSHOT_PROFILE,{});
            LOG_D("Automation: the state before the application saved");
        }
        catch(...)
        {
            LOG_W("Automation: the state before the application can not be saved");
        }
    }

    /*
     * The application exited and the power source has no profile: the state before the application
     */
    if(leaving && profile.isEmpty() && snapshot)
    {
        profile = SNAPSHOT_PROFILE;
    }

    /*
     * The same profile as for the previous rule (the low battery without its own profile): nothing to load
     */
    if(!previous.isEmpty() && profileOf(previous) == profile)
    {
        return;
    }

    if(profile.isEmpty())
    {
        LOG_D(QString("Automation: no profile for ").append(rule));
        return;
    }

    if(!DaemonSettingsManager::getInstance().profileExists(profile))
    {
        LOG_W(QString("Automation: profile \"").append(profile).append("\" for ").append(rule).append(" does not exist, skipped"));
        return;
    }

    /*
     * A battery rule with a profile saved again later with a mode which needs the charger
     */
    if(!application && rule != "ac" && profile != SNAPSHOT_PROFILE && needsCharger(profile))
    {
        LOG_W(QString("Automation: profile \"").append(profile).append("\" for ").append(rule).append(" needs the full power adapter (its power mode), skipped"));
        return;
    }

    LOG_I(QString("Automation: loading profile \"").append(profile).append("\" for ").append(rule).append(" (").append(reason).append(')'));

    QStringList skipped;

    try
    {
        skipped = DaemonSettingsManager::getInstance().loadProfile(m_dataProviderManager,profile);
    }
    catch(std::exception& ex)
    {
        LOG_W(QString("Automation: loading profile \"").append(profile).append("\" failed: ").append(ex.what()));
        return;
    }
    catch(...)
    {
        LOG_W(QString("Automation: loading profile \"").append(profile).append("\" failed"));
        return;
    }

    /*
     * The state before the application is used once
     */
    if(!application && snapshot)
    {
        try
        {
            DaemonSettingsManager::getInstance().deleteProfile(SNAPSHOT_PROFILE);
        }
        catch(...)
        {
        }
    }

    m_lastProfile = profile == SNAPSHOT_PROFILE ? QString("the state before ").append(previousApp) : profile;

    /*
     * Settings not settable now (a CPU offline, no NVIDIA GPU): the user is told how many
     */
    notify(m_lastProfile,skipped.isEmpty() ? reason : QString(reason).append(QString(", %1 settings not applied").arg(skipped.size())));
}

void DataProviderAutomation::notify(const QString &profile, const QString &reason)
{
    legion::messages::Notification notification;

    notification.set_action(legion::messages::Notification::PROFILE_LOADED_AUTOMATICALLY);
    notification.set_profile(profile.toStdString());
    notification.set_reason(reason.toStdString());

    QByteArray payload;

    payload.resize(notification.ByteSizeLong());

    if(notification.SerializeToArray(payload.data(),payload.size()))
    {
        emit DataProvider::notification(payload);
    }
}

}
