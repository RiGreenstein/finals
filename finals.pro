QT += core gui network qml quick quickcontrols2
CONFIG += c++20 release
TARGET = finals
TEMPLATE = app
HEADERS += src/grades.h src/check.h src/backend.h src/theme.h
SOURCES += src/main.cpp src/grades.cpp src/check.cpp src/backend.cpp src/theme.cpp
win32: LIBS += -lcrypt32
RESOURCES += src/resources.qrc
