TEMPLATE = app
TARGET = $${APPLICATION_NAME}

QT       += core gui widgets network qml quick quickwidgets quickcontrols2 concurrent dbus

CONFIG += c++20 link_pkgconfig
PKGCONFIG += protobuf

DESTDIR = $${DESTINATION_BIN_PATH}

SOURCES +=               \
        Application.cpp  \
        DataProvider.cpp \
        DataProviderManager.cpp \
        MainWindow.cpp   \
        ProtocolProcessor.cpp \
        ProtocolProcessorBase.cpp \
        ProtocolProcessorNotifier.cpp \
        Settings.cpp \
        main.cpp

HEADERS +=          \
        Application.h \
        DataProvider.h \
        DataProviderManager.h \
        MainWindow.h  \
        ProtocolProcessor.h \
        RequestResult.h \
        ProtocolProcessorBase.h \
        ProtocolProcessorNotifier.h \
        Settings.h

HEADERS += \
        ../LenovoLegion-Daemon/ProtocolParser.h

SOURCES += \
        ../LenovoLegion-Daemon/ProtocolParser.cpp

# Protocol messages, shared library (the same as the daemon uses, see LenovoLegion-Messages.pro)
include(../LenovoLegion-Messages/LenovoLegion-Messages.pri)

LIBS += -l$${PROJECT_LIBS_NAME}

RESOURCES += \
    Resources.qrc

OTHER_FILES += \
    LenovoLegion.desktop

QMAKE_POST_LINK += $$quote($${SYSTEM_CP} $${PROJECT_ROOT_PATH}/LenovoLegion-Application/LenovoLegionIco.png $${DESTINATION_PATH}$$escape_expand(\\n\\t))

# Generic GUI (UiDesign.md): window, generic data model and state for QML
SOURCES += \
        Ui/Advisor/Advisor.cpp \
        Ui/Advisor/AdvisorModel.cpp \
        Ui/Advisor/AdvisorSettings.cpp \
        Ui/Advisor/Assessment.cpp \
        Ui/Advisor/Metrics/CpuFrequencyMetrics.cpp \
        Ui/Advisor/Metrics/CpuPowerMetrics.cpp \
        Ui/Advisor/Metrics/GpuMeasuredMetrics.cpp \
        Ui/Advisor/Metrics/GpuMetrics.cpp \
        Ui/Advisor/Metrics/MeasuredMetrics.cpp \
        Ui/Advisor/SourcesSnapshot.cpp \
        Ui/Advisor/Rules/RuleBatteryPowerWaste.cpp \
        Ui/Advisor/Rules/RuleConservationMode.cpp \
        Ui/Advisor/Rules/RuleCpuFrequencyCapped.cpp \
        Ui/Advisor/Rules/RuleEnergyPreference.cpp \
        Ui/Advisor/Rules/RuleFanCurve.cpp \
        Ui/Advisor/Rules/RuleLowWattageAdapter.cpp \
        Ui/Advisor/Rules/RuleMeasuredGpu.cpp \
        Ui/Advisor/Rules/RuleMeasuredThrottling.cpp \
        Ui/Advisor/Rules/RuleGpuConfig.cpp \
        Ui/Advisor/Rules/RuleShortTermBelowLongTerm.cpp \
        Ui/AppSettings.cpp \
        Ui/AppState.cpp \
        Ui/DataSource.cpp \
        Ui/DiagnosticsExport.cpp \
        Ui/FieldModel.cpp \
        Ui/KeyboardLayout.cpp \
        Ui/PageSources.cpp \
        Ui/Reflection.cpp \
        Ui/SettingsDescription.cpp \
        Ui/Theme.cpp

HEADERS += \
        Ui/Advisor/Advisor.h \
        Ui/Advisor/AdvisorModel.h \
        Ui/Advisor/AdvisorSettings.h \
        Ui/Advisor/Assessment.h \
        Ui/Advisor/Finding.h \
        Ui/Advisor/Metric.h \
        Ui/Advisor/Metrics/Common.h \
        Ui/Advisor/Registry.h \
        Ui/Advisor/Rule.h \
        Ui/Advisor/Snapshot.h \
        Ui/Advisor/SourcesSnapshot.h \
        Ui/Advisor/Rules/Common.h \
        Ui/AppSettings.h \
        Ui/AppState.h \
        Ui/DataSource.h \
        Ui/DiagnosticsExport.h \
        Ui/FieldModel.h \
        Ui/KeyboardLayout.h \
        Ui/PageSources.h \
        Ui/Reflection.h \
        Ui/SettingsDescription.h \
        Ui/Theme.h

RESOURCES += \
        Ui/Ui.qrc

DISTFILES += \
        UiDesign.md
