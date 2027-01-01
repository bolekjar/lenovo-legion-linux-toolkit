#-------------------------------------------------
#
# Daemon module PowerConfig - check of the configuration of the system for the power settings of the CPU
# Dynamic module (.so) loaded by the daemon from modules/ (see LenovoLegion-Daemon/ModulesDesign.md)
#
#-------------------------------------------------
TEMPLATE        = lib
TARGET          = DaemonModulePowerConfig

include(../ModuleKit/ModuleKit.pri)

HEADERS += \
    SysFsDataProviderPowerConfig.h

SOURCES += \
    ModulePowerConfig.cpp \
    SysFsDataProviderPowerConfig.cpp
