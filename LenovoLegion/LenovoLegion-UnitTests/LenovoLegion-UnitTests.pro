#-------------------------------------------------
#
# Unit tests of the GUI without the daemon: rules, metrics and the assessment of the power assistant
# (UiDesign.md 9) on fixed snapshots. Built next to the libraries, not installed.
#
#-------------------------------------------------
TEMPLATE = app
TARGET   = $${PROJECT_TEST_NAME}

DESTDIR  = $${DESTINATION_LIB_PATH}

QT      += testlib
QT      -= gui

CONFIG  += c++20 qt console warn_on depend_includepath testcase
CONFIG  -= app_bundle

ADVISOR_PATH = $$PWD/../LenovoLegion-Application/Ui/Advisor

INCLUDEPATH += $${ADVISOR_PATH}

SOURCES += \
    tst_Advisor.cpp \
    $${ADVISOR_PATH}/Assessment.cpp \
    $${ADVISOR_PATH}/Metrics/CpuFrequencyMetrics.cpp \
    $${ADVISOR_PATH}/Metrics/CpuPowerMetrics.cpp \
    $${ADVISOR_PATH}/Metrics/GpuMeasuredMetrics.cpp \
    $${ADVISOR_PATH}/Metrics/GpuMetrics.cpp \
    $${ADVISOR_PATH}/Metrics/MeasuredMetrics.cpp \
    $${ADVISOR_PATH}/Rules/RuleBatteryPowerWaste.cpp \
    $${ADVISOR_PATH}/Rules/RuleConservationMode.cpp \
    $${ADVISOR_PATH}/Rules/RuleCpuFrequencyCapped.cpp \
    $${ADVISOR_PATH}/Rules/RuleEnergyPreference.cpp \
    $${ADVISOR_PATH}/Rules/RuleFanCurve.cpp \
    $${ADVISOR_PATH}/Rules/RuleLowWattageAdapter.cpp \
    $${ADVISOR_PATH}/Rules/RuleMeasuredGpu.cpp \
    $${ADVISOR_PATH}/Rules/RuleMeasuredThrottling.cpp \
    $${ADVISOR_PATH}/Rules/RuleGpuConfig.cpp \
    $${ADVISOR_PATH}/Rules/RuleShortTermBelowLongTerm.cpp

HEADERS += \
    MapSnapshot.h
