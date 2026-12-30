# QtParentalControl 0.6.0 — фактические проверки

| Проверка | Результат |
|---|---|
| GCC 14.2.0, C++20, -O2 -Wall -Wextra -Wpedantic | 8/8 PASS |
| timer, session, time_state, vault_transaction, wire, server_session, write_queue | 7/7 PASS — регрессия |
| client_state | PASS — все 1440 минутных лимитов, неверные значения, два отдельных профиля, черновики, статусы, capabilities, тайм-аут доступности, повторы и более старые пакеты, оценка остатка, пауза/возобновление |
| AddressSanitizer | 8/8 PASS, ASAN_OPTIONS=detect_leaks=0 |
| UndefinedBehaviorSanitizer | 8/8 PASS, UBSAN_OPTIONS=halt_on_error=1 |
| Qt-тест network | Добавлены проверки сохранения лимитов, типов, отзыва ключа, отказа записи и чтения старого v2; не скомпилирован и не запущен |
| Qt-тесты auth, storage, async_worker, vault_native | Не запускались |
| Qt 6.11 GUI / CMake / qmake / Android APK | Не собраны: отсутствуют Qt 6 SDK, CMake, Android SDK и Java compiler. qmake представлен неработающим qtchooser |
| GitHub Actions | Не запускались по решению пользователя до 0.9.x |
| Android-сервер | По-прежнему этап 0.7.x, в архиве нет APK сервера |

Логи фактических тестов: reports/060-core.txt, reports/060-address.txt, reports/060-undefined.txt.

```sh
for t in timer session time_state vault_transaction wire server_session write_queue client_state; do
  g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic tests/$t.cpp -o /tmp/qpc-$t || exit 1
  /tmp/qpc-$t || exit 1
done
```

Санитайзеры собирались отдельно с `-O1 -g -fno-omit-frame-pointer -fno-pie -no-pie -fsanitize=address` и `-fsanitize=undefined`. Отдельной проверки утечек и TSan нет. Переносимые тесты не создают реальных сетевых соединений, нативных секретов или действий ОС. Работоспособность приложения на телефоне (в том числе отображение, UDP, JNI, сворачивание и обновление APK) не подтверждена. Матрица будущих проверок — docs/CLIENT.md.
