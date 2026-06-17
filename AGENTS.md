# AGENTS.md

Welcome! This repository contains **winrec**, a lightweight Windows background audio recorder written in C that records input from multiple devices (microphones and loopback system audio) simultaneously.

## Project Overview
- **Language:** C (C11 with atomics)
- **APIs Used:** WASAPI, Media Foundation (Sink Writer, Resampler MFT), Win32 API (System Tray UI, notifications).
- **Output Formats:** AAC or FLAC files stored in `mixed/`, `multitrack/`, or `separate/` subdirectories.

## Setup & Development Commands
- **Build the application:**
  Must be run from a Visual Studio Developer Command Prompt (or with `vcvars64.bat` loaded).
  ```cmd
  build.cmd
  ```
  This compiles resources (`winrec.rc`) and builds `winrec.exe`.

- **Run the application:**
  ```cmd
  winrec.exe
  ```

- **Mix multitrack recordings:**
  A helper batch script exists to mix recorded tracks using local `ffmpeg`:
  ```cmd
  scripts\mix_multitrack.bat
  ```

- **Release a new version:**
  Automatically increments the patch version in C headers/resources, commits, creates a git tag, and pushes to GitHub (which triggers the `.github/workflows/release.yml` GitHub Actions pipeline to build and publish the `.exe`):
  ```cmd
  do_release.bat
  ```

## File Architecture
- [winrec.h](file:///D:/projects/tools/winrec/winrec.h): Shared global macros, headers, and function declarations.
- [winrec_config.h](file:///D:/projects/tools/winrec/winrec_config.h): Configurations (`WrecConfig`) and recording modes (`WrecRecordMode`).
- [winrec_audio_capture.h](file:///D:/projects/tools/winrec/winrec_audio_capture.h): Low-level WASAPI audio capturing logic (WASAPI clients, audio capture threads, double-buffered ring buffers).
- [winrec_encoder.h](file:///D:/projects/tools/winrec/winrec_encoder.h): Media Foundation encoder utilizing IMFSinkWriter and Resampler MFTs to write streams and custom-mix them in mixed modes.
- [winrec_tray.h](file:///D:/projects/tools/winrec/winrec_tray.h): System tray window, WndProc message handling, menus, and dynamic device discovery/notification timer callbacks.
- [winrec.c](file:///D:/projects/tools/winrec/winrec.c): Entry point, application lifecycle, initialization, start/stop flow, and hotplugging logic.
- `scripts/`: Contains helper scripts like `do_release.ps1` and `mix_multitrack.bat`.

## Coding Standards & Rules
1. **Plain C (C11):** Keep the codebase simple and compliant with standard C. Avoid unnecessary C++-isms.
2. **Resource Management:** Since this is a lightweight long-running system utility, always verify COM reference counting and memory allocation. Avoid leaks at all costs.
3. **No Thread Blocking on GUI Thread:** Ensure all heavy operations (e.g. file writes, encoding, and WASAPI polling) happen on background worker threads.
4. **Resampling:** Always resample input formats to the configured target format (e.g. 48kHz, 16-bit PCM, 2 channels) before mixing or writing.
5. **Mixed Split Mode (`WREC_MODE_MIXED_SPLIT`):**
   - Microphones (non-loopback) are downmixed to mono and mixed into the **Left** channel.
   - Loopback system audio devices are downmixed to mono and mixed into the **Right** channel.
6. **DO NOT Manually Increment Versions:** The application version (`WREC_VERSION` in `winrec.h` and resource file versions in `winrec.rc`) is handled entirely by the automated release script. Never bump the version manually unless explicitly requested by the user.
