#-------------------------------------------------
#
# Unit tests of ModuleKit without the hardware: the views of the drivers on fake files of the kernel in a temporary
# directory (LenovoLegion-Daemon/ModulesDesign.md 2.7). Built next to the libraries, not installed.
#
#-------------------------------------------------
TEMPLATE = app
TARGET   = LenovoLegion-ModuleKitTests

DESTDIR  = $${DESTINATION_LIB_PATH}

QT       = core testlib

CONFIG  += c++20 console warn_on testcase link_pkgconfig
CONFIG  -= app_bundle

PKGCONFIG += protobuf hidapi-hidraw

# The same includes as a daemon module (ModuleKit, the SDK, the messages)
MODULEKIT_PATH = $$PWD/../LenovoLegion-DaemonModules/ModuleKit

INCLUDEPATH =  \
    $${MODULEKIT_PATH} \
    $$PWD/../LenovoLegion-DaemonModules/RGB4Zone \
    $$PWD/../LenovoLegion-DaemonSDK \
    $$PWD/../LenovoLegion-PrepareBuild

LIBS           += -L$${DESTINATION_LIB_PATH} -lDaemonModuleKit
PRE_TARGETDEPS += $${DESTINATION_LIB_PATH}/libDaemonModuleKit.a

LIBS           += -L$${DESTINATION_BIN_PATH} -lLenovoLegionMessages
QMAKE_LFLAGS   += '-Wl,-rpath,\'$${DESTINATION_BIN_PATH}\''

SOURCES += \
    tst_ModuleKit.cpp
