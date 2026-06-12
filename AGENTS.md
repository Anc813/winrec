# AGENTS.md

Welcome! This repository contains **winrec**, a lightweight Windows background audio recorder written in C that records input from multiple devices (microphones and loopback system audio) simultaneously.

## Project Overview
- **Language:** C (C11 with atomics)
- **APIs Used:** WASAPI, Media Foundation (Sink Writer, Resampler MFT), Win32 API (System Tray UI, notifications).
- **Output Formats:** AAC or FLAC files stored in `mixed/` or `multitrack/` subdirectories.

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
  mix_multitrack.bat
  ```

## File Architecture
- [winrec.h](file:///D:/projects/tools/winrec/winrec.h): Shared global macros, headers, and function declarations.
- [winrec_config.h](file:///D:/projects/tools/winrec/winrec_config.h): Configurations (`WrecConfig`) and recording modes (`WrecRecordMode`).
- [winrec_audio_capture.h](file:///D:/projects/tools/winrec/winrec_audio_capture.h): Low-level WASAPI audio capturing logic (WASAPI clients, audio capture threads, double-buffered ring buffers).
- [winrec_encoder.h](file:///D:/projects/tools/winrec/winrec_encoder.h): Media Foundation encoder utilizing IMFSinkWriter and Resampler MFTs to write streams and custom-mix them in mixed modes.
- [winrec_tray.h](file:///D:/projects/tools/winrec/winrec_tray.h): System tray window, WndProc message handling, menus, and dynamic device discovery/notification timer callbacks.
- [winrec.c](file:///D:/projects/tools/winrec/winrec.c): Entry point, application lifecycle, initialization, start/stop flow, and hotplugging logic.

## Coding Standards & Rules
1. **Plain C (C11):** Keep the codebase simple and compliant with standard C. Avoid unnecessary C++-isms.
2. **Resource Management:** Since this is a lightweight long-running system utility, always verify COM reference counting and memory allocation. Avoid leaks at all costs.
3. **No Thread Blocking on GUI Thread:** Ensure all heavy operations (e.g. file writes, encoding, and WASAPI polling) happen on background worker threads.
4. **Resampling:** Always resample input formats to the configured target format (e.g. 48kHz, 16-bit PCM, 2 channels) before mixing or writing.
5. **Mixed Split Mode (`WREC_MODE_MIXED_SPLIT`):**
   - Microphones (non-loopback) are downmixed to mono and mixed into the **Left** channel.
   - Loopback system audio devices are downmixed to mono and mixed into the **Right** channel.
6. **Version Increment:** Every code change/fix/improvement must increment the application version `WREC_VERSION` in [winrec.h](file:///D:/projects/tools/winrec/winrec.h), and also update the version resources (`FILEVERSION`, `PRODUCTVERSION`, `FileVersion`, `ProductVersion`) in [winrec.rc](file:///D:/projects/tools/winrec/winrec.rc).
