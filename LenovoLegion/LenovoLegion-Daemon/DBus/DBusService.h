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
#include <QObject>
#include <QStringList>
#include <QVariantMap>

namespace LenovoLegionDaemon {

class DataProviderManager;

/*
 * D-Bus interface of the daemon on the system bus (io.github.bolekjar.LenovoLegion, object
 * /io/github/bolekjar/LenovoLegion), a facade for the desktop (the notification agent, widgets, scripts):
 *  - ...Profiles:      the saved profiles, the active one, Load / Save, ProfileLoaded, ActiveProfileChanged,
 *  - ...Power:         the power profile (SetPowerProfile), the power source, PowerProfileChanged,
 *  - ...Notifications: Notify(kind, title, text) – what the user should see (a profile loaded automatically, a low
 *                      wattage power adapter), shown by the notification agent of the session,
 *  - ...Data:          every data type of the GUI as JSON (the protobuf message, the field names of the .proto): Get,
 *                      Set (only the fields to change, checked as a request of the GUI), Changed(type).
 * The methods go the same way as the requests of the socket (the data providers) and send the same notifications, so
 * the GUI shows a change made over D-Bus. Reading is allowed to everybody, the methods which change something only to
 * root and the members of the group legion (the same as the socket). The properties announce their changes by
 * org.freedesktop.DBus.Properties.PropertiesChanged.
 *
 * Without the system bus or the policy (/usr/share/dbus-1/system.d/io.github.bolekjar.LenovoLegion.conf) the daemon
 * runs without D-Bus (a warning).
 */
class DBusService : public QObject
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
     * The caller of the current method may change the settings, otherwise an error reply (AccessDenied)
     */
    static bool authorize(const QDBusContext& context);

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
    QString getJson(const QString& type) const;
    void    setJson(const QString& type,const QString& json);

signals:
    void profileLoaded(const QString& name,const QString& reason,const QStringList& skipped);
    void activeProfileChanged(const QString& name);
    void powerProfileChanged(const QString& name);
    void notify(const QString& kind,const QString& title,const QString& text);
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

private:
    DataProviderManager* m_dataProviderManager;
    bool                 m_registered = false;
    bool                 m_onBattery  = false;
    bool                 m_lowWattage = false;
};

/*
 * io.github.bolekjar.LenovoLegion.Profiles
 */
class DBusProfilesAdaptor : public QDBusAbstractAdaptor, protected QDBusContext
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

signals:
    void ProfileLoaded(const QString& name,const QString& reason,const QStringList& skipped);
    void ActiveProfileChanged(const QString& name);

private:
    DBusService* m_service;
};

/*
 * io.github.bolekjar.LenovoLegion.Power
 */
class DBusPowerAdaptor : public QDBusAbstractAdaptor, protected QDBusContext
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
};

/*
 * io.github.bolekjar.LenovoLegion.Data
 */
class DBusDataAdaptor : public QDBusAbstractAdaptor, protected QDBusContext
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
     * Only the fields to change: Set("CPU_POWER", "{\"cpu_ltp_limit\":{\"current_value\":80}}")
     */
    void Set(const QString& type,const QString& json);

signals:
    void Changed(const QString& type);

private:
    DBusService* m_service;
};

}
