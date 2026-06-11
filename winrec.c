#include "winrec.h"
#include "winrec_config.h"
#include "winrec_audio_capture.h"
#include "winrec_encoder.h"
#include "winrec_device_enum.h"
#include "winrec_tray.h"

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
bool g_Running = false;
bool g_Recording = false;
wchar_t g_MappingFileName[256] = {0};
static WrecTray g_Tray;

// COM Notification Client to monitor device plug/unplug events
typedef struct
{
    const IMMNotificationClientVtbl* lpVtbl;
    LONG References;
}
WrecNotificationClient;

static HRESULT STDMETHODCALLTYPE NotificationClient_QueryInterface(IMMNotificationClient* this, REFIID riid, void** ppvObject);
static ULONG STDMETHODCALLTYPE NotificationClient_AddRef(IMMNotificationClient* this);
static ULONG STDMETHODCALLTYPE NotificationClient_Release(IMMNotificationClient* this);

static HRESULT STDMETHODCALLTYPE NotificationClient_QueryInterface(IMMNotificationClient* this, REFIID riid, void** ppvObject)
{
    if (ppvObject == NULL) return E_POINTER;
    // {7991EEC9-7E6D-482F-95AA-DBCA4F518222}
    static const GUID iid_notification_client = { 0x7991eec9, 0x7e6d, 0x482f, { 0x95, 0xaa, 0xdb, 0xca, 0x4f, 0x51, 0x82, 0x22 } };
    static const GUID iid_iunknown = { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

    if (IsEqualGUID(riid, &iid_notification_client) || IsEqualGUID(riid, &iid_iunknown))
    {
        *ppvObject = this;
        NotificationClient_AddRef(this);
        return S_OK;
    }
    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE NotificationClient_AddRef(IMMNotificationClient* this)
{
    WrecNotificationClient* Client = (WrecNotificationClient*)this;
    return InterlockedIncrement(&Client->References);
}

static ULONG STDMETHODCALLTYPE NotificationClient_Release(IMMNotificationClient* this)
{
    WrecNotificationClient* Client = (WrecNotificationClient*)this;
    return InterlockedDecrement(&Client->References);
}

static HRESULT STDMETHODCALLTYPE NotificationClient_OnDeviceStateChanged(IMMNotificationClient* this, LPCWSTR pwstrDeviceId, DWORD dwNewState)
{
    (void)this; (void)pwstrDeviceId; (void)dwNewState;
    if (g_Tray.Window) PostMessageW(g_Tray.Window, WM_WREC_DEVICE_CHANGE, 0, 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE NotificationClient_OnDeviceAdded(IMMNotificationClient* this, LPCWSTR pwstrDeviceId)
{
    (void)this; (void)pwstrDeviceId;
    if (g_Tray.Window) PostMessageW(g_Tray.Window, WM_WREC_DEVICE_CHANGE, 0, 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE NotificationClient_OnDeviceRemoved(IMMNotificationClient* this, LPCWSTR pwstrDeviceId)
{
    (void)this; (void)pwstrDeviceId;
    if (g_Tray.Window) PostMessageW(g_Tray.Window, WM_WREC_DEVICE_CHANGE, 0, 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE NotificationClient_OnDefaultDeviceChanged(IMMNotificationClient* this, EDataFlow flow, ERole role, LPCWSTR pwstrDefaultDeviceId)
{
    (void)this; (void)flow; (void)role; (void)pwstrDefaultDeviceId;
    if (g_Tray.Window) PostMessageW(g_Tray.Window, WM_WREC_DEVICE_CHANGE, 0, 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE NotificationClient_OnPropertyValueChanged(IMMNotificationClient* this, LPCWSTR pwstrDeviceId, const PROPERTYKEY key)
{
    (void)this; (void)pwstrDeviceId; (void)key;
    return S_OK;
}

static IMMNotificationClientVtbl g_NotificationClientVtbl =
{
    .QueryInterface = &NotificationClient_QueryInterface,
    .AddRef = &NotificationClient_AddRef,
    .Release = &NotificationClient_Release,
    .OnDeviceStateChanged = &NotificationClient_OnDeviceStateChanged,
    .OnDeviceAdded = &NotificationClient_OnDeviceAdded,
    .OnDeviceRemoved = &NotificationClient_OnDeviceRemoved,
    .OnDefaultDeviceChanged = &NotificationClient_OnDefaultDeviceChanged,
    .OnPropertyValueChanged = &NotificationClient_OnPropertyValueChanged
};

static WrecNotificationClient g_NotificationClient =
{
    .lpVtbl = &g_NotificationClientVtbl,
    .References = 1
};

static void GenerateFileName(LPWSTR Buffer, size_t MaxLen, const SYSTEMTIME* st, int Index)
{
    _snwprintf_s(Buffer, MaxLen, _TRUNCATE, L"winrec_%04d%02d%02d_%02d%02d%02d_%d.m4a",
        st->wYear, st->wMonth, st->wDay, st->wHour, st->wMinute, st->wSecond, Index);
}

bool StartRecording(void)
{
    if (g_Recording) return true;

    WrecDeviceList_Refresh(&g_DeviceList);

    g_CaptureCount = 0;

    SYSTEMTIME st;
    GetLocalTime(&st);

    _snwprintf_s(g_MappingFileName, ARRAYSIZE(g_MappingFileName), _TRUNCATE, L"winrec_%04d%02d%02d_%02d%02d%02d_devices.txt",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    FILE* f = NULL;
    _wfopen_s(&f, g_MappingFileName, L"w, ccs=UTF-8");

    // NOTE: This records each audio device to a separate M4A file.
    // This separate-file mode is highly useful for debugging audio capture issues.
    // In the future, if multiplexing into a single file is implemented, we can use 
    // g_Config.SeparateFiles to toggle between separate-files debug mode and single-file mode.
    for (DWORD i = 0; i < g_DeviceList.Count && g_CaptureCount < MAX_CAPTURES; i++)
    {
        WrecDeviceInfo* Info = &g_DeviceList.Devices[i];

        WrecCaptureSlot* Slot = &g_Captures[g_CaptureCount];
        ZeroMemory(Slot, sizeof(*Slot));
        Slot->DeviceIndex = i;

        bool ok = false;
        if (Info->DataFlow == eRender)
        {
            IMMDevice* Device;
            if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(g_DeviceList.Enumerator, Info->Id, &Device)))
            {
                ok = WrecAudioCapture_StartLoopback(&Slot->Capture, Device);
                IMMDevice_Release(Device);
            }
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
        GenerateFileName(FileName, ARRAYSIZE(FileName), &st, g_CaptureCount);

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

        if (f)
        {
            fwprintf(f, L"File: %s\n", FileName);
            fwprintf(f, L"Device Name: %s\n", Info->Name);
            fwprintf(f, L"Type: %s\n", Info->DataFlow == eRender ? L"System Audio (Loopback)" : L"Microphone Capture");
            fwprintf(f, L"Format: %d Hz, %d channels\n", Slot->Capture.Format->nSamplesPerSec, Slot->Capture.Format->nChannels);
            fwprintf(f, L"----------------------------------------\n\n");
        }

        Slot->Recording = true;
        g_CaptureCount++;

        wchar_t msg[512];
        _snwprintf_s(msg, ARRAYSIZE(msg), _TRUNCATE, L"WREC: Recording '%s' to %s\n", Info->Name, FileName);
        OutputDebugStringW(msg);
    }

    if (f)
    {
        fclose(f);
    }

    if (g_CaptureCount == 0)
    {
        OutputDebugStringW(L"WREC: No devices to record\n");
        return false;
    }

    g_Recording = true;
    WrecTray_UpdateTooltip(&g_Tray, L"winrec (Recording...)");
    return true;
}

void StopRecording(void)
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
    g_MappingFileName[0] = L'\0';

    WrecTray_UpdateTooltip(&g_Tray, L"winrec (Idle)");
    OutputDebugStringW(L"WREC: Recording stopped\n");
}

void OnDeviceChange(void)
{
    if (!g_Recording) return;

    WrecDeviceList_Refresh(&g_DeviceList);

    // 1. Stop recording for slots whose devices are no longer active
    for (int i = 0; i < g_CaptureCount; i++)
    {
        WrecCaptureSlot* Slot = &g_Captures[i];
        if (!Slot->Recording) continue;

        bool Active = false;
        for (DWORD j = 0; j < g_DeviceList.Count; j++)
        {
            if (wcscmp(Slot->Capture.DeviceId, g_DeviceList.Devices[j].Id) == 0)
            {
                Active = true;
                break;
            }
        }

        if (!Active)
        {
            wchar_t msg[512];
            _snwprintf_s(msg, ARRAYSIZE(msg), _TRUNCATE, L"WREC: Device disconnected, stopping record: '%s'\n", Slot->Capture.DeviceId);
            OutputDebugStringW(msg);

            WrecEncoder_Stop(&Slot->Encoder);
            WrecAudioCapture_Stop(&Slot->Capture);
            Slot->Recording = false;
        }
    }

    // 2. Start recording for new active devices
    for (DWORD i = 0; i < g_DeviceList.Count; i++)
    {
        WrecDeviceInfo* Info = &g_DeviceList.Devices[i];

        bool AlreadyRecording = false;
        int EmptySlotIndex = -1;

        for (int j = 0; j < MAX_CAPTURES; j++)
        {
            WrecCaptureSlot* Slot = &g_Captures[j];
            if (Slot->Recording && wcscmp(Slot->Capture.DeviceId, Info->Id) == 0)
            {
                AlreadyRecording = true;
                break;
            }
            if (!Slot->Recording && EmptySlotIndex == -1)
            {
                EmptySlotIndex = j;
            }
        }

        if (!AlreadyRecording && EmptySlotIndex != -1)
        {
            WrecCaptureSlot* Slot = &g_Captures[EmptySlotIndex];
            ZeroMemory(Slot, sizeof(*Slot));
            Slot->DeviceIndex = i;

            bool ok = false;
            if (Info->DataFlow == eRender)
            {
                IMMDevice* Device;
                if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(g_DeviceList.Enumerator, Info->Id, &Device)))
                {
                    ok = WrecAudioCapture_StartLoopback(&Slot->Capture, Device);
                    IMMDevice_Release(Device);
                }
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

            if (!ok) continue;

            WrecEncoder_Init(&Slot->Encoder);

            wchar_t FileName[256];
            SYSTEMTIME st;
            GetLocalTime(&st);
            GenerateFileName(FileName, ARRAYSIZE(FileName), &st, EmptySlotIndex);

            WrecEncoderConfig EncConfig =
            {
                .AudioFormat = Slot->Capture.Format,
                .Config = &g_Config,
            };

            if (!WrecEncoder_Start(&Slot->Encoder, FileName, &EncConfig))
            {
                WrecAudioCapture_Stop(&Slot->Capture);
                continue;
            }

            if (g_MappingFileName[0])
            {
                FILE* f = NULL;
                _wfopen_s(&f, g_MappingFileName, L"a, ccs=UTF-8");
                if (f)
                {
                    fwprintf(f, L"File: %s\n", FileName);
                    fwprintf(f, L"Device Name: %s\n", Info->Name);
                    fwprintf(f, L"Type: %s\n", Info->DataFlow == eRender ? L"System Audio (Loopback)" : L"Microphone Capture");
                    fwprintf(f, L"Format: %d Hz, %d channels\n", Slot->Capture.Format->nSamplesPerSec, Slot->Capture.Format->nChannels);
                    fwprintf(f, L"----------------------------------------\n\n");
                    fclose(f);
                }
            }

            Slot->Recording = true;
            if (EmptySlotIndex >= g_CaptureCount)
            {
                g_CaptureCount = EmptySlotIndex + 1;
            }

            wchar_t msg[512];
            _snwprintf_s(msg, ARRAYSIZE(msg), _TRUNCATE, L"WREC: New device connected, starting record: '%s' to %s\n", Info->Name, FileName);
            OutputDebugStringW(msg);
        }
    }
}

static void ProcessAudioData(void)
{
    for (int i = 0; i < g_CaptureCount; i++)
    {
        WrecCaptureSlot* Slot = &g_Captures[i];
        if (!Slot->Recording) continue;

        AudioData Data;
        while (WrecAudioCapture_GetData(&Slot->Capture, &Data, 0))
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
    IMMDeviceEnumerator_RegisterEndpointNotificationCallback(g_DeviceList.Enumerator, (IMMNotificationClient*)&g_NotificationClient);

    if (!WrecTray_Init(&g_Tray, hInstance))
    {
        OutputDebugStringW(L"WREC: Failed to initialize tray icon\n");
        return 1;
    }
    WrecTray_Show(&g_Tray);

    g_Running = true;

    if (!StartRecording())
    {
        OutputDebugStringW(L"WREC: Failed to start recording\n");
    }

    MSG msg;
    while (g_Running)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                g_Running = false;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        ProcessAudioData();
        Sleep(10);
    }

    StopRecording();
    WrecTray_Free(&g_Tray);
    IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(g_DeviceList.Enumerator, (IMMNotificationClient*)&g_NotificationClient);
    WrecDeviceList_Free(&g_DeviceList);
    MFShutdown();
    CoUninitialize();

    return 0;
}
