# QtParentalControl 0.8.1 — отчёт об испытаниях
Дата: 29.12.2026. Базовая версия: 0.8.0 (проверенная SHA-256
c8986dd4fbbebcc1436edcc23f5966bbe5b11a7cc51fbadf8a4aa89762eb227f).

## Выполнено
Среда Linux x86-64: GCC 14.2.0, OpenJDK 21.0.13.1, Python 3.12.16.
Нативные Qt 6.11, CMake/CTest и Android SDK/NDK в этой среде отсутствуют.

| Проверка | Результат |
|---|---|
| Переносимое ядро C++20 GCC -O2 | 15/15 |
| AddressSanitizer | 15/15 (detect_leaks=0) |
| UndefinedBehaviorSanitizer | 15/15 (halt_on_error=1) |
| Java ManagedPolicy с подменой Android API | 11 сценариев |
| Java ScreenObserver с подменой Android API | 5 групп сценариев |
| Java ParentLanBridge с подменой Android API | 13 проверок |
| Python local_build (unittest) | 9/9 |
| Статическая проверка обоих Android manifest | OK |
| Согласованность версии, кодов APK, списка тестов CMake/скрипта | OK |

Исходный список переносимых тестов включает android_power, recovery,
screen_time, client_state, local_control, timer, session, time_state,
vault_transaction, server_session, write_queue, wire, server_runtime,
reminder_service, managed_policy. Каждый тест прошёл в трёх конфигурациях,
итого 45 отдельных запусков (не 45 уникальных тестов).
GCC в ASan-сборке по-прежнему предупреждает о std::optional<ScreenSample>
(-Wmaybe-uninitialized в screen_time.hpp). Динамических срабатываний ASan/UBSan
не наблюдалось; это не доказательство отсутствия ошибок.

Новые Python-тесты проверяют формирование команд, Unicode/пробелы,
валидацию режимов, dry-run без записи, защиту чужого каталога, выбор
отдельного каталога, опциональный нативный vault и остановку после ошибки.
Реальные внешние инструменты не запускались: один тест моделирует ошибку
subprocess. Java-тесты проверяют условия API 37/target 37, отказ,
вызов диалога только Activity, выдачу, отзыв, исключения и null.
Android-заглушки находятся исключительно в tests/java-mock.

## Подготовлено, но не выполнено
- CMake configure/build и CTest на Windows (MSVC/MinGW), Linux, macOS;
  qmake с Qt 6.11; реальные Qt-тесты auth/network/storage/async_worker/service_integration.
- В tests/network.cpp добавлены 3 loopback-сценария: закрытие без ACK,
  с подписанным ACK, с неполным ACK; каждый проверяет единственный вызов.
  Эти тесты ещё **не компилировались и не запускались**.
- Сборка обоих APK, установка, JNI, реальные системные разрешения
  Android, фон/сон, смена IP, Android DPM, расход батареи.
- Нативные системные хранилища и действия рабочего стола, подпись APK,
  реальные бинарные зависимости и проверка CI.
- LeakSanitizer, TSan не выполнялись.
- Реального выключения компьютера и назначения Device Owner не было.

Результаты: reports/core-0.8.1.txt, asan-0.8.1.txt, ubsan-0.8.1.txt,
java-mock-0.8.1.txt, local-build-0.8.1.txt, static-0.8.1.txt.
Чек-лист испытаний и примеры команд: [docs/LOCAL_BUILD.md](docs/LOCAL_BUILD.md).

## Совместимость
QPC5 и форматы сохранения не менялись. Содержимое QPC5 остаётся открытым,
с аутентификацией HMAC; предназначено для доверенной локальной сети.
Прямых вызовов OpenSSL/TLS не добавлено. Проверка фактических зависимостей
Qt-сборок отложена до 0.9.x, как и GitHub Actions.
