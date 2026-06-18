#include "winrec.h"
#include "winrec_config.h"
#include "winrec_device_enum.h"
#include "winrec_audio_capture.h"
#include "winrecs_encoder.h"
#include "winrecs_tray.h"
#include "winrecs_screen_capture.h"
#include <d3d11.h>
#include <d3dcompiler.h>

#pragma comment (lib, "ntdll")

#define MAX_CAPTURES 16

typedef struct {
    int DeviceIndex;
    WrecAudioCapture Capture;
    bool Recording;
    WrecEncoder* Encoder; // Only used in WREC_MODE_SEPARATE
} WrecCaptureSlot;

static WrecConfig g_Config;
static WrecDeviceList g_DeviceList;
static WrecTray g_Tray;
static WrecCaptureSlot g_Captures[MAX_CAPTURES];
static int g_CaptureCount = 0;

static ID3D11Device* g_D3D11Device = NULL;

static void WriteLog(LPCWSTR fmt, ...)
{
    wchar_t buf[1024];
    va_list args;
    va_start(args, fmt);
    wvnsprintfW(buf, ARRAYSIZE(buf), fmt, args);
    va_end(args);
    OutputDebugStringW(buf);
    
    HANDLE hLog = CreateFileW(L"winrecs_debug.log", FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hLog != INVALID_HANDLE_VALUE) {
        DWORD written;
        SetFilePointer(hLog, 0, NULL, FILE_END);
        WriteFile(hLog, buf, lstrlenW(buf) * sizeof(wchar_t), &written, NULL);
        CloseHandle(hLog);
    }
}
static ScreenCapture g_ScreenCapture;

static WrecEncoder* g_Encoder = NULL;
bool g_Running = false;
bool g_Recording = false;
UINT64 g_StartTick = 0;
wchar_t g_MappingFileName[256];
static CRITICAL_SECTION g_EncoderLock;

static bool ScreenCaptureCallback(ScreenCapture* Capture, ScreenCaptureFrame* Frame)
{
    EnterCriticalSection(&g_EncoderLock);
    if (g_Encoder)
    {
        uint64_t TimePeriod = MFllMulDiv(1, MF_UNITS_PER_SECOND, g_Config.VideoFps, 0);
        WrecEncoder_NewVideoFrame(g_Encoder, Frame->Texture, Frame->Rect, Frame->Time, TimePeriod);
    }
    LeaveCriticalSection(&g_EncoderLock);
    return true;
}

static WrecTray g_Tray;

WrecDisplay g_Displays[16];
int g_DisplayCount = 0;
int g_SelectedDisplay = -1;

static BOOL CALLBACK EnumDisplayMonitorsCallback(HMONITOR hMonitor, HDC hdcMonitor, LPRECT lprcMonitor, LPARAM dwData)
{
    (void)hdcMonitor; (void)dwData;
    if (g_DisplayCount >= 16) return FALSE;

    MONITORINFOEXW mi = { .cbSize = sizeof(mi) };
    if (GetMonitorInfoW(hMonitor, (MONITORINFO*)&mi))
    {
        g_Displays[g_DisplayCount].Handle = hMonitor;
        g_Displays[g_DisplayCount].Rect = *lprcMonitor;
        SAFE_WCSCOPY(g_Displays[g_DisplayCount].DeviceName, mi.szDevice);
        g_Displays[g_DisplayCount].Primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        
        if (g_Displays[g_DisplayCount].Primary && g_SelectedDisplay == -1)
        {
             g_SelectedDisplay = g_DisplayCount;
        }

        g_DisplayCount++;
    }
    return TRUE;
}

void RefreshDisplays(void)
{
    g_DisplayCount = 0;
    EnumDisplayMonitors(NULL, NULL, EnumDisplayMonitorsCallback, 0);
    if (g_SelectedDisplay >= g_DisplayCount || g_SelectedDisplay < 0)
    {
        g_SelectedDisplay = 0;
    }
}

// Track background finalize threads
static HANDLE g_FinalizeThreads[MAX_CAPTURES + 1];
static int g_FinalizeThreadCount = 0;
static CRITICAL_SECTION g_FinalizeLock;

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

static void AddFinalizeThread(HANDLE Thread)
{
    EnterCriticalSection(&g_FinalizeLock);
    if (g_FinalizeThreadCount < (int)ARRAYSIZE(g_FinalizeThreads))
    {
        g_FinalizeThreads[g_FinalizeThreadCount++] = Thread;
    }
    else
    {
        CloseHandle(Thread);
    }
    LeaveCriticalSection(&g_FinalizeLock);
}

static void WaitForFinalizeThreads(void)
{
    EnterCriticalSection(&g_FinalizeLock);
    for (int i = 0; i < g_FinalizeThreadCount; i++)
    {
        WaitForSingleObject(g_FinalizeThreads[i], INFINITE);
        CloseHandle(g_FinalizeThreads[i]);
    }
    g_FinalizeThreadCount = 0;
    LeaveCriticalSection(&g_FinalizeLock);
}

typedef struct {
    WrecEncoder* Encoder;
} FinalizeThreadArg;

static DWORD CALLBACK FinalizeEncoderThread(LPVOID Arg)
{
    FinalizeThreadArg* threadArg = (FinalizeThreadArg*)Arg;
    WrecEncoder* Encoder = threadArg->Encoder;
    HeapFree(GetProcessHeap(), 0, threadArg);

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    WrecEncoder_Stop(Encoder);
    CoUninitialize();

    HeapFree(GetProcessHeap(), 0, Encoder);
    return 0;
}

static void StartFinalizeEncoder(WrecEncoder* Encoder)
{
    if (!Encoder) return;
    FinalizeThreadArg* arg = (FinalizeThreadArg*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(FinalizeThreadArg));
    if (arg)
    {
        arg->Encoder = Encoder;
        HANDLE Thread = CreateThread(NULL, 0, &FinalizeEncoderThread, arg, 0, NULL);
        if (Thread)
        {
            AddFinalizeThread(Thread);
        }
        else
        {
            // Fallback if thread creation fails
            WrecEncoder_Stop(Encoder);
            HeapFree(GetProcessHeap(), 0, Encoder);
            HeapFree(GetProcessHeap(), 0, arg);
        }
    }
}

static void StopAndDrainCaptureSlot(WrecCaptureSlot* Slot, WrecEncoder* Encoder, int StreamIdx)
{
    if (!Slot->Recording) return;
    WrecAudioCapture_StopThread(&Slot->Capture);

    AudioData Data;
    while (WrecAudioCapture_GetData(&Slot->Capture, &Data, 0))
    {
        WrecEncoder_NewSamples(Encoder, StreamIdx, Data.Samples, (DWORD)Data.Count, Data.Time);
        WrecAudioCapture_ReleaseData(&Slot->Capture, &Data);
    }

    WrecAudioCapture_FreeResources(&Slot->Capture);
}

static void GenerateFileName(LPWSTR Buffer, size_t MaxLen, const SYSTEMTIME* st, int Index)
{
    CreateDirectoryW(L"separate", NULL);
    wnsprintfW(Buffer, (int)MaxLen, L"separate\\winrec_%04d%02d%02d_%02d%02d%02d_%d.m4a",
        st->wYear, st->wMonth, st->wDay, st->wHour, st->wMinute, st->wSecond, Index);
}

bool StartRecording(void)
{
    if (g_Recording) return true;

    // Очищаем дескрипторы потоков финализации от предыдущего цикла старт/стоп.
    // К этому моменту все фоновые потоки уже завершились, но их HANDLE не были закрыты.
    WaitForFinalizeThreads();

    WrecDeviceList_Refresh(&g_DeviceList);

    g_CaptureCount = 0;

    SYSTEMTIME st;
    GetLocalTime(&st);

    // Initialize all captures first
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

        if (ok)
        {
            Slot->Recording = true;
            g_CaptureCount++;
        }
        else
        {
            wchar_t msg[512];
            wnsprintfW(msg, (int)ARRAYSIZE(msg), L"WREC: Failed to start capture for device: '%s'\n", Info->Name);
            OutputDebugStringW(msg);
        }
    }

    if (g_CaptureCount == 0)
    {
        OutputDebugStringW(L"WREC: No devices to record\n");
        return false;
    }

    if (g_Config.RecordMode == WREC_MODE_SEPARATE)
    {
        // 1. Create mapping file in the separate directory
        CreateDirectoryW(L"separate", NULL);
        wnsprintfW(g_MappingFileName, (int)ARRAYSIZE(g_MappingFileName), L"separate\\winrec_%04d%02d%02d_%02d%02d%02d_devices.txt",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

        // Mapping file handle
        HANDLE hMapFile = CreateFileW(g_MappingFileName, GENERIC_WRITE, FILE_SHARE_READ, NULL,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hMapFile != INVALID_HANDLE_VALUE)
        {
            WORD bom = 0xFEFF;
            DWORD Written;
            WriteFile(hMapFile, &bom, sizeof(bom), &Written, NULL);
        }

        // 2. Start separate encoder for each slot
        for (int i = 0; i < g_CaptureCount; i++)
        {
            WrecCaptureSlot* Slot = &g_Captures[i];
            WrecDeviceInfo* Info = &g_DeviceList.Devices[Slot->DeviceIndex];

            Slot->Encoder = (WrecEncoder*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(WrecEncoder));
            if (!Slot->Encoder) continue;
            WrecEncoder_Init(Slot->Encoder);

            wchar_t FileName[256];
            GenerateFileName(FileName, ARRAYSIZE(FileName), &st, i);

            DWORD NatW = (g_ScreenCapture.CurrentSize.Width > 0 ? g_ScreenCapture.CurrentSize.Width : 1920) & ~1;
            DWORD NatH = (g_ScreenCapture.CurrentSize.Height > 0 ? g_ScreenCapture.CurrentSize.Height : 1080) & ~1;
            DWORD OutW = NatW;
            DWORD OutH = NatH;
            if (g_Config.VideoHeightLimit > 0 && OutH > g_Config.VideoHeightLimit)
            {
                OutW = (OutW * g_Config.VideoHeightLimit / OutH) & ~1;
                OutH = g_Config.VideoHeightLimit & ~1;
            }

            WrecEncoderConfig EncConfig =
            {
                .AudioFormats = { Slot->Capture.Format },
                .IsLoopback = { Slot->Capture.IsLoopback },
                .StreamCount = 1,
                .Config = &g_Config,
                .HasVideo = true,
                .VideoFps = g_Config.VideoFps,
                .VideoInputWidth  = NatW,
                .VideoInputHeight = NatH,
                .VideoWidth  = OutW,
                .VideoHeight = OutH,
                .VideoQuality = g_Config.VideoQuality,
                .D3D11Device = g_D3D11Device,
            };

            if (!WrecEncoder_Start(Slot->Encoder, FileName, &EncConfig))
            {
                OutputDebugStringW(L"WREC: Failed to start separate encoder\n");
                WrecAudioCapture_Stop(&Slot->Capture);
                Slot->Recording = false;
                HeapFree(GetProcessHeap(), 0, Slot->Encoder);
                Slot->Encoder = NULL;
                continue;
            }

            if (hMapFile != INVALID_HANDLE_VALUE)
            {
                wchar_t MapBuf[1024];
                int MapLen = wnsprintfW(MapBuf, (int)ARRAYSIZE(MapBuf),
                    L"File: %s\r\nDevice Name: %s\r\nType: %s\r\nFormat: %d Hz, %d channels\r\n----------------------------------------\r\n\r\n",
                    FileName, Info->Name,
                    Info->DataFlow == eRender ? L"System Audio (Loopback)" : L"Microphone Capture",
                    Slot->Capture.Format->nSamplesPerSec, Slot->Capture.Format->nChannels);
                DWORD Written;
                WriteFile(hMapFile, MapBuf, MapLen * sizeof(wchar_t), &Written, NULL);
            }

            wchar_t msg[512];
            wnsprintfW(msg, (int)ARRAYSIZE(msg), L"WREC: Recording '%s' to separate file %s\n", Info->Name, FileName);
            OutputDebugStringW(msg);
        }

        if (hMapFile != INVALID_HANDLE_VALUE) CloseHandle(hMapFile);
    }
    else
    {
        // 1. Determine directory and filenames
        wchar_t TargetDir[64];
        wchar_t FileName[256];
        if (g_Config.RecordMode == WREC_MODE_MIXED || g_Config.RecordMode == WREC_MODE_MIXED_SPLIT)
        {
            SAFE_WCSCOPY(TargetDir, L"mixed");
            CreateDirectoryW(TargetDir, NULL);
            wnsprintfW(FileName, (int)ARRAYSIZE(FileName), L"mixed\\winrec_%04d%02d%02d_%02d%02d%02d.mp4",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        }
        else
        {
            SAFE_WCSCOPY(TargetDir, L"multitrack");
            CreateDirectoryW(TargetDir, NULL);
            wnsprintfW(FileName, (int)ARRAYSIZE(FileName), L"multitrack\\winrec_%04d%02d%02d_%02d%02d%02d.mp4",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        }

        // 2. Open devices.txt mapping file (UTF-16 BOM) - only if mapping filename is set (e.g. WREC_MODE_SEPARATE)
        HANDLE hMapFile = INVALID_HANDLE_VALUE;
        if (g_MappingFileName[0] != L'\0')
        {
            hMapFile = CreateFileW(g_MappingFileName, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (hMapFile != INVALID_HANDLE_VALUE)
            {
                WORD bom = 0xFEFF;
                DWORD Written;
                WriteFile(hMapFile, &bom, sizeof(bom), &Written, NULL);

                wchar_t MapBuf[1024];
                LPCWSTR ModeStr = L"Unknown";
                if (g_Config.RecordMode == WREC_MODE_MIXED) ModeStr = L"Mixed Stereo";
                else if (g_Config.RecordMode == WREC_MODE_MIXED_SPLIT) ModeStr = L"Mixed Split (Mic L / System R)";
                else if (g_Config.RecordMode == WREC_MODE_MULTITRACK) ModeStr = L"Multitrack";

                int MapLen = wnsprintfW(MapBuf, (int)ARRAYSIZE(MapBuf),
                    L"Output File: %s\r\nRecord Mode: %s\r\n========================================\r\n\r\n",
                    FileName, ModeStr);
                WriteFile(hMapFile, MapBuf, MapLen * sizeof(wchar_t), &Written, NULL);
            }
        }

        // 3. Configure shared encoder
        g_Encoder = (WrecEncoder*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(WrecEncoder));
        if (!g_Encoder)
        {
            if (hMapFile != INVALID_HANDLE_VALUE) CloseHandle(hMapFile);
            return false;
        }
        WrecEncoder_Init(g_Encoder);

        HMONITOR hMonitor = NULL;
        if (g_SelectedDisplay >= 0 && g_SelectedDisplay < g_DisplayCount)
        {
            hMonitor = g_Displays[g_SelectedDisplay].Handle;
        }
        else if (g_DisplayCount > 0)
        {
            hMonitor = g_Displays[0].Handle;
        }

        ScreenCapture_Create(&g_ScreenCapture, ScreenCaptureCallback, true);
        if (hMonitor)
        {
            WriteLog(L"WREC: Creating screen capture for monitor...\n");
            if (!ScreenCapture_CreateForMonitor(&g_ScreenCapture, g_D3D11Device, hMonitor, NULL))
            {
                WriteLog(L"WREC: Failed to create screen capture for monitor\n");
            }
            WriteLog(L"WREC: Screen capture created, size: %dx%d\n", g_ScreenCapture.CurrentSize.Width, g_ScreenCapture.CurrentSize.Height);
        }

        DWORD NatW = (g_ScreenCapture.CurrentSize.Width > 0 ? g_ScreenCapture.CurrentSize.Width : 1920) & ~1;
        DWORD NatH = (g_ScreenCapture.CurrentSize.Height > 0 ? g_ScreenCapture.CurrentSize.Height : 1080) & ~1;
        DWORD OutW = NatW;
        DWORD OutH = NatH;
        if (g_Config.VideoHeightLimit > 0 && OutH > g_Config.VideoHeightLimit)
        {
            OutW = (OutW * g_Config.VideoHeightLimit / OutH) & ~1;
            OutH = g_Config.VideoHeightLimit & ~1;
        }

        WrecEncoderConfig EncConfig =
        {
            .StreamCount = g_CaptureCount,
            .Config = &g_Config,
            .HasVideo = true,
            .VideoFps = g_Config.VideoFps,
            .VideoInputWidth  = NatW,
            .VideoInputHeight = NatH,
            .VideoWidth  = OutW,
            .VideoHeight = OutH,
            .VideoQuality = g_Config.VideoQuality,
            .D3D11Device = g_D3D11Device,
        };

        for (int i = 0; i < g_CaptureCount; i++)
        {
            WrecCaptureSlot* Slot = &g_Captures[i];
            WrecDeviceInfo* Info = &g_DeviceList.Devices[Slot->DeviceIndex];

            EncConfig.AudioFormats[i] = Slot->Capture.Format;
            EncConfig.IsLoopback[i] = Slot->Capture.IsLoopback;

            if (hMapFile != INVALID_HANDLE_VALUE)
            {
                wchar_t MapBuf[1024];
                int MapLen = wnsprintfW(MapBuf, (int)ARRAYSIZE(MapBuf),
                    L"Stream Index: %d\r\nDevice Name: %s\r\nType: %s\r\nFormat: %d Hz, %d channels\r\n----------------------------------------\r\n\r\n",
                    i, Info->Name,
                    Info->DataFlow == eRender ? L"System Audio (Loopback)" : L"Microphone Capture",
                    Slot->Capture.Format->nSamplesPerSec, Slot->Capture.Format->nChannels);
                DWORD Written;
                WriteFile(hMapFile, MapBuf, MapLen * sizeof(wchar_t), &Written, NULL);
            }
        }

        if (hMapFile != INVALID_HANDLE_VALUE) CloseHandle(hMapFile);

        // 4. Start shared encoder
        if (!WrecEncoder_Start(g_Encoder, FileName, &EncConfig))
        {
            OutputDebugStringW(L"WREC: Failed to start shared encoder\n");
            for (int i = 0; i < g_CaptureCount; i++)
            {
                WrecAudioCapture_Stop(&g_Captures[i].Capture);
                g_Captures[i].Recording = false;
            }
            g_CaptureCount = 0;
            HeapFree(GetProcessHeap(), 0, g_Encoder);
            g_Encoder = NULL;
            return false;
        }

        if (g_ScreenCapture.Item)
        {
            ScreenCapture_Start(&g_ScreenCapture, true, false, false);
        }

        wchar_t msg[512];
        wnsprintfW(msg, (int)ARRAYSIZE(msg), L"WREC: Started shared recording to %s\n", FileName);
        OutputDebugStringW(msg);
    }

    g_Recording = true;
    g_StartTick = GetTickCount64();
    SetTimer(g_Tray.Window, 1002, 1000, NULL);
    g_Tray.IconData.hIcon = g_Tray.RecordIcon;
    WrecTray_UpdateTooltip(&g_Tray, L"winrec (Recording: 00:00:00)");
    return true;
}

void StopRecording(void)
{
    if (!g_Recording) return;

    // ШАГ 1. Безопасно забираем указатели на энкодеры, чтобы фоновый поток WGC их больше не видел
    EnterCriticalSection(&g_EncoderLock);
    
    WrecEncoder* SharedEnc = g_Encoder;
    g_Encoder = NULL; // Коллбек WGC сработает вхолостую
    
    WrecEncoder* SepEnc[MAX_CAPTURES] = {0};
    for (int i = 0; i < MAX_CAPTURES; i++) {
        SepEnc[i] = g_Captures[i].Encoder;
        g_Captures[i].Encoder = NULL;
    }
    LeaveCriticalSection(&g_EncoderLock);

    // ШАГ 2. Останавливаем системный захват (и ждем его завершения)
    if (g_Config.RecordMode != WREC_MODE_SEPARATE)
    {
        ScreenCapture_Stop(&g_ScreenCapture);
        ScreenCapture_Release(&g_ScreenCapture);
    }

    // ШАГ 3. Останавливаем WASAPI микрофоны и скидываем энкодеры в фоновый поток финализации
    if (g_Config.RecordMode == WREC_MODE_SEPARATE)
    {
        for (int i = 0; i < MAX_CAPTURES; i++)
        {
            WrecCaptureSlot* Slot = &g_Captures[i];
            if (Slot->Recording)
            {
                StopAndDrainCaptureSlot(Slot, SepEnc[i], 0);
                StartFinalizeEncoder(SepEnc[i]);
                Slot->Recording = false;
            }
        }
    }
    else
    {
        for (int i = 0; i < MAX_CAPTURES; i++)
        {
            WrecCaptureSlot* Slot = &g_Captures[i];
            if (Slot->Recording)
            {
                StopAndDrainCaptureSlot(Slot, SharedEnc, i);
                Slot->Recording = false;
            }
        }
        StartFinalizeEncoder(SharedEnc);
    }

    KillTimer(g_Tray.Window, 1002);
    g_CaptureCount = 0;
    g_Recording = false;
    g_MappingFileName[0] = L'\0';

    g_Tray.IconData.hIcon = g_Tray.IdleIcon;
    WrecTray_UpdateTooltip(&g_Tray, L"winrec (Idle)");
    OutputDebugStringW(L"WREC: Recording stopped safely\n");
}

void OnDeviceChange(void)
{
    if (!g_Recording) return;

    WrecDeviceList_Refresh(&g_DeviceList);

    // 1. Stop recording for slots whose devices are no longer active
    for (int i = 0; i < MAX_CAPTURES; i++)
    {
        WrecCaptureSlot* Slot = &g_Captures[i];
        if (!Slot->Recording) continue;

        bool Active = false;
        for (DWORD j = 0; j < g_DeviceList.Count; j++)
        {
            if (SAFE_WCSCMP(Slot->Capture.DeviceId, g_DeviceList.Devices[j].Id) == 0)
            {
                Active = true;
                break;
            }
        }

        if (!Active)
        {
            wchar_t msg[512];
            wnsprintfW(msg, (int)ARRAYSIZE(msg), L"WREC: Device disconnected, stopping record: '%s'\n", Slot->Capture.DeviceId);
            OutputDebugStringW(msg);

            if (g_Config.RecordMode == WREC_MODE_SEPARATE)
            {
                StopAndDrainCaptureSlot(Slot, Slot->Encoder, 0);
                StartFinalizeEncoder(Slot->Encoder);
                Slot->Encoder = NULL;
            }
            else
            {
                StopAndDrainCaptureSlot(Slot, g_Encoder, i);
                g_Encoder->Streams[i].Active = false;
            }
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
            if (Slot->Recording && SAFE_WCSCMP(Slot->Capture.DeviceId, Info->Id) == 0)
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

            if (g_Config.RecordMode == WREC_MODE_SEPARATE)
            {
                Slot->Encoder = (WrecEncoder*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(WrecEncoder));
                if (!Slot->Encoder)
                {
                    WrecAudioCapture_Stop(&Slot->Capture);
                    continue;
                }
                WrecEncoder_Init(Slot->Encoder);

                wchar_t FileName[256];
                SYSTEMTIME st;
                GetLocalTime(&st);
                GenerateFileName(FileName, ARRAYSIZE(FileName), &st, EmptySlotIndex);

                WrecEncoderConfig EncConfig =
                {
                    .AudioFormats = { Slot->Capture.Format },
                    .StreamCount = 1,
                    .Config = &g_Config,
                };

                if (!WrecEncoder_Start(Slot->Encoder, FileName, &EncConfig))
                {
                    WrecAudioCapture_Stop(&Slot->Capture);
                    HeapFree(GetProcessHeap(), 0, Slot->Encoder);
                    Slot->Encoder = NULL;
                    continue;
                }

                if (g_MappingFileName[0])
                {
                    HANDLE hMapAppend = CreateFileW(g_MappingFileName, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (hMapAppend != INVALID_HANDLE_VALUE)
                    {
                        SetFilePointer(hMapAppend, 0, NULL, FILE_END);
                        wchar_t MapBuf[1024];
                        int MapLen = wnsprintfW(MapBuf, (int)ARRAYSIZE(MapBuf),
                            L"File: %s\r\nDevice Name: %s\r\nType: %s\r\nFormat: %d Hz, %d channels\r\n----------------------------------------\r\n\r\n",
                            FileName, Info->Name,
                            Info->DataFlow == eRender ? L"System Audio (Loopback)" : L"Microphone Capture",
                            Slot->Capture.Format->nSamplesPerSec, Slot->Capture.Format->nChannels);
                        DWORD Written;
                        WriteFile(hMapAppend, MapBuf, MapLen * sizeof(wchar_t), &Written, NULL);
                        CloseHandle(hMapAppend);
                    }
                }

                Slot->Recording = true;
                if (EmptySlotIndex >= g_CaptureCount)
                {
                    g_CaptureCount = EmptySlotIndex + 1;
                }

                wchar_t msg[512];
                wnsprintfW(msg, (int)ARRAYSIZE(msg), L"WREC: New device connected, starting record: '%s' to %s\n", Info->Name, FileName);
                OutputDebugStringW(msg);
            }
            else if (g_Config.RecordMode == WREC_MODE_MIXED || g_Config.RecordMode == WREC_MODE_MIXED_SPLIT)
            {
                if (WrecEncoder_AddInputStream(g_Encoder, EmptySlotIndex, Slot->Capture.Format, Slot->Capture.IsLoopback))
                {
                    if (g_MappingFileName[0])
                    {
                        HANDLE hMapAppend = CreateFileW(g_MappingFileName, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                        if (hMapAppend != INVALID_HANDLE_VALUE)
                        {
                            SetFilePointer(hMapAppend, 0, NULL, FILE_END);
                            wchar_t MapBuf[1024];
                            int MapLen = wnsprintfW(MapBuf, (int)ARRAYSIZE(MapBuf),
                                L"Stream Index: %d (Dynamically Added)\r\nDevice Name: %s\r\nType: %s\r\nFormat: %d Hz, %d channels\r\n----------------------------------------\r\n\r\n",
                                EmptySlotIndex, Info->Name,
                                Info->DataFlow == eRender ? L"System Audio (Loopback)" : L"Microphone Capture",
                                Slot->Capture.Format->nSamplesPerSec, Slot->Capture.Format->nChannels);
                            DWORD Written;
                            WriteFile(hMapAppend, MapBuf, MapLen * sizeof(wchar_t), &Written, NULL);
                            CloseHandle(hMapAppend);
                        }
                    }

                    Slot->Recording = true;
                    if (EmptySlotIndex >= g_CaptureCount)
                    {
                        g_CaptureCount = EmptySlotIndex + 1;
                    }

                    wchar_t msg[512];
                    wnsprintfW(msg, (int)ARRAYSIZE(msg), L"WREC: New device connected, adding to mix: '%s'\n", Info->Name);
                    OutputDebugStringW(msg);
                }
                else
                {
                    WrecAudioCapture_Stop(&Slot->Capture);
                    OutputDebugStringW(L"WREC: Failed to add new input stream to encoder\n");
                }
            }
            else // WREC_MODE_MULTITRACK
            {
                WrecAudioCapture_Stop(&Slot->Capture);
                wchar_t msg[512];
                wnsprintfW(msg, (int)ARRAYSIZE(msg), L"WREC: Dynamic connection of device '%s' ignored (not supported in Multitrack mode)\n", Info->Name);
                OutputDebugStringW(msg);
            }
        }
    }
}

static void ProcessAudioData(void)
{
    if (g_Config.RecordMode == WREC_MODE_SEPARATE)
    {
        for (int i = 0; i < MAX_CAPTURES; i++)
        {
            WrecCaptureSlot* Slot = &g_Captures[i];
            if (!Slot->Recording) continue;

            AudioData Data;
            while (WrecAudioCapture_GetData(&Slot->Capture, &Data, 0))
            {
                WrecEncoder_NewSamples(Slot->Encoder, 0, Data.Samples, (DWORD)Data.Count, Data.Time);
                WrecAudioCapture_ReleaseData(&Slot->Capture, &Data);
            }
        }
    }
    else
    {
        for (int i = 0; i < MAX_CAPTURES; i++)
        {
            WrecCaptureSlot* Slot = &g_Captures[i];
            if (!Slot->Recording) continue;

            AudioData Data;
            while (WrecAudioCapture_GetData(&Slot->Capture, &Data, 0))
            {
                WrecEncoder_NewSamples(g_Encoder, i, Data.Samples, (DWORD)Data.Count, Data.Time);
                WrecAudioCapture_ReleaseData(&Slot->Capture, &Data);
            }
        }
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nCmdShow)
{
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    // Set current working directory to the directory where the executable is located.
    // This ensures that when the program runs at Windows startup, files and directories
    // are created in the application's folder rather than a system directory (like C:\Windows\system32).
    wchar_t exePath[MAX_PATH];
    if (GetModuleFileNameW(NULL, exePath, ARRAYSIZE(exePath)) > 0)
    {
        wchar_t* lastBackslash = StrRChrW(exePath, NULL, L'\\');
        if (lastBackslash)
        {
            *lastBackslash = L'\0';
            SetCurrentDirectoryW(exePath);
        }
    }

    WriteLog(L"WREC: Application starting (with file logging)\n");
    InitializeCriticalSection(&g_FinalizeLock);
    InitializeCriticalSection(&g_EncoderLock);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_LITE);

    UINT createDeviceFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL featureLevel;
    D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, createDeviceFlags, NULL, 0, D3D11_SDK_VERSION, &g_D3D11Device, &featureLevel, NULL);


    WrecConfig_Load(&g_Config);
    WrecDeviceList_Init(&g_DeviceList);
    RefreshDisplays();
    IMMDeviceEnumerator_RegisterEndpointNotificationCallback(g_DeviceList.Enumerator, (IMMNotificationClient*)&g_NotificationClient);

    if (!WrecTray_Init(&g_Tray, hInstance))
    {
        OutputDebugStringW(L"WREC: Failed to initialize tray icon\n");
        DeleteCriticalSection(&g_FinalizeLock);
        DeleteCriticalSection(&g_EncoderLock);
        return 1;
    }
    WrecTray_Show(&g_Tray);

    g_Running = true;

    if (g_Config.AutoStartRecord)
    {
        if (!StartRecording())
        {
            OutputDebugStringW(L"WREC: Failed to start recording\n");
        }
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

        if (g_Encoder || g_Config.RecordMode == WREC_MODE_SEPARATE)
        {
            UINT64 QpcTime;
            QueryPerformanceCounter((LARGE_INTEGER*)&QpcTime);
            LARGE_INTEGER Freq;
            QueryPerformanceFrequency(&Freq);
            uint64_t CurrentHns = MFllMulDiv(QpcTime, MF_UNITS_PER_SECOND, Freq.QuadPart, 0);
            uint64_t TimePeriod = MFllMulDiv(1, MF_UNITS_PER_SECOND, g_Config.VideoFps, 0);

            EnterCriticalSection(&g_EncoderLock); // ВХОД В БЛОКИРОВКУ (ЗАЩИТА ОТ ГОНКИ ПОТОКОВ)

            if (g_Config.RecordMode == WREC_MODE_SEPARATE)
            {
                for (int i = 0; i < MAX_CAPTURES; i++)
                {
                    if (g_Captures[i].Recording && g_Captures[i].Encoder && g_Captures[i].Encoder->VideoStreamIndex >= 0)
                    {
                        UINT64 RelTime = (CurrentHns > g_Captures[i].Encoder->StartTime) ? (CurrentHns - g_Captures[i].Encoder->StartTime) : 0;
                        UINT64 ExpectedFrames = RelTime / TimePeriod;

                        if (ExpectedFrames > g_Captures[i].Encoder->VideoTotalFrames)
                        {
                            RECT EmptyRect = {0};
                            UINT64 FakeTime = g_Captures[i].Encoder->StartTime + (g_Captures[i].Encoder->VideoTotalFrames * TimePeriod);
                            WrecEncoder_NewVideoFrame(g_Captures[i].Encoder, NULL, EmptyRect, FakeTime, TimePeriod);
                        }
                    }
                }
            }
            else
            {
                if (g_Encoder && g_Encoder->VideoStreamIndex >= 0)
                {
                    UINT64 RelTime = (CurrentHns > g_Encoder->StartTime) ? (CurrentHns - g_Encoder->StartTime) : 0;
                    UINT64 ExpectedFrames = RelTime / TimePeriod;

                    if (ExpectedFrames > g_Encoder->VideoTotalFrames)
                    {
                        RECT EmptyRect = {0};
                        UINT64 FakeTime = g_Encoder->StartTime + (g_Encoder->VideoTotalFrames * TimePeriod);
                        WrecEncoder_NewVideoFrame(g_Encoder, NULL, EmptyRect, FakeTime, TimePeriod);
                    }
                }
            }

            LeaveCriticalSection(&g_EncoderLock); // ВЫХОД ИЗ БЛОКИРОВКИ
        }

        Sleep(10);
    }

    StopRecording();
    WaitForFinalizeThreads();
    DeleteCriticalSection(&g_FinalizeLock);
    DeleteCriticalSection(&g_EncoderLock);
    WrecTray_Free(&g_Tray);
    IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(g_DeviceList.Enumerator, (IMMNotificationClient*)&g_NotificationClient);
    WrecDeviceList_Free(&g_DeviceList);
    MFShutdown();
    CoUninitialize();

    if (g_D3D11Device) ID3D11Device_Release(g_D3D11Device);

    return 0;
}

// _fltused must be defined when using float/double without CRT
// Referenced by compiler-generated floating-point code
int _fltused = 0;

#pragma function(memset, memcpy, memcmp)

// CRT-free memset (compiler may generate calls for struct zero-init etc.)
// With /Oi-, compiler generates calls instead of inline code
void* __cdecl memset(void* dst, int val, size_t len)
{
    unsigned char* d = (unsigned char*)dst;
    while (len--) *d++ = (unsigned char)val;
    return dst;
}

// CRT-free memcpy (compiler may generate calls for struct copy etc.)
void* __cdecl memcpy(void* dst, const void* src, size_t len)
{
    unsigned char* d = (unsigned char*)dst;
    const unsigned char* s = (const unsigned char*)src;
    while (len--) *d++ = *s++;
    return dst;
}

// CRT-free memcmp (compiler may generate calls for struct compare etc.)
int __cdecl memcmp(const void* a, const void* b, size_t len)
{
    const unsigned char* pa = (const unsigned char*)a;
    const unsigned char* pb = (const unsigned char*)b;
    while (len--) { int d = *pa++ - *pb++; if (d) return d; }
    return 0;
}

// Custom entry point for CRT-free executable (__cdecl by default in C)
// Named wWinMainCRTStartup because linker expects Unicode entry point with _UNICODE defined
// Note: ZeroMemory/CopyMemory/IsEqualGUID handled via inline helpers in winrec.h
void wWinMainCRTStartup(void)
{
    ExitProcess(wWinMain(GetModuleHandleW(NULL), NULL, GetCommandLineW(), SW_SHOWDEFAULT));
}

void WrecDebugLog(const wchar_t* Msg)
{
#undef OutputDebugStringW
    OutputDebugStringW(Msg);
#define OutputDebugStringW(msg) WrecDebugLog(msg)
}
