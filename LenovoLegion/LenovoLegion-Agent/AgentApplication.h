// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <Core/ApplicationInterface.h>
#include <Core/ExceptionBuilder.h>

#include <QCoreApplication>
#include <QHash>
#include <QString>
#include <QTimer>

class QDBusServiceWatcher;
class QDBusError;

namespace LenovoLegionAgent {

/*
 * Notification agent of a user session: LenovoLegion-Daemon (root, system bus) tells what the user should see by the
 * D-Bus signal io.github.bolekjar.LenovoLegion.Notifications.Event(category, kind, title, text); the agent shows it as a
 * notification of the desktop (org.freedesktop.Notifications on the session bus); EventAction(…, action, label) adds a
 * button (power-mode-external: the previous power mode set again by Power.SetPowerProfile). A notification of the same category
 * replaces the previous one while it is shown (several automatic profile loads in a row show the last one; a closed or
 * expired one is not replaced, KDE Plasma would only update it in its history without a popup). The changes made by
 * the keys or the firmware (power mode, keyboard lighting, camera, …) are short and transient (not kept by the
 * notification server); the user switches the categories off in the Settings of the GUI (NOTIFICATION_SETTINGS, shared
 * with the GUI).
 *
 * Started at the login by XDG autostart (/etc/xdg/autostart/lenovo-legion-agent.desktop), one instance per user. The
 * user switches it off by the standard override ~/.config/autostart/lenovo-legion-agent.desktop with Hidden=true (the
 * switch in the Settings of the GUI): the agent then exits / shows nothing.
 *
 * It also tells when the daemon is not running: its name left the system bus and did not come back in DAEMON_RESTART_MS
 * (a restart), the service is not active by systemd (stopped, failed). The notification stays until the daemon runs
 * again, then "runs again" replaces it. Checked also after DAEMON_START_MS at the login, together with the releases of the
 * daemon and the kernel modules (restart needed after an update). Not while the system shuts down
 * (systemd stops the daemon before the session of the user: the notification would be kept by the notification server
 * and shown after the next login).
 *
 * At the login the notification server of the desktop may come later than the agent (e.g. the omarchy shell, it is not
 * activatable by D-Bus): a notification without the server waits for it (the last one of a key, at most PENDING_MS).
 */
class AgentApplication : public QCoreApplication,
                         public bj::framework::ApplicationInterface
{
    Q_OBJECT

public:

    DEFINE_EXCEPTION(AgentApplication);

    enum ERROR_CODES : int {
        SIGNAL_ERROR    = -1,
        NO_SESSION_BUS  = -2
    };

    static constexpr const char* const SERVICE   = "io.github.bolekjar.LenovoLegion";
    static constexpr const char* const PATH      = "/io/github/bolekjar/LenovoLegion";
    static constexpr const char* const INTERFACE = "io.github.bolekjar.LenovoLegion.Notifications";
    static constexpr const char* const POWER     = "io.github.bolekjar.LenovoLegion.Power";
    static constexpr int               ACTION_TIMEOUT_MS = 15000;   // a notification with a button

    static constexpr const char* const AUTOSTART = "lenovo-legion-agent.desktop";

    /*
     * Categories switched off by the user: [Categories] <category>=false, the same file and defaults as the GUI
     * (AppSettings); the power adapter is off by default (the desktop tells it itself)
     */
    static constexpr const char* const NOTIFICATION_SETTINGS = "LenovoLegion/notifications.conf";
    static constexpr int               EVENT_TIMEOUT_MS      = 2500;

    static constexpr const char* const DAEMON_UNIT     = "lenovo-legion-daemon.service";
    static constexpr const char* const DAEMON_KEY      = "daemon";
    static constexpr const char* const VERSIONS_KEY    = "versions";
    static constexpr int               DAEMON_RESTART_MS = 3000;
    static constexpr int               DAEMON_START_MS   = 15000;

    static constexpr const char* const NOTIFICATIONS = "org.freedesktop.Notifications";
    static constexpr qint64            PENDING_MS    = 60000;

public:

    AgentApplication(int &argc, char *argv[]);
    ~AgentApplication() override = default;

    bool notify(QObject* receiver, QEvent* event) override;

    /*
     * The user switched the agent off (XDG autostart override Hidden=true)
     */
    static bool disabledByUser();

private:

    virtual void appRollBackImpl()                                          noexcept override;
    virtual void appStartImpl()                                                      override;
    virtual void appInitImpl(std::unique_ptr<ApplicationModulesHandler_T> modules)   override;
    virtual void appStopImpl()                                              noexcept override;
    virtual void appMainLoop()                                                       override;

    virtual void setLogingSeverityLevel(const bj::framework::Logger::SEVERITY_BITSET& severity) override;

    virtual const QDir  modulesPath() const                                          override;

    void signalEventHandler(int signal) noexcept;

private slots:

    /*
     * Signal Event of the daemon
     */
    void daemonEvent(const QString& category,const QString& kind,const QString& title,const QString& text);

    /*
     * Signal EventAction of the daemon: the notification with a button (action "power-profile:<name>")
     */
    void daemonEventAction(const QString& category,const QString& kind,const QString& title,const QString& text,const QString& action,const QString& label);

    /*
     * Signal ActionInvoked of the notification server: the button of a notification with an action
     */
    void actionInvoked(uint id,const QString& key);

    void daemonUnregistered();
    void daemonRegistered();
    void checkDaemon();

    /*
     * The releases of the daemon and the kernel modules loaded now (D-Bus Data.Get MODULES) against the agent: another
     * release = the system was not restarted after an update, told once
     */
    void checkVersions();

    /*
     * The notification server of the desktop came: the waiting notifications
     */
    void notificationsRegistered();

    /*
     * Signal NotificationClosed of the notification server (expired, dismissed, closed): the notification is not
     * replaced any more, the next one of its key is a new one
     */
    void notificationClosed(uint id,uint reason);

private:

    /*
     * ActiveState of the service of the daemon (systemd), empty when it is not known
     */
    static QString daemonUnitState();

    /*
     * The system shuts down or reboots (SystemState of systemd "stopping")
     */
    static bool systemStopping();

    /*
     * The user did not switch the category off
     */
    static bool categoryEnabled(const QString& category);

    /*
     * A notification of the desktop, replaces the previous one of the key; timeout 0 = until it is replaced or closed;
     * transient: not kept by the notification server (its history)
     */
    void showNotification(const QString& kind,const QString& title,const QString& text,const QString& key,int timeout,bool transient = false,
                          const QString& action = {},const QString& label = {});

    /*
     * The action of a button: "power-profile:<name>" sets the power profile (Power.SetPowerProfile of the daemon)
     */
    void runAction(const QString& action);

    /*
     * Notify of the notification server failed: no server now (ServiceUnknown), the notification waits for it (not a
     * transient one: it is out of date then)
     */
    void notificationFailed(const QString& kind,const QString& title,const QString& text,const QString& key,int timeout,bool transient,
                            const QString& action,const QString& label,const QDBusError& error);

private:

    struct Pending
    {
        QString kind;
        QString title;
        QString text;
        int     timeout = 0;
        qint64  since   = 0;   // QDateTime::currentMSecsSinceEpoch
        QString action;
        QString label;
    };

private:
    QHash<QString,uint>    m_ids;     // the last notification of a key
    QHash<uint,QString>    m_actions; // the action of a shown notification with a button
    QHash<QString,Pending> m_pending; // waiting for the notification server, the last one of a key
    QDBusServiceWatcher*   m_notificationsWatcher = nullptr;
    QDBusServiceWatcher*  m_daemonWatcher = nullptr;
    QTimer                m_daemonCheck;
    bool                  m_daemonDown = false;
    bool                  m_versionsTold = false;
};

}
