#include "winrec.h"
#include "winrec_config.h"
#include "winrec_audio_capture.h"
#include "winrec_encoder.h"
#include "winrec_device_enum.h"

#include <stdio.h>
#include <time.h>

#define MAX_CAPTURES 16

typedef struct
{
    WrecAudioCapture Capture;
    WrecEncoder Encoder;
    int DeviceIndex;
    bool Recording;
}
WrecCaptureSlot;

static WrecConfig g_Config;
static WrecDeviceList g_DeviceList;
static WrecCaptureSlot g_Captures[MAX_CAPTURES];
static int g_CaptureCount = 0;
static bool g_Running = false;
static bool g_Recording = false;

static void GenerateFileName(LPWSTR Buffer, size_t MaxLen, int Index)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    _snwprintf_s(Buffer, MaxLen, _TRUNCATE, L"winrec_%04d%02d%02d_%02d%02d%02d_%d.m4a",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, Index);
}

static bool StartRecording(void)
{
    if (g_Recording) return true;

    WrecDeviceList_Refresh(&g_DeviceList);

    g_CaptureCount = 0;

    for (DWORD i = 0; i < g_DeviceList.Count && g_CaptureCount < MAX_CAPTURES; i++)
    {
        WrecDeviceInfo* Info = &g_DeviceList.Devices[i];

        WrecCaptureSlot* Slot = &g_Captures[g_CaptureCount];
        ZeroMemory(Slot, sizeof(*Slot));
        Slot->DeviceIndex = i;

        bool ok = false;
        if (Info->DataFlow == eRender)
        {
            ok = WrecAudioCapture_StartLoopback(&Slot->Capture);
        }
        else
        {
            IMMDevice* Device;
            if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(g_DeviceList.Enumerator, Info->Id, &Device)))
            {
                ok = WrecAudioCapture_StartDevice(&Slot->Capture, Device);
                IMMDevice_Release(Device);
            }
        }

        if (!ok)
        {
            OutputDebugStringW(L"WREC: Failed to start capture for device\n");
            continue;
        }

        WrecEncoder_Init(&Slot->Encoder);

        wchar_t FileName[256];
        GenerateFileName(FileName, ARRAYSIZE(FileName), g_CaptureCount);

        WrecEncoderConfig EncConfig =
        {
            .AudioFormat = Slot->Capture.Format,
            .Config = &g_Config,
        };

        if (!WrecEncoder_Start(&Slot->Encoder, FileName, &EncConfig))
        {
            OutputDebugStringW(L"WREC: Failed to start encoder\n");
            WrecAudioCapture_Stop(&Slot->Capture);
            continue;
        }

        Slot->Recording = true;
        g_CaptureCount++;

        wchar_t msg[512];
        _snwprintf_s(msg, ARRAYSIZE(msg), _TRUNCATE, L"WREC: Recording '%s' to %s\n", Info->Name, FileName);
        OutputDebugStringW(msg);
    }

    if (g_CaptureCount == 0)
    {
        OutputDebugStringW(L"WREC: No devices to record\n");
        return false;
    }

    g_Recording = true;
    return true;
}

static void StopRecording(void)
{
    if (!g_Recording) return;

    for (int i = 0; i < g_CaptureCount; i++)
    {
        WrecCaptureSlot* Slot = &g_Captures[i];
        if (Slot->Recording)
        {
            WrecEncoder_Stop(&Slot->Encoder);
            WrecAudioCapture_Stop(&Slot->Capture);
            Slot->Recording = false;
        }
    }

    g_CaptureCount = 0;
    g_Recording = false;

    OutputDebugStringW(L"WREC: Recording stopped\n");
}

static void ProcessAudioData(void)
{
    for (int i = 0; i < g_CaptureCount; i++)
    {
        WrecCaptureSlot* Slot = &g_Captures[i];
        if (!Slot->Recording) continue;

        AudioData Data;
        if (WrecAudioCapture_GetData(&Slot->Capture, &Data, 0))
        {
            if (Slot->Encoder.StartTime == 0)
            {
                Slot->Encoder.StartTime = Data.Time;
            }

            WrecEncoder_NewSamples(&Slot->Encoder, Data.Samples, (DWORD)Data.Count, Data.Time);
            WrecAudioCapture_ReleaseData(&Slot->Capture, &Data);
        }
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nCmdShow)
{
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_LITE);

    WrecConfig_Default(&g_Config);
    WrecDeviceList_Init(&g_DeviceList);

    g_Running = true;

    if (!StartRecording())
    {
        OutputDebugStringW(L"WREC: Failed to start recording\n");
    }

    while (g_Running)
    {
        ProcessAudioData();
        Sleep(10);
    }

    StopRecording();
    WrecDeviceList_Free(&g_DeviceList);
    MFShutdown();
    CoUninitialize();

    return 0;
}
