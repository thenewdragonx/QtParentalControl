# Фактические проверки QtParentalControl 0.5.2

| Проверка | Результат |
|---|---|
| GCC 14.2.0 C++20, -O2 -Wall -Wextra -Wpedantic | 7/7 PASS |
| timer, session, time_state, vault_transaction, wire | 5/5 PASS, регрессионные тесты 0.5.1 |
| server_session | PASS: 10 сценариев, включая ожидание записи, отказ, позднее подтверждение, START, длительный сон, восстановление |
| write_queue | PASS: 100 000 ревизий, ограничение очереди, устаревшие/ошибочные подтверждения и восстановление |
| AddressSanitizer | 7/7 PASS (detect_leaks=0; отдельная проверка утечек не выполнялась) |
| UndefinedBehaviorSanitizer | 7/7 PASS (halt_on_error=1) |
| Qt-тест async_worker | Исходник и регистрация в CMake добавлены, не скомпилирован и не запущен |
| Qt-тесты auth, network, storage и нативный vault_native | Не запускались |
| Сборка CMake/qmake, Qt 6.11, APK и системные хранилища | Не выполнена, в среде нет SDK Qt/Android, CMake и qmake |
| GitHub Actions | Не запускались; отложены до 0.9.x |
| Android-сервер | Общее ядро подготовлено, отдельный APK и служба не реализованы |

Команды переносимых проверок (в корне проекта):

```sh
for t in timer session time_state vault_transaction wire server_session write_queue; do
  g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic tests/$t.cpp -o /tmp/qpc-$t
  /tmp/qpc-$t || exit 1
done
```

Санитайзеры: отдельно `-O1 -g -fno-omit-frame-pointer -fno-pie -no-pie -fsanitize=address` и `-fsanitize=undefined`.
Логи: reports/052-core.txt, reports/052-address.txt, reports/052-undefined.txt.

Тесты переносимого ядра используют имитации действий ОС; реальные выключения, блокировки, ключи и сетевые команды не создавались. Тесты не подтверждают отсутствие ошибок непосредственно в Qt-потоках, QSettings, нативных хранилищах или JNI. ThreadSanitizer не запускался — многопоточная Qt-часть недоступна. Реальную проверку отзывчивости и порядка операций запланировать на сборку с Qt SDK.
