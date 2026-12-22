<p align="center">
  <img src="res/logo-header.svg" alt="Remote Desktop" width="1000"><br><br>
  <a href="#сборка-для-windows">Сборка</a> •
  <a href="#команды-для-ии">Команды для ИИ</a> •
  <a href="#архитектура">Архитектура</a> •
  <a href="#исходники">Исходники</a> •
  <a href="#что-дальше">Что дальше</a><br>
  <b>Русский</b> | <a href="docs/README-EN.md" lang="en">English</a>
</p>

**Remote Desktop** — программа для удалённого управления компьютером с Windows. Написана на чистом C11 и повторяет возможности [RustDesk](https://github.com/rustdesk/rustdesk): захват экрана, передача видео, ввод мыши и клавиатуры, а также управление через нейросети.

> [!NOTE]
> Хост принимает команды в формате JSON через стандартный ввод и выводит распознанное действие. Сетевое подключение к другому компьютеру реализовано на транспортном уровне (TLS + сообщения), а выполнение команд ИИ доступно через AI SDK с 20+ инструментами.

## Сборка для Windows

Понадобятся [CMake](https://cmake.org/download/) версии 3.20 или новее, компилятор с поддержкой C11, [mbedTLS](https://github.com/Mbed-TLS/mbedtls) и (опционально) [x264](https://www.videolan.org/developers/x264.html) и [FFmpeg](https://ffmpeg.org/) для кодирования/декодирования видео. В Visual Studio Build Tools выберите набор «Разработка классических приложений на C++».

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

Хост распознаёт `view_screen`, `move_mouse`, `click`, `press_key`, `type_text` и `open_app`. Для `move_mouse` координаты `x` и `y` теперь извлекаются корректно:

```powershell
'{"action":"move_mouse","x":400,"y":300}' | .\build\Release\rd-host.exe
# PREVIEW: move_mouse x=400 y=300 argument= (confirmation required)
```

## Архитектура

Проект разбит на модули, каждый отвечает за свою часть протокола RustDesk:

| Модуль | Ответственность |
|--------|-----------------|
| `rd_transport` | TLS-транспорт на mbedTLS, сервер/клиент, соединения |
| `rd_protocol` | Формат сообщений (заголовок, версия, типы) |
| `rd_auth` | Аутентификация (пароль, ключи, токен) |
| `rd_router` | Маршрутизация сообщений и обработчики |
| `rd_screen` | Захват экрана (DXGI Desktop Duplication + GDI) |
| `rd_encode` | Кодирование/декодирование видео (x264 + FFmpeg) |
| `rd_input` | Инъекция ввода: мышь, клавиатура, текст, тач, жесты |
| `rd_ai` | AI SDK: инструменты, natural language, анализ экрана |
| `rd_ai_tools` | 20+ инструментов для нейросетей |
| `rd_nl_parser` | Natural language → вызовы инструментов, риск, валидация |
| `rd_screen_analyze` | Окна, процессы, UI-дерево, OCR-заглушка |
| `rd_ui` | Пользовательский интерфейс (Win32, тёмная тема) |
| `rd_service` | Windows-служба, автозапуск, UAC |

## Исходники

- [rd-host](src/host_main.c) читает команды, управляет соединениями и AI-сессиями.
- [rd-client](src/client_main.c) подключается к хосту, декодирует кадры и показывает их в UI.
- [rd_ai.c](src/rd_ai.c) разбирает JSON-команды и формирует ответ `PREVIEW`.
- [rd_ai_tools.c](src/rd_ai_tools.c) реализует инструменты нейросети: скриншот, мышь, клавиши, окна, процессы, файлы, clipboard, OCR, UI-дерево.
- [rd_protocol.c](src/rd_protocol.c) отправляет и принимает сообщения через уже открытый сокет.

## Что дальше

Ближайшая цель — стабильное соединение клиента и хоста с аутентификацией, шифрованием и потоковой передачей экрана, а затем расширение AI-инструментов: полноценный OCR и поиск элементов по изображению.
