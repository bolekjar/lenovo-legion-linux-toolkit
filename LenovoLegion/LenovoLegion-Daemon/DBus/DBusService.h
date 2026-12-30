// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../LenovoLegion-PrepareBuild/Notification.pb.h"

#include <QDBusAbstractAdaptor>
#include <QDBusContext>
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

namespace LenovoLegionDaemon {

class DataProviderManager;

/*
 * D-Bus interface of the daemon on the system bus (io.github.bolekjar.LenovoLegion, object
 * /io/github/bolekjar/LenovoLegion), a facade for the desktop (the notification agent, widgets, scripts):
 *  - ...Profiles:      the saved profiles, the active one, Load / Save / Delete, ProfileLoaded, ActiveProfileChanged,
 *  - ...Power:         the power profile (SetPowerProfile), the power source, PowerProfileChanged,
 *  - ...Notifications: Event(category, kind, title, text) – what the user should see, shown by the notification agent;
 *    EventAction(category, kind, title, text, actions) – the same with buttons, actions the pairs action, label (the
 *    same as the actions of org.freedesktop.Notifications.Notify, the first one the main one): "profile:<name>" the
 *    agent loads the profile by Profiles.Load, "power-profile:<name>" sets the power profile by Power.SetPowerProfile
 *                      of the session: a profile loaded automatically, a low wattage power adapter, and the changes
 *                      made by the keys or the firmware (power mode, keyboard lighting, camera, Fn lock, touchpad /
 *                      Windows key, logo light, power adapter); not the changes made by a client (the GUI, D-Bus, a
 *                      profile). Notify(kind, title, text) – the profile and the adapter only (compatibility),
 *  - ...Data:          every data type of the GUI as JSON (the protobuf message, the field names of the .proto): Get,
 *                      GetWith (with a request message: histories, the state of the LEDs), Set (only the fields to
 *                      change, checked as a request of the GUI, the skipped values are the error), Changed(type).
 * The methods go the same way as the requests of the socket (the data providers) and send the same notifications, so
 * the GUI shows a change made over D-Bus. Reading is allowed to everybody, the methods which change something only to
 * root and the members of the group legion (the same as the socket), also GetWith of GPU_RUNTIME_PM (the processes of
 * all users which hold the GPU). The properties announce their changes by
 * org.freedesktop.DBus.Properties.PropertiesChanged.
 *
 * Without the system bus or the policy (/usr/share/dbus-1/system.d/io.github.bolekjar.LenovoLegion.conf) the daemon
 * runs without D-Bus (a warning).
 *
 * The context of a call (QDBusContext: the caller, the error reply) is the one of this object: Qt sets it on the parent
 * of an adaptor (qdbuscontext.cpp), never on the adaptor itself. The adaptors authorize the caller and reply errors
 * through it (authorize(), sendErrorReply() of this object).
 */
class DBusService : public QObject, public QDBusContext
{
    Q_OBJECT

public:
    static constexpr const char* SERVICE = "io.github.bolekjar.LenovoLegion";
    static constexpr const char* PATH    = "/io/github/bolekjar/LenovoLegion";

    static constexpr const char* INTERFACE_PROFILES      = "io.github.bolekjar.LenovoLegion.Profiles";
    static constexpr const char* INTERFACE_POWER         = "io.github.bolekjar.LenovoLegion.Power";
    static constexpr const char* INTERFACE_NOTIFICATIONS = "io.github.bolekjar.LenovoLegion.Notifications";
    static constexpr const char* INTERFACE_DATA          = "io.github.bolekjar.LenovoLegion.Data";

    explicit DBusService(DataProviderManager* dataProviderManager,QObject* parent = nullptr);
    ~DBusService() override;

    /*
     * Registers the service on the system bus, false (logged) when it is not possible
     */
    bool start();

    DataProviderManager* dataProviderManager() const { return m_dataProviderManager; }

    /*
     * The caller of the current method may change the settings (or do the action of the error reply), otherwise an
     * error reply (AccessDenied); false also without the context of a call (not called from D-Bus)
     */
    bool authorize(const QString& action = "change the settings");

    /*
     * A client (the GUI, D-Bus, a profile) changed something: the events of the firmware which follow are its
     * changes, not the ones of the keys (CLIENT_CHANGE_MS)
     */
    void clientChange();
    bool recentClientChange() const;

    /*
     * Notification to the clients of the socket (the GUI reads the data again)
     */
    void broadcast(legion::messages::Notification_Action action,int dataType = -1);

    /*
     * Current values (also for the properties)
     */
    QString     activeProfile() const;
    QStringList profiles() const;
    QString     powerProfile() const;
    QStringList supportedPowerProfiles() const;
    bool        onBattery() const;
    bool        lowWattageAdapter() const;

    /*
     * Data types offered by ...Data: the registered data providers with a message (legion.ui.message), without
     * DIAGNOSTICS (only for the export), PROFILES and AUTOMATION (their own commands)
     */
    QStringList dataTypes() const;

    /*
     * The data of a type as JSON / set from JSON (errors are thrown with a text for the reply)
     */
    QString getJson(const QString& type,const QString& request = {}) const;
    void    setJson(const QString& type,const QString& json);

signals:
    void profileLoaded(const QString& name,const QString& reason,const QStringList& skipped);
    void activeProfileChanged(const QString& name);
    void powerProfileChanged(const QString& name);
    void notify(const QString& kind,const QString& title,const QString& text);
    void userEvent(const QString& category,const QString& kind,const QString& title,const QString& text);
    void userEventAction(const QString& category,const QString& kind,const QString& title,const QString& text,const QStringList& actions);
    void dataChanged(const QString& type);

private slots:

    /*
     * The notifications of the data providers translated to the signals of D-Bus
     */
    void providerNotification(const QByteArray& payload);

private:
    void propertiesChanged(const QString& interface,const QVariantMap& properties);

    /*
     * Changed(type) of the data types a notification makes the clients read again (legion.ui.reload, all without it)
     */
    void announceChanged(const legion::messages::Notification& notification);

    /*
     * Events of the keys and of the firmware (Event): power mode, keyboard lighting, camera, Fn lock, touchpad /
     * Windows key, logo light, power adapter
     */
    void keyEvent(const legion::messages::Notification& notification);


    /*
     * The keys disabled by the firmware (Notification::KeylockDisabledBit) by the data OTHER, -1 not known
     */
    int keyLockState() const;

public:
    static constexpr qint64 CLIENT_CHANGE_MS = 3000;

private:
    DataProviderManager* m_dataProviderManager;
    bool                 m_registered = false;
    bool                 m_onBattery  = false;
    bool                 m_lowWattage = false;
    QElapsedTimer        m_clientChange;
    QString              m_powerProfile;          // the last power profile told by Event
    int                  m_keyLock    = -1;       // the keys disabled by the firmware, -1 not known
};

/*
 * io.github.bolekjar.LenovoLegion.Profiles
 */
class DBusProfilesAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","io.github.bolekjar.LenovoLegion.Profiles")

    Q_PROPERTY(QString     ActiveProfile READ activeProfile)
    Q_PROPERTY(QStringList Profiles      READ profiles)

public:
    explicit DBusProfilesAdaptor(DBusService* service);

    QString     activeProfile() const;
    QStringList profiles() const;

public slots:
    void Load(const QString& name);
    void Save(const QString& name,const QString& description);

    /*
     * A saved profile deleted (also from the rules of the automatic switching, as in the GUI), an error when it does not
     * exist
     */
    void Delete(const QString& name);

signals:
    void ProfileLoaded(const QString& name,const QString& reason,const QStringList& skipped);
    void ActiveProfileChanged(const QString& name);

private:
    DBusService* m_service;
};

/*
 * io.github.bolekjar.LenovoLegion.Power
 */
class DBusPowerAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","io.github.bolekjar.LenovoLegion.Power")

    Q_PROPERTY(QString     PowerProfile           READ powerProfile)
    Q_PROPERTY(QStringList SupportedPowerProfiles READ supportedPowerProfiles)
    Q_PROPERTY(bool        OnBattery              READ onBattery)
    Q_PROPERTY(bool        LowWattageAdapter      READ lowWattageAdapter)

public:
    explicit DBusPowerAdaptor(DBusService* service);

    QString     powerProfile() const;
    QStringList supportedPowerProfiles() const;
    bool        onBattery() const;
    bool        lowWattageAdapter() const;

public slots:

    /*
     * "quiet", "balanced", "performance", "extreme", "custom"
     */
    void SetPowerProfile(const QString& name);

signals:
    void PowerProfileChanged(const QString& name);

private:
    DBusService* m_service;
};

/*
 * io.github.bolekjar.LenovoLegion.Notifications
 */
class DBusNotificationsAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","io.github.bolekjar.LenovoLegion.Notifications")

public:
    explicit DBusNotificationsAdaptor(DBusService* service);

signals:

    /*
     * kind: "info" or "warning"
     */
    void Notify(const QString& kind,const QString& title,const QString& text);

    /*
     * category: "power-mode", "power-mode-external", "keyboard", "camera", "fn-lock", "key-lock", "logo", "charger", "profile", "adapter";
     * kind: "info" or "warning"; a new event of a category replaces the previous one
     */
    void Event(const QString& category,const QString& kind,const QString& title,const QString& text);

    /*
     * An event with the buttons of the notification: actions the pairs action, label, the first one the main one;
     * "profile:<name>" (Profiles.Load), "power-profile:<name>" (Power.SetPowerProfile)
     */
    void EventAction(const QString& category,const QString& kind,const QString& title,const QString& text,const QStringList& actions);
};

/*
 * io.github.bolekjar.LenovoLegion.Data
 */
class DBusDataAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","io.github.bolekjar.LenovoLegion.Data")

    Q_PROPERTY(QStringList DataTypes READ dataTypes)

public:
    explicit DBusDataAdaptor(DBusService* service);

    QStringList dataTypes() const;

public slots:

    /*
     * The data of the type as JSON ("CPU_POWER")
     */
    QString Get(const QString& type);

    /*
     * The data of a type with a request (JSON of its request message, legion.ui.request of the data type), e.g.
     * GetWith("HW_MONITORING", "{\"history\":true}"), GetWith("RGB_CONTROLLER", "{\"request_flags\":4095}")
     */
    QString GetWith(const QString& type,const QString& request);

    /*
     * Only the fields to change: Set("CPU_POWER", "{\"cpu_ltp_limit\":{\"current_value\":80}}")
     */
    void Set(const QString& type,const QString& json);

signals:
    void Changed(const QString& type);

private:
    DBusService* m_service;
};

}
