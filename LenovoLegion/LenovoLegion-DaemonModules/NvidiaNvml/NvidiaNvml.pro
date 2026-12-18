#-------------------------------------------------
#
# Daemon module NvidiaNvml - NVIDIA GPU (NVML)
# Dynamic module (.so) loaded by the daemon from modules/ (see LenovoLegion-Daemon/ModulesDesign.md)
#
#-------------------------------------------------
TEMPLATE        = lib
TARGET          = DaemonModuleNvidiaNvml

include(../ModuleKit/ModuleKit.pri)

# NVML (libnvidia-ml), only this module depends on it. Always from CUDA, the build does not depend on the NVIDIA
# driver: nvml.h and the stub library (the same soname libnvidia-ml.so.1, the driver library is loaded at run time).
# CUDA: $CUDA_PATH of the environment, /opt/cuda (Arch), /usr/local/cuda (NVIDIA repository of Ubuntu, Fedora)
CUDA_PATH       = $$(CUDA_PATH)
isEmpty(CUDA_PATH):exists(/opt/cuda/include/nvml.h):        CUDA_PATH = /opt/cuda
isEmpty(CUDA_PATH):exists(/usr/local/cuda/include/nvml.h):  CUDA_PATH = /usr/local/cuda

!exists($${CUDA_PATH}/include/nvml.h)|!exists($${CUDA_PATH}/lib64/stubs/libnvidia-ml.so) {
    error("NVML of CUDA not found (include/nvml.h, lib64/stubs/libnvidia-ml.so): install CUDA or set CUDA_PATH")
}

INCLUDEPATH     += $${CUDA_PATH}/include
LIBS            += -L$${CUDA_PATH}/lib64/stubs -lnvidia-ml

HEADERS += \
    DataProviderNvidiaNvml.h

SOURCES += \
    DataProviderNvidiaNvml.cpp \
    ModuleNvidiaNvml.cpp
