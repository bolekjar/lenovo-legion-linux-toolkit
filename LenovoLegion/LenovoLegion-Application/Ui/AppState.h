// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>

namespace LenovoLegionGui {

/*
 * State of the application for the window of the generic GUI (context property "appState", Shell.qml): connection to the
 * daemon, version, About (also from the tray menu) and Quit. Set by MainWindow.
 */
class AppState : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool    connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString version   READ version   CONSTANT)
    // Start of the graphical session (seconds since the epoch, 0 unknown): the oldest of its display sockets
    // ($XDG_RUNTIME_DIR/$WAYLAND_DISPLAY, /tmp/.X11-unix/X<n> of $DISPLAY: Xwayland); a dGPU plugged in later is not used
    Q_PROPERTY(qint64  sessionStarted READ sessionStarted CONSTANT)

public:

    AppState(const QString& version,const std::function<void ()>& reconnect,const std::function<void ()>& quit,QObject* parent = nullptr);

    bool    connected() const;
    QString version() const;
    qint64  sessionStarted() const;

    void setConnected(bool connected);

    Q_INVOKABLE void reconnect();
    Q_INVOKABLE void quit();

    /*
     * Restart of the system by logind (systemctl reboot, polkit asks when other users are logged in), e.g. after a change
     * of the GPU mode; restartFailed when it is refused
     */
    Q_INVOKABLE void restartSystem();

signals:

    void connectedChanged();

    void restartFailed(const QString& error);

    /*
     * The About dialog is opened (tray menu)
     */
    void aboutRequested();

    /*
     * Notification of the daemon (Notification.proto) for QML: the set fields by their names, enums by the names of
     * their values (e.g. { action: "SPECIAL_KEY_PRESSED", special_key: "CAMERAON" })
     */
    void daemonNotification(const QVariantMap& notification);

private:

    bool                   m_connected = false;
    qint64                 m_sessionStarted = 0;
    QString                m_version;
    std::function<void ()> m_reconnect;
    std::function<void ()> m_quit;
};

}
