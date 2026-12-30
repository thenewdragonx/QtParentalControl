# QtParentalControl 0.6.1 — фактические проверки

| Проверка | Результат |
|---|---|
| GCC 14.2.0, C++20, -O2 -Wall -Wextra -Wpedantic | 10/10 PASS |
| timer, session, time_state, vault_transaction, wire, server_session, write_queue, client_state | 8/8 PASS |
| server_runtime | PASS: новое/устаревшее подтверждение записи, объединение снимков, завершение перерыва, недопустимые часы, STOP, разделение desktop/reminder |
| reminder_service | PASS: отказ foreground/хранилища, отсутствие снимка, stop при загрузке, сеть offline, повтор запуска слушателя, таймер независимо от сети, отказ записи, восстановление и устаревшие generation/operation |
| AddressSanitizer | 10/10 PASS, ASAN_OPTIONS=detect_leaks=0 |
| UndefinedBehaviorSanitizer | 10/10 PASS, UBSAN_OPTIONS=halt_on_error=1 |
| Qt service_integration | Добавлен тест подписанного reminder, loopback QPC5, неверного ключа и отсутствия ACK при утрате актуального listener ticket; не скомпилирован и не запущен |
| Qt GUI, auth, network, storage, async_worker, vault_native | Не проверены: Qt 6 SDK, CMake и рабочий qmake отсутствуют |
| Android APK и системная служба | Не собраны; Java/JNI-адаптер, manifest FGS и APK Android-сервера запланированы на 0.7.0 |
| GitHub Actions | Не запускались до 0.9.x по решению пользователя |

Логи: reports/061-core.txt, reports/061-address.txt, reports/061-undefined.txt.

```sh
for t in timer session time_state vault_transaction wire server_session write_queue client_state server_runtime reminder_service; do
  g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic tests/$t.cpp -o /tmp/qpc-$t || exit 1
  /tmp/qpc-$t || exit 1
done
```

Санитайзеры собирались отдельно с `-O1 -g -fno-omit-frame-pointer -fno-pie -no-pie -fsanitize=address` и `-fsanitize=undefined`. Проверка утечек отдельно не выполнена, TSan не запускался. Переносимые тесты моделируют поступление команд, хранилище и действия, не выполняют реальную блокировку/выключение, не запускают службу Android или реальные сетевые соединения. Qt-интеграционный тест пока является исходником, а не выполненной проверкой. Полное тестирование Android-клиента 0.6.0 и новых связей Qt 0.6.1 требует SDK и устройств. Сохранение снимка в момент внезапного завершения процесса ОС не гарантируется.
