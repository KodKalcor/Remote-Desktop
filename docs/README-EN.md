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

Run `rd-client.exe` on both computers. It is in `bin` in the portable distribution. If you have the source code, [build the project](#build-for-windows) first.

1. **On the computer that needs help**, select a monitor. Share the nine-digit **Ваш ID** (Your ID) and **Временный пароль** (Temporary password) from the left panel through a private channel.
2. **On the second computer**, enter the ID and click **Подключиться** (Connect). Enter the password when prompted. Spaces in the ID and hyphens in the password are optional.
3. **The owner** reviews the request, selects permissions and clicks **Разрешить** (Allow). Screen sharing starts after approval.

**Копировать ID и пароль** copies an invitation. Click **Вставить** (Paste) on the other computer and verify the ID. The password changes after five minutes of waiting, at the end of a session, after a declined request or when the owner clicks **Обновить** (Refresh). The ID stays the same when restarting the app in the same Windows profile.

> [!TIP]
> Select **Передача файлов** (File transfer) to exchange files without sharing the screen. For an incoming-only window, run `rd-host.exe`.

## Features

By default, the other person can view the selected screen and send messages. The owner can change these permissions during a session.

| Permission | What it enables |
| --- | --- |
| **Управление** (Control) | Mouse movement, clicks, scrolling, dragging and keyboard input. |
| **Файлы и текст** (Files and text) | Send files and clipboard text in either direction. The recipient chooses a new file name or declines the transfer. Copying text requires confirmation. |
| **Звук ПК** (Computer audio) | Share Windows playback audio. In the client, open **Настройки** (Settings) and enable **Звук с удалённого ПК** (Remote audio). The microphone stays off. |
| **Codex** | Share screenshots and receive individual action requests. Requires Control. |

- **Запомнить ID** saves the computer to the recent list. You can rename computers and add favorites in the address book. Passwords are never saved there.
- **Настройки** controls the light or dark theme, image quality and frame rate.
- **F11** toggles full screen. Select **100 %** for native image size.
- **Ещё** (More) lets you save a screenshot, record silent AVI video or request another monitor. Changing the shared monitor requires owner approval and stops recording and Codex access.
- **Отключить** ends the current session. **Стоп** stops accepting requests in this window.

## Relay

**On the same LAN**, ID discovery works without a server. It uses UDP `21119` and an automatically selected TCP port. If the network isolates clients or blocks broadcasts, configure an ID server.

**Over the internet**, both computers need a common server. No public server is configured.

1. Run `rd-relay.exe` on a Windows machine reachable from both computers. It listens on TCP `21118` by default.
2. Open **Настройки сети** (Network settings) on both computers. Enter the same server name, optionally followed by a colon and port number.
3. Wait for registration to complete. Connect using the ID and password as usual.

The host and client establish TLS with each other. The server matches participants by ID and forwards the encrypted stream. Clear the **Сервер ID** field to return to LAN mode. Use version 0.2.0 on both endpoints and the server.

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

The binaries are in `out/desktop` and the portable build is in `out/portable`. To run the optional local connection test, add `-DRD_TEST_GUI=ON` to the first CMake command. The test runs on a separate Windows desktop with two temporary profiles and a synthetic video source. Connections are limited to `127.0.0.1`.
