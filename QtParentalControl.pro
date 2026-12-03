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
# Единые параметры защиты для Windows.
win32-g++ {
 QMAKE_CXXFLAGS += -fstack-protector-strong
 QMAKE_LFLAGS += -Wl,--dynamicbase,--nxcompat,--high-entropy-va
}
win32-msvc {
 QMAKE_CXXFLAGS += /GS /guard:cf
 QMAKE_LFLAGS += /guard:cf /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA
 QMAKE_LFLAGS += /MANIFESTINPUT:\"$$shell_path($$PWD/app.manifest)\"
}
