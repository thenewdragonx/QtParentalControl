QT += core widgets network
CONFIG += c++20
CONFIG -= console
TEMPLATE = app
android {
 TARGET = parent_client
 SOURCES += client.cpp
} else {
 TARGET = parent_server
 win32:RC_FILE = windows.rc
 SOURCES += server.cpp
 win32-g++:LIBS += -luser32
 win32-msvc:LIBS += user32.lib
}
HEADERS += timer.hpp protocol.hpp
win32:INCLUDEPATH += $$PWD
