QT += core gui qml quick quickcontrols2 network

CONFIG += c++17 release
TARGET = rog-control
TEMPLATE = app

HEADERS += \
    src/theme.h \
    src/daemon_client.h

SOURCES += \
    src/main.cpp \
    src/theme.cpp \
    src/daemon_client.cpp

RESOURCES += src/resources.qrc
