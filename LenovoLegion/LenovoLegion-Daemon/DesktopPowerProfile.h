// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2027
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <chrono>
#include <optional>

class QTimer;

namespace LenovoLegionDaemon {

class DataProviderManager;
class DBusService;

/*
 * The power profile of the desktop follows the power mode and the other way round (DaemonSettings
 * desktop_power_profile, off by default): the D-Bus API of the power profiles (org.freedesktop.UPower.PowerProfiles,
 * the older net.hadess.PowerProfiles) of power-profiles-daemon, tuned-ppd or tlp-pd, which the widgets of the desktop
 * use.
 *  - The desktop: its ActiveProfile changed (the widget, powerprofilesctl) sets the power mode (power-saver: Quiet,
 *    balanced: Balanced, performance: Performance) when the power mode is not already of that profile (Extreme and
 *    Custom are of performance). The program of the API writes the power mode itself first: with the exclusive power
 *    mode control the kernel module refuses it (not told to the user then) and power-profiles-daemon keeps its old
 *    profile, no change of ActiveProfile: the refusal (POWER_MODE_REFUSED of the program) sets the power mode then,
 *    the program follows platform_profile. A refusal of a program starting (it restores its saved profile at the
 *    boot, at a restart) sets the desktop to the power mode instead.
 *  - The power mode: changed (Fn+Q, the application, a profile) the ActiveProfile is set SETTLE later when the program
 *    did not follow it itself (power-profiles-daemon and tuned-ppd follow platform_profile), also when switched on;
 *    not for Extreme and Custom (the program would write performance, another mode: refused). The program writes the
 *    mode of the profile: the kernel module lets a write of the current mode pass (nothing changes).
 * A profile not available (performance without a driver of it, a mode which needs the charger) is not set; an error of
 * the API (the program not running, not authorized) is logged once until it works again.
 */
class DesktopPowerProfile : public QObject
{
    Q_OBJECT

public:

    static constexpr std::chrono::milliseconds SETTLE{1500};

    DesktopPowerProfile(DataProviderManager* dataProviderManager,DBusService* dbusService,QObject* parent);
    ~DesktopPowerProfile() override;

    // The instance of the daemon (nullptr before it is created)
    static DesktopPowerProfile* instance();

    // Follows the setting: the signals of the API connected / disconnected, the desktop set to the power mode
    void update();

    bool enabled() const { return m_enabled; }

    // The programs of the API which write the power mode themselves (their refusals are expected while it is enabled)
    static bool apiProgram(const QString& name);

    // The power profile of the desktop of a power mode (PowerProfile.Profiles), empty for an unknown one
    static QString desktopProfile(int powerMode);

private slots:

    void propertiesChanged(const QString& interface,const QVariantMap& changed,const QStringList& invalidated);
    void providerNotification(const QByteArray& payload);

private:

    void connectApi(bool connect);

    // The desktop: the power mode of its profile set
    void desktopChanged(const QString& profile);

    // The power mode of the desktop set (why: for the log), when it is available now
    void setPowerMode(int mode,const QString& why);

    // The power mode: the profile of the desktop set when it differs
    void syncDesktop();

    // The ActiveProfile and the Profiles of the API, nothing when it is not available
    std::optional<QString> activeProfile(QStringList* available = nullptr);
    bool                   setActiveProfile(const QString& profile,QString& error);

    void failed(const QString& what);

    DataProviderManager* m_dataProviderManager;
    DBusService*         m_dbusService;
    QTimer*              m_settle;
    bool                 m_enabled   = false;
    bool                 m_connected = false;
    bool                 m_failedLogged = false;
};

}
