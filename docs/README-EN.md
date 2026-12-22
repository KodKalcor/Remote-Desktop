<p align="center">
  <img src="../res/logo-header.svg" alt="Remote Desktop" width="1000"><br><br>
  <a href="#building-on-windows">Build</a> •
  <a href="#ai-commands">AI commands</a> •
  <a href="#architecture">Architecture</a> •
  <a href="#source-files">Source files</a> •
  <a href="#next-steps">Next steps</a><br>
  <a href="../README.md" lang="ru">Русский</a> | <b>English</b>
</p>

**Remote Desktop** is an app for controlling a Windows PC remotely. Written in pure C11, it mirrors [RustDesk](https://github.com/rustdesk/rustdesk): screen capture, video streaming, mouse and keyboard input, plus AI-driven control.

> [!NOTE]
> The host accepts JSON commands on standard input and prints the recognized action. Network connectivity to another machine is implemented at the transport level (TLS + framed messages), and AI command execution is available through the AI SDK with 20+ tools.

## Building on Windows

You'll need [CMake](https://cmake.org/download/) 3.20 or later, a C11 compiler, [mbedTLS](https://github.com/Mbed-TLS/mbedtls), and optionally [x264](https://www.videolan.org/developers/x264.html) and [FFmpeg](https://ffmpeg.org/) for video encode/decode. If you're using Visual Studio Build Tools, select the **Desktop development with C++** workload.

Run these commands in PowerShell from the project root.

```powershell
cmake -S . -B build
cmake --build build --config Release
```

With the Visual Studio generator, you'll find `rd-host.exe` and `rd-client.exe` in `build\Release`.

## AI commands

You only need one computer for this example. Pipe a single line of JSON to the host in PowerShell.

```powershell
'{"action":"type_text","argument":"Hello!"}' | .\build\Release\rd-host.exe
```

The last line of output shows what the host understood.

```text
PREVIEW: type_text x=0 y=0 argument=Hello! (confirmation required)
```

The host also recognizes `view_screen`, `move_mouse`, `click`, `press_key`, `type_text` and `open_app`. The `move_mouse` coordinates `x` and `y` are now parsed correctly:

```powershell
'{"action":"move_mouse","x":400,"y":300}' | .\build\Release\rd-host.exe
# PREVIEW: move_mouse x=400 y=300 argument= (confirmation required)
```

## Architecture

The project is split into modules, each covering one part of the RustDesk protocol:

| Module | Responsibility |
|--------|----------------|
| `rd_transport` | mbedTLS transport, server/client, connections |
| `rd_protocol` | Message framing (header, version, types) |
| `rd_auth` | Authentication (password, keys, token) |
| `rd_router` | Message routing and handlers |
| `rd_screen` | Screen capture (DXGI Desktop Duplication + GDI) |
| `rd_encode` | Video encode/decode (x264 + FFmpeg) |
| `rd_input` | Input injection: mouse, keyboard, text, touch, gestures |
| `rd_ai` | AI SDK: tools, natural language, screen analysis |
| `rd_ai_tools` | 20+ AI tools |
| `rd_nl_parser` | Natural language → tool calls, risk, validation |
| `rd_screen_analyze` | Windows, processes, UI tree, OCR stub |
| `rd_ui` | User interface (Win32, dark theme) |
| `rd_service` | Windows service, autostart, UAC |

## Source files

- [rd-host](../src/host_main.c) reads commands, manages connections and AI sessions.
- [rd-client](../src/client_main.c) connects to the host, decodes frames and displays them in the UI.
- [rd_ai.c](../src/rd_ai.c) parses JSON commands and formats the `PREVIEW` response.
- [rd_ai_tools.c](../src/rd_ai_tools.c) implements the AI tools: screenshot, mouse, keys, windows, processes, files, clipboard, OCR, UI tree.
- [rd_protocol.c](../src/rd_protocol.c) sends and receives messages over an open socket.

## Next steps

The next goal is a stable client–host connection with authentication, encryption and screen streaming, then expanding the AI tools: full OCR and image-based element search.
