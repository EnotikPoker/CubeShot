# Сборка, упаковка и выпуск

Нужны **CMake ≥ 3.21**, Git, C++17, **OpenSSL ≥ 3.0**, Protobuf с `protoc`
той же версии и, для клиента, **SDL3 ≥ 3.4**, **SDL3_ttf ≥ 3.2.2**. GameNetworkingSockets 1.6.0
CMake скачивает по закреплённому коммиту при первой конфигурации.
HTTP/HTTPS-каталог использует cpp-httplib0.59.0 и nlohmann-json3.12.0:
vcpkg устанавливает их по закреплённому baseline, нативный CMake скачивает
закреплённые заголовки с проверкой SHA256. Работа с LAN не требует Steam. Текст Rubik отрисовывается SDL3_ttf 3.2.2 под разрешение окна.
SDL_image и установка шрифтов не требуются; SDL3_ttf и FreeType входят в готовые архивы.
PNG, шрифт и его лицензия хранятся в `assets/`; CMake копирует их рядом с клиентом.
Редактирование атласа описано в [assets/README.md](../assets/README.md).

## Linux

SDL3_ttf можно собрать в локальный префикс без системной установки
(нужны SDL3 и заголовки FreeType):

```bash
python3 tools/bootstrap_ttf.py
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/build/_prefix"
```

Для сборки Linux через vcpkg дополнительно нужны заголовки PulseAudio
(`libpulse-dev` на Ubuntu); собственный overlay включает аудиобэкенд SDL.

Если SDL3, SDL3_ttf, OpenSSL и Protobuf уже установлены:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

Если Protobuf отсутствует, можно собрать **3.21.12** локально без установки
системных пакетов (потребуется Python 3):

```bash
python3 tools/bootstrap_protobuf.py
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/build/_prefix"
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

Скрипт сохраняет исходники, `protoc`, библиотеки и заголовки в игнорируемом
`build/`. SDL3 и OpenSSL устанавливаются отдельно. Если SDL3 находится
в нестандартном месте, передайте оба префикса через `;` в `CMAKE_PREFIX_PATH`.

## Windows

Нужны Visual Studio 2022 с инструментами C++, CMake, Git и
[vcpkg](https://learn.microsoft.com/en-us/vcpkg/get_started/get-started).
В PowerShell после установки vcpkg:

```powershell
$env:VCPKG_ROOT = "C:/vcpkg"
cmake -S . -B build -A x64 `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
.\build\bin\Release\cubeshot_client.exe
```

Манифест `vcpkg.json` закрепляет набор зависимостей и включает SDL3, OpenSSL
и Protobuf. DLL копируются рядом с программами. Клиент и сервер должны
оставаться в одном каталоге. Для готовых пакетов используйте упаковку ниже:
она добавляет DLL Visual C++ Runtime, которые обычная папка сборки может не содержать.
CI `.github/workflows/build.yml` собирает обе ОС, запускает тесты и сохраняет
проверенные игровые архивы как артефакты. Матрица: 42 CTest с клиентом и 32 без SDL.
Зависимости vcpkg кэшируются по ОС, манифесту и overlay-портам; их ABI дополнительно
проверяет сам vcpkg. Кэш сохраняется до тестов, чтобы их сбой не требовал заново
собирать библиотеки. Повторные прогоны одной ветки заменяют устаревшие; main и
релизные теги не отменяют друг друга. Группы и ограничения — в [TESTING.md](TESTING.md).

## Переносимые пакеты и выпуск

После **Release**-сборки с закреплёнными зависимостями vcpkg:

```bash
python3 tools/package_game.py --build build --config Release
python3 tools/check_package.py build/packages/CubeShot-linux-x64.tar.gz --version 0.24.0 --require-release
```

На Windows во второй команде используйте `CubeShot-windows-x64.zip`.
Linux-упаковка требует `patchelf`, `binutils`, системные runtime X11/Wayland
и сборку на Ubuntu 22.04: пакет не должен требовать glibc новее 2.35.
Библиотеки приложения находятся в `lib/`. `libstdc++` и `libgcc_s` лежат
в `lib/fallback/`: используются после системных библиотек, чтобы старый runtime
из Ubuntu 22.04 не подменял runtime, необходимый новым драйверам Mesa/LLVM.
Для локальной отладки на более новой системе есть `--allow-newer-glibc`;
такой пакет помечается как непригодный для публикации. Debug-пакеты также
не публикуются. Проверка запуска требует графической сессии или Xvfb/Weston
и свободного UDP-порта 27015.

Клиент поддерживает `--version` и `--smoke-test`, сервер — `--version`.
Smoke-проверка рисует меню и сцену, запускает соседний сервер, подключается
как хозяин и завершает процессы. Инструмент проверки архива использует
временный профиль и чужой рабочий каталог, не изменяя обычные настройки.
Вывод упаковки и проверок архивов сохраняется в диагностических CI-артефактах.

Выпуск: слейте версию в main, создайте и отправьте аннотированный тег `vX.Y.Z`,
совпадающий с версией проекта. Тег должен указывать на проверенный коммит
этой версии, уже включённый в main. Например, после успешного CI ветки и её слияния:

```bash
git tag -a v0.24.0 <проверенный-коммит-0.24.0> -m "CubeShot 0.24.0"
git push origin v0.24.0
```

CI проверяет версию и принадлежность коммита main. Если есть успешный push-прогон
точно этого коммита, с выполненными тестами обеих ОС, проверками архивов и ещё
доступными артефактами, публикация использует их. Pull request с синтетическим
merge-коммитом не считается такой проверкой. Если подходящего прогона нет,
выполняются полная сборка и проверка архивов. Выпуск содержит обе ОС и SHA256.
До завершения проверок и загрузки обоих архивов Release остаётся непубличным.
Существующие публичные выпуски автоматически не перезаписываются.
Публикация ветки разработки без тега создаёт только CI-артефакты.

## Сервер без SDL

```bash
cmake -S . -B build-server -DCUBESHOT_BUILD_CLIENT=OFF -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$PWD/build/_prefix"
cmake --build build-server --parallel 4
ctest --test-dir build-server --output-on-failure
./build-server/bin/cubeshot_server --port 27015
```

При сборке сервера через vcpkg добавьте
`-DVCPKG_MANIFEST_NO_DEFAULT_FEATURES=ON`, чтобы не устанавливать SDL3.
`--owner-token` предназначен для автоматического запуска хозяином;
обычный самостоятельный сервер начинает с дуэли; первый человек настраивает
формат и вместимость до четырёх участников.


[Архитектура](ARCHITECTURE.md) · [README](../README.md)
