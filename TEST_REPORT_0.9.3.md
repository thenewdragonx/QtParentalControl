# QtParentalControl 0.9.3 Beta — аудит пакетов и тестовая подпись

Дата: 30.12.2026. Основа: QtParentalControl-0.9.2-Beta.zip,
SHA-256 d7f08445e4a36e714b06e59df4bff5fa0a19d6ffca2651f172d8fe9f00515eb6.

## 1. Третий CI 0.9.2 (предыдущий выпуск)

| Конфигурация | Подтверждено журналами и артефактами 0.9.2 |
|---|---|
| Core Ubuntu 24.04 | 15/15 CTest |
| Core Windows 2022 | 15/15 CTest |
| Windows MinGW | 20/20 CTest, CMake/qmake, упаковка |
| Windows MSVC | 20/20 CTest, CMake/qmake, упаковка |
| Desktop Ubuntu | 20/20 CTest, CMake/qmake, unbundled |
| Android CLIENT/SERVER | Два Debug APK arm64-v8a, apksigner PASS |
| Quality | Python 62/62, Java mock 67 проверок/групп, ASan/UBSan по 15/15, actionlint без диагностик |
| macOS / общий prerelease gate | Новые логи отсутствуют |

Итого 90/90 CTest. В предыдущем анализе все 15 ZIP прошли CRC.
Windows: по 52 SHA-256 в каждом dist, 20 PE в каждом пакете;
debuglink CRC32 3110e06e и PDB GUID ff15bc6a-b427-4b90-aaa0-62e5d4b51037
age 1 соответствуют EXE. Android: по 16 ELF AArch64, хеши совпадают
с SHA256SUMS; каждый APK содержит неиспользуемый
libplugins_tls_qopensslbackend_arm64-v8a.so; прямых DT_NEEDED
libssl/libcrypto в проверенных библиотеках нет. Анализ не включал
запуск приложений и повторную SDK-проверку подписей.
Это не результаты CI 0.9.3.

## 2. Изменения 0.9.3

- Android CMake обе цели применяют qt_import_plugins(... EXCLUDE_BY_TYPE tls)
  до автоматической финализации. Это официальный механизм Qt 6.11
  для деплоя динамических Android-плагинов. Остальной автоматический
  список зависимостей сохранён. Не редактируются SDK, APK, libs.xml,
  сгенерированный deployment JSON. Состав реального 0.9.3 APK ещё
  должен подтвердить CI. Qt 6.11.2:
  https://doc.qt.io/qt-6/qt-import-plugins.html.
- qmake desktop сохранён. Для Android .pro сохранён для разработки
  с предупреждением; QTPLUGIN в qmake официально описан для static
  plugins, поэтому строгий APK без TLS собирается через CMake.
  https://doc.qt.io/qt-6/qmake-variable-reference.html#qtplugin
- ci_checks.py отклоняет libssl/libcrypto и Qt TLS plugins по имени,
  включая mangled names в APK. Проверяет фактические ELF64 LE
  ET_DYN/AArch64 у всех нативных APK .so. Требует Qt6Core, Gui, Network,
  Widgets, Android platform plugin, libc++_shared.so; одна роль,
  один ABI, прежние метаданные/permissions, CRC, прямые импорты
  и действительная подпись. Windows dist дополнительно проверяет
  отсутствие TLS plugins. Это не доказательство отсутствия всех
  возможных транзитивных зависимостей ОС.
- Android CI: необязательный отдельный debug keystore через
  QPC_BETA_DEBUG_KEYSTORE_B64; отсутствие секрета не ломает сборку.
  При наличии секрета Android Gradle использует стандартный debug
  keystore, apksigner сравнивает сертификат с keytool экспортом.
  Неверный секрет/подпись блокируют выдачу артефакта. В логи
  попадает только публичный отпечаток, приватный ключ не поставляется.
  Реальное использование Gradle ещё проверить в CI.
- UUID, QPC5, форматы, разрешения, ограничения, таймеры, Android
  и desktop runtime не менялись (в трёх .cpp изменены только строки
  версии). Android versionCode 903; Win32 manifest и RC 0.9.3.
- Добавлены docs/ANDROID_SIGNING.md и docs/DEVICE_TESTS.md.
- Сохранены все прежние исходники, тесты, исторические отчёты.
  Не создавались бинарные артефакты приложения.

## 3. Проверки в текущей среде

| Проверка | Результат |
|---|---|
| Переносимое ядро GCC/C++20 | 15/15 |
| ASan (без LeakSanitizer, как CI) | 15/15 |
| UBSan | 15/15 |
| Python local_build | 16/16 |
| Python ci_checks | 25/25 (+8) |
| Python ci_platforms | 29/29 |
| Python android_ci_signing | 7/7 (+7) |
| Статические версия, Android, YAML | PASS |
| Реальный keytool с временным JKS | PASS |
| Проверка ранее предоставленных APK 0.9.2 | 2/2 корректно отвергнуты по TLS backend, 32/32 ELF headers AArch64 |
| Qt 6.11 / CMake / Gradle / JDK compiler / actionlint | Не выполнено: нет рабочего инструментария |
| Физические устройства / macOS 0.9.3 | Не испытано |

77/77 Python (+15), 45/45 переносимых выполнений (три режима).
Первый ASan с включённым LeakSanitizer завершился ошибкой среды
ptrace; сохранён лог. Повтор с detect_leaks=0:halt_on_error=1
(параметры существующего CI) прошёл 15/15. Проверка утечек
памяти этим прогоном не выполнялась. Java runtime и keytool
доступны, javac нет. Временный JKS создан только для теста:
экспорт DER, SHA-256, точное копирование и права доступа проверены;
fixture и ключ удалены. Реальные APK 0.9.2 не изменялись, не
переподписывались и не запускались. Отчёты: reports/*-0.9.3.txt.

## 4. Следующий шаг

1. Запустить Android Qt 6.11 - client and server или общий
   QtParentalControl 0.9.3 Beta - all checks. Прислать Android
   logs-* и оба APK; в APK не должно быть libplugins_tls_*.so,
   при этом штатные Qt platform/network plugins должны присутствовать.
2. Получить актуальные macOS core/desktop и общий gate.
3. Провести первые W01–W09, A01–A05 по docs/DEVICE_TESTS.md,
   с отключённым системным выключением и обычным Android-режимом.
4. По желанию закрепить debug подпись для последующих Beta.
   Секрет не обязателен. Установка поверх старой случайной подписи
   0.9.2 не гарантируется. Не удалять важные профили.
5. Не объявлять RC/stable до тестов на физических устройствах.
