QT += core widgets network
!versionAtLeast(QT_VERSION, 6.11.0): error(Qt 6.11 or newer is required)
CONFIG += c++20
CONFIG -= console
TEMPLATE = app
# qmake QTPLUGIN only controls static plugins; use CMake for audited Android APKs.
android:warning("Android qmake is a development build only; use CMake for TLS-free audited APKs.")
android:contains(CONFIG,qpc_android_server) {
 TARGET = parent_server_android
 SOURCES += android_server_main.cpp server_storage.cpp
 HEADERS += android_cadence.hpp server_runtime.hpp reminder_service.hpp reminder_network.hpp async_server_storage.hpp server_session.hpp write_queue.hpp time_state.hpp server_storage.hpp local_control.hpp managed_policy.hpp screen_time.hpp
 ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android_server
 ANDROID_MIN_SDK_VERSION = 28
 ANDROID_VERSION_CODE = 904
 ANDROID_VERSION_NAME = 0.9.4
} else {
 android|contains(CONFIG,qpc_client) {
  TARGET = parent_client
  SOURCES += client.cpp
  android:ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
  android:ANDROID_MIN_SDK_VERSION = 28
  android:ANDROID_VERSION_CODE = 904
  android:ANDROID_VERSION_NAME = 0.9.4
 } else {
  TARGET = parent_server
  win32:RC_FILE = windows.rc
  SOURCES += server.cpp server_storage.cpp system_actions.cpp
  HEADERS += server_runtime.hpp reminder_service.hpp reminder_network.hpp async_server_storage.hpp server_session.hpp write_queue.hpp time_state.hpp screen_time.hpp server_storage.hpp system_actions.hpp
  win32-g++:LIBS += -luser32
  win32-msvc:LIBS += user32.lib
 }
}
SOURCES += discovery.cpp network.cpp roster.cpp vault.cpp
HEADERS += retry_backoff.hpp client_state.hpp async_storage.hpp serial_worker.hpp timer.hpp protocol.hpp session.hpp auth.hpp wire.hpp exchange.hpp discovery.hpp network.hpp roster.hpp vault.hpp vault_transaction.hpp
VERSION = 0.9.4
win32:INCLUDEPATH += $$PWD
# Единые параметры защиты для Windows.
win32-g++ {
 QMAKE_CXXFLAGS += -fstack-protector-strong
 QMAKE_LFLAGS += -Wl,--dynamicbase,--nxcompat,--high-entropy-va
}
win32-msvc {
 QMAKE_CXXFLAGS += /GS /guard:cf /utf-8 /Zc:__cplusplus
 QMAKE_LFLAGS += /guard:cf /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA
 !contains(CONFIG,qpc_client) {
  # Манифест уже включён в windows.rc. Не создавать второй.
  CONFIG -= embed_manifest_exe
  QMAKE_LFLAGS += /MANIFEST:NO
 }
}

win32-g++:LIBS += -lcrypt32
win32-msvc:LIBS += crypt32.lib
linux:!android: QT += dbus
macx: LIBS += -framework Security -framework CoreFoundation
