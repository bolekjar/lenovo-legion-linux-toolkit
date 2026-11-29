#-------------------------------------------------
#
# Daemon module PowerStatistics - statistics of the power behaviour (CPU power, temperature, throttling, iGPU
# throttling) collected all the time for the power assistant of the GUI (UiDesign.md 9.3)
# Dynamic module (.so) loaded by the daemon from modules/ (see LenovoLegion-Daemon/ModulesDesign.md)
#
#-------------------------------------------------
TEMPLATE        = lib
TARGET          = DaemonModulePowerStatistics

include(../ModuleKit/ModuleKit.pri)

HEADERS += \
    SysFsDataProviderPowerStatistics.h

SOURCES += \
    SysFsDataProviderPowerStatistics.cpp \
    ModulePowerStatistics.cpp
