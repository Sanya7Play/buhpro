# Хранилище БухПро и регистрация на сайте

## Сервер: относительные пути

В этой версии восстановлена переносимая структура сервера. Системные каталоги
`ProgramData` и `/var/lib` больше не выбираются автоматически. Данные разрешено
хранить рядом с сервером; переменные окружения принимают **относительные и
абсолютные** пути. Относительные значения отсчитываются от рабочей папки процесса.

Без `DOCUMENT_SERVER_STORAGE_ROOT` используются прежние имена:

| Данные | Путь | Переопределение |
|---|---|---|
| Документы | `server_data/` | `DOCUMENT_SERVER_DATA_ROOT` |
| Форум, пользователи, сессии, подписки | `forum_data/forum.sqlite` | `DOCUMENT_SERVER_FORUM_DB_PATH` |
| Серверные ключи и TLS | `keys/` | `DOCUMENT_SERVER_KEYS_ROOT` |
| Пакеты обновления | `updates/` | `DOCUMENT_SERVER_UPDATES_ROOT` |
| PDF/JSON отчёты | `reports/` | `ANALYTICS_REPORT_DIR` |

Для базы, ключей, обновлений и отчётов сначала берётся существующий путь в
рабочей папке, иначе — путь рядом с EXE. Набор `server_data` ищется по порядку:
рабочая папка, папка EXE, на один и на два уровня выше EXE. Поэтому сборка
в `server/build/<Qt-kit>/` находит `server/server_data`. Набор должен содержать
`manifest.json`, `documents.json` и `dictionaries/dictionaries.json`;
если его нет, сервер завершает работу с сообщением об ошибке.

Для однозначного выбора можно задать все пути явно. Например, запуск из
папки исходников `server`:

```powershell
Remove-Item Env:DOCUMENT_SERVER_STORAGE_ROOT -ErrorAction SilentlyContinue
$env:DOCUMENT_SERVER_DATA_ROOT = '.\server_data'
$env:DOCUMENT_SERVER_FORUM_DB_PATH = '.\forum_data\forum.sqlite'
$env:DOCUMENT_SERVER_KEYS_ROOT = '.\keys'
$env:DOCUMENT_SERVER_UPDATES_ROOT = '.\updates'
$env:ANALYTICS_REPORT_DIR = '.\reports'
.\build-new\server.exe --print-storage-paths
.\build-new\server.exe
```

`--print-storage-paths` выводит итоговые пути в JSON, не создавая каталогов,
базы или ключей. В выводе пути абсолютные: это результат разрешения относительных
настроек, а не требование записывать абсолютные пути в конфигурацию.
Службе/Qt Creator задайте ту же рабочую папку, от которой рассчитаны значения.
Пустые значения и QRC-пути отклоняются. Ссылки с отсутствующей целью отклоняются;
проверки выхода клиентских запросов за пределы каталога документов сохранены.

## Уже настроенный общий каталог

`DOCUMENT_SERVER_STORAGE_ROOT` сохранён для совместимости. Если он задан,
внутри него остаётся структура **`documents/`, `forum/forum.sqlite`, `keys/`,
`updates/`, `reports/`**. Можно использовать относительное значение `./data`.
Отдельные переменные имеют приоритет и, если они относительные, также считаются
от рабочей папки, а не от общего корня. При сохранённых старых абсолютных
переменных сервер продолжит использовать прежние данные; чтобы включить
переносимую схему по умолчанию, удалите соответствующие переменные из окружения.

## Существующая база и ключи

Пересоберите сервер и клиент. Старые EXE в архивных `build/` не обновлялись.
В исходном архиве рабочие `forum_data/forum.sqlite` и `keys/` находятся внутри
старой папки `server/build/Desktop_Qt_6_11_1_llvm_mingw_64_bit-…/`.
Перед запуском новой сборки укажите **именно эту базу и эти ключи**, например
относительными путями `./build/OLD_QT_BUILD/forum_data/forum.sqlite` и
`./build/OLD_QT_BUILD/keys` из папки исходников, или перенесите их в выбранную
папку. Не заменяйте действующую базу пустой и не пересоздавайте ключи.

Для переноса остановите сервер приложения и backend сайта, сохраните резервную
копию. Скрипт ниже копирует документы и ключи и делает SQLite backup, включая
подтверждённые транзакции из WAL; источники не удаляются, существующий каталог
назначения не перезаписывается. Сначала выполните с `--dry-run`, затем без него:

```powershell
python .\tools\migrate_storage.py --documents .\server_data --database .\build\OLD_QT_BUILD\forum_data\forum.sqlite --keys .\build\OLD_QT_BUILD\keys --destination .\data --dry-run
python .\tools\migrate_storage.py --documents .\server_data --database .\build\OLD_QT_BUILD\forum_data\forum.sqlite --keys .\build\OLD_QT_BUILD\keys --destination .\data
$env:DOCUMENT_SERVER_STORAGE_ROOT = '.\data'
```

Замените `OLD_QT_BUILD` именем прежнего каталога сборки. Для переноса отчётов
добавьте `--reports ./old-reports`. Старые отдельные переопределения удалите
или обновите. Backend сайта и инструменты подписок должны открывать **тот же
физический файл SQLite**, что показывает `forumDatabase` в JSON сервера.
Если у сайта другая рабочая папка, его относительный путь будет другим;
можно оставить абсолютный путь в настройках backend сайта.

Автоматического перемещения рабочих данных и перевыпуска ключей нет. Публичные
ресурсы клиента должны соответствовать сохранённым серверным ключам.

## Данные клиента

По умолчанию сохраняется прежний системный каталог профиля пользователя:
на Windows `%APPDATA%\CommunityForum\UnifiedClient`, на Linux
`$XDG_DATA_HOME/CommunityForum/UnifiedClient` (обычно
`~/.local/share/CommunityForum/UnifiedClient`). Это абсолютный путь вне EXE.
Существующие черновики и избранное при обновлении остаются доступны.

Внутри сохраняется разделение `servers/<хеш адреса>/users/<хеш UUID>/`:
`documents/` — документы и индекс, `forum.sqlite` — локальная база форума,
`user-state/` — история и избранное, `settings.ini` — настройки аккаунта.
Токены входа и настройки запоминания email сохраняют прежнее системное хранилище.

Для другого места задайте `DOCUMENT_CLIENT_STORAGE_ROOT` или параметр запуска
`--data-root`, например:

```powershell
.\unified_client.exe --data-root 'D:\BuhProUserData'
```

При смене корня закройте клиент и скопируйте дерево `servers/` из прежнего каталога
в новый, чтобы сохранить локальные черновики и избранное. Без копирования будет
создан новый локальный профиль, документы загрузятся с сервера. Папку программы
и относительные пути использовать нельзя.

## Регистрация только на сайте

Форма создания аккаунта и метод `AuthController::registerAccount` удалены
из клиента. Кнопка «Зарегистрироваться» открывает HTTPS-страницу в системном
браузере. После регистрации пользователь возвращается в приложение и входит
с email и паролем; проверка подписки работает как прежде.

Точный адрес рабочего сайта в предоставленных исходниках не задан. Перед выпуском
укажите **реальный адрес страницы регистрации** в настройке CMake
`UNIFIED_REGISTRATION_URL` и пересоберите клиент. Например, если переменная
PowerShell `$RegistrationUrl` уже содержит этот адрес:

```powershell
cmake -S unified_client -B build-client -DUNIFIED_REGISTRATION_URL="$RegistrationUrl"
cmake --build build-client --config Release
```

Порядок выбора адреса:

1. `--registration-url` либо `DOCUMENT_CLIENT_REGISTRATION_URL` при запуске;
2. `UNIFIED_REGISTRATION_URL`, встроенный при сборке;
3. `DOCUMENT_CLIENT_SUBSCRIPTION_URL`, если отдельный адрес не задан.

Принимаются только корректные HTTPS-адреса без логина/пароля в URL. Если адрес
пуст или некорректен, клиент показывает сообщение о недоступности страницы,
не создаёт аккаунт и не открывает посторонний адрес. Runtime-параметры нужны
для настройки установки; обычным пользователям достаточно встроенного URL.

Серверный `POST /api/auth/v1/register` сохранён для backend сайта. При использовании
этого API оставьте `AUTH_ALLOW_REGISTRATION=1`; отключение формы в клиенте
не означает отключение серверного endpoint. Сам сайт и его backend в этих двух
проектах не менялись.

## Проверки

Результаты проверки этой версии: [STORAGE_VALIDATION.md](STORAGE_VALIDATION.md).

Команды из каталогов соответствующих проектов:

```sh
python tests/test_storage.py /absolute/path/to/server -v
python tests/test_subscriptions.py -v
python tests/subscription_http.py /absolute/path/to/server
ctest --test-dir /absolute/path/to/client-build --output-on-failure
python tests/run_integration.py /absolute/path/to/server /absolute/path/to/unified_integration_test
```

Для клиентских тестовых целей задайте `-DUNIFIED_BUILD_TESTS=ON` при настройке CMake.
GUI-тесту нужны совместимые Qt Quick Controls, Dialogs и Effects. Тесты используют
изолированные временные данные, не рабочую базу из архива.
