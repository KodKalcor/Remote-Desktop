<p align="center">
  <img src="res/logo-header.svg" alt="Remote Desktop" width="1000"><br><br>
  <a href="#сборка-для-windows">Сборка</a> •
  <a href="#команды-для-ии">Команды для ИИ</a> •
  <a href="#исходники">Исходники</a> •
  <a href="#что-дальше">Что дальше</a><br>
  <b>Русский</b> | <a href="docs/README-EN.md" lang="en">English</a>
</p>

**Remote Desktop** — программа для удалённого управления компьютером с Windows.

> [!NOTE]
> В текущей версии хост принимает команды в формате JSON и показывает в консоли распознанное действие и его параметры. Подключение к другому компьютеру и выполнение команд пока недоступны.

## Сборка для Windows

Понадобятся [CMake](https://cmake.org/download/) версии 3.20 или новее и компилятор с поддержкой C11. В Visual Studio Build Tools выберите набор «Разработка классических приложений на C++». В него входит и компилятор C.

Запустите сборку из корня проекта в PowerShell.

```powershell
cmake -S . -B build
cmake --build build --config Release
```

При сборке через Visual Studio оба файла, `rd-host.exe` и `rd-client.exe`, появятся в `build\Release`.

## Команды для ИИ

Второй компьютер для этого примера не нужен. Передайте хосту одну строку JSON через PowerShell.

```powershell
'{"action":"type_text","argument":"Hello!"}' | .\build\Release\rd-host.exe
```

В конце вывода появится строка с распознанной командой.

```text
PREVIEW: type_text x=0 y=0 argument=Hello! (confirmation required)
```

Текст останется в консоли. Подтверждение и выполнение команд ещё не реализованы.

Кроме `type_text`, хост распознаёт `view_screen`, `move_mouse`, `click`, `press_key` и `open_app`. У `move_mouse` есть известная ошибка — для строки `{"action":"move_mouse","x":400,"y":300}` хост выводит `x=0 y=0`.

## Исходники

- [rd-host](src/host_main.c) читает команды из стандартного ввода по одной на строку.
- [rd-client](src/client_main.c) пока выводит сообщение о запуске и завершает работу.
- [rd_ai.c](src/rd_ai.c) разбирает команды и формирует ответ `PREVIEW`.
- [rd_protocol.c](src/rd_protocol.c) отправляет и принимает сообщения через уже открытый сокет. Формат заголовка описан в [rd_protocol.h](include/rd_protocol.h).

## Что дальше

Ближайшая цель — увидеть экран одного компьютера в окне другого. Для этого нужно связать клиент и хост, добавить проверку доступа и шифрование, а затем наладить захват и передачу изображения.
