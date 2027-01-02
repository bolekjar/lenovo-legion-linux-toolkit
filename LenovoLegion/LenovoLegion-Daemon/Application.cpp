// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include <Application.h>
#include "Paths.h"
#include "Authorization.h"
#include "DBus/DBusService.h"
#include "DesktopPowerProfile.h"

#include "ProtocolProcessor.h"
#include "ProtocolProcessorNotifier.h"

#include "DataProviderManager.h"
#include "SysFsDriverManager.h"
#include "DaemonSettingsManager.h"
#include "PowerModeOwner.h"

/*
 * Data providers of the framework, hardware is handled by daemon modules (.so in modules/, see ModulesDesign.md)
 */
#include "DataProviders/DataProviderDaemonSettings.h"
#include "DataProviders/DataProviderProfiles.h"
#include "DataProviders/DataProviderDiagnostics.h"
#include "DataProviders/DataProviderAutomation.h"
#include "DataProviders/DataProviderModules.h"

#include "Modules/ModuleLoader.h"
#include "Modules/ModuleDataProviderAdapter.h"


#include <Core/LoggerHolder.h>
#include <Core/Application.h>

#include <OS/Linux/Signal.h>

#include <QDir>

#include <algorithm>
#include <vector>

#include <cerrno>
#include <cstddef>
#include <signal.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <grp.h>
#include <pwd.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>

namespace LenovoLegionDaemon {

Application::Application(int &argc, char *argv[]) :
    QCoreApplication(argc,argv),
    m_socketsPath(SOCKET_DIR),
    m_serverSocket(new QLocalServer(this)),
    m_serverSocketNotification(new QLocalServer(this)),
    m_sysFsDriverManager(new SysFsDriverManager(this)),
    m_dataProviderManager(new DataProviderManager(this)),
    m_dataProviderModules(nullptr),
    m_dbusService(new DBusService(m_dataProviderManager,this)),
    m_protocolProcessor(nullptr),
    m_protocolProcessorNotification(nullptr)
{
    /*
     * The settings and the logs outside of the directory of the version (Paths.h), the settings of a previous version
     * taken over at the first start
     */
    Paths::createDirectories();

    LoggerHolder::getInstance().init(QDir(Paths::logDir()).filePath(QString(bj::framework::Application::apps_names[1]).append(".log")).toStdString());

    Paths::importLegacySettings();
    Paths::migrateSettings();


    /*
     * Data providers of the framework, hardware data providers are daemon modules loaded in appInitImpl
     */
    m_dataProviderManager->addDataProvider(new DataProviderDaemonSettings(m_dataProviderManager));
    auto* profiles = new DataProviderProfiles(m_dataProviderManager);

    m_dataProviderManager->addDataProvider(profiles);

    connect(m_dataProviderManager,&DataProviderManager::providerNotification,profiles,&DataProviderProfiles::providerNotification);

    m_dataProviderAutomation = new DataProviderAutomation(m_dataProviderManager);
    m_dataProviderManager->addDataProvider(m_dataProviderAutomation);

    connect(m_dataProviderManager,&DataProviderManager::providerNotification,m_dataProviderAutomation,&DataProviderAutomation::providerNotification);

    m_dataProviderManager->addDataProvider(new DataProviderDiagnostics(m_dataProviderManager));

    m_dataProviderModules = new DataProviderModules(m_dataProviderManager);
    m_dataProviderManager->addDataProvider(m_dataProviderModules);
}

void Application::appRollBackImpl() noexcept
{
    /*
     * Initialization failed, remove sockets
     */
    m_serverSocket->close();
    m_serverSocketNotification->close();
}

void Application::appStartImpl()
{}

void Application::appInitImpl(std::unique_ptr<ApplicationModulesHandler_T> modules)
{
     LOG_I(QString("Application ").append(bj::framework::Application::apps_names[1]).append(" version=").append(bj::framework::Application::app_version).append(" is starting ..."));

    /*
     * Kernel modules of another release: an update without a restart of the system (the kernel modules are loaded at
     * the boot, the daemon works with their interface)
     */
    if(const QStringList others = DataProviderModules::kernelModulesOfAnotherRelease(); !others.isEmpty())
    {
        LOG_W(QString("Kernel modules of another release are loaded (").append(others.join(", ")).append("), the daemon is ")
              .append(bj::framework::Application::app_version).append(": restart the system after the update"));
    }

    /*
     * Check if you are root
     */
    if(geteuid() != 0)
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::NOT_ROOT,"You must be root to run this application!");
    }

    /*
     * Check socket directory
     */
    if(!prepareSocketDir())
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::SOCKET_DIR_ERROR,std::string("Socket directory ").append(m_socketsPath.toStdString()).append(" is not usable !").c_str());
    }

    /*
     * Set signal handler
     */
    if(!bj::framework::Signal::SetSignalHandler(SIGINT,std::bind(&Application::signalEventHandler,this,std::placeholders::_1)) ||
       !bj::framework::Signal::SetSignalHandler(SIGTERM,std::bind(&Application::signalEventHandler,this,std::placeholders::_1)))
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::SIGNAL_ERROR,std::string("Unable to set signal handler : ").append(strerror(errno)).c_str());
    }


    /*
     * Start servers before touching the hardware, fail fast if sockets are not usable.
     * Connections are accepted from the event loop, i.e. after the initialization is finished.
     */

    /*
     * Start Server
     */
    connect(m_serverSocket,&QLocalServer::newConnection,this,&Application::newConnectionHandler);

    startServer(m_serverSocket,QString(m_socketsPath).append(SOCKET_NAME).toStdString().c_str());


    /*
     * Start notification server
     */
    connect(m_serverSocketNotification,&QLocalServer::newConnection,this,&Application::newConnectionNotificationHandler);

    startServer(m_serverSocketNotification,QString(m_socketsPath).append(SOCKET_NAME_NOTIFICATION).toStdString().c_str());


    /*
     * Settings of the daemon first: the debug / trace logging also for the loading and the init of the modules
     */
    DaemonSettingsManager::getInstance().loadDaemonSettings();

    /*
     * The power mode owned before anything sets it (the saved settings; power-profiles-daemon, tuned starting after the
     * daemon are refused)
     */
    PowerModeOwner::getInstance().update(m_dataProviderManager);

    /*
     * Load daemon modules (.so) from modules/, registered as data providers
     */
    std::vector<ModuleLoader::NotLoaded> notLoaded;

    ModuleLoader::loadModules(*modules,m_sysFsDriverManager,m_dataProviderManager,notLoaded);

    m_dataProviderModules->setNotLoaded(notLoaded);


    /*
     * A module may hold the profiles of the automation from its init (IModuleHost::holdAutomation)
     */
    ModuleDataProviderAdapter::setAutomationHoldHandler([this](ModuleDataProviderAdapter& module,bool hold) {
        m_dataProviderAutomation->hold(module.info().name,hold);
    });

    /*
     * Init Data Providers
     */
    m_dataProviderManager->initDataProviders();


    /*
     * Load settings
     */
    DaemonSettingsManager::getInstance().loadAllSettings(m_dataProviderManager);

    /*
     * The power profile of the desktop follows the power mode restored (when it is switched on)
     */
    m_desktopPowerProfile = new DesktopPowerProfile(m_dataProviderManager,m_dbusService,this);
    m_desktopPowerProfile->update();

    /*
     * The drivers of a module came later (a kernel module, a device registered later): its settings applied again
     */
    m_hardwareTimer = new QTimer(this);
    m_hardwareTimer->setSingleShot(true);
    m_hardwareTimer->setInterval(HARDWARE_SETTLE_MS);

    connect(m_hardwareTimer,&QTimer::timeout,this,[this] {
        DaemonSettingsManager::getInstance().applyAfterHardware(m_dataProviderManager,std::exchange(m_hardwareModules,{}));
    });

    ModuleDataProviderAdapter::setHardwareHandler([this](ModuleDataProviderAdapter& module) {
        // lenovo_legion loaded later: its device of the power mode owned now
        PowerModeOwner::getInstance().update(m_dataProviderManager);

        // A driver coming while the settings are applied (e.g. NVML opened by them) gets them already
        if(DaemonSettingsManager::getInstance().applying())
        {
            return;
        }

        m_hardwareModules.insert(&module);

        if(!m_hardwareTimer->isActive())
        {
            m_hardwareTimer->start();
        }
    });

    /*
     * Automatic switching of the profiles: the rule of the current power source after the saved settings
     */
    m_dataProviderAutomation->start();

    /*
     * D-Bus facade on the system bus, after the saved settings (optional: without the bus or its policy the daemon runs
     * without it)
     */
    m_dbusService->start();
}

void Application::appStopImpl() noexcept
{
    LOG_I("Stopping application ... ");

    // No settings applied any more for a driver coming while the modules stop
    ModuleDataProviderAdapter::setHardwareHandler({});
    ModuleDataProviderAdapter::setAutomationHoldHandler({});
    m_hardwareModules.clear();

    if(m_hardwareTimer != nullptr)
    {
        m_hardwareTimer->stop();
    }


    /*
     * Stop notification Protocol processor
     */
    deleteProtocolProcessor(m_protocolProcessorNotification);


    /*
     * Stop Protocol processors
     */
    deleteProtocolProcessor(m_protocolProcessor);

    /*
     * Event loop is not running anymore, process deferred deletes of protocol processors now
     */
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    /*
     * Stop Server
     */
    disconnect(m_serverSocket,&QLocalServer::newConnection,this,&Application::newConnectionHandler);
    m_serverSocket->close();

    /*
     * Stop notification server
     */
    disconnect(m_serverSocketNotification,&QLocalServer::newConnection,this,&Application::newConnectionNotificationHandler);
    m_serverSocketNotification->close();

    /*
     * Save settings
     */
    DaemonSettingsManager::getInstance().saveAllSettingsOnExit(m_dataProviderManager);

    /*
     * Remove Data Providers
     */
    m_dataProviderManager->cleanDataProviders();


    LOG_I(QString("Application ").append(bj::framework::Application::apps_names[1]).append(" version=").append(bj::framework::Application::app_version).append(" stopped !"));
}

namespace {

/*
 * Notification of systemd (Type=notify, sd_notify without libsystemd): a datagram to $NOTIFY_SOCKET ("@..." abstract)
 */
void notifySystemd(const char* state)
{
    const char* path = getenv("NOTIFY_SOCKET");

    if(path == nullptr || path[0] == '\0' || strlen(path) >= sizeof(sockaddr_un::sun_path))
    {
        return;
    }

    const int fd = socket(AF_UNIX,SOCK_DGRAM | SOCK_CLOEXEC,0);

    if(fd < 0)
    {
        return;
    }

    sockaddr_un address {};
    address.sun_family = AF_UNIX;
    memcpy(address.sun_path,path,strlen(path));

    if(address.sun_path[0] == '@')
    {
        address.sun_path[0] = '\0';
    }

    const socklen_t length = static_cast<socklen_t>(offsetof(sockaddr_un,sun_path) + strlen(path));

    if(sendto(fd,state,strlen(state),MSG_NOSIGNAL,reinterpret_cast<const sockaddr*>(&address),length) < 0)
    {
        LOG_W(QString("systemd can not be notified: ").append(strerror(errno)));
    }

    close(fd);
}

}

void Application::appMainLoop()
{
    LOG_I("Application appMainLoop started!");

    /*
     * Ready for systemd (Type=notify): the modules initialized, the saved settings applied, the dGPU removed in the GPU
     * mode iGPU only; the display manager starts after it (Before=display-manager.service), the session finds the
     * hardware set and the dGPU not opened by the session in iGPU only
     */
    notifySystemd("READY=1");

    exec();
    LOG_I("Application appMainLoop ended!");
}

void Application::setLogingSeverityLevel(const bj::framework::Logger::SEVERITY_BITSET &severity)
{
    LoggerHolder::getInstance().setSeverity(severity);
}

const QDir Application::modulesPath() const
{
    return QDir(QCoreApplication::applicationDirPath().append(QDir::separator()).append(bj::framework::Application::modules_dir).append(QDir::separator()));
}

void Application::newConnectionHandler()
{
    acceptConnection<ProtocolProcessor>(m_serverSocket,m_protocolProcessor,"client");
}

void Application::newConnectionNotificationHandler()
{
    acceptConnection<ProtocolProcessorNotifier>(m_serverSocketNotification,m_protocolProcessorNotification,"notification client");
}

template<class Processor>
void Application::acceptConnection(QLocalServer *server, ProtocolProcessorBase *&protocolProcessor, const QString &name)
{
    LOG_D(QString("New ").append(name).append(" connection !"));

    QLocalSocket* newSocket = server->nextPendingConnection();
    if(!newSocket)
    {
        LOG_W("nextPendingConnection returned null!");
        return;
    }

    if(!isClientAuthorized(newSocket))
    {
        LOG_W(QString("Unauthorized ").append(name).append(", refuse connection !"));
        ProtocolProcessorBase::refuseConnection(newSocket);
        return;
    }

    if(protocolProcessor != nullptr && protocolProcessor->isRunning())
    {
        LOG_W(QString("Other ").append(name).append(" is connected, refuse connection !"));
        ProtocolProcessorBase::refuseConnection(newSocket);
        return;
    }

    deleteProtocolProcessor(protocolProcessor);

    ProtocolProcessorBase* newProcessor = nullptr;
    QString                error;

    try {
        newProcessor = new Processor(m_dataProviderManager, newSocket, this);

        connect(newProcessor,&ProtocolProcessorBase::clientDisconnected,this,[this,&protocolProcessor,name]() {
            LOG_D(QString(name).append(" disconnected, stopping processor !"));
            deleteProtocolProcessor(protocolProcessor);
        });

        newProcessor->start();

        // Only assign to member if everything succeeded
        protocolProcessor = newProcessor;
        return;
    }
    catch(const bj::framework::exception::Exception& ex)
    {
        error = QString::fromStdString(bj::framework::exception::ExceptionBuilder::print(ex));
    }
    catch(const std::exception& ex)
    {
        error = QString::fromUtf8(ex.what());
    }
    catch(...)
    {
        error = "Unknown error !";
    }

    LOG_E(QString("Unable to accept ").append(name).append(" connection, connection is dropped: ").append(error));

    /*
     * Processor owns the socket (closed and deleted in its destructor)
     */
    if(newProcessor != nullptr)
    {
        delete newProcessor;
    }
    else
    {
        ProtocolProcessorBase::refuseConnection(newSocket);
    }
}

void Application::deleteProtocolProcessor(ProtocolProcessorBase *&protocolProcessor)
{
    if(protocolProcessor == nullptr)
    {
        return;
    }

    // Disconnect ALL signals/slots FIRST to prevent queued signals from delivering
    disconnect(protocolProcessor, nullptr, nullptr, nullptr);

    // Block signals immediately (additional safety)
    protocolProcessor->blockSignals(true);

    // Stop the processor (closes socket, prevents new events)
    protocolProcessor->stop();

    protocolProcessor->deleteLater();
    protocolProcessor = nullptr;
}


bool Application::prepareSocketDir() const
{
    struct stat st {};

    /*
     * Started without systemd (RuntimeDirectory): the directory is created, owned by root, writable only by root
     */
    if(lstat(m_socketsPath.toStdString().c_str(),&st) != 0 && errno == ENOENT)
    {
        if(mkdir(m_socketsPath.toStdString().c_str(),0755) != 0 && errno != EEXIST)
        {
            LOG_E(QString("Unable to create socket directory ").append(m_socketsPath).append(" : ").append(strerror(errno)));
            return false;
        }

        chmod(m_socketsPath.toStdString().c_str(),0755);   // not changed by the umask
    }

    if(lstat(m_socketsPath.toStdString().c_str(),&st) != 0)
    {
        LOG_E(QString("Unable to stat socket directory ").append(m_socketsPath).append(" : ").append(strerror(errno)));
        return false;
    }

    if(!S_ISDIR(st.st_mode) || st.st_uid != 0 || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0)
    {
        LOG_E(QString("Socket directory ").append(m_socketsPath).append(" must be a directory owned by root and writable only by root !"));
        return false;
    }

    return true;
}

void Application::startServer(QLocalServer *server, const char *name)
{
    /*
     * Socket is created as 0660 root:root, group is changed to SOCKET_GROUP afterwards.
     * If the group is missing, socket stays accessible only by root.
     */
    server->setSocketOptions(QLocalServer::UserAccessOption | QLocalServer::GroupAccessOption);
    server->setMaxPendingConnections(1);

    /*
     * The path must fit sun_path of sockaddr_un, a longer path fails with an unclear error
     */
    if(strlen(name) >= sizeof(sockaddr_un::sun_path))
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::SOCKET_LISTEN_ERROR,QString("Socket path ").append(name).append(" is too long (max ").append(QString::number(sizeof(sockaddr_un::sun_path) - 1)).append(" bytes)").toStdString().c_str());
    }

    /*
     * Remove stale socket after crash, SOCKET_DIR is writable only by root
     */
    QLocalServer::removeServer(name);

    if(!server->listen(name))
    {
        THROW_EXCEPTION(exception_T,ERROR_CODES::SOCKET_LISTEN_ERROR,QString("Unable to listen on ").append(name).append(" : ").append(server->errorString()).toStdString().c_str());
    }

    const struct group* grp = getgrnam(SOCKET_GROUP);
    if(grp == nullptr)
    {
        LOG_E(QString("Group ").append(SOCKET_GROUP).append(" does not exist, socket ").append(server->fullServerName()).append(" is accessible only by root !"));
        return;
    }

    if(lchown(server->fullServerName().toLocal8Bit().constData(),0,grp->gr_gid) != 0)
    {
        LOG_E(QString("Unable to change group of socket ").append(server->fullServerName()).append(" : ").append(strerror(errno)));
    }
}

bool Application::isClientAuthorized(QLocalSocket *socket) const
{
    struct ucred cred {};
    socklen_t    len = sizeof(cred);

    if(getsockopt(static_cast<int>(socket->socketDescriptor()),SOL_SOCKET,SO_PEERCRED,&cred,&len) != 0)
    {
        LOG_W(QString("Unable to get client credentials : ").append(strerror(errno)));
        return false;
    }

    return Authorization::isAuthorized(cred.uid,cred.gid);
}

void Application::signalEventHandler(int signal) noexcept
{
    LOG_D(QString("Signal ").append(QString::number(signal)).append(" received!"));

    if(signal == SIGINT || signal == SIGTERM)
    {
        QCoreApplication::exit(0);
    }
}



bool Application::notify(QObject* receiver, QEvent* event) {
  try {
      return QCoreApplication::notify(receiver, event);
  }
  catch(const bj::framework::exception::Exception& ex)
  {
      LOG_E(bj::framework::exception::ExceptionBuilder::print(ex).c_str());
  } catch (...) {
      LOG_E(bj::framework::exception::ExceptionBuilder::print(__FILE__,__FUNCTION__,__LINE__,1,"Unknown error !").c_str());
  }

  /*
   * Errors of a client connection are handled by its protocol processor (only that client is disconnected),
   * calls into daemon modules by ModuleHost. Anything else is only logged, the clients stay connected.
   */
  return false;
}

}
