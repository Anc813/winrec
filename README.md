# winrec

**winrec** is a lightweight, low-resource audio recorder for Windows that runs quietly in your system tray. It records audio from all your active microphones and system sound (loopback) simultaneously. 

## Features

- **System Tray Integration**: Unobtrusive interface that stays out of your way.
- **Multiple Recording Modes**:
  - *Mixed Stereo*: Everything downmixed to a single stereo track.
  - *Mixed Split*: Microphones on the Left channel, System audio on the Right channel.
  - *Multitrack*: Everything saved into a single MP4 container with multiple discrete audio tracks.
  - *Separate Files*: Saves each audio device as its own separate file.
- **High Quality**: Encodes directly to AAC or FLAC using native Windows Media Foundation (system codecs).
- **Auto-Start**: Can be configured to start with Windows and begin recording immediately.
- **Hot-Plug Support**: Automatically detects when microphones are plugged in or removed during a recording.

## Requirements

- Windows 10 version 1903 or later
- Visual Studio 2019 or later (for building from source)

## Usage

Simply run `winrec.exe`. The application will appear in your system tray (as a green circle when idle). 

- **Left-click** the tray icon to quickly start or stop recording.
- **Right-click** to open the context menu, where you can:
  - Change the recording mode.
  - Open the folder containing your last recording.
  - Configure the application to start with Windows.
  - Exit the application.

Recordings are automatically organized into folders (`mixed/`, `multitrack/`, `separate/`) inside the application directory.

## Building

To build the executable from source:
1. Open the Visual Studio Developer Command Prompt.
2. Run the `build.cmd` script in the root directory.

The build process will generate a lightweight `winrec.exe` file.

## Architecture

- `winrec.c` - Main entry point and application lifecycle.
- `winrec_tray.h` - System tray window and message handling.
- `winrec_audio_capture.h` - Low-level WASAPI audio capturing logic (loopback + microphones).
- `winrec_encoder.h` - Media Foundation encoder utilizing IMFSinkWriter and Resampler MFTs.
- `winrec_device_enum.h` - Audio device discovery.
- `winrec_config.h` - Application configuration and modes.

## Acknowledgements

This project was inspired by and uses techniques from [wcap](https://github.com/mmozeiko/wcap) by Martins Mozeiko.

This project was developed with the assistance of LLM agents (Antigravity).

## License

This project is licensed under the MIT License. See the [LICENSE](LICENSE) file for details.
