#pragma once

#include "winrec.h"

typedef enum
{
    WREC_AUDIO_AAC,
    WREC_AUDIO_FLAC,
}
WrecAudioCodec;

typedef enum
{
    WREC_MODE_SEPARATE,
    WREC_MODE_MULTITRACK,
    WREC_MODE_MIXED,
    WREC_MODE_MIXED_SPLIT
}
WrecRecordMode;

typedef struct
{
    WrecAudioCodec AudioCodec;
    DWORD AudioBitrate;
    DWORD AudioSamplerate;
    DWORD AudioChannels;
    DWORD MaxRecordSeconds;
    DWORD MaxFileSizeMB;
    bool FragmentedOutput;
    WrecRecordMode RecordMode;
    bool AutoStartRecord;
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
    Config->RecordMode = WREC_MODE_MIXED;
    Config->AutoStartRecord = false;
}

extern WrecConfig g_Config;
