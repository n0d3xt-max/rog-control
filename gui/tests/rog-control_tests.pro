QT += core gui qml quick quickcontrols2 network testlib

CONFIG += c++17 console
TARGET = rog-control_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += \
    ../src/theme.h \
    ../src/daemon_client.h

SOURCES += \
    rog-control_tests.cpp \
    ../src/theme.cpp \
    ../src/daemon_client.cpp

RESOURCES += ../src/resources.qrc
