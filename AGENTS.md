# AGENTS.md

This file provides critical context and rules for any AI agent working on the **winrec** repository. Always read and adhere to these guidelines before making changes.

## 1. Project Identity
**winrec** is a lightweight, background audio recorder for Windows. It simultaneously records from all active microphones and the default system audio (loopback), encoding the output to high-quality AAC or FLAC files using native Windows Media Foundation codecs.

## 2. Core Constraints & Coding Standards
- **Plain C (C11):** The project is strictly written in C. Avoid C++ paradigms, classes, or unnecessary abstractions. Use atomics where thread synchronization is required.
- **Zero Resource Leaks:** As a long-running system tray utility, memory and handle management is critical. Always check HRESULTs and ensure COM interfaces (`Release()`), memory (`free()`, `CoTaskMemFree()`), and handles (`CloseHandle()`) are properly freed.
- **Non-blocking GUI Thread:** Heavy operations (I/O, file writing, COM encoding, audio polling) MUST run on background threads. The GUI thread (System Tray WndProc) must remain highly responsive.
- **Audio Resampling:** Always resample input formats from whatever the WASAPI endpoint provides to the user's configured target format (e.g., 48kHz, 16-bit PCM, stereo) before mixing or sending to the Media Foundation Sink Writer.

## 3. Project Structure
The repository is kept intentionally flat for simplicity:
- `winrec.c` — The main application entry point, lifecycle, and hot-plug logic.
- `winrec.h` — Common macros, global types, and inline helpers.
- `winrec_config.h` — Configuration structs (`WrecConfig`) and definitions for recording modes.
- `winrec_audio_capture.h` — WASAPI integration. Handles audio capture threads, device clients, and double-buffered ring buffers.
- `winrec_encoder.h` — Media Foundation integration. Uses `IMFSinkWriter` and Resampler MFTs to encode and mix streams into `.m4a` or `.flac` files.
- `winrec_tray.h` — System tray integration, context menus, and event timers.
- `winrec_device_enum.h` — Audio endpoint discovery and enumeration.
- `winrec.rc` / `winrec.res` — Windows resource files (version info, icons).
- `scripts/` — Helper scripts (e.g., `do_release.ps1`, `mix_multitrack.bat`).

## 4. Development Workflow
- **Building:** Run `build.cmd` in a Visual Studio Developer Command Prompt. It builds `winrec.exe`.
- **Testing:** Run `winrec.exe`. Use the system tray icon to interact with it.
- **Releasing (CRITICAL):** Do **NOT** manually edit `winrec.h` or `winrec.rc` to bump versions. Version increments, git tags, and GitHub Actions releases are fully automated. When instructed to release a new version, simply run `do_release.bat`.

## 5. Architectural Quirks to Remember
- **Mixed Split Mode (`WREC_MODE_MIXED_SPLIT`):** Microphones are downmixed to mono and written to the **Left** channel. System loopback audio is downmixed to mono and written to the **Right** channel.
- **Waitable Objects:** We prefer event-driven WASAPI (using `SetEventHandle`) over sleep-polling for lower latency and CPU usage.
