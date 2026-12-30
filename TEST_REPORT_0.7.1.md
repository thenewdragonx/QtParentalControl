# QtParentalControl 0.7.1 — отчёт проверки
Дата: 29.12.2026 (Europe/Moscow).

Основа: полный архив 0.7.0, SHA-256
60919a2ebc219aeeae13c42d700acf718ee4584efcdf2691f4e73f327e128156.
Функциональность desktop, обычного Android-сервера и родительского
клиента сохранена в исходниках; версия обновлена.

## Выполнено

| Набор | GCC 14.2 -O2 | ASan (без LSan) | UBSan |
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
| managed_policy | PASS | PASS | PASS |
| Итого | 12/12 | 12/12 | 12/12 |

- C++20, GCC 14.2.0; обычный режим -O2 -Wall -Wextra -pedantic,
  ASan -fsanitize=address -fno-pie -no-pie, ASAN_OPTIONS=detect_leaks=0,
  UBSan -fsanitize=undefined -fno-sanitize-recover=all.
- Wire: 172800 комбинаций секунд и scope, 32768 детерминированных
  мутаций. Отдельное действие для GAMELOCK/GAMESTART, команды разных
  scope не взаимозаменяемы.
- ManagedPolicy C++: напоминания, отсутствие автоармирования по
  сохранённому таймеру, новая команда, истечение таймера, освобождение,
  фиксация отказа, повторная попытка освобождения, идемпотентная остановка.
- Static XML/package: разрешения, system-bound DeviceAdminReceiver,
  отсутствие boot receiver и запрещающих системных политик, DPM role
  check, фильтр сторонних игр, проверка записи журнала до DPM, разделение
  команд, связность IPC и Android target.

## Java mock-проверки

Использован доступный модуль компилятора OpenJDK 21.0.13.1
(`java -m jdk.compiler/com.sun.tools.javac.Main`). Скомпилированы
фактические ManagedPolicy.java и PolicyAdminReceiver.java вместе с
тестовыми заменителями Android API из tests/java-mock. Запущены 11 сценариев:

1. Обычный профиль и отсутствие Device Owner.
2. Фильтр игр, локальный выбор, запрет параллельного изменения,
   запись до DPM, приостановка и освобождение.
3. Отказ второй игры → откат частичного применения.
4. Отказ записи журнала → отсутствие DPM-действий.
5. Уже приостановленные сторонним действием пакеты не снимаются.
6. Восстановление старого журнала, отказ освобождения и повтор.
7. Изменение роли выбранной игры → снятие собственной политики.
8. Независимое локальное восстановление и очистка списка.
9. Повреждённый выбор отклоняется.
10. Отказ очистки списка не препятствует попытке снятия.
11. Потеря Device Owner: журнал сохранён; восстановление при возврате роли.

Все 11 сценариев PASS. Модели реализуют только используемые вызовы,
не являются Android SDK и не сопровождают APK.
`scripts/test_android_policy_mock.py` воспроизводит эту проверку.
`reports/core-0.7.1.txt` содержит фактические результаты.

## Не выполнено

- Qt 6.11 Android/desktop SDK и Android SDK/NDK отсутствуют.
  CMake отсутствует, qmake — нерабочая обёртка Qt5.
  Не выполнены Qt-конфигурация, компиляция Qt/C++ и полного Android Java
  пакета против настоящего android.jar, Gradle, сборка APK и установка.
  JVM mock-тесты не доказывают совместимость реальных Android API,
  корректность Qt JNI/QtService, фактическую атомарность Android AtomicFile,
  фазу foreground service, DPM-снятие и provisioning/deprovisioning.
- Qt HMAC/network-интеграционные тесты расширены (проверка команд
  противоположного scope), но не запущены. Реальные UDP/TCP, Android
  Keystore, IPC, нативные действия desktop и зависимости бинарников
  не проверены.
- LeakSanitizer отключён из-за известного ограничения ptrace среды;
  TSan не запускался. GitHub Actions оставлен на 0.9.x.
- При аварийном завершении процесса реальные DPM-ограничения могут
  сохраниться, onDestroy не гарантирован. Код содержит явное снятие,
  журнал и восстановление, но испытание на отдельном тестовом устройстве
  необходимо. Не назначать экспериментальный APK Device Owner на
  повседневном телефоне. См. docs/ANDROID_MANAGED_POLICY.md.

**Результат:** исходники готовы к первому полноценному тесту SDK/Android,
не подтверждение работоспособного APK.
