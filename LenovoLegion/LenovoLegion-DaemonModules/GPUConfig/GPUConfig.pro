#-------------------------------------------------
#
# Daemon module GPUConfig - check of the configuration of the system for the discrete NVIDIA GPU
# Dynamic module (.so) loaded by the daemon from modules/ (see LenovoLegion-Daemon/ModulesDesign.md)
#
#-------------------------------------------------
TEMPLATE        = lib
TARGET          = DaemonModuleGPUConfig

include(../ModuleKit/ModuleKit.pri)

HEADERS += \
    SysFsDataProviderGPUConfig.h

SOURCES += \
    ModuleGPUConfig.cpp \
    SysFsDataProviderGPUConfig.cpp
