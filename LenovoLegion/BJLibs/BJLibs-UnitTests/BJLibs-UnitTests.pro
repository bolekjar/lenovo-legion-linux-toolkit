TEMPLATE = app

DESTDIR = $${DESTINATION_LIB_PATH}


QT += testlib
QT -= gui

CONFIG += qt console warn_on depend_includepath testcase
CONFIG -= app_bundle

SOURCES += \
    tst_BJLibs.cpp

LIBS += -l$${PROJECT_LIBS_NAME}

# Linked again when the static library changes (an incremental build ran the old test otherwise)
unix {
PRE_TARGETDEPS += $${DESTINATION_LIB_PATH}/lib$${PROJECT_LIBS_NAME}.a
}

windows {
LIBS += -lDbgHelp
}
