# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.4.0] - 2026-12-30

- Combine Windows session tabs, settings and window controls in one title bar. Keep edge resizing, dragging, the system menu, double-click to maximize and a separate disconnect action.
- Center the remote desktop within the usable screen on Android and iOS. Account for the camera cutout, status bar, navigation and gesture area in either orientation, including at 6× zoom.
- Map touch and mouse input to the visible area. Release a drag when it leaves that area and skip stale frames during rotation.
- Test Windows caption controls on an isolated desktop and check the rendered mobile margins and input boundaries with a simulated session.

## [1.3.1] - 2026-12-29

- Show the Remote Desktop logo in both Windows installers, including the files-in-use dialogs. Shorten the Russian instructions so the full text fits.
- Add an optional Authenticode release step for the five Windows executables and both MSI packages. Verify the publisher, certificate, timestamp, archive contents and installer artwork before publication. Version 1.3.1 ships without Authenticode.
- Fix C23 compiler warnings in the Windows tests and optional legacy SDK. Detect truncated replies and size the parser's escape buffer for its maximum input.

## [1.3.0] - 2026-12-29

- Build project C sources for Windows, Linux, macOS, Android, iOS, the relay and STUN with ISO C23. Check language features and the standard version at configuration time.
- Check buffer arithmetic when capturing, encoding and sending frames. Copy raw pixels directly into the outgoing packet and handle padded rows.
- Verify RD2 headers and monitor lists against fixed byte sequences. The protocol, saved settings and update signing keys stay compatible with 1.2.0.
- Exercise checked arithmetic, raw frames, GCC and Clang builds and the standalone relay container in tests.

## [1.2.0] - 2026-12-29

- Organize Windows preferences into a separate tab with 14 sections, a scrollable content area, keyboard navigation and a persistent action bar.
- Add an eight-section sidebar to Linux and macOS. Keep phones on their compact layout.
- Set session volume, initial zoom and fullscreen mode, thumbnail visibility, clipboard sharing, PDF print requests and the recording folder on Windows.
- Choose when to accept ID requests without changing the saved password, second factor or device restrictions. Send a Wake-on-LAN packet by MAC address on the local network.
- Add VARNETH INTERACTIVE publisher and website metadata to desktop binaries, installers and platform packages. Keep existing application identities and update verification keys.
- Test preference persistence, cancel, navigation and installer metadata, including upgrades from 1.1.0.

## [1.1.0] - 2026-12-29

- Send an owner request as soon as the viewer connects by ID. Viewers can enter a password while waiting on Windows, Linux, macOS, Android and iOS.
- Start an authenticated session after either password with all supported human permissions by default. Keep saved owner choices, device limits, two-factor checks and separate consent for AI tools.
- Accept personal passwords from eight non-space characters and recognize one-time codes with or without separators. Keep the two credentials independent.
- Keep requests open during password entry and discard typed text on approval or rejection. Require a new TLS handshake for the password and a fresh approval for an ID-only session.
- Test the phone transport against a Windows host using synthetic frames and two local relays.

## [1.0.0] - 2026-12-28

- Stop pending Windows updates when the update mode changes, clean up interrupted downloads and explain the selected mode in settings.
- Show the installed version once in the app on Android, Linux and macOS. A Windows client running in the tray can report the update without interrupting background reception.
- Verify staged desktop packages again before installing. Retry temporary network failures and show the result of a manual check on mobile.
- Correct screen updates along monitor edges, after size changes and when many regions change at once. Stop capturing a disconnected display.
- Improve small icons, punctuation and Android system bar contrast. Keep iPhone controls and remote gestures inside the visible area in both orientations.
- Add upgrade checks for both Windows installers, Windows ZIP, Linux and macOS. Cover mobile launch and older Windows peers.
- Verify public downloads and package signatures before updating the signed channel. Include the release checklist and the verification command in the repository.

## [0.9.0] - 2026-12-28

- Add a connection test for each relay and an optional local event history on all clients. Show session and permission changes in Windows.
- Add a block option for device keys, retry cooldown after five failed handshakes or second factors, and notices for background sessions.
- Expand the Windows MCP and JSON interfaces to 20 tools. Support monitor selection, foreground-window inspection, visible labels, OCR, timeouts and stopping the agent. Require owner approval and recheck the selected window before delivering results.
- Allow owners to limit agents to one active window and revoke access with Ctrl+Alt+F11. A monitor change or closed target revokes access.
- Publish a separate signed catalog for release packages, server tools and the five individual Windows executables.

## [0.8.0] - 2026-12-28

- Add personal HTTPS WebDAV sync with conditional writes and conflict retries across the five clients.
- Add groups, favorite and history merge, clear markers, native credential vaults and local-only mode.
- Add optional Windows viewer keys, per-device permission ceilings and trusted-only admission.
- Exercise real HTTPS WebDAV on Linux, phone UI, Windows channel-bound identities, credentials and multi-process address books.

## [0.7.0] - 2026-12-28

- Added Windows session tabs, live connection indicators, opt-in protected thumbnails and shared address book updates.
- Added drag and drop, ZIP folder transfer and verified resume for interrupted transfers between Windows clients.
- Added throughput readings, light and dark palettes on portable devices, and Android capture resizing without restarting screen sharing.

## [0.6.0] - 2026-12-28

- Signed updates with automatic, approval and manual modes. Added a per-user Windows installer.
- Adaptive frame pacing up to 60 FPS and Windows Media Foundation H.264 and HEVC with JPEG fallback.
- Mutual opt-in for direct Windows video with encrypted ICE transport and reliable relay fallback.
- New requests after an interrupted session require fresh approval. Added an optional standalone Linux STUN responder.
- Android now uses a persistent release signing key. iOS checks for releases and links to the download page.

## [0.5.0] - 2026-12-28

### Added

- Android and iOS viewers have a movable two-ring menu, touchpad and direct input, two-finger scrolling and zoom, a monitor picker and a function key panel.
- Windows hosts can send cursor positions and accept Unicode text from a mobile viewer with control permission.
- Mobile viewers support chat, file and text exchange, Windows audio, screenshots and silent AVI recording.
- Windows has a split file view for local files and incoming offers, a shortcut menu, a permissions summary and settings with a sidebar.

### Changed

- The mobile wheel uses one antialiased surface with opaque joins. Tests check the sector boundaries at nine radii.
- Windows renders at per-monitor DPI and keeps adjacent controls aligned at fractional scales. A rendering test covers 100%, 125%, 150% and 200%.
- Windows uses filtered downscaling and full color resolution at JPEG quality 80 or above.

## [0.4.0] - 2026-12-27

### Added

- Direct ID requests with an eight-digit code to compare before screen sharing. Windows peers can switch to password login while waiting.
- A personal password alongside the rotating one. Windows owners can grant view or control after password verification, limit ID requests to an open window, set an idle timeout and lock the PC after control ends.
- A Windows x64 MSI with shortcuts, an optional background service and a tray menu. Background reception pauses on lock.
- A Russian mobile interface with a large local ID, sharing, recent sessions, favorites, a list or grid, device names, individual quality settings and an interactive guide.
- Android gesture control in multiple owner-selected apps with taps, drags, long presses, scrolling and Back.
- Windows settings for automatic incoming and outgoing recordings, quick access to recordings and downloads, per-device quality, cursor visibility and a compact list.
- Application icons for Windows, Linux, macOS, Android and iOS.

### Changed

- Password-only access is opt-in. It honors two-factor authentication and never grants file, sound or agent permissions automatically.
- The mobile owner still confirms screen sharing. The iOS ReplayKit broadcast extension supports ID requests and one-time passwords.

## [0.3.1] - 2026-12-27

### Added

- Windows settings now generate project configurations for Claude Code, GitHub Copilot, Cursor, Gemini CLI, OpenCode, Codex and other local MCP clients.
- Agents that can launch a local process can list the 12 session tools and invoke them with JSON over standard input.
- Windows tests cover protocol negotiation, configuration paths and access checks for both interfaces.

### Changed

- The Windows agent server is now `rd-mcp.exe`. Update existing project configurations and keep it beside `rd-client.exe`.
- Both sides of the session now show the **ИИ-агенты** permission. The owner still approves each input action and application launch.

## [0.3.0] - 2026-12-27

### Added
- Experimental SDL clients for Linux, macOS, Android and iOS, built by GitHub Actions.
- Optional Windows authenticator enrollment, six-digit challenges and replay prevention for incoming sessions.
- PDF print jobs and opt-in administration tools for the Windows printer queue, failed logons, firewall and Defender.

### Changed
- The Windows home screen has a connection bar, a centered ID and recent device cards. Incoming sessions show permissions alongside chat and file transfers.
- Viewers select the remote monitor by number and resolution during an approved session. The host starts on its primary monitor.
- Endpoints try both relays in parallel. Windows uses socket notifications and a bounded queue of unacknowledged frames.

## [0.2.2] - 2026-12-27

### Changed
- Network settings show connection modes without displaying saved relay addresses. Custom server entry is masked.

## [0.2.1] - 2026-12-27

### Added
- Native Linux relay and Docker build using the same C source as the Windows relay.
- Relay pairing via `--peer`, a systemd unit and automatic fallback for new connections.
- Shared ID server settings in the portable package or embedded in both Windows apps.

### Changed
- Internet connections are the default. LAN discovery requires explicit selection.
- Clients try multiple DNS results. Waiting hosts re-register when relay heartbeats stop.

## [0.2.0] - 2026-12-27

### Added
- Persistent nine-digit device IDs, temporary passwords, LAN discovery and ID registration on a self-hosted relay.
- Integrated Windows home page, searchable address book, favorites, dark theme and display presets.
- File-only sessions, in-session chat, native zoom, snapshots, local AVI recording and monitor switching.
- Isolated Windows integration tests with separate device profiles and a synthetic video source.

### Changed
- The connection form asks for an ID and then a password. Both endpoints and the relay should use this version.
- The address book keeps only the ID and local metadata for new entries. Older IP-based entries are hidden.

## [0.1.0] - 2026-12-27

### Added
- Attended Windows sessions with one-time invitations, TLS, monitor selection and an optional relay.
- Screen sharing, keyboard and mouse control, text chat, clipboard transfers, file transfers and playback audio.
- A project-local Codex MCP server with 12 tools, host approval for actions and session revocation.
- Portable builds and automated tests for direct and relayed sessions.

### Changed
- Both endpoints now use wire protocol v2. Upgrade the host and client together.
- The host requires interactive approval. Service installation and startup commands are disabled. The stop and uninstall commands remain available.

## [0.0.2] - 2026-12-26

### Features
- Added AI SDK with 20+ built-in tools for remote desktop control
- Natural language parser with local heuristics and LLM integration hook
- Decision cache for user confirmations
- Risk assessment for tool calls
- Prompt templates for GPT, Claude, and Llama
- Screen analysis: window enumeration, process listing, UI tree, OCR stub
- DXGI Desktop Duplication for high-performance screen capture
- GDI fallback for screen capture
- x264 encoding with configurable presets, profiles, and rate control
- FFmpeg decoding for H.264/H.265/VP8/VP9/AV1
- mbedTLS-based TLS transport with self-signed certificate generation
- Windows service installation and management
- Input injection: mouse, keyboard, text, touch, gestures
- UI framework with connection management, toolbar, status bar
- Protocol with message framing and versioning
- Authentication framework (SRP, password, token)
- Message router with default handlers

### Bug Fixes
- Fixed move_mouse coordinate parsing in rd_ai.c (sscanf → proper JSON key lookup)
- Fixed memory leaks in rd_ai_tools.c (tool result cleanup)
- Fixed double-free in rd_router connection management
- Fixed TLS handshake state tracking in rd_transport.c
- Fixed dirty region detection off-by-one in rd_screen.c
- Fixed encoder stats calculation in rd_encode.c
- Fixed input event batch processing in rd_input.c
- **Restored clean MinGW build** - aligned the transport, router, UI, encode, input, screen, service and AI modules with their public headers (mbedTLS 3.x APIs, Win32/DXGI declarations, missing wrappers and feature guards)
- **Fixed AI JSON parsing in rd_ai.c** - replaced the strstr-based parser with a recursive-descent JSON parser supporting nested objects and arrays, covering all 20+ tool types from rd_ai_tools.h
- **Implemented the high-level transport API** - added `rd_transport_create/destroy/start/stop/get_connection/get_peer_addr` on top of the server/client transport and router, with peer address tracking
- **Fixed the `rd-host` stdin preview mode** - JSON command lines piped to `rd-host.exe` once again print the documented `PREVIEW:` output
- **Fixed callback and configuration mismatches in host/client entry points** - aligned handlers with router callback signatures and actual screen/input config fields
- **Completed end-to-end password authentication** - server now issues a PBKDF2-derived salt/iteration challenge, the client derives the key from the plaintext password, and both sides verify an HMAC challenge-response over per-connection auth state; router tracks connections for broadcast and cleanup
- **Fixed transport reliability** - idle non-blocking reads no longer disconnect active peers, partial TLS/plain writes are retried until fully sent, and `rd_connection_poll` now honors its timeout on both handshake and connected states
- **Pumped transport from the UI loop** - a 20 ms Win32 timer invokes `on_tick` so authentication and incoming messages progress while the UI window is open
- **Fixed GDI multi-monitor capture** - `BitBlt` now reads from the selected monitor's virtual-screen origin instead of `(0, 0)`, and capture thread creation failures are reported
- **Hardened AI command parsing** - explicit `action`/`tool`/`name` fields take precedence over keywords in the argument payload, and nested tool-call argument objects are resolved
- **Added CTest suite** (`tests/test_core.c`) covering the documented preview outputs, nested tool-call parsing, password hashing, and the full challenge-response handshake
- **Persisted UI connections and settings** - connection list is saved to/loaded from `%APPDATA%\RemoteDesktop\connections.dat`, and `rd_ui_save_settings` / `rd_ui_load_settings` now read and write the UI configuration and apply theme/layout changes
- **Implemented routed AI command handling** - the default `RD_MSG_AI_COMMAND` handler parses JSON commands and replies with an `RD_MSG_AI_RESPONSE` preview or a structured error instead of ignoring them
- **Hardened host input/AI request handling** - input payloads are validated for exact event size and valid type before injection, and AI responses are assembled in a dynamically grown buffer instead of risking truncation/overflow on large tool results
- **Eliminated compiler warnings** - replaced deprecated `mbedtls_x509write_crt_set_serial` with raw serial bytes, fixed include order for winsock2, guarded MSVC `#pragma comment` with `_MSC_VER`, and cleaned unused variables

### Performance Improvements
- Optimized screen capture with dirty region detection
- Added frame buffer reuse in DXGI capture path
- Reduced allocations in natural language parser
- Improved x264 configuration for zero-latency streaming

## [0.0.1] - 2025-01-19

### Features
- Initial C remote desktop scaffold
- Project structure with CMake, source, include, docs, resources
- Basic host and client entry points
- Core protocol definitions
- AI command parsing (JSON-based)
- README with build instructions and AI command examples

---

## Navigation

- [0.0.2](#002---2026-12-26)
- [0.0.1](#001---2025-01-19)
