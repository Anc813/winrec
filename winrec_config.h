#pragma once

#include "winrec.h"

typedef enum
{
    WREC_AUDIO_AAC,
    WREC_AUDIO_FLAC,
}
WrecAudioCodec;

typedef struct
{
    WrecAudioCodec AudioCodec;
    DWORD AudioBitrate;
    DWORD AudioSamplerate;
    DWORD AudioChannels;
    DWORD MaxRecordSeconds;
    DWORD MaxFileSizeMB;
    bool FragmentedOutput;
}
WrecConfig;

static void WrecConfig_Default(WrecConfig* Config)
{
    Config->AudioCodec = WREC_AUDIO_AAC;
    Config->AudioBitrate = 192;
    Config->AudioSamplerate = 48000;
    Config->AudioChannels = 2;
    Config->MaxRecordSeconds = 0;
    Config->MaxFileSizeMB = 0;
    Config->FragmentedOutput = true;
}
