// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "AppState.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

namespace LenovoLegionGui {

AppState::AppState(const QString &version, const std::function<void ()> &reconnect, const std::function<void ()> &quit, QObject *parent) :
    QObject(parent),
    m_version(version),
    m_reconnect(reconnect),
    m_quit(quit)
{
    QStringList sockets;

    if(const QString wayland = qEnvironmentVariable("WAYLAND_DISPLAY"); !wayland.isEmpty())
    {
        sockets << (QDir::isAbsolutePath(wayland) ? wayland : qEnvironmentVariable("XDG_RUNTIME_DIR") + "/" + wayland);
    }

    if(const auto display = QRegularExpression("^:(\\d+)").match(qEnvironmentVariable("DISPLAY")); display.hasMatch())
    {
        sockets << QString("/tmp/.X11-unix/X%1").arg(display.captured(1));
    }

    for(const QString& socket : sockets)
    {
        const QFileInfo info(socket);

        if(!info.exists())
        {
            continue;
        }

        const QDateTime created = info.birthTime().isValid() ? info.birthTime() : info.lastModified();
        const qint64    seconds = created.toSecsSinceEpoch();

        if(m_sessionStarted == 0 || seconds < m_sessionStarted)
        {
            m_sessionStarted = seconds;
        }
    }
}

bool AppState::connected() const
{
    return m_connected;
}

qint64 AppState::sessionStarted() const
{
    return m_sessionStarted;
}

QString AppState::version() const
{
    return m_version;
}

void AppState::setConnected(bool connected)
{
    if(connected != m_connected)
    {
        m_connected = connected;
        emit connectedChanged();
    }
}

void AppState::reconnect()
{
    if(m_reconnect)
    {
        m_reconnect();
    }
}

void AppState::quit()
{
    if(m_quit)
    {
        m_quit();
    }
}

void AppState::restartSystem()
{
    auto* process = new QProcess(this);

    process->setProcessChannelMode(QProcess::MergedChannels);

    connect(process,&QProcess::finished,this,[this,process](int exitCode,QProcess::ExitStatus status) {
        if(status != QProcess::NormalExit || exitCode != 0)
        {
            const QString output = QString::fromUtf8(process->readAll()).trimmed();
            emit restartFailed(output.isEmpty() ? QString("systemctl reboot failed (%1)").arg(exitCode) : output);
        }

        process->deleteLater();
    });

    connect(process,&QProcess::errorOccurred,this,[this,process](QProcess::ProcessError error) {
        if(error == QProcess::FailedToStart)
        {
            emit restartFailed("systemctl can not be started");
            process->deleteLater();
        }
    });

    process->start("systemctl",{ "reboot" });
}

}
