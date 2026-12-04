// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "AgentApplication.h"

#include <Core/Application.h>
#include <Core/LoggerHolder.h>

#include <OS/Linux/Signal.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QVariantMap>

#include <signal.h>
#include <string.h>

namespace LenovoLegionAgent {

AgentApplication::AgentApplication(int &argc, char *argv[]) :
    QCoreApplication(argc,argv)
{
    LoggerHolder::getInstance().init(QCoreApplication::applicationDirPath().append(QDir::separator()).append(bj::framework::Application::log_dir)
                                     .append(QDir::separator()).append(bj::framework::Application::apps_names[2]).append(".log").toStdString());
}

bool AgentApplication::disabledByUser()
{
    const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).filePath(QString("autostart/").append(AUTOSTART));

    if(!QFileInfo::exists(path))
    {
        return false;
    }

    QSettings entry(path,QSettings::IniFormat);

    return entry.value("Desktop Entry/Hidden",false).toBool() || !entry.value("Desktop Entry/X-GNOME-Autostart-enabled",true).toBool();
}

void AgentApplication::appRollBackImpl() noexcept
{}

void AgentApplication::appStartImpl()
{}

void AgentApplication::appInitImpl(std::unique_ptr<ApplicationModulesHandler_T>)
{
    LOG_I(QString("Application ").append(bj::framework::Application::apps_names[2]).append(" version=").append(bj::framework::Application::app_version).append(" is starting ..."));

    if(!bj::framework::Signal::SetSignalHandler(SIGINT,std::bind(&AgentApplication::signalEventHandler,this,std::placeholders::_1)) ||
       !bj::framework::Signal::SetSignalHandler(SIGTERM,std::bind(&AgentApplication::signalEventHandler,this,std::placeholders::_1)))
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::SIGNAL_ERROR,std::string("Unable to set signal handler : ").append(strerror(errno)).c_str());
    }

    if(!QDBusConnection::sessionBus().isConnected())
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::NO_SESSION_BUS,"No session bus, the notifications can not be shown !");
    }

    /*
     * The signal of the daemon: also when the daemon starts later or restarts (the match follows the name)
     */
    if(!QDBusConnection::systemBus().connect(SERVICE,PATH,INTERFACE,"Notify",this,SLOT(daemonNotification(QString,QString,QString))))
    {
        LOG_W(QString("The signal Notify of the daemon can not be received: ").append(QDBusConnection::systemBus().lastError().message()));
    }
}

void AgentApplication::appStopImpl() noexcept
{
    LOG_I("Stopping application ... ");
}

void AgentApplication::appMainLoop()
{
    LOG_I("Application appMainLoop started!");
    exec();
    LOG_I("Application appMainLoop ended!");
}

void AgentApplication::setLogingSeverityLevel(const bj::framework::Logger::SEVERITY_BITSET &severity)
{
    LoggerHolder::getInstance().setSeverity(severity);
}

const QDir AgentApplication::modulesPath() const
{
    return QDir(QCoreApplication::applicationDirPath().append(QDir::separator()).append(bj::framework::Application::modules_dir).append(QDir::separator()));
}

void AgentApplication::signalEventHandler(int signal) noexcept
{
    if(signal == SIGINT || signal == SIGTERM)
    {
        QCoreApplication::exit(0);
    }
}

void AgentApplication::daemonNotification(const QString &kind, const QString &title, const QString &text)
{
    /*
     * Switched off while running (the switch in the Settings of the GUI)
     */
    if(disabledByUser())
    {
        LOG_D(QString("Notification not shown (switched off): ").append(title));
        return;
    }

    /*
     * The icon as a file URI (the specification: a URI or an icon name; some servers, e.g. quickshell, do not take a
     * plain path), also as image-path for the servers which show only the image
     */
    const QString path = QDir(QCoreApplication::applicationDirPath()).filePath("LenovoLegionIco.png");
    const QString icon = QFileInfo::exists(path) ? QUrl::fromLocalFile(path).toString() : QString("computer");

    QVariantMap hints;

    hints.insert("urgency",QVariant::fromValue(static_cast<uchar>(kind == "warning" ? 2 : 1)));
    hints.insert("desktop-entry",QString("LenovoLegion"));
    hints.insert("image-path",icon);

    /*
     * The same kind of a notification replaces the previous one ("Profile …" by the first word)
     */
    const QString key = title.section(' ',0,0);

    QDBusMessage message = QDBusMessage::createMethodCall("org.freedesktop.Notifications","/org/freedesktop/Notifications",
                                                          "org.freedesktop.Notifications","Notify");

    message << QString("Lenovo Legion")
            << m_ids.value(key,0u)
            << icon
            << title
            << text
            << QStringList()
            << hints
            << static_cast<int>(kind == "warning" ? 10000 : 5000);

    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message),this);

    connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,key,title](QDBusPendingCallWatcher* call) {
        const QDBusPendingReply<uint> reply = *call;

        if(reply.isError())
        {
            LOG_W(QString("Notification \"").append(title).append("\" not shown: ").append(reply.error().message()));
        }
        else
        {
            m_ids.insert(key,reply.value());
        }

        call->deleteLater();
    });
}

bool AgentApplication::notify(QObject *receiver, QEvent *event)
{
    try {
        return QCoreApplication::notify(receiver,event);
    }
    catch(const bj::framework::exception::Exception& ex)
    {
        LOG_E(bj::framework::exception::ExceptionBuilder::print(ex).c_str());
    }
    catch(...)
    {
        LOG_E(bj::framework::exception::ExceptionBuilder::print(__FILE__,__FUNCTION__,__LINE__,1,"Unknown error !").c_str());
    }

    return false;
}

}
