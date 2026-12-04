QT += core network testlib
CONFIG += c++20 testcase
win32: LIBS += -lcrypt32
TARGET = finals_tests
INCLUDEPATH += ../src
SOURCES += finals_tests.cpp ../src/grades.cpp ../src/check.cpp
