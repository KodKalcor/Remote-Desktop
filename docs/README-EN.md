<p align="center">
  <img src="../res/logo-header.svg" alt="Remote Desktop" width="1000"><br><br>
  <a href="#connect">Connect</a> •
  <a href="#features">Features</a> •
  <a href="#relay">Relay</a> •
  <a href="#codex">Codex</a> •
  <a href="#build-for-windows">Build</a><br>
  <a href="../README.md" lang="ru">Русский</a> | <b>English</b>
</p>

**Remote Desktop** lets you share a screen, give someone control of your mouse and keyboard, and exchange files and messages. [Download the builds](https://github.com/KodKalcor/Remote-Desktop/releases/tag/v0.3.0).

The Windows x64 client includes chat, file transfers, audio and Codex. The experimental Linux and macOS clients can view, share and control a desktop. Hosting on Linux requires X11. Android supports viewing and controlling another desktop, screen sharing and optional touch assistance in a locally selected app. On iOS you can control a desktop and share the Remote Desktop app window. Full screen sharing requires the ReplayKit extension and App Groups. Installing on an iPhone requires Apple signing. [Platform details](../portable/README.md).

<p align="center"><img src="../res/windows-home.png" alt="Remote Desktop on Windows" width="900"></p>

## Connect

Run `bin/rd-client.exe` on both computers and wait for **Сервер ID подключён** (Connected to ID server). They can be on different networks. If the package has no server yet, [configure it once before distribution](#relay).

1. **On the computer that needs help**, share the nine-digit ID and temporary password at the top of the window through a private channel.
2. **On the second computer**, enter the ID and click **Подключиться** (Connect). Enter the password when prompted. Spaces in the ID and hyphens in the password are optional.
3. **The owner** reviews the request, selects permissions and clicks **Разрешить** (Allow). Screen sharing starts after approval.

**Пригласить** copies an invitation. Click **Вставить** (Paste) on the other computer and verify the ID. The password changes after five minutes of waiting, at the end of a session, after a declined request or when the owner clicks **Обновить** (Refresh). The ID stays the same when restarting the app in the same Windows profile.

On Windows, open **Защита** to enroll an authenticator app. After the password, enter a fresh six-digit code before the owner can approve a session. The optional [Windows components](../windows/README.md) include a separate PDF printer queue, logon monitoring, firewall blocks and Defender folder protection. The owner chooses which PDF to send. The recipient can save it and open the print dialog in a PDF viewer.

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
- The viewer starts on the primary display. Use the numbered monitor button to select a screen by number and resolution. Switching requires no extra prompt and stops recording and Codex access. **Ещё** (More) also offers screenshots and silent AVI recording.
- **Отключить** ends the current session. **Стоп** stops accepting requests in this window.

## Relay

Both computers make outbound connections to the ID servers. Home routers need no port forwarding. Relays see the ID and network addresses, match the two parties and forward the encrypted stream. The desktop apps establish TLS with each other. The owner approves each session.

The release builds include two linked ID servers. Each endpoint tries both and uses the first responsive TCP connection. The servers forward requests between them when needed. An interrupted session requires a fresh connection. Relay addresses are hidden in the interface and remain visible in network traffic and binaries.

**For administrators.** The source distribution has no public server configured. Run one instance with a publicly reachable TCP port. To use Docker on Linux, run these commands from the project root.

```sh
docker build -t rd-relay .
docker run -d --name rd-relay --restart unless-stopped --read-only --cap-drop ALL -p 21118:21118/tcp rd-relay
```

For native Linux, run `cmake -S . -B build && cmake --build build`, then `./build/rd-relay`. On Windows run `bin/rd-relay.exe`. Each relay accepts up to 60 sockets including waiting devices and inter-server connections. ID registration is open, so monitor bandwidth usage on public deployments.

**Two servers.** Run each relay with `--peer IPv4:21118` using the other server's public IPv4. Both nodes must see each other's source IPs. For automatic startup on Linux, install the executable at `/usr/local/bin/rd-relay` and the [service unit](../deploy/rd-relay.service) in `/etc/systemd/system/`. Put `RD_PEER_ARGS="--peer 192.0.2.2:21118"` in `/etc/rd-relay.conf`, replacing the example with the partner address. Run `systemctl daemon-reload` and `systemctl enable --now rd-relay`.

Copy `bin/rd-server.ini.example` to `bin/rd-server.ini`, replace the example hostname and port with the external TCP endpoint, and distribute the whole `bin` folder. Users only need an ID and password.

```ini
[connection]
relay=one.example.org:21118,two.example.org:21118
```

To embed one or two endpoints at [build time](#build-for-windows), add `"-DRD_DEFAULT_RELAY=one.example.org,two.example.org"`. In **Настройки сети** (Network settings), **Через интернет · автоматически** uses the addresses in `rd-server.ini` or the built-in addresses if the file is absent.

Select **Через свой сервер** to override the defaults. The input is masked and the app never fills the field with saved addresses. Leave it empty to keep an existing override. This protects on-screen privacy. Addresses remain visible in system settings and network connections.

**Только локальная сеть** (LAN only) explicitly enables discovery over UDP `21119` and an automatically selected TCP session port. If the ID server goes offline, the app retries registration without switching to LAN discovery.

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
