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
    bool RecordDefaultOnly;
    DWORD VideoFps;
    DWORD VideoQuality;
    DWORD VideoHeightLimit;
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
    Config->RecordDefaultOnly = false;
    Config->VideoFps = 60;
    Config->VideoQuality = 90;
    Config->VideoHeightLimit = 0;
}

extern WrecConfig g_Config;

static void WrecConfig_Save(const WrecConfig* Config)
{
    HKEY Key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\winrec", 0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        DWORD CodecVal = (DWORD)Config->AudioCodec;
        DWORD ModeVal = (DWORD)Config->RecordMode;
        DWORD FragVal = Config->FragmentedOutput ? 1 : 0;
        DWORD AutoVal = Config->AutoStartRecord ? 1 : 0;
        DWORD DefaultOnlyVal = Config->RecordDefaultOnly ? 1 : 0;

        RegSetValueExW(Key, L"AudioCodec", 0, REG_DWORD, (const BYTE*)&CodecVal, sizeof(CodecVal));
        RegSetValueExW(Key, L"AudioBitrate", 0, REG_DWORD, (const BYTE*)&Config->AudioBitrate, sizeof(Config->AudioBitrate));
        RegSetValueExW(Key, L"AudioSamplerate", 0, REG_DWORD, (const BYTE*)&Config->AudioSamplerate, sizeof(Config->AudioSamplerate));
        RegSetValueExW(Key, L"AudioChannels", 0, REG_DWORD, (const BYTE*)&Config->AudioChannels, sizeof(Config->AudioChannels));
        RegSetValueExW(Key, L"MaxRecordSeconds", 0, REG_DWORD, (const BYTE*)&Config->MaxRecordSeconds, sizeof(Config->MaxRecordSeconds));
        RegSetValueExW(Key, L"MaxFileSizeMB", 0, REG_DWORD, (const BYTE*)&Config->MaxFileSizeMB, sizeof(Config->MaxFileSizeMB));
        RegSetValueExW(Key, L"FragmentedOutput", 0, REG_DWORD, (const BYTE*)&FragVal, sizeof(FragVal));
        RegSetValueExW(Key, L"RecordMode", 0, REG_DWORD, (const BYTE*)&ModeVal, sizeof(ModeVal));
        RegSetValueExW(Key, L"AutoStartRecord", 0, REG_DWORD, (const BYTE*)&AutoVal, sizeof(AutoVal));
        RegSetValueExW(Key, L"RecordDefaultOnly", 0, REG_DWORD, (const BYTE*)&DefaultOnlyVal, sizeof(DefaultOnlyVal));
        RegSetValueExW(Key, L"VideoFps", 0, REG_DWORD, (const BYTE*)&Config->VideoFps, sizeof(Config->VideoFps));
        RegSetValueExW(Key, L"VideoQuality", 0, REG_DWORD, (const BYTE*)&Config->VideoQuality, sizeof(Config->VideoQuality));
        RegSetValueExW(Key, L"VideoHeightLimit", 0, REG_DWORD, (const BYTE*)&Config->VideoHeightLimit, sizeof(Config->VideoHeightLimit));

        RegCloseKey(Key);
    }
}

static void WrecConfig_Load(WrecConfig* Config)
{
    WrecConfig_Default(Config);

    HKEY Key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\winrec", 0, KEY_READ, &Key) == ERROR_SUCCESS)
    {
        DWORD CodecVal;
        DWORD Size = sizeof(CodecVal);
        if (RegQueryValueExW(Key, L"AudioCodec", NULL, NULL, (BYTE*)&CodecVal, &Size) == ERROR_SUCCESS)
        {
            Config->AudioCodec = (WrecAudioCodec)CodecVal;
        }

        Size = sizeof(Config->AudioBitrate);
        RegQueryValueExW(Key, L"AudioBitrate", NULL, NULL, (BYTE*)&Config->AudioBitrate, &Size);

        Size = sizeof(Config->AudioSamplerate);
        RegQueryValueExW(Key, L"AudioSamplerate", NULL, NULL, (BYTE*)&Config->AudioSamplerate, &Size);

        Size = sizeof(Config->AudioChannels);
        RegQueryValueExW(Key, L"AudioChannels", NULL, NULL, (BYTE*)&Config->AudioChannels, &Size);

        Size = sizeof(Config->MaxRecordSeconds);
        RegQueryValueExW(Key, L"MaxRecordSeconds", NULL, NULL, (BYTE*)&Config->MaxRecordSeconds, &Size);

        Size = sizeof(Config->MaxFileSizeMB);
        RegQueryValueExW(Key, L"MaxFileSizeMB", NULL, NULL, (BYTE*)&Config->MaxFileSizeMB, &Size);

        DWORD FragVal;
        Size = sizeof(FragVal);
        if (RegQueryValueExW(Key, L"FragmentedOutput", NULL, NULL, (BYTE*)&FragVal, &Size) == ERROR_SUCCESS)
        {
            Config->FragmentedOutput = (FragVal != 0);
        }

        DWORD ModeVal;
        Size = sizeof(ModeVal);
        if (RegQueryValueExW(Key, L"RecordMode", NULL, NULL, (BYTE*)&ModeVal, &Size) == ERROR_SUCCESS)
        {
            Config->RecordMode = (WrecRecordMode)ModeVal;
        }

        DWORD AutoVal;
        Size = sizeof(AutoVal);
        if (RegQueryValueExW(Key, L"AutoStartRecord", NULL, NULL, (BYTE*)&AutoVal, &Size) == ERROR_SUCCESS)
        {
            Config->AutoStartRecord = (AutoVal != 0);
        }

        DWORD DefaultOnlyVal;
        Size = sizeof(DefaultOnlyVal);
        if (RegQueryValueExW(Key, L"RecordDefaultOnly", NULL, NULL, (BYTE*)&DefaultOnlyVal, &Size) == ERROR_SUCCESS)
        {
            Config->RecordDefaultOnly = (DefaultOnlyVal != 0);
        }

        Size = sizeof(Config->VideoFps);
        RegQueryValueExW(Key, L"VideoFps", NULL, NULL, (BYTE*)&Config->VideoFps, &Size);

        Size = sizeof(Config->VideoQuality);
        RegQueryValueExW(Key, L"VideoQuality", NULL, NULL, (BYTE*)&Config->VideoQuality, &Size);

        Size = sizeof(Config->VideoHeightLimit);
        RegQueryValueExW(Key, L"VideoHeightLimit", NULL, NULL, (BYTE*)&Config->VideoHeightLimit, &Size);

        RegCloseKey(Key);
    }
}
