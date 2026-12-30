# QtParentalControl 0.9.1 Beta — анализ первого CI и исправления
Дата: 30.12.2026. База: 0.9.0 Beta (SHA-256 исходного ZIP:
9fd40a92da9c270249c8b50fe6c8ddcff99bdd5b749d246cb53b8e046bd6ad34).

## Результаты реальных журналов 0.9.0
| Архив логов | CTest | Наблюдаемый результат |
|---|---:|---|
| core-windows-2022 | 15/15 | PASS |
| core-ubuntu-24.04 | 15/15 | PASS |
| core-macos-15 | 15/15 | PASS |
| windows-mingw | 20/20 | CMake, qmake двух ролей, упаковка, PE/импорты PASS |
| desktop-ubuntu-24.04 | 20/20 | CMake, qmake двух ролей, импортный аудит PASS |
| desktop-macos-15 | 20/20 | CMake, qmake двух ролей, импортный аудит PASS |
| windows-msvc | — | c1010001 + LNK1327 (manifest) |
| android-client | — | sdkmanager: command not found |
| android-server | — | sdkmanager: command not found |
| quality | — | Python 16+17, JVM 11+5+13+19+19 проверок/групп, ASan/UBSan по 15; actionlint без диагностик |
Итого: 105/105 фактически выполненных CTest; семь jobs с успешными заключительными журналами, три с ошибками. Это анализ переданных файлов, а не наблюдение состояния самого GitHub run. Подробные SHA-256 и численность из JUnit: reports/CI-0.9.0-user-logs-summary.txt.

### Windows MSVC
Сборка C++ дошла до линковки parent_server.exe. mt.exe получил два
фрагмента манифеста с различным assemblyIdentity/name. Раньше
/MANIFESTINPUT использовался
для полного app.manifest вместе с генерируемым MSVC манифестом.
Теперь windows.rc включает полный ресурс RT_MANIFEST #1 для обеих
сборок; CMake MSVC /MANIFEST:NO, qmake дополнительно отключает
embed_manifest_exe только у сервера. Клиент не затрагивается.
Проверка Windows Resource API читает встроенный ресурс без запуска
приложения; проверяются идентификация, версия, asInvoker,
uiAccess=false и Windows compatibility ID. CMake, qmake, упаковка.
Флаги защиты PE сохранены. Повторный MSVC/MinGW runner обязателен.

### Android
Оба jobs остановились до Qt и CMake: отсутствовал sdkmanager.
Введён setup-android@v4.0.4 с CLI tools 22.0 (15859902) и явным
принятием SDK-лицензий на runner. Python-скрипт с явным --sdk_root,
точными версиями SDK и NDK, проверкой файлов и Pkg.Revision,
передачей синхронизированных путей в GITHUB_ENV только после успеха.
JDK 21, API 36, tools 36.0.0, NDK r27c, Qt 6.11.2 сохранены.
Реальные загрузка/установка, компиляция и APK ещё не проверены.

### OpenSSL и диагностика
В 0.9.0 MinGW прошёл аудит EXE/DLL и PE (DllCharacteristics 0x0160);
Linux/macOS прошли проверку прямых импортов. Linux ldd содержит
libk5crypto.so.3 из Kerberos, это не libcrypto OpenSSL. Аудит не
доказывает отсутствие всех системных транзитивных зависимостей.
Лог MinGW imports.txt занимал 33 591 584 байта; теперь выводится
список всех распознанных зависимостей без секций и символов
objdump, ошибки инструментов и неизвестный формат не скрываются.
Устранены три источника предупреждений MinGW (roster.cpp,
server_storage.cpp, два неиспользуемых helpers vault.cpp).
QPC5 и форматы хранилищ не менялись. Код приложения не добавляет OpenSSL.

## Локальные проверки 0.9.1
| Проверка | Результат |
|---|---|
| GCC C++20 portable | 15/15 |
| ASan (без LeakSanitizer) | 15/15 |
| UBSan | 15/15 |
| Python local_build | 16/16 |
| Python ci_checks | 17/17 |
| Python ci_platforms | 20/20 |
| Статические проверки release, Android, YAML | PASS |
Всего 53 Python и 45 выполнений переносимых тестов (15 обычных +
15 ASan + 15 UBSan). Платформенные Python-тесты проверяют SDK
с заглушкой subprocess, XML манифеста и вывод аудита; не заменяют
реальный вызов Windows API, sdkmanager или Android SDK.

Java mock уже прошёл в переданных логах 0.9.0; Java-исходники не
изменялись. В текущей среде нет javac, Qt SDK, CMake, Windows SDK,
Android SDK, actionlint; эти проверки не повторены локально.
Новый архив — исходники, не готовые EXE/APK. 0.9.1 не объявляется
зелёным до нового CI. Для 0.9.2 остаются реальные устройства,
LAN, сон, штатное отключение/снятие ограничений и хранилища.

См. reports/*-0.9.1.txt и docs/CI_BETA.md.
