# QtParentalControl 0.9.2 Beta — второй CI и исправления
Дата: 30.12.2026. База: 0.9.1 Beta, SHA-256 исходного архива
5a0a3beacdebf07aea62a97cf311e64fce23f039ae8c4802f3ac7474f478f264.

## 1. Анализ предоставленных журналов 0.9.1
Получено 12 ZIP, включая полный GitHub run log и три бинарных артефакта.
Проверены CRC ZIP и реальные JUnit. Архивы 0.9.0 не смешиваются с
результатами 0.9.1.

| Конфигурация | Результат |
|---|---|
| Core Ubuntu 24.04 | 15/15 CTest |
| Core Windows 2022 | 15/15 CTest |
| Desktop Ubuntu 24.04 | 20/20; CMake/qmake двух ролей, ELF/import audit, tar |
| Windows MinGW | 20/20; CMake/qmake двух ролей, PE, манифест, упаковка |
| Quality | Python 53/53; Java mock 67 проверок/групп; ASan 15/15, UBSan 15/15; actionlint без диагностик |
| Windows MSVC | CVT1100, LNK1123 при линковке parent_server.exe |
| Android CLIENT | SDK и NDK установлены; AQT: No architectures available |
| Android SERVER | SDK и NDK установлены; AQT: No architectures available |
| macOS core и desktop | Нет новых журналов, не подтверждены |

70/70 реально выполненных CTest. Полный gate: QUALITY success,
CORE abandoned, WINDOWS failure, DESKTOP abandoned, ANDROID failure.
macOS успешно собирался в 0.9.0, но этот результат нельзя переносить
в новую версию. Причина abandoned по файлам не установлена.

## 2. Фактические артефакты 0.9.1
- Windows ZIP: 52 файла dist, все SHA-256 совпадают с package-hashes.csv.
- parent_server.exe: x64 PE32+ GUI, DllCharacteristics 0x0160;
  GNU debuglink CRC32 ee78c76f совпадает с предоставленным parent_server.debug.
- В Windows-пакете проверено 20 EXE/DLL посредством objdump;
  прямых импортов OpenSSL и файлов libssl/libcrypto/tls не выявлено.
- В Linux tar.gz — parent_server (386016 байт), parent_client
  (403032 байта), оба ELF с mode 0755. readelf: прямых импортов OpenSSL нет.
  Это unbundled пакет, для запуска требуется совместимый Qt runtime.
- MinGW журнал imports.txt уменьшился с 33 591 584 до 5064 байт
  без исключения проверок библиотек.
- Исполняемые файлы не запускались. Это проверка целостности,
  структуры, импортов и пары EXE/debug, не функциональное испытание.

## 3. Причины и исправления
MSVC 0.9.1: CMake вызывает vs_link_exe с --manifests
parent_server.exe.manifest, после /MANIFEST:NO добавляет
/MANIFEST:EMBED,ID=1 и /MANIFESTINPUT. Qt 6.11 создаёт свой
манифест автоматически, а RC уже содержит ресурс типа MANIFEST #1.
Результат — CVT1100 (duplicate resource) и LNK1123.

0.9.2: для MSVC CMake явно включает app.manifest как
target_sources и определяет QPC_MANIFEST_FROM_CMAKE только для RC.
Qt должен распознать явный .manifest и не генерировать другой.
RC сохраняет VERSIONINFO, но исключает RT_MANIFEST #1 в данной
конфигурации. CMake/линкер выполняют штатное встраивание.
У MinGW CMake и qmake используется RC как ранее. qmake MSVC
по-прежнему отключает embed_manifest_exe и добавляет /MANIFEST:NO.
Проверка встроенного asInvoker/uiAccess=false, версии и Windows
10/11 compatibility остаётся обязательной. Флаги CFG/ASLR/NX
не меняются. Источник: https://doc.qt.io/qt-6.11/windows-deployment.html

Android: SDK 36, Build Tools 36.0.0, NDK r27c (27.2.12479018)
успешно установлены в обеих ролях 0.9.1. Ошибка нового шага:
aqt list-qt linux android --arch 6.11.2 не находит архитектуры.
Qt Android 6.7+ находится в all_os/android, а linux_x64/android
содержит старые версии. 0.9.2 устанавливает Linux desktop host и
Android target с явным all_os; list-qt служит диагностикой,
установка точной версии обязательна, файлы Qt и необходимые .so
проверяются до конфигурации. CMake проверяет Qt EXACT 6.11.2 в
CI Android; локальная сборка сохраняет минимум Qt 6.11.0.
См. https://download.qt.io/online/qtsdkrepository/all_os/android/
и https://github.com/jurplel/install-qt-action/releases
(v4.4.1: выбор all_os для Android/WASM). AQT commit не меняли.
SDK setup, NDK, JDK 21 и arm64-v8a не меняли.

## 4. Локальные проверки 0.9.2
| Проверка | Результат |
|---|---|
| GCC C++20 portable | 15/15 |
| ASan (без LeakSanitizer) | 15/15 |
| UBSan | 15/15 |
| Python local_build | 16/16 |
| Python ci_checks | 17/17 |
| Python ci_platforms | 29/29 |
| Статические release, Android, YAML | PASS |
Всего 62 Python и 45 выполнений переносимых тестов. Добавлены 9
проверок выбора all_os, порядка установки, версий и диагностики.
Это модельные SDK-тесты, а не фактическая загрузка Qt на runner.
Java исходники не изменялись; JVM, actionlint, Qt, CMake, MSVC и
Android SDK не запускались локально (инструментарий отсутствует).
Проверки 0.9.1 переданы отдельно и не обозначают успех 0.9.2.

Новая версия — исходники 0.9.2 Beta, не EXE/APK. Протокол QPC5,
таймер, файлы настроек и функции управления не менялись.
Следующий шаг — полный CI, особенно MSVC и Android, плюс macOS.
Физические устройства перенесены на следующую Beta после
успешной сборки. См. reports/*-0.9.2.txt, отчёт
reports/CI-0.9.1-user-logs-summary.txt и docs/CI_BETA.md.
