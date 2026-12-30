# QtParentalControl 0.7.0 — отчёт проверки исходников
Дата: 29.12.2026 (Europe/Moscow).

## Выполнено
- За основу взят полный архив 0.6.1; существующие проекты Windows/Linux/macOS
  и Android-клиент сохранены, номера версии обновлены.
- Добавлены исходники отдельного Android-сервера, Manifest, Java QtService,
  минимальный UI и связь между процессами, локальное сохранение таймера,
  LAN-слушатель, discovery и смена ключа, без системных ограничений телефона.
- GCC 14.2.0, C++20, -O2 -Wall -Wextra -pedantic: 11 из 11 переносимых тестов.
- GCC 14.2.0 AddressSanitizer: 11 из 11 с ASAN_OPTIONS=detect_leaks=0.
  Первичная проверка с LeakSanitizer не стартовала корректно из-за ограничений
  ptrace в среде; утечки памяти не проверены.
- GCC 14.2.0 UndefinedBehaviorSanitizer: 11 из 11, -fno-sanitize-recover=all.
- Новый local_control_test: фрагментация каждой локальной команды, запрет
  лишних строк и байт, неверных команд и превышения буфера.
- scripts/check_android_server.py: статическая проверка XML, приватной службы,
  набора разрешений, раздельных пакетов, KeyVault, связей с LAN и CMake.

## Результаты

| Набор | Обычный | ASan (без LSan) | UBSan |
|---|---|---|---|
| client_state | PASS | PASS | PASS |
| local_control | PASS | PASS | PASS |
| timer | PASS | PASS | PASS |
| session | PASS | PASS | PASS |
| time_state | PASS | PASS | PASS |
| vault_transaction | PASS | PASS | PASS |
| server_session | PASS | PASS | PASS |
| write_queue | PASS | PASS | PASS |
| wire | PASS | PASS | PASS |
| server_runtime | PASS | PASS | PASS |
| reminder_service | PASS | PASS | PASS |

## Не выполнено / ограничения
- Отсутствует Qt 6.11 SDK, Android SDK/NDK и рабочий Java-компилятор; qmake
  обнаружен только как нерабочая системная обёртка Qt5, CMake отсутствует.
  Не выполнялись конфигурация Qt, компиляция Android C++/Java, Gradle,
  создание и установка APK. API JNI/QtService, IPC на Android, права,
  нативный Keystore, реальные UDP discovery/TCP, окончательное поведение
  foreground service, реакции Android на остановку и сон не подтверждены.
- Qt-интеграционные тесты из прежнего проекта не выполнялись. Нет
  проверок на Windows/Linux/macOS/Android и анализа бинарных зависимостей.
- Нет проверки LSan и TSan. Portability-тесты проверяют общее ядро,
  а не работоспособность Android-адаптера целиком.
- CI до 0.9.x по принятому плану не запускался.
- APK является следующим проверяемым этапом. Матрица реальных испытаний:
  docs/ANDROID_SERVER.md.
