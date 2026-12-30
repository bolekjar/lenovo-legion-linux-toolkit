// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QObject>

#include <functional>

namespace LenovoLegionGui {

/*
 * Settings of the application (ApplicationSettings, LenovoLegionGui.ini) for QML pages (context property "appSettings",
 * PreferencesPage): every change is saved at once and announced by ApplicationSettings (theme, logging, tray).
 * reconnectDaemon() connects to the daemon again (set by MainWindow, setReconnect).
 */
class AppSettings : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool startMinimized READ startMinimized WRITE setStartMinimized NOTIFY changed)
    Q_PROPERTY(bool minimizeToTray READ minimizeToTray WRITE setMinimizeToTray NOTIFY changed)
    Q_PROPERTY(bool debugLogging   READ debugLogging   WRITE setDebugLogging   NOTIFY changed)
    Q_PROPERTY(bool traceLogging   READ traceLogging   WRITE setTraceLogging   NOTIFY changed)

    // Desktop notifications of the daemon by the notification agent (LenovoLegion-Agent, XDG autostart): switched off
    // for the user by the standard override ~/.config/autostart/lenovo-legion-agent.desktop (Hidden=true)
    Q_PROPERTY(bool desktopNotifications READ desktopNotifications WRITE setDesktopNotifications NOTIFY changed)

    // The agent of the user runs (its name on the session bus): it runs the commands of the profiles
    Q_PROPERTY(bool agentRunning READ agentRunning NOTIFY agentRunningChanged)

    // ApplicationSettings::ThemeType: 0 no theme, 1 white, 2 gray, 3 dark
    Q_PROPERTY(int  theme          READ theme          WRITE setTheme          NOTIFY changed)

public:

    explicit AppSettings(QObject* parent = nullptr);

    bool startMinimized() const;
    bool minimizeToTray() const;
    bool debugLogging() const;
    bool traceLogging() const;
    int  theme() const;
    bool desktopNotifications() const;
    bool agentRunning() const;

    void setStartMinimized(bool value);
    void setMinimizeToTray(bool value);
    void setDebugLogging(bool value);
    void setTraceLogging(bool value);
    void setTheme(int value);
    void setDesktopNotifications(bool value);

    /*
     * Categories of the desktop notifications (the Event of the daemon): ~/.config/LenovoLegion/notifications.conf,
     * [Categories] <category>=false, read by the agent at every notification (AgentApplication::NOTIFICATION_SETTINGS,
     * the same defaults: all on except "charger")
     */
    Q_INVOKABLE bool notificationEnabled(const QString& category) const;
    Q_INVOKABLE void setNotificationEnabled(const QString& category,bool value);

    /*
     * Commands of the profiles of the user, run by the agent after a profile is loaded:
     * ~/.config/LenovoLegion/profile-commands.conf, [Commands] <percent encoded profile name>=<command>
     * (AgentApplication::PROFILE_COMMANDS, written only by the GUI, read by the agent before every run); an empty
     * command removes it. runProfileCommand asks the agent to run a command now (the button "Run now", also before it
     * is set): the same code and environment as after a load of the profile, the answer by profileCommandStarted
     * (empty error = started; the result is a notification of the agent as then).
     */
    Q_INVOKABLE QString profileCommand(const QString& profile) const;
    Q_INVOKABLE void    setProfileCommand(const QString& profile,const QString& command);
    Q_INVOKABLE void    runProfileCommand(const QString& profile,const QString& command);

    /*
     * The commands of the profiles which do not exist any more removed (deleted by D-Bus, the command line tool, another
     * user): a new profile of the same name would take the old command otherwise. Only with the list of the daemon.
     */
    Q_INVOKABLE void    pruneProfileCommands(const QStringList& profiles);

    /*
     * Starts the agent of the user now (the status bar, desktop notifications switched on); it exits itself when it is
     * switched off or runs already (its name on the session bus)
     */
    Q_INVOKABLE void startAgent();

    Q_INVOKABLE void resetToDefaults();
    Q_INVOKABLE void reconnectDaemon();

    /*
     * Reconnection to the daemon (DataProviderManager of MainWindow)
     */
    static void setReconnect(const std::function<void ()>& reconnect);

signals:

    void changed();
    void agentRunningChanged();
    void profileCommandStarted(const QString& profile,const QString& error);

private:

    static std::function<void ()> s_reconnect;
};

}
