# QtParentalControl 0.9.0 Beta — отчёт о подготовке CI
Дата: 30.12.2026. Основа: 0.8.2, SHA-256
50efd4a12f20a4c5b16f4782d7f98c816a3b50828162fbf9acc9ff79725aef90.
Восстановлена из сохранённого архива, контрольная сумма совпала.

## Выполнено локально

| Проверка | Результат |
|---|---|
| Переносимое ядро C++20 GCC -O2 | 15/15 |
| AddressSanitizer (detect_leaks=0) | 15/15 |
| UndefinedBehaviorSanitizer (halt_on_error=1) | 15/15 |
| Java ManagedPolicy (Android mock) | 11 сценариев |
| Java ScreenObserver (Android mock) | 5 групп |
| Java ParentLanBridge (Android mock) | 13 проверок |
| Java ServerBridge (Android mock) | 19 проверок |
| Java ReminderAndroidService (Qt/Android mock) | 19 проверок |
| Python local_build | 16/16 |
| Python ci_checks | 17/17 (модельные данные) |
| Метаданные версии/APK, оба manifest | PASS |
| Статическая структура GitHub Actions | 6 YAML, PASS |
| Bash syntax | 16 фрагментов, PASS |
| Реальный ELF переносимого теста timer | readelf, PASS |

45 запусков — это один набор из 15 уникальных переносимых тестов в трёх
конфигурациях. Сохранены Java mock и реальные исходники адаптеров; это
не Android runtime тест. Python ci_checks проверяет корректные и
повреждённые модельные отчёты CTest, парсинг PE/ELF/Mach-O, неверный
APK id/version/SDK/ABI/роль/состав, ошибки инструментов, наличие
нежелательных OpenSSL библиотек и обязательные прямые импорты.
Отдельно скомпилирован реальный ELF переносимого timer-test и проверен
системным readelf. Это не аудит Qt-бинарников.

Логи: reports/*-0.9.0.txt. Предыдущие отчёты оставлены как история.

## Подготовлено, но ещё не выполнено

- GitHub Actions на Windows 2022 x64 MSVC и MinGW, Ubuntu 24.04,
  macOS 15, Android arm64 CLIENT/SERVER. Репозиторий/запуск CI в текущем
  рабочем окружении не предоставлен; конфигурации сохранены в архиве.
- Установка SDK Qt 6.11.2 через зафиксированный upstream aqt commit.
  Установку и команды PowerShell проверить на настоящем runner.
- Настоящие CMake/CTest с Qt, qmake, actionlint на GitHub, Gradle,
  APK signature и бинарные аудиты приложения на каждой платформе.
  В локальном окружении нет CMake/Qt 6.11/Android SDK/actionlint/PowerShell,
  поэтому статическая проверка не является доказательством работоспособности CI.
- Реальные устройства, нативное хранилище и разрешения, Qt/JNI,
  управление приложениями, сон, выключение. CI не выполняет
  Device Owner, реальное выключение или принудительную установку APK.
- LeakSanitizer, TSan и полный аудит транзитивных зависимостей.

## Критерии первого предрелизного запуска

Запустить вручную общий workflow из docs/CI_BETA.md. Получить 15 CTest
в core, 20 в каждом desktop Qt job, 2 тестовых APK с раздельными
package ID, отчёты и артефакты. Сбой любой группы делает Prerelease gate
неуспешным. При первой ошибке сохранить все logs-* и устранить её
в 0.9.1; не считать Beta стабильной до испытаний на устройствах.

QPC5 (HMAC, открытое содержимое, доверенная LAN), форматы хранения и
правила управления не менялись. Direct/bundle checks не доказывают
отсутствие всех транзитивных зависимостей OpenSSL до реальной сборки.
