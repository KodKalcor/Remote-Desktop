# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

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

### Performance Improvements
- Optimized screen capture with dirty region detection
- Added frame buffer reuse in DXGI capture path
- Reduced allocations in natural language parser
- Improved x264 configuration for zero-latency streaming

## [0.1.0] - 2025-01-19

### Features
- Initial C remote desktop scaffold
- Project structure with CMake, source, include, docs, resources
- Basic host and client entry points
- Core protocol definitions
- AI command parsing (JSON-based)
- README with build instructions and AI command examples

---

## Navigation

- [Unreleased](#unreleased)
- [0.1.0](#010---2025-01-19)