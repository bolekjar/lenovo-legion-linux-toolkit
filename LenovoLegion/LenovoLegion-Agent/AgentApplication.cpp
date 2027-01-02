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

#include <QDateTime>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusConnectionInterface>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFileInfo>
#include <QSettings>
#include <QProcessEnvironment>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <iterator>
#include <memory>

#include <signal.h>
#include <unistd.h>
#include <string.h>

#include <utility>

namespace LenovoLegionAgent {

AgentApplication::AgentApplication(int &argc, char *argv[]) :
    QCoreApplication(argc,argv)
{
    /*
     * The log of the user (the agent runs in every session, also of the users not in the group legion)
     */
    const QDir state(QDir(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)).filePath("LenovoLegion"));

    state.mkpath(".");

    LoggerHolder::getInstance().init(state.filePath(QString(bj::framework::Application::apps_names[2]).append(".log")).toStdString());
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
     * RunCommand for the GUI on the session bus of the user. One agent per user: a second one does not get the name and
     * exits (the notifications and the commands would run twice)
     */
    if(!QDBusConnection::sessionBus().registerService(AGENT_SERVICE))
    {
        LOG_I(QString("The name ").append(AGENT_SERVICE).append(" on the session bus is taken, another agent runs: exiting (")
                  .append(QDBusConnection::sessionBus().lastError().message()).append(')'));
        QTimer::singleShot(0,this,[] { QCoreApplication::exit(0); });
        return;
    }

    if(!QDBusConnection::sessionBus().registerObject(AGENT_PATH,this,QDBusConnection::ExportScriptableSlots))
    {
        LOG_W(QString("The agent can not be registered on the session bus: ").append(QDBusConnection::sessionBus().lastError().message()));
    }

    /*
     * The signal of the daemon: also when the daemon starts later or restarts (the match follows the name)
     */
    if(!QDBusConnection::systemBus().connect(SERVICE,PATH,INTERFACE,"Event",this,SLOT(daemonEvent(QString,QString,QString,QString))))
    {
        LOG_W(QString("The signal Event of the daemon can not be received: ").append(QDBusConnection::systemBus().lastError().message()));
    }

    if(!QDBusConnection::systemBus().connect(SERVICE,PATH,INTERFACE,"EventAction",this,
                                             SLOT(daemonEventAction(QString,QString,QString,QString,QStringList))))
    {
        LOG_W(QString("The signal EventAction of the daemon can not be received: ").append(QDBusConnection::systemBus().lastError().message()));
    }

    /*
     * A profile loaded: its command (also when the daemon starts later or restarts)
     */
    if(!QDBusConnection::systemBus().connect(SERVICE,PATH,PROFILES,"ProfileLoaded",this,SLOT(profileLoaded(QString,QString,QStringList))))
    {
        LOG_W(QString("The signal ProfileLoaded of the daemon can not be received: ").append(QDBusConnection::systemBus().lastError().message()));
    }

    QTimer::singleShot(LOGIN_COMMAND_MS,this,[this] {
        if(QDBusConnection::systemBus().interface()->isServiceRegistered(SERVICE))
        {
            runLoginCommand();
        }
    });

    /*
     * The daemon not running: its name on the system bus, the state of the service by systemd; at the login after
     * DAEMON_START_MS (the daemon may start later)
     */
    m_daemonWatcher = new QDBusServiceWatcher(SERVICE,QDBusConnection::systemBus(),
                                              QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration,this);

    connect(m_daemonWatcher,&QDBusServiceWatcher::serviceUnregistered,this,&AgentApplication::daemonUnregistered);
    connect(m_daemonWatcher,&QDBusServiceWatcher::serviceRegistered,this,&AgentApplication::daemonRegistered);

    /*
     * The notification server may come after the agent at the login (waiting notifications)
     */
    m_notificationsWatcher = new QDBusServiceWatcher(NOTIFICATIONS,QDBusConnection::sessionBus(),QDBusServiceWatcher::WatchForRegistration,this);

    connect(m_notificationsWatcher,&QDBusServiceWatcher::serviceRegistered,this,&AgentApplication::notificationsRegistered);

    /*
     * A closed or expired notification is not replaced (KDE Plasma updates a replaced notification in its history
     * without a popup)
     */
    if(!QDBusConnection::sessionBus().connect(QString(),"/org/freedesktop/Notifications",NOTIFICATIONS,"NotificationClosed",
                                              this,SLOT(notificationClosed(uint,uint))))
    {
        LOG_W(QString("The signal NotificationClosed can not be received: ").append(QDBusConnection::sessionBus().lastError().message()));
    }

    if(!QDBusConnection::sessionBus().connect(QString(),"/org/freedesktop/Notifications",NOTIFICATIONS,"ActionInvoked",
                                              this,SLOT(actionInvoked(uint,QString))))
    {
        LOG_W(QString("The signal ActionInvoked can not be received: ").append(QDBusConnection::sessionBus().lastError().message()));
    }

    m_daemonCheck.setSingleShot(true);
    connect(&m_daemonCheck,&QTimer::timeout,this,&AgentApplication::checkDaemon);
    m_daemonCheck.start(DAEMON_START_MS);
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

bool AgentApplication::categoryEnabled(const QString &category)
{
    const QSettings settings(QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).filePath(NOTIFICATION_SETTINGS),QSettings::IniFormat);

    return settings.value(QString("Categories/").append(category),category != "charger").toBool();
}

void AgentApplication::daemonEvent(const QString &category, const QString &kind, const QString &title, const QString &text)
{
    if(!categoryEnabled(category))
    {
        LOG_D(QString("Notification not shown (category ").append(category).append(" switched off): ").append(title));
        return;
    }

    /*
     * A profile and the power adapter stay longer, the changes of the keys and of the firmware are short and transient
     */
    if(category == "profile" || category == "adapter")
    {
        showNotification(kind,title,text,QString("event/").append(category),kind == "warning" ? 10000 : 5000);
    }
    else
    {
        showNotification(kind,title,text,QString("event/").append(category),EVENT_TIMEOUT_MS,true);
    }
}

void AgentApplication::daemonEventAction(const QString &category, const QString &kind, const QString &title, const QString &text,
                                         const QStringList &actions)
{
    if(!categoryEnabled(category))
    {
        LOG_D(QString("Notification not shown (category ").append(category).append(" switched off): ").append(title));
        return;
    }

    // Kept (not transient): it may wait for the notification server at the login
    showNotification(kind,title,text,QString("event/").append(category),ACTION_TIMEOUT_MS,false,actions);
}

void AgentApplication::actionInvoked(uint id, const QString &key)
{
    const auto it = m_actions.constFind(id);

    // Only an action offered by the notification
    if(it == m_actions.cend() || !it.value().contains(key))
    {
        return;
    }

    runAction(key);
}

QString AgentApplication::profileCommand(const QString &name)
{
    const QSettings settings(QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).filePath(PROFILE_COMMANDS),QSettings::IniFormat);

    // The name percent encoded (the same as the GUI): "/" would be a group of QSettings
    return settings.value(QString("Commands/").append(QString::fromLatin1(QUrl::toPercentEncoding(name)))).toString().trimmed();
}

void AgentApplication::profileLoaded(const QString &name, const QString &reason, const QStringList &)
{
    runProfileCommand(name,reason);
}

void AgentApplication::runLoginCommand()
{
    if(m_loginCommandDone)
    {
        return;
    }

    m_loginCommandDone = true;

    QDBusMessage get = QDBusMessage::createMethodCall(SERVICE,PATH,"org.freedesktop.DBus.Properties","Get");

    get << QString(PROFILES) << QString("ActiveProfile");

    const QDBusReply<QDBusVariant> active = QDBusConnection::systemBus().call(get);

    if(!active.isValid())
    {
        LOG_W(QString("The active profile of the daemon can not be read: ").append(active.error().message()));
        return;
    }

    const QString name = active.value().variant().toString();

    if(!name.isEmpty())
    {
        runProfileCommand(name,"login");
    }
}

void AgentApplication::runProfileCommand(const QString &name, const QString &reason)
{
    if(const QString command = profileCommand(name); !command.isEmpty())
    {
        runCommand(name,reason,command);
    }
}

QString AgentApplication::RunCommand(const QString &profile, const QString &command)
{
    return runCommand(profile,"run now",command.trimmed());
}

QString AgentApplication::runCommand(const QString &name, const QString &reason, const QString &command)
{
    if(command.isEmpty())
    {
        return "the command is empty";
    }

    if(m_commands.contains(name))
    {
        LOG_W(QString("The command of the profile ").append(name).append(" still runs, not started again"));
        return "the command of the profile still runs";
    }

    auto* process = new QProcess(this);

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LEGION_PROFILE",name);
    environment.insert("LEGION_REASON",reason);
    process->setProcessEnvironment(environment);
    process->setProcessChannelMode(QProcess::MergedChannels);

    // A process group of its own: the timeout stops also the processes the command started
    process->setChildProcessModifier([] { ::setpgid(0,0); });

    m_commands.insert(name,process);

    /*
     * The state of the run: the end of the output (COMMAND_OUTPUT_MAX), stopped by the timeout
     */
    struct Run
    {
        QByteArray output;
        bool       timedOut = false;
    };

    const auto run = std::make_shared<Run>();

    const auto failed = [this,name](const QString& text) {
        LOG_W(QString("The command of the profile ").append(name).append(" failed: ").append(text));

        if(categoryEnabled("profile-command"))
        {
            showNotification("warning",QString("Command of the profile ").append(name).append(" failed"),text,"event/profile-command",10000);
        }
    };

    connect(process,&QProcess::readyReadStandardOutput,process,[process,run] {
        run->output.append(process->readAllStandardOutput());

        if(run->output.size() > COMMAND_OUTPUT_MAX)
        {
            run->output = run->output.right(COMMAND_OUTPUT_MAX);
        }
    });

    connect(process,&QProcess::finished,this,[this,name,process,failed,run](int code,QProcess::ExitStatus status) {
        run->output.append(process->readAllStandardOutput());

        const QString last = QString::fromUtf8(run->output.right(COMMAND_OUTPUT_MAX)).trimmed().section('\n',-1);

        if(run->timedOut)
        {
            failed(QString("it did not end in %1 s, stopped").arg(COMMAND_TIMEOUT_MS / 1000).append(last.isEmpty() ? QString() : QString(": ").append(last)));
        }
        else if(status != QProcess::NormalExit || code != 0)
        {
            failed(QString(status != QProcess::NormalExit ? "it crashed" : QString("exit %1").arg(code)).append(last.isEmpty() ? QString() : QString(": ").append(last)));
        }
        else
        {
            LOG_I(QString("The command of the profile ").append(name).append(" ended"));
        }

        m_commands.remove(name);
        process->deleteLater();
    });

    connect(process,&QProcess::errorOccurred,this,[this,name,process,failed](QProcess::ProcessError error) {
        if(error != QProcess::FailedToStart)
        {
            return;
        }

        failed(process->errorString());
        m_commands.remove(name);
        process->deleteLater();
    });

    /*
     * Not ended in COMMAND_TIMEOUT_MS: its process group stopped (SIGTERM, then SIGKILL)
     */
    QTimer::singleShot(COMMAND_TIMEOUT_MS,process,[name,process,run] {
        if(process->state() == QProcess::NotRunning)
        {
            return;
        }

        const pid_t group = static_cast<pid_t>(process->processId());

        LOG_W(QString("The command of the profile ").append(name).append(" did not end in %1 s, stopping it").arg(COMMAND_TIMEOUT_MS / 1000));

        run->timedOut = true;
        ::kill(-group,SIGTERM);

        QTimer::singleShot(COMMAND_KILL_MS,process,[process,group] {
            if(process->state() != QProcess::NotRunning)
            {
                ::kill(-group,SIGKILL);
            }
        });
    });

    LOG_I(QString("Running the command of the profile ").append(name).append(" (").append(reason).append("): ").append(command));

    process->start("/bin/sh",{ "-c", command });

    return {};
}

void AgentApplication::runAction(const QString &action)
{
    /*
     * The actions of the buttons: the prefix, the method of the daemon called with the rest, the texts
     */
    struct Action
    {
        const char* prefix;
        const char* interface;
        const char* method;
        const char* log;        // + the name
        const char* failed;     // the title of the notification of an error
    };

    static constexpr Action ACTIONS[] = {
        { "profile:",       PROFILES, "Load",            "Notification: loading the profile ",   "Profile not loaded"   },
        { "power-profile:", POWER,    "SetPowerProfile", "Notification: setting the power profile ", "Power mode not set" },
    };

    const auto it = std::find_if(std::begin(ACTIONS),std::end(ACTIONS),[&action](const Action& known) { return action.startsWith(known.prefix); });

    if(it == std::end(ACTIONS))
    {
        LOG_W(QString("Unknown action of a notification: ").append(action));
        return;
    }

    const QString name   = action.mid(QString(it->prefix).size());
    const QString failed = it->failed;

    LOG_I(QString(it->log).append(name));

    QDBusMessage message = QDBusMessage::createMethodCall(SERVICE,PATH,it->interface,it->method);

    message << name;

    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message),this);

    connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,action,failed](QDBusPendingCallWatcher* call) {
        const QDBusPendingReply<> reply = *call;

        if(reply.isError())
        {
            LOG_W(QString("The action ").append(action).append(" failed: ").append(reply.error().message()));
            showNotification("warning",failed,reply.error().message(),"event/power-mode-external",ACTION_TIMEOUT_MS);
        }

        call->deleteLater();
    });
}

void AgentApplication::daemonUnregistered()
{
    /*
     * A restart of the daemon gives its name back at once
     */
    m_daemonCheck.start(DAEMON_RESTART_MS);
}

void AgentApplication::daemonRegistered()
{
    m_daemonCheck.stop();

    checkVersions();
    checkExclusivePowerMode();

    // The daemon started after the login: the command of its active profile once
    runLoginCommand();

    if(m_daemonDown)
    {
        m_daemonDown = false;
        LOG_I("The daemon runs again");
        showNotification("info","Lenovo Legion daemon runs again","The settings are applied and the profiles switched again.",DAEMON_KEY,5000);
    }
}

void AgentApplication::checkDaemon()
{
    if(!m_daemonDown && QDBusConnection::systemBus().interface()->isServiceRegistered(SERVICE))
    {
        checkVersions();
        checkExclusivePowerMode();
        return;
    }

    if(m_daemonDown)
    {
        return;
    }

    /*
     * A shutdown stops the daemon before the session of the user
     */
    if(systemStopping())
    {
        LOG_I("The daemon stopped, the system shuts down");
        return;
    }

    const QString state = daemonUnitState();

    /*
     * The service runs only without D-Bus (no policy): the GUI works, nothing to tell
     */
    if(state == "active" || state == "activating" || state == "reloading")
    {
        LOG_W(QString("The daemon runs (").append(state).append(") without its name on the system bus, the policy io.github.bolekjar.LenovoLegion.conf missing?"));
        return;
    }

    m_daemonDown = true;
    LOG_W(QString("The daemon is not running (").append(state.isEmpty() ? QString("unknown") : state).append(')'));

    showNotification("warning","Lenovo Legion daemon is not running",
                     QString(state == "failed" ? "The daemon failed." : "The daemon is stopped.")
                     .append(" The settings are not applied and the profiles are not switched. Check: systemctl status lenovo-legion-daemon"),
                     DAEMON_KEY,0);
}

bool AgentApplication::systemStopping()
{
    QDBusMessage get = QDBusMessage::createMethodCall("org.freedesktop.systemd1","/org/freedesktop/systemd1","org.freedesktop.DBus.Properties","Get");

    get << QString("org.freedesktop.systemd1.Manager") << QString("SystemState");

    const QDBusReply<QDBusVariant> state = QDBusConnection::systemBus().call(get);

    return state.isValid() && state.value().variant().toString() == "stopping";
}

void AgentApplication::checkVersions()
{
    if(m_versionsTold)
    {
        return;
    }

    /*
     * The whole versions (2.34.0.beta.5 is not 2.34.0.beta.6), a daemon or a kernel module of a development build
     * (0.0.0, 2.34.0.beta.5.r10.g3b41e65) is another version too; not for a development build of the agent
     */
    const auto release = [](const QString& version) { return version.trimmed(); };
    const auto shown   = [](const QString& version) { return version == "0.0.0" ? QString("(a development build)") : version; };

    const QString agent = release(bj::framework::Application::app_version);

    if(agent.isEmpty() || agent == "0.0.0")
    {
        return;
    }

    QDBusMessage get = QDBusMessage::createMethodCall(SERVICE,PATH,"io.github.bolekjar.LenovoLegion.Data","Get");

    get << QString("MODULES");

    const QDBusReply<QString> reply = QDBusConnection::systemBus().call(get);

    if(!reply.isValid())
    {
        LOG_D(QString("Versions of the daemon not known: ").append(reply.error().message()));
        return;
    }

    const QJsonObject modules = QJsonDocument::fromJson(reply.value().toUtf8()).object();
    QStringList       others;

    if(const QString daemon = release(modules.value("daemon_version").toString()); !daemon.isEmpty() && daemon != agent)
    {
        others.append(QString("the daemon ").append(shown(daemon)));
    }

    for(const QJsonValue& module : modules.value("kernel_modules").toArray())
    {
        const QString loaded = release(module.toObject().value("version").toString());

        if(!loaded.isEmpty() && loaded != agent)
        {
            others.append(QString("the kernel module ").append(module.toObject().value("name").toString()).append(' ').append(shown(loaded)));
        }
    }

    if(others.isEmpty())
    {
        return;
    }

    m_versionsTold = true;

    LOG_W(QString("Another release runs: ").append(others.join(", ")).append(", the agent is ").append(agent));

    showNotification("warning","Lenovo Legion: restart the system",
                     QString("The update to ").append(agent).append(" is installed, but ").append(others.join(", "))
                     .append(" still runs. Restart the system to use the new version."),VERSIONS_KEY,0);
}

void AgentApplication::checkExclusivePowerMode()
{
    if(m_exclusiveTold || !categoryEnabled("power-mode-external"))
    {
        return;
    }

    QDBusMessage get = QDBusMessage::createMethodCall(SERVICE,PATH,"io.github.bolekjar.LenovoLegion.Data","Get");

    get << QString("DAEMON_SETTINGS");

    const QDBusReply<QString> reply = QDBusConnection::systemBus().call(get);

    if(!reply.isValid())
    {
        LOG_D(QString("The exclusive power mode control not known: ").append(reply.error().message()));
        return;
    }

    // An older daemon has no state, switched off by the user: nothing to tell
    const QJsonObject settings = QJsonDocument::fromJson(reply.value().toUtf8()).object();
    const QString     state    = settings.value("exclusive_power_mode_state").toString();

    if(!settings.value("exclusive_power_mode").toBool() || state.isEmpty() || state == "EXCLUSIVE_POWER_MODE_OWNED")
    {
        return;
    }

    m_exclusiveTold = true;

    const QString error = settings.value("exclusive_power_mode_error").toString();

    LOG_W(QString("The exclusive power mode control is not active: ").append(error));

    showNotification("warning","Power mode not protected",
                     QString("The exclusive power mode control of Lenovo Legion Linux Toolkit is not active")
                     .append(error.isEmpty() ? QString() : QString(": ").append(error))
                     .append(". Other programs may change the power mode. See Help, System check."),EXCLUSIVE_KEY,0);
}

QString AgentApplication::daemonUnitState()
{
    QDBusMessage getUnit = QDBusMessage::createMethodCall("org.freedesktop.systemd1","/org/freedesktop/systemd1",
                                                          "org.freedesktop.systemd1.Manager","LoadUnit");

    getUnit << QString(DAEMON_UNIT);

    const QDBusReply<QDBusObjectPath> unit = QDBusConnection::systemBus().call(getUnit);

    if(!unit.isValid())
    {
        return {};
    }

    QDBusMessage get = QDBusMessage::createMethodCall("org.freedesktop.systemd1",unit.value().path(),"org.freedesktop.DBus.Properties","Get");

    get << QString("org.freedesktop.systemd1.Unit") << QString("ActiveState");

    const QDBusReply<QDBusVariant> state = QDBusConnection::systemBus().call(get);

    return state.isValid() ? state.value().variant().toString() : QString();
}

void AgentApplication::showNotification(const QString &kind, const QString &title, const QString &text, const QString &key, int timeout, bool transient,
                                        const QStringList &actions)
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

    /*
     * Normal urgency also for a warning: a critical one (2) is never expired by the notification servers (mako, swaync,
     * KDE, quickshell ignore its timeout), so e.g. a profile loaded with a skipped setting stayed shown; a notification
     * which has to stay uses the timeout 0
     */
    hints.insert("urgency",QVariant::fromValue(static_cast<uchar>(1)));
    hints.insert("desktop-entry",QString("LenovoLegion"));
    hints.insert("image-path",icon);

    if(transient)
    {
        hints.insert("transient",true);
    }

    QDBusMessage message = QDBusMessage::createMethodCall("org.freedesktop.Notifications","/org/freedesktop/Notifications",
                                                          "org.freedesktop.Notifications","Notify");

    message << QString("Lenovo Legion")
            << m_ids.value(key,0u)
            << icon
            << title
            << text
            << actions
            << hints
            << timeout;

    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message),this);

    connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,kind,title,text,key,timeout,transient,actions](QDBusPendingCallWatcher* call) {
        const QDBusPendingReply<uint> reply = *call;

        if(reply.isError())
        {
            notificationFailed(kind,title,text,key,timeout,transient,actions,reply.error());
        }
        else
        {
            m_ids.insert(key,reply.value());

            // The notification replaced keeps its id: its actions are the new ones (or none)
            QStringList keys;

            for(qsizetype i = 0; i + 1 < actions.size(); i += 2)
            {
                keys << actions.at(i);
            }

            if(keys.isEmpty())
            {
                m_actions.remove(reply.value());
            }
            else
            {
                m_actions.insert(reply.value(),keys);
            }
        }

        call->deleteLater();
    });
}

void AgentApplication::notificationClosed(uint id, uint reason)
{
    for(auto it = m_ids.begin(); it != m_ids.end(); ++it)
    {
        if(it.value() == id)
        {
            LOG_D(QString("Notification %1 of %2 closed (reason %3), the next one is a new one").arg(id).arg(it.key()).arg(reason));
            m_ids.erase(it);
            m_actions.remove(id);
            return;
        }
    }
}

void AgentApplication::notificationFailed(const QString &kind, const QString &title, const QString &text, const QString &key, int timeout, bool transient,
                                          const QStringList &actions, const QDBusError &error)
{
    if(error.type() != QDBusError::ServiceUnknown || transient)
    {
        LOG_W(QString("Notification \"").append(title).append("\" not shown: ").append(error.message()));
        return;
    }

    /*
     * The server came while the call failed: at once, otherwise when it comes
     */
    if(QDBusConnection::sessionBus().interface()->isServiceRegistered(NOTIFICATIONS))
    {
        showNotification(kind,title,text,key,timeout,false,actions);
        return;
    }

    LOG_I(QString("Notification \"").append(title).append("\" waits for the notification server of the desktop"));

    m_pending.insert(key,{ kind, title, text, timeout, QDateTime::currentMSecsSinceEpoch(), actions });
}

void AgentApplication::notificationsRegistered()
{
    const auto pending = std::exchange(m_pending,{});
    const qint64 now   = QDateTime::currentMSecsSinceEpoch();

    for(auto it = pending.cbegin(); it != pending.cend(); ++it)
    {
        if(now - it->since > PENDING_MS)
        {
            LOG_D(QString("Notification not shown (too old): ").append(it->title));
            continue;
        }

        showNotification(it->kind,it->title,it->text,it.key(),it->timeout,false,it->actions);
    }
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
