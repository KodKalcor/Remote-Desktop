<p align="center">
  <img src="../res/logo-header.svg" alt="Remote Desktop" width="1000"><br><br>
  <a href="#connect">Connect</a> •
  <a href="#features">Features</a> •
  <a href="#relay">Relay</a> •
  <a href="#ai-agents">AI agents</a> •
  <a href="#build-for-windows">Build</a><br>
  <a href="../README.md" lang="ru">Русский</a> | <b>English</b>
</p>

**Remote Desktop** lets you share a screen, give someone control of your mouse and keyboard, and exchange files and messages. [Windows x64 installer](https://github.com/KodKalcor/Remote-Desktop/releases/download/v1.4.0/Remote-Desktop-1.4.0-win64-user.msi) · [Machine installer](https://github.com/KodKalcor/Remote-Desktop/releases/download/v1.4.0/Remote-Desktop-1.4.0-win64.msi) · [Windows ZIP](https://github.com/KodKalcor/Remote-Desktop/releases/download/v1.4.0/Remote-Desktop-1.4.0-win64.zip) · [Android APK](https://github.com/KodKalcor/Remote-Desktop/releases/download/v1.4.0/Remote-Desktop-1.4.0-android-arm64.apk) · [All 1.4.0 downloads](https://github.com/KodKalcor/Remote-Desktop/releases/tag/v1.4.0).

The Windows x64 client includes chat, file transfers, audio and AI agent tools. The Linux and macOS clients can view, share and control a desktop. Hosting on Linux requires X11. Android supports viewing and controlling another desktop, screen sharing and optional touch assistance in apps selected by the owner. On iOS you can control a desktop and share the Remote Desktop app window. Full screen sharing requires the ReplayKit extension and App Groups. Installing on an iPhone requires Apple signing. [Platform details](../portable/README.md).

<p align="center"><img src="../res/windows-home.png" alt="Remote Desktop on Windows" width="900"></p>

On Android and iOS, the remote screen stays clear of the camera cutout, status bar and gesture area as you zoom or rotate the device.

## Desktop settings

On Windows, drag the app name or a blank area of the tab bar to move the window. Double-click to maximize or restore it. Use **+** to open another connection.

Open the **Settings** tab and select a category in the sidebar. On Windows, switch back to your session without losing your edits. **Apply** saves changes across pages. **Cancel** or **Esc** closes the tab. Separate dialogs, including password and two-factor setup, have their own save buttons.

<p align="center"><img src="../res/windows-settings.png" alt="Display settings on Windows" width="900"></p>

**Security** controls incoming requests by ID. **Display** sets the initial zoom and fullscreen mode. **Audio** changes the session volume independently of Windows. **File transfer** controls clipboard sharing and the initial save folder. **Recording** selects a folder for future sessions. **Printer** can decline incoming PDF jobs. To wake a PC on your local network, enter its MAC address in **Wake-on-LAN** and click **Send**.

Linux and macOS have eight sections for the features available on those clients. Press **Ctrl + ,** or **Command + ,** to open the sidebar. Changes take effect immediately.

Remote Desktop is published by [VARNETH INTERACTIVE](https://varneth.ru/). The **About** page links to the publisher. Windows installer and file metadata are separate from Authenticode. These builds do not have a Windows code signing certificate.

## Connect

Install the MSI and open **Remote Desktop** from Start or run `bin/rd-client.exe` from the ZIP. Update both ends together for the latest controls.

Open up to five independent sessions in Windows tabs. Drag a file or a folder into an authorized session. Folders arrive as a ZIP with fewer than 4 GiB of data and up to 4096 entries. To resume an interrupted transfer between Windows clients, send the same file and select the original destination. Both sides check the prefix and final digest. Optional card thumbnails stay in the local Windows profile.

**Personal WebDAV** is optional. Open **Settings → Interface → Profile and history** on Windows or **WebDAV profile** in the sidebar. Point both clients at the same existing HTTPS folder. Its readable JSON file holds IDs, labels, groups, favorites and the latest 256 sessions. Use a private folder and an app password. Clear operations propagate on the next sync. Remote-access passwords, trusted keys and thumbnails stay local.

**Trusted Windows devices** are opt-in. Enable viewer key sharing under Security, connect, then compare the fingerprint on both ends before saving a permission ceiling on the host. Login and configured two-factor checks still apply. Trusted-only admission excludes older and non-Windows clients.

**Network and events** shows connection times to both relays on request. The session toolbar shows the end-to-end delay. Up to 128 events stay on the device. Windows logs session permissions and agent tool names and outcomes without storing the contents of actions. You can block an individual device key. Enable trusted-only mode to reject unknown or anonymous clients.

For a manual check, download `RemoteDesktop.files` with the release. From a trusted source tree use PowerShell 7.2 or newer to run `./windows/Verify-Release.ps1 -Version 1.4.0 -Catalog ./RemoteDesktop.files -Path ./bin/rd-client.exe`. The catalog also covers release archives and installers.

Open **Settings → Updates** to choose how to install new releases. By default the app checks the signed GitHub channel on startup and every six hours. It installs updates between sessions and reports the new version after restart. Choose approval mode to confirm before downloading or manual mode to turn off background checks. To upgrade from 0.5.0 or earlier, download a new release once. Use the per-user MSI or a writable folder for unattended Windows updates. System installations may require UAC. Android may request installation permission. On iOS, check for releases and sign the app with your Apple identity.

<p align="center">
  <img src="../res/windows-updates.png" width="620" alt="Update modes on Windows">
  &nbsp;
  <img src="../res/mobile-updates.png" width="206" alt="Checking for updates on Android">
</p>

Both Windows participants can opt into ICE video under Connection settings. This discloses their network addresses to each other. Control remains on TLS and video falls back to TLS on packet loss. Automatic reconnect requests require new authorization.

1. Share your nine-digit ID. On mobile, tap **Принять сеанс** (Receive a session).
2. Enter the ID on your computer or phone and press **Подключиться** (Connect). The owner immediately sees an incoming request.

- **Without a password**, compare the eight digits shown on both screens over a separate channel, such as a phone call. The owner selects permissions and presses **Разрешить** (Allow) or **Отклонить** (Decline).
- **With a password**, choose **Войти по паролю** (Sign in with a password) while waiting or use the password field on your phone. The default policy starts the session without another owner click.

You can also use **По паролю** next to the ID field to enter a password directly. Update both devices to 1.1.0 or later to switch to password entry during a mobile request. **Пригласить** copies an invitation with the temporary password, which changes after five minutes of waiting, at the end of a session, on rejection or when refreshed.

Set or remove a personal password under **Настройки → Безопасность → Пароль и доступ** (Settings → Security → Password and access). Use at least eight non-space characters. If the password looks like a 16-character temporary code, select **Считать пароль постоянным**. Windows protects the derived key with DPAPI. The password stays out of the invitation and device history. The temporary password still works.

On Windows the default **Полный доступ без подтверждения** policy allows either password to start a session with control, chat, clipboard, file exchange and PC audio. Saved limits, device rules and two-factor authentication still apply. The owner can choose view-only, view and control, or manual confirmation instead. ID-only requests always need approval. AI agents require separate permission. When **Защита** is enabled, enter a fresh authenticator code after password verification or approval of an ID request.

If you plan to roll back to Windows version 1.0.0, select **Спрашивать разрешение владельца** (Ask for approval) and save before downgrading. Older versions do not recognize the new full-access policy.

### Background mode on Windows

On first launch the installed app offers to set up a Windows service. With it enabled, the app starts in the tray after sign-in. Closing the window ends the current session and keeps the device available while unlocked. Right-click the tray icon to exit completely. Manage the service in **Настройки → Безопасность → Фоновая служба**. The ZIP offers a per-user tray option. The access settings also include an inactivity timeout, optional locking of this PC after a control session and a choice to accept ID requests only while the window is open.

### Control a PC from your phone

Tap the floating button on the edge of the screen. Choose **Ввод** (Input), **Мониторы** (Monitors) or **Действия** (Actions) on the inner ring, then choose a command on the outer ring. Double-tap and drag to move the button.

Use the touchpad to move the pointer or switch to direct touch to click at the point you tap. Hold to right-click. Double-tap and drag to move an item. Scroll with two fingers and pinch to zoom. Input includes F1–F12, modifiers and Unicode text for Windows. The actions menu includes snapshots and silent recordings.

### Control a PC from Windows

Use the numbered monitor button to switch displays, the keyboard button for shortcuts and the padlock to check permissions. Open **Передача файлов** (File transfer) to select local files on the left and review files offered by the other person on the right. Choose a destination to accept a file. Press **К экрану** (Back to screen) to resume the desktop.

### Control Android from a desktop

Open **Настройки → Настроить управление с ПК** on Android and enable the Remote Desktop accessibility service. Tap **Принять сеанс**, connect from the computer, choose **Управление в выбранных приложениях**, pick apps and approve screen sharing. The operator can see the shared screen. Taps, drags, wheel scrolling and right-click to go back work while an approved app has focus. End the session from the app or notification.

### Windows components

The optional [Windows components](../windows/README.md) include a separate PDF printer queue, logon monitoring, firewall blocks and Defender folder protection. The owner chooses which PDF to send. The recipient can save it and open the print dialog in a PDF viewer.

> [!TIP]
> Select **Файлы** (File transfer) to exchange files without sharing the screen. For an incoming-only window, run `rd-host.exe`.

## Features

The owner can change session permissions or disconnect at any time. A file-only session never transmits video.

| Permission | What it enables |
| --- | --- |
| **Управление** (Control) | Mouse movement, clicks, scrolling, dragging and keyboard input. |
| **Файлы и текст** (Files and text) | Send files and clipboard text in either direction. The recipient chooses a new file name or declines the transfer. Copying text requires confirmation. |
| **Звук ПК** (Computer audio) | Share Windows playback audio. In the client, open **Настройки → Аудио** (Settings → Audio) and enable **Воспроизводить звук с удалённого компьютера** (Remote audio). The microphone stays off. |
| **AI agents** | Share screenshots and receive individual action requests. Requires Control. |

- **Запомнить ID** saves the computer to the recent list. You can rename computers and add favorites in the address book. Passwords are never saved there.
- **Настройки** controls the light or dark theme, image quality and frame rate.
- **F11** toggles full screen. Select **100 %** for native image size.
- The viewer starts on the primary display. Use the numbered monitor button to select a screen by number and resolution. Switching requires no extra prompt and stops recording and agent access. **Ещё** (More) also offers screenshots and silent AVI recording.
- **Отключить** ends the current session. **Стоп** stops accepting requests in this window.

## Relay

Both computers make outbound connections to the ID servers. Home routers need no port forwarding. Relays see the ID and network addresses, match the two parties and forward the encrypted stream. The desktop apps establish TLS with each other. The receiving device enforces the owner's access policy.

The release builds include two linked ID servers. Each endpoint tries both and uses the first responsive TCP connection. The servers forward requests between them when needed. An interrupted session requires a fresh connection. Relay addresses are hidden in the interface and remain visible in network traffic and binaries.

**For administrators.** The source distribution has no public server configured. Run one instance with a publicly reachable TCP port. To use Docker on Linux, run these commands from the project root.

```sh
docker build -t rd-relay .
docker run -d --name rd-relay --restart unless-stopped --read-only --cap-drop ALL -p 21118:21118/tcp rd-relay
```

To build the Linux nodes with Clang 18, run `CC=clang-18 cmake -S . -B build && cmake --build build`, then `./build/rd-relay`. On Windows run `bin/rd-relay.exe`. Each relay accepts up to 60 sockets including waiting devices and inter-server connections. ID registration is open, so monitor bandwidth usage on public deployments.

**Two servers.** Run each relay with `--peer IPv4:21118` using the other server's public IPv4. Both nodes must see each other's source IPs. For automatic startup on Linux, install the executable at `/usr/local/bin/rd-relay` and the [service unit](../deploy/rd-relay.service) in `/etc/systemd/system/`. Put `RD_PEER_ARGS="--peer 192.0.2.2:21118"` in `/etc/rd-relay.conf`, replacing the example with the partner address. Run `systemctl daemon-reload` and `systemctl enable --now rd-relay`.

Copy `bin/rd-server.ini.example` to `bin/rd-server.ini`, replace the example hostname and port with the external TCP endpoint, and distribute the whole `bin` folder. Users can request access by ID.

```ini
[connection]
relay=one.example.org:21118,two.example.org:21118
```

To embed one or two endpoints at [build time](#build-for-windows), add `"-DRD_DEFAULT_RELAY=one.example.org,two.example.org"`. In **Настройки сети** (Network settings), **Через интернет · автоматически** uses the addresses in `rd-server.ini` or the built-in addresses if the file is absent.

Select **Через свой сервер** to override the defaults. The input is masked and the app never fills the field with saved addresses. Leave it empty to keep an existing override. This protects on-screen privacy. Addresses remain visible in system settings and network connections.

**Только локальная сеть** (LAN only) explicitly enables discovery over UDP `21119` and an automatically selected TCP session port. If the ID server goes offline, the app retries registration without switching to LAN discovery.

## AI agents

On Windows, an agent can inspect the selected display, click a button or type in an active session. Use a local MCP client with stdio support or an agent that can run a program and exchange JSON.

1. In `rd-client.exe`, open **Настройки → ИИ-агенты** (Settings → AI agents). Select a client, copy the configuration and add it to the indicated project file. If other servers are already configured, merge only the `remote_desktop` entry. Keep `rd-client.exe` and `rd-mcp.exe` in the same folder.
2. Restart your agent and allow the project server to start. Connect to the remote computer and ask the owner to enable **Управление** (Control) and **ИИ-агенты** (AI agents).
3. Click **ИИ-агенты** on the session toolbar and confirm access. Ask the agent to check the display dimensions with `session_status`.

When building in `out/desktop`, open the repository root in your agent. The project already contains the following settings. No global changes are needed.

| Agent | Project file |
| --- | --- |
| Claude Code, GitHub Copilot | `.mcp.json` |
| Cursor | `.cursor/mcp.json` |
| Gemini CLI | `.gemini/settings.json` |
| OpenCode | `opencode.json` |
| Codex | `.codex/config.toml` |

For other clients, use the full path to `rd-mcp.exe` without arguments. The settings dialog also offers the VS Code `servers` format. From the extracted folder, use PowerShell to print a configuration, list tools or check the session.

```powershell
.\bin\rd-mcp.exe --config cursor
.\bin\rd-mcp.exe --list-tools
'{"name":"session_status","arguments":{}}' | & .\bin\rd-mcp.exe --call
```

`--call` reads one UTF-8 JSON line and returns JSON. Exit codes are 0 for success, 1 for a refused or unavailable action and 2 for an invalid request.

| Task | Tools |
| --- | --- |
| Check the connection and view the screen | `session_status`, `screenshot` |
| Control the mouse | `move_mouse`, `click`, `double_click`, `right_click`, `scroll`, `drag` |
| Type text or press keys | `type_text`, `press_key`, `shortcut` |
| Open Notepad or Calculator | `open_app` |
| List and select monitors | `list_monitors`, `select_monitor` |
| Inspect or wait for the foreground window | `get_active_window`, `wait_for_window` |
| Find visible controls and labels | `get_ui_tree`, `find_text` |
| Read text with Windows OCR | `read_text` |
| Disconnect the agent locally | `stop_agent` |

The Windows owner can use **Окно ИИ** to limit the agent to one foreground window. Enable agent access again and focus the selected window. This disables full screenshots, display selection, dragging and app launches for the agent. The human viewer can still see the shared desktop. Window reads and monitor switches require owner approval. **Ctrl+Alt+F11** revokes agent access and leaves the human session open. **Ctrl+Alt+F12** ends sharing.

> [!IMPORTANT]
> Selecting an agent sets the configuration format. While access is enabled, any local program able to run this copy of `rd-mcp.exe` as your user can request screenshots without further approval in full desktop mode. The contents of the shared screen may enter the model's context. Mouse actions, keyboard input and app launches each require confirmation on the host. Requests expire after 30 seconds. To revoke access, click **ИИ-агенты** again in the client or clear the checkbox on the host.

## Build for Windows

The clients, nodes and tests use ISO C23 for all project C sources. The Windows build requires CMake 3.21+, GCC 15+, Mbed TLS 3.6 and libjpeg-turbo 3. Use a fresh build directory after switching compilers. CMake may spell the standard flag `-std=c2x`. Configuration checks for `__STDC_VERSION__ >= 202311L` and compiles a C23 example. Install the dependencies in the **MSYS2 MINGW64** terminal.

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

To package an MSI with WiX Toolset 3, run `.\windows\Build-Msi.ps1 -Package out/portable -Wix out/wix -Notices out/THIRD-PARTY-NOTICES.txt` with the third-party license file for the build.

Add `-PerUser` for the per-user installer. To build both installers and the ZIP from `out/desktop`, run `.\windows\Build-WindowsPackages.ps1` in PowerShell 7.2 or newer. It checks the packaged files and the installer artwork. See the [release checklist in Russian](https://github.com/KodKalcor/Remote-Desktop/blob/main/updates/README.md) for Authenticode signing and update publication.
