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

namespace LenovoLegionAgent {

/*
 * Notification agent of a user session: LenovoLegion-Daemon (root, system bus) tells what the user should see by the
 * D-Bus signal io.github.bolekjar.LenovoLegion.Notifications.Notify(kind, title, text); the agent shows it as a
 * notification of the desktop (org.freedesktop.Notifications on the session bus). A notification of the same title
 * replaces the previous one (several automatic profile loads in a row show the last one).
 *
 * Started at the login by XDG autostart (/etc/xdg/autostart/lenovo-legion-agent.desktop), one instance per user. The
 * user switches it off by the standard override ~/.config/autostart/lenovo-legion-agent.desktop with Hidden=true (the
 * switch in the Settings of the GUI): the agent then exits / shows nothing.
 *
 * It also tells when the daemon is not running: its name left the system bus and did not come back in DAEMON_RESTART_MS
 * (a restart), the service is not active by systemd (stopped, failed). The notification stays until the daemon runs
 * again, then "runs again" replaces it. Checked also after DAEMON_START_MS at the login.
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

    static constexpr const char* const AUTOSTART = "lenovo-legion-agent.desktop";

    static constexpr const char* const DAEMON_UNIT     = "lenovo-legion-daemon.service";
    static constexpr const char* const DAEMON_KEY      = "daemon";
    static constexpr int               DAEMON_RESTART_MS = 3000;
    static constexpr int               DAEMON_START_MS   = 15000;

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
     * Signal Notify of the daemon
     */
    void daemonNotification(const QString& kind,const QString& title,const QString& text);

    void daemonUnregistered();
    void daemonRegistered();
    void checkDaemon();

private:

    /*
     * ActiveState of the service of the daemon (systemd), empty when it is not known
     */
    static QString daemonUnitState();

    /*
     * A notification of the desktop, replaces the previous one of the key; timeout 0 = until it is replaced or closed
     */
    void showNotification(const QString& kind,const QString& title,const QString& text,const QString& key,int timeout);

private:
    QHash<QString,uint>   m_ids;     // the last notification of a key
    QDBusServiceWatcher*  m_daemonWatcher = nullptr;
    QTimer                m_daemonCheck;
    bool                  m_daemonDown = false;
};

}
