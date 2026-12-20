<p align="center">
  <img src="../res/logo-header.svg" alt="Remote Desktop" width="1000"><br><br>
  <a href="#building-on-windows">Build</a> •
  <a href="#ai-commands">AI commands</a> •
  <a href="#source-files">Source files</a> •
  <a href="#next-steps">Next steps</a><br>
  <a href="../README.md" lang="ru">Русский</a> | <b>English</b>
</p>

I'm building a remote desktop app in plain C, inspired by [RustDesk](https://github.com/rustdesk/rustdesk). I'm starting with Windows and plan to support Linux later.

I'd like to be able to hand off a task to an AI assistant during a session, like opening an editor and typing some text. The person at the remote computer will decide what to allow.

> [!NOTE]
> The project is still in early development. The host can recognize commands locally. Remote connections, screen sharing and mouse control aren't available yet.

## Building on Windows

You'll need [CMake](https://cmake.org/download/) 3.20 or later and a C11 compiler. If you're using Visual Studio Build Tools, select the **Desktop development with C++** workload. It includes the C compiler.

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

The text stays in the console. Command approval and execution aren't implemented yet.

The host also recognizes `view_screen`, `move_mouse`, `click`, `press_key` and `open_app`. There's a known issue with `move_mouse`. Given `{"action":"move_mouse","x":400,"y":300}`, the host prints `x=0 y=0`.

## Source files

- [rd-host](../src/host_main.c) reads one command per line from standard input.
- [rd-client](../src/client_main.c) currently prints a startup message and exits.
- [rd_ai.c](../src/rd_ai.c) parses commands and formats the `PREVIEW` response.
- [rd_protocol.c](../src/rd_protocol.c) sends and receives messages over an open socket. [rd_protocol.h](../include/rd_protocol.h) defines the message header.

## Next steps

The next goal is to see one computer's desktop in a window on another. That means connecting the client and host, adding authentication and encryption, then capturing and streaming the screen.
