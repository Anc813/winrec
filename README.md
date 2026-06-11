# winrec

Audio recorder for Windows. Records system audio and microphone simultaneously.

## Features

- Records system audio (loopback) from default playback device
- Records from all active microphones
- Encodes to AAC using Windows Media Foundation (system codecs)
- One MP4/M4A file per device

## Requirements

- Windows 10 version 1903 or later
- Visual Studio 2019 or later (for building)

## Building

1. Open Visual Studio Developer Command Prompt
2. Run `build.cmd`

Or open `winrec.sln` in Visual Studio and build.

## Usage

Run `winrec.exe`. It will:

1. Enumerate all audio devices
2. Start recording from all active devices
3. Create files named `winrec_YYYYMMDD_HHMMSS_N.m4a`
4. Press Ctrl+C to stop recording

## Architecture

- `winrec.h` - Common types and macros
- `winrec_config.h` - Configuration
- `winrec_audio_capture.h` - WASAPI audio capture (loopback + microphone)
- `winrec_encoder.h` - Media Foundation AAC encoder
- `winrec_device_enum.h` - Audio device enumeration
- `winrec.c` - Main entry point

## Based on

This project uses techniques from [wcap](https://github.com/mmozeiko/wcap) by Martins Mozeiko.
