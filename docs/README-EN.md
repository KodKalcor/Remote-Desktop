<p align="center">
  <img src="../res/logo-header.svg" alt="Remote Desktop" width="1000"><br><br>
  <a href="#connect">Connect</a> •
  <a href="#features">Features</a> •
  <a href="#relay">Relay</a> •
  <a href="#codex">Codex</a> •
  <a href="#build-for-windows">Build</a><br>
  <a href="../README.md" lang="ru">Русский</a> | <b>English</b>
</p>

**Remote Desktop** lets you share a screen, give someone control of your mouse and keyboard, and exchange files and messages. The app runs on Windows x64 and is written in C11. The current interface is in Russian.

## Connect

Extract the portable archive on both computers and open the `bin` folder. If you have the source code, [build the project](#build-for-windows) first.

1. **On the computer that needs help**, open `rd-host.exe`. Choose a network address and a monitor, then click **Создать код** (Create code).
2. Send the address, port and one-time code to the person helping you over a private channel. The code expires after five minutes.
3. **On the second computer**, open `rd-client.exe`, enter the connection details and click **Подключиться** (Connect).
4. Review the request on the first computer and click **Разрешить** (Allow). Screen sharing starts after approval.

For a direct connection, the client must be able to reach the selected IPv4 address and TCP port on the host. The default port is `21117`. Use `127.0.0.1` only when testing on the same computer.

> [!TIP]
> You can also start sharing from **Мой экран** (My screen) in the client. To end the session, click **Отключить** (Disconnect) on the host or press **Ctrl + Alt + F12** if available.

## Features

By default, the other person can view the selected screen and send messages. The owner can change these permissions during a session.

| Permission | What it enables |
| --- | --- |
| **Управление** (Control) | Mouse movement, clicks, scrolling, dragging and keyboard input. |
| **Файлы и текст** (Files and text) | Send files and clipboard text in either direction. The recipient chooses a new file name or declines the transfer. Copying text requires confirmation. |
| **Звук ПК** (Computer audio) | Share Windows playback audio. In the client, open **Параметры** (Settings) and enable **Звук с удалённого ПК** (Remote audio). The microphone stays off. |
| **Codex** | Share screenshots and receive individual action requests. Requires Control. |

Press **F11** to toggle full screen. Open Settings to adjust image quality and set a frame rate limit of up to 30 fps. **Запомнить адрес без кода** saves the address and port for later use.

Each code is valid for one session with one other participant. Reconnecting requires a new code. Both computers need the same protocol version. Version 0.1.0 uses protocol v2 and requires someone at the remote computer to approve the connection.

## Relay

If the computers cannot reach each other directly, run `rd-relay.exe` on a Windows machine that both can reach.

1. Run `rd-relay.exe --port 21118`. Check that both computers can reach this TCP port.
2. On the host, select **Ретранслятор** (Relay), enter the server address and port `21118`, then create a code.
3. In the client, enter the same server address and port. Paste the entire code. The client recognizes relay invitations automatically.

Both applications make outbound connections to the relay. The host and client establish TLS with each other. You supply the relay server.

## Codex

Codex is optional. To use it with an active session, build in `out/desktop` and start a new Codex session at the repository root. The [MCP configuration](https://developers.openai.com/codex/mcp/) in `.codex/config.toml` applies to this project. No additional API key is required.

1. Start `out/desktop/rd-client.exe`. The client and `rd-codex.exe` must be in the same folder.
2. Connect to the remote computer and ask its owner to enable **Управление** and **Codex**.
3. Click **Codex** in the client and confirm. To check the connection, ask Codex to get the remote screen dimensions with `session_status`.

| Task | Tools |
| --- | --- |
| Check the connection and view the screen | `session_status`, `screenshot` |
| Control the mouse | `move_mouse`, `click`, `double_click`, `right_click`, `scroll`, `drag` |
| Type text or press keys | `type_text`, `press_key`, `shortcut` |
| Open Notepad or Calculator | `open_app` |

> [!IMPORTANT]
> While access is enabled, Codex can request screenshots without further approval. The contents of the shared screen may enter the model's context. Mouse actions, keyboard input and app launches each require confirmation on the host. Requests expire after 30 seconds. To revoke access, click **Codex** again in the client or clear the checkbox on the host.

## Build for Windows

The build requires CMake 3.20 or newer, a C11 compiler, Mbed TLS 3.6 and libjpeg-turbo 3. Install the dependencies in the **MSYS2 MINGW64** terminal.

```bash
pacman -S --needed mingw-w64-x86_64-{gcc,cmake,ninja,mbedtls,libjpeg-turbo}
```

Open PowerShell at the repository root. On the first build, CMake downloads yyjson 0.13.0 and verifies the archive checksum.

```powershell
$env:Path = "C:\msys64\mingw64\bin;$env:Path"
cmake -S . -B out/desktop -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/msys64/mingw64
cmake --build out/desktop --parallel
ctest --test-dir out/desktop --output-on-failure
cmake --install out/desktop --prefix out/portable --component desktop --strip
```

The binaries are in `out/desktop` and the portable build is in `out/portable`. To run the optional local connection test, add `-DRD_TEST_GUI=ON` to the first CMake command. The test opens both applications and streams the current desktop over `127.0.0.1`.
