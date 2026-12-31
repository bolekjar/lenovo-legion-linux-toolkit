// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#include "MainWindow.h"

#include "Settings.h"
#include "DataProviderManager.h"

#include "Ui/DiagnosticsExport.h"
#include "Ui/Advisor/Advisor.h"
#include "Ui/AppSettings.h"
#include "Ui/AppState.h"
#include "Ui/DataSource.h"
#include "Ui/FieldModel.h"
#include "Ui/KeyboardLayout.h"
#include "Ui/PageSources.h"
#include "Ui/Reflection.h"
#include "Ui/Theme.h"

#include <Core/Application.h>
#include <Core/LoggerHolder.h>

#include <QApplication>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QQuickWidget>
#include <QScreen>


namespace  LenovoLegionGui {

MainWindow::MainWindow(DataProviderManager &dataProviderManager, QWidget *parent) :
    QMainWindow(parent),
    m_dataProviderManager(dataProviderManager),
    m_view(nullptr),
    m_appState(nullptr)
{
    setWindowTitle("Lenovo Legion Linux Toolkit");
    setWindowIcon(QIcon(":/images/icons/LenovoLegionIco.png"));

    /*
     * Initial size: 85 % of the available area of the screen, at least the size of the layout (1483 x 961), at most the
     * available area (the logical size of a scaled display is smaller: 2560 x 1600 at 125 % is 2048 x 1280)
     */
    const QSize layoutSize(1483,961);

    if(const QScreen* screen = QGuiApplication::primaryScreen(); screen != nullptr)
    {
        const QSize available = screen->availableSize();

        resize((available * 0.85).expandedTo(layoutSize).boundedTo(available));
    }
    else
    {
        resize(layoutSize);
    }

    registerTypes();
    DataSource::setDataProvider(m_dataProviderManager.dataProvider());

    /*
     * Not connected until DataProviderManager reports the connection: no requests (no errors in the log)
     */
    DataSource::setConnected(false);

    /*
     * Reconnection to the daemon from the QML pages (Settings, status bar)
     */
    AppSettings::setReconnect([this]() {
        m_dataProviderManager.reconnectToDaemon();
    });

    m_view = new QQuickWidget(this);
    m_view->setResizeMode(QQuickWidget::SizeRootObjectToView);

    /*
     * Theme of the application, follows the theme selected in Settings
     */
    ApplicationSettings::ThemeType themeType = ApplicationSettings::ThemeType::NoTheme;
    ApplicationSettings::instance()->loadStylesheetTheme(themeType);
    auto* theme = new Theme(themeType,m_view);
    connect(ApplicationSettings::instance(),&ApplicationSettings::themeChanged,theme,&Theme::setTheme);

    m_appState = new AppState(QString::fromUtf8(bj::framework::Application::app_version),
                              [this]() { m_dataProviderManager.reconnectToDaemon(); },
                              [this]() { quitApplication(); },
                              m_view);

    m_view->rootContext()->setContextProperty("theme",theme);
    m_view->rootContext()->setContextProperty("appSettings",new AppSettings(m_view));
    m_view->rootContext()->setContextProperty("appState",m_appState);
    m_view->rootContext()->setContextProperty("advisor",new Advisor::Advisor(m_view));
    m_view->rootContext()->setContextProperty("diagnostics",new DiagnosticsExport(m_dataProviderManager.dataProvider(),m_view));
    m_view->rootContext()->setContextProperty("dataSources",DataSourceHub::instance());   // the writes running (status bar)

    connect(m_view,&QQuickWidget::statusChanged,this,[this](QQuickWidget::Status status) {
        if(status == QQuickWidget::Error)
        {
            for(const auto& error : m_view->errors())
            {
                LOG_E(QString("QML window: ").append(error.toString()));
            }
        }
    });

    m_view->setSource(QUrl("qrc:/ui/Shell.qml"));
    setCentralWidget(m_view);

    /*
     * Connect data provider manager events
     */
    connect(&m_dataProviderManager,&DataProviderManager::daemonNotification,this,&MainWindow::daemonNotification);
    connect(&m_dataProviderManager,&DataProviderManager::dameonConnectionStatus,this,&MainWindow::dameonConnectionStatus);
}

MainWindow::~MainWindow()
{
    AppSettings::setReconnect({});

    /*
     * Data sources of the pages are deleted with the view (they wait for their pending requests)
     */
    delete m_view;
    m_view = nullptr;
}

void MainWindow::addModules(std::unique_ptr<bj::framework::ApplicationModulesHandler>)
{}

void MainWindow::showAbout()
{
    show();
    raise();
    activateWindow();
    emit m_appState->aboutRequested();
}

void MainWindow::quitApplication()
{
    LOG_D("MainWindow: quit");

    m_quitting = true;
    QApplication::quit();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    /*
     * The application quits (Exit, Quit of the tray, the end of the session): the window is closed
     */
    if (m_quitting || !event->spontaneous() || !isVisible())
    {
        event->accept();
        return;
    }

    bool minimizeToTray = false;
    ApplicationSettings::instance()->loadMinimizeToTray(minimizeToTray);

    if (minimizeToTray)
    {
        hide();
        event->ignore();
        LOG_T("Window minimized to system tray");
        return;
    }

    /*
     * Closing the window quits the application: not left to the last closed window (the visible tray icon and the
     * hidden detail windows keep it running on some desktops, e.g. KDE)
     */
    event->accept();
    m_quitting = true;
    QMetaObject::invokeMethod(qApp,&QCoreApplication::quit,Qt::QueuedConnection);
}

void MainWindow::dameonConnectionStatus(bool isConnected)
{
    LOG_D(QString("MainWindow: daemon ").append(isConnected ? "connected" : "disconnected"));

    /*
     * The existing data sources (status bar, panels) read the data again, then the pages are created (Shell.qml).
     * The data sources of a new page load their data at once when they are created: the bindings of the page get the
     * data together (e.g. a slider value is not clamped by an empty range and the global values of the frequencies
     * are set). When disconnected the pages are removed first.
     */
    if(isConnected)
    {
        DataSource::setConnected(true);
        DataSource::reloadAll();
        m_appState->setConnected(true);
    }
    else
    {
        m_appState->setConnected(false);
        DataSource::setConnected(false);
        DataSource::reloadAll();
    }
}

void MainWindow::daemonNotification(const legion::messages::Notification &msg)
{
    /*
     * Only the data types of the notification ((legion.ui.reload) in Notification.proto)
     */
    if(msg.action() == legion::messages::Notification::DATA_CHANGED)
    {
        DataSource::reloadDataType(static_cast<int>(msg.data_type()));
    }
    else
    {
        DataSource::reloadForNotification(msg.action());
    }

    /*
     * Everything else (e.g. information about the camera shutter) is up to QML
     */
    QVariantMap notification = Reflection::toVariant(msg);

    const auto* descriptor = msg.GetDescriptor();

    for(int i = 0; i < descriptor->field_count(); ++i)
    {
        const auto* field = descriptor->field(i);
        const QString name = QString::fromStdString(std::string(field->name()));

        if(!field->is_repeated() && field->has_presence() && !msg.GetReflection()->HasField(msg,field))
        {
            notification.remove(name);
            continue;
        }

        if(field->cpp_type() == google::protobuf::FieldDescriptor::CPPTYPE_ENUM && !field->is_repeated() && notification.contains(name))
        {
            const auto* value = field->enum_type()->FindValueByNumber(notification.value(name).toInt());

            if(value != nullptr)
            {
                notification.insert(name,QString::fromStdString(std::string(value->name())));
            }
        }
    }

    emit m_appState->daemonNotification(notification);
}

void MainWindow::registerTypes()
{
    static bool registered = false;

    if(registered)
    {
        return;
    }

    registered = true;

    QQuickStyle::setStyle("Fusion");

    qmlRegisterType<DataSource>("LenovoLegion.Ui",1,0,"DataSource");
    qmlRegisterType<PageSources>("LenovoLegion.Ui",1,0,"PageSources");
    qmlRegisterType<KeyboardLayout>("LenovoLegion.Ui",1,0,"KeyboardLayout");
    qmlRegisterUncreatableType<FieldModel>("LenovoLegion.Ui",1,0,"FieldModel","FieldModel is created by DataSource.field()");
}

}
