#-------------------------------------------------
#
# Notification agent: shows the notifications of LenovoLegion-Daemon (D-Bus signal Notify on the system bus) as
# notifications of the desktop in the session of a user. Started at the login (XDG autostart).
#
#-------------------------------------------------
TEMPLATE = app
TARGET = $${APPLICATION_NAME3}

QT       += core dbus
QT       -= gui

CONFIG += c++20 cmdline

DESTDIR = $${DESTINATION_BIN_PATH}

SOURCES += \
        AgentApplication.cpp \
        main.cpp

HEADERS += \
        AgentApplication.h

LIBS += -l$${PROJECT_LIBS_NAME}

DISTFILES += \
        lenovo-legion-agent.desktop
