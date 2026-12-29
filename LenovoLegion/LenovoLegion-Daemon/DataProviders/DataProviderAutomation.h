// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../DataProvider.h"

#include "../LenovoLegion-PrepareBuild/MessageRegistry.pb.h"
#include "../LenovoLegion-PrepareBuild/Profiles.pb.h"

#include "AutomationProcesses.h"

#include <QSet>
#include <QTimer>

namespace LenovoLegionDaemon {

class DataProviderManager;

/*
 * Automatic switching of the saved profiles (DataType AUTOMATION): a profile for the full power adapter, USB-C power,
 * the battery and the low battery (5 - 50 %, only with its own profile). The rule of the power source follows
 * Battery.power_source (PowerSource of the modules, the same as the firmware decides it):
 *  - the full adapter: "ac" (never the low battery),
 *  - the low battery: on the battery, and on USB-C or a low wattage adapter while the battery discharges; it takes
 *    precedence over the applications,
 *  - USB-C power: "usb_c" with its profile, otherwise the battery rules,
 *  - a low wattage adapter and the battery: "battery" (the firmware runs in the battery mode).
 * The rule is evaluated
 *  - after the battery notifications of the Battery module (power supply changed, adapter connected),
 *  - every CHECK_INTERVAL (the charge falls slowly, an event after a resume may be missing),
 *  - at the start of the daemon after the saved settings (start()).
 * A profile is loaded only when the rule changes and the new state lasts SETTLE_TIME (plugging the charger in and out
 * does not load twice); a profile set by the user stays until the next change. A missing profile is logged and
 * skipped. The loaded profile is told to the clients by the notification PROFILE_LOADED_AUTOMATICALLY.
 *
 * The rules of the applications (AutomationProcesses, every APP_SCAN_MS) take precedence over the power source: the first
 * rule of the list with a matching process; a profile which needs the full power adapter is used only on it. After the last
 * matching process exits (APP_EXIT_MS) the power rule applies again; without its profile the state before the
 * application, saved as the internal profile SNAPSHOT_PROFILE, is loaded.
 */
class DataProviderAutomation : public DataProvider
{
    Q_OBJECT

public:
    explicit DataProviderAutomation(DataProviderManager* dataProviderManager);
    ~DataProviderAutomation() override = default;

    QByteArray serializeAndGetData() override;
    QByteArray deserializeAndSetData(const QByteArray& data) override;

    void init() override;
    void clean() override;

    /*
     * The rule of the current power source, after the saved settings were applied at the start of the daemon
     */
    void start();

    /*
     * A deleted profile is removed from the rules
     */
    void profileDeleted(const QString& name);

    /*
     * A module holds the profiles (IModuleHost::holdAutomation, e.g. PowerProfile until power-profiles-daemon has set
     * its mode at its start): the rule waits, applied when no module holds them
     */
    void hold(const QString& module,bool hold);

public slots:

    /*
     * Notification of a data provider: the battery ones evaluate the rules
     */
    void providerNotification(const QByteArray& payload);

public:
    static constexpr quint8 dataType = legion::messages::DataType::AUTOMATION;

    static constexpr int SETTLE_TIME_MS     = 2000;
    static constexpr int CHECK_INTERVAL_MS  = 60000;
    static constexpr int APP_SCAN_MS        = 2000;
    static constexpr int APP_EXIT_MS        = 5000;   // a launcher hands over to the game, a game restarts

    static constexpr const char* SNAPSHOT_PROFILE = "__automation_before_application__";

    // Level of the low battery rule (%): 0 % or 1 % would load the profile when the notebook turns off
    static constexpr uint32_t LOW_BATTERY_MIN     = 5;
    static constexpr uint32_t LOW_BATTERY_MAX     = 50;
    static constexpr uint32_t LOW_BATTERY_DEFAULT = 20;

private:

    /*
     * The rule which applies now: "app:<index>", "ac", "usb_c", "battery", "low_battery", "" without the data of the battery
     */
    QString currentRule() const;

    /*
     * The rule of the power source: "ac", "usb_c", "battery", "low_battery", "" without the data of the battery
     */
    QString powerRule() const;

    /*
     * The processes of the users against the rules of the applications
     */
    void scanApplications();

    void notify(const QString& profile,const QString& reason);

    QString profileOf(const QString& rule) const;

    void evaluate();
    void apply();

private:
    QSet<QString>                   m_holds;        // the modules which hold the profiles
    DataProviderManager*            m_dataProviderManager;
    legion::messages::Automation    m_rules;

    QTimer                          m_settleTimer;
    QTimer                          m_checkTimer;
    QTimer                          m_appTimer;

    AutomationProcesses::Match      m_app;             // the application of the rule which matches now
    QString                         m_appliedApp;      // the application the applied app rule was loaded for

    QString                         m_appliedRule;     // the rule the last profile was loaded for ("" = none)
    QString                         m_pendingRule;     // the rule waiting for SETTLE_TIME
    QString                         m_lastProfile;
    bool                            m_started = false;
};

}
