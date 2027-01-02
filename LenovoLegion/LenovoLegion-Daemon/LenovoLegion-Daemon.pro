TEMPLATE = app
TARGET = $${APPLICATION_NAME2}

QT       += core network dbus
# No Qt Gui: it links libGL and libGLX loads the GPU vendor library (NVIDIA GLX) at the start of the daemon
QT       -= gui

CONFIG += c++20 cmdline link_pkgconfig

PKGCONFIG += protobuf

DESTDIR = $${DESTINATION_BIN_PATH}

# Main Framework sources
SOURCES +=  \
        Application.cpp \
        Authorization.cpp \
        DBus/DBusService.cpp \
        DaemonSettingsManager.cpp \
        DataProvider.cpp \
        DataProviderManager.cpp \
        ProtocolParser.cpp \
        ProtocolProcessor.cpp \
        ProtocolProcessorBase.cpp \
        ProtocolProcessorNotifier.cpp \
        SysFsDriverManager.cpp \
        Settings.cpp \
        Paths.cpp \
        PowerModeOwner.cpp \
        DesktopPowerProfile.cpp \
        main.cpp

# Data providers of the framework
SOURCES += \
        DataProviders/DataProviderDaemonSettings.cpp \
        DataProviders/DataProviderProfiles.cpp \
        DataProviders/DataProviderAutomation.cpp \
        DataProviders/DataProviderDiagnostics.cpp \
        DataProviders/AutomationProcesses.cpp \
        DataProviders/DataProviderModules.cpp

# Daemon modules framework sources
SOURCES +=  \
        Modules/ModuleDataProviderAdapter.cpp \
        Modules/ModuleHost.cpp \
        Modules/ModuleLoader.cpp \
        Modules/ModuleSettingsStorage.cpp

#Main Framework headers
HEADERS += \
        Application.h \
        Authorization.h \
        DBus/DBusService.h \
        DaemonSettingsManager.h \
        DataProvider.h \
        PowerModeOwner.h \
        DesktopPowerProfile.h \
        ProfileKeeper.h \
        DataProviderManager.h \
        Message.h \
        ProtocolParser.h \
        ProtocolProcessor.h \
        ProtocolProcessorBase.h \
        ProtocolProcessorNotifier.h \
        Settings.h \
        Paths.h \
        SysFsDriverManager.h

# Data providers of the framework
HEADERS += \
        DataProviders/DataProviderDaemonSettings.h \
        DataProviders/DataProviderProfiles.h \
        DataProviders/DataProviderAutomation.h \
        DataProviders/DataProviderDiagnostics.h \
        DataProviders/AutomationProcesses.h \
        DataProviders/DataProviderModules.h

HEADERS +=  \
        Modules/ModuleDataProviderAdapter.h \
        Modules/ModuleHost.h \
        Modules/ModuleLoader.h \
        Modules/ModuleSettingsStorage.h

# Daemon module API (SDK) headers in the code model of the daemon (the SDK project is TEMPLATE = aux, not compiled)
HEADERS += $$files($$PWD/../LenovoLegion-DaemonSDK/*.h)

# Daemon module API (SDK) and messages used by modules,
# hardware is handled by modules (.so) loaded at runtime from modules/ (LenovoLegion-DaemonModules)
INCLUDEPATH += $$PWD/../LenovoLegion-DaemonSDK \
               $$PWD/../LenovoLegion-PrepareBuild

# Protocol messages, shared library (must be linked only once per process, see LenovoLegion-Messages.pro)
include(../LenovoLegion-Messages/LenovoLegion-Messages.pri)

LIBS += -l$${PROJECT_LIBS_NAME} -ludev

DISTFILES +=  \
    lenovo-legion-daemon.service \
    io.github.bolekjar.LenovoLegion.conf \
    lenovo-legion.sysusers \
    lenovo-legion-setup.sh \
    lenovo-legion-cleanup.sh \
    ModulesDesign.md
