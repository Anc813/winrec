#pragma once

#include "winrec.h"
#include <audioclient.h>
#include <mmdeviceapi.h>

typedef struct
{
    IAudioClient* PlayClient;
    IAudioClient* RecordClient;
    IAudioCaptureClient* CaptureClient;
    WAVEFORMATEX* Format;
    uint64_t StartQpc;
    uint64_t StartPos;
    uint64_t Freq;
    bool UseDeviceTimestamp;
    bool CheckDeviceTimestamp;

    bool Stop;
    HANDLE Event;
    HANDLE Thread;

    uint8_t* Buffer;
    uint32_t BufferSize;
    _Atomic(uint32_t) BufferRead;
    _Atomic(uint32_t) BufferWrite;

    IMMDevice* Device;
    bool IsLoopback;
    wchar_t DeviceId[256];
}
WrecAudioCapture;

static bool WrecAudioCapture_StartLoopback(WrecAudioCapture* Capture, IMMDevice* Device);
static bool WrecAudioCapture_StartDevice(WrecAudioCapture* Capture, IMMDevice* Device);
static void WrecAudioCapture_Stop(WrecAudioCapture* Capture);
static void WrecAudioCapture_StopThread(WrecAudioCapture* Capture);
static void WrecAudioCapture_FreeResources(WrecAudioCapture* Capture);
static bool WrecAudioCapture_GetData(WrecAudioCapture* Capture, AudioData* Data, uint64_t ExpectedTimestamp);
static void WrecAudioCapture_ReleaseData(WrecAudioCapture* Capture, AudioData* Data);

DEFINE_GUID(CLSID_MMDeviceEnumerator, 0xbcde0395, 0xe52f, 0x467c, 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e);
DEFINE_GUID(IID_IMMDeviceEnumerator, 0xa95664d2, 0x9614, 0x4f35, 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6);
DEFINE_GUID(IID_IAudioClient, 0x1cb9ad4c, 0xdbfa, 0x4c32, 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2);
DEFINE_GUID(IID_IAudioCaptureClient, 0xc8adbd64, 0xe71e, 0x48a0, 0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17);
DEFINE_GUID(IID_IAudioRenderClient, 0xf294acfc, 0x3146, 0x4483, 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2);

static DWORD CALLBACK WrecAudioCapture__Thread(LPVOID Arg)
{
    WrecAudioCapture* Capture = Arg;

    DWORD Task = 0;
    HANDLE Handle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &Task);

    IAudioCaptureClient* CaptureClient = Capture->CaptureClient;
    uint32_t BytesPerFrame = Capture->Format->nBlockAlign;
    uint32_t BufferSize = Capture->BufferSize;
    uint32_t BufferWrite = 0;
    HANDLE Event = Capture->Event;

    while (WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0)
    {
        if (Capture->Stop)
        {
            break;
        }

        BYTE* Buffer = NULL;
        DWORD Flags = 0;
        UINT32 Frames = 0;
        UINT64 Position = 0;
        UINT64 Timestamp = 0;

        bool DeviceError = false;
        for (;;)
        {
            BYTE* Buffer = NULL;
            DWORD Flags = 0;
            UINT32 Frames = 0;
            UINT64 Position = 0;
            UINT64 Timestamp = 0;

            HRESULT hr = IAudioCaptureClient_GetBuffer(CaptureClient, &Buffer, &Frames, &Flags, &Position, &Timestamp);
            if (FAILED(hr))
            {
                if (hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == AUDCLNT_E_SERVICE_NOT_RUNNING || hr == AUDCLNT_E_RESOURCES_INVALIDATED)
                {
                    DeviceError = true;
                }
                break;
            }

            if (Frames == 0)
            {
                break;
            }

            uint32_t BufferAvailable = BufferSize - (BufferWrite - atomic_load_explicit(&Capture->BufferRead, memory_order_relaxed));
            uint32_t WriteSize = sizeof(Frames) + sizeof(Position) + sizeof(Timestamp) + Frames * BytesPerFrame;

            if (WriteSize <= BufferAvailable)
            {
                uint8_t* BufferPtr = Capture->Buffer + (BufferWrite & (BufferSize - 1));
                CopyMemory(BufferPtr, &Frames, sizeof(Frames)); BufferPtr += sizeof(Frames);
                CopyMemory(BufferPtr, &Position, sizeof(Position)); BufferPtr += sizeof(Position);
                CopyMemory(BufferPtr, &Timestamp, sizeof(Timestamp)); BufferPtr += sizeof(Timestamp);

                if (Flags & AUDCLNT_BUFFERFLAGS_SILENT)
                {
                    ZeroMemory(BufferPtr, Frames * BytesPerFrame);
                }
                else
                {
                    CopyMemory(BufferPtr, Buffer, Frames * BytesPerFrame);
                }

                BufferWrite += WriteSize;
                atomic_store_explicit(&Capture->BufferWrite, BufferWrite, memory_order_release);
            }

            IAudioCaptureClient_ReleaseBuffer(CaptureClient, Frames);
        }

        if (DeviceError)
        {
            break;
        }
    }

    AvRevertMmThreadCharacteristics(Handle);
    return 0;
}

static bool WrecAudioCapture__Init(WrecAudioCapture* Capture, IAudioClient* Client, WAVEFORMATEX* Format)
{
    Capture->RecordClient = Client;
    Capture->Format = Format;
    Capture->StartPos = 0;
    Capture->UseDeviceTimestamp = true;
    Capture->CheckDeviceTimestamp = true;

    IAudioCaptureClient* CaptureClient;
    HR(IAudioClient_GetService(Client, &IID_IAudioCaptureClient, (void**)&CaptureClient));
    Capture->CaptureClient = CaptureClient;

    DWORD BufferSizeIndex;
    _BitScanReverse(&BufferSizeIndex, max(65535, Format->nAvgBytesPerSec - 1));
    uint32_t BufferSize = 1 << (BufferSizeIndex + 1);

    uint8_t* Placeholder1 = (uint8_t*)VirtualAlloc2(NULL, NULL, 2 * BufferSize, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, NULL, 0);
    uint8_t* Placeholder2 = (uint8_t*)Placeholder1 + BufferSize;

    VirtualFree(Placeholder1, BufferSize, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);

    HANDLE Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, BufferSize, NULL);
    void* View1 = MapViewOfFile3(Section, NULL, Placeholder1, 0, BufferSize, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, NULL, 0);
    void* View2 = MapViewOfFile3(Section, NULL, Placeholder2, 0, BufferSize, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, NULL, 0);

    CloseHandle(Section);

    Capture->Buffer = (uint8_t*)View1;
    Capture->BufferSize = BufferSize;
    atomic_init(&Capture->BufferRead, 0);
    atomic_init(&Capture->BufferWrite, 0);

    Capture->Stop = false;
    Capture->Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Capture->Thread = CreateThread(NULL, 0, &WrecAudioCapture__Thread, Capture, 0, NULL);

    HR(IAudioClient_SetEventHandle(Capture->RecordClient, Capture->Event));
    HR(IAudioClient_Start(Capture->RecordClient));

    LARGE_INTEGER Start;
    QueryPerformanceCounter(&Start);
    Capture->StartQpc = Start.QuadPart;

    LARGE_INTEGER Freq;
    QueryPerformanceFrequency(&Freq);
    Capture->Freq = Freq.QuadPart;

    return true;
}

static void WrecAudioCapture__SetDeviceId(WrecAudioCapture* Capture, IMMDevice* Device)
{
    LPWSTR Id = NULL;
    if (SUCCEEDED(IMMDevice_GetId(Device, &Id)))
    {
        SAFE_WCSCOPY(Capture->DeviceId, Id);
        CoTaskMemFree(Id);
    }
    else
    {
        Capture->DeviceId[0] = L'\0';
    }
}

static bool WrecAudioCapture_StartLoopback(WrecAudioCapture* Capture, IMMDevice* Device)
{
    Capture->IsLoopback = true;
    Capture->PlayClient = NULL;
    Capture->Device = Device;
    IMMDevice_AddRef(Device);
    WrecAudioCapture__SetDeviceId(Capture, Device);

    {
        IAudioClient* Client;
        HR(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&Client));

        WAVEFORMATEX* Format;
        HR(IAudioClient_GetMixFormat(Client, &Format));
        HR(IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, 0, 10000000, 0, Format, NULL));

        IAudioRenderClient* Render;
        HR(IAudioClient_GetService(Client, &IID_IAudioRenderClient, &Render));

        BYTE* Buffer;
        HR(IAudioRenderClient_GetBuffer(Render, Format->nSamplesPerSec, &Buffer));
        HR(IAudioRenderClient_ReleaseBuffer(Render, Format->nSamplesPerSec, AUDCLNT_BUFFERFLAGS_SILENT));
        IAudioRenderClient_Release(Render);
        CoTaskMemFree(Format);

        HR(IAudioClient_Start(Client));
        Capture->PlayClient = Client;
    }

    {
        IAudioClient* Client;
        HR(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&Client));

        WAVEFORMATEX* Format;
        HR(IAudioClient_GetMixFormat(Client, &Format));

        REFERENCE_TIME DefaultPeriod, MinimumPeriod;
        HR(IAudioClient_GetDevicePeriod(Client, &DefaultPeriod, &MinimumPeriod));

        DWORD Flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        HR(IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, Flags, DefaultPeriod, 0, Format, NULL));

        if (!WrecAudioCapture__Init(Capture, Client, Format))
        {
            IAudioClient_Release(Client);
            CoTaskMemFree(Format);
            return false;
        }
    }

    return true;
}

static bool WrecAudioCapture_StartDevice(WrecAudioCapture* Capture, IMMDevice* Device)
{
    Capture->IsLoopback = false;
    Capture->PlayClient = NULL;
    Capture->Device = Device;
    IMMDevice_AddRef(Device);
    WrecAudioCapture__SetDeviceId(Capture, Device);

    IAudioClient* Client;
    HR(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&Client));

    WAVEFORMATEX* Format;
    HR(IAudioClient_GetMixFormat(Client, &Format));

    REFERENCE_TIME DefaultPeriod, MinimumPeriod;
    HR(IAudioClient_GetDevicePeriod(Client, &DefaultPeriod, &MinimumPeriod));

    DWORD Flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    HR(IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, Flags, DefaultPeriod, 0, Format, NULL));

    if (!WrecAudioCapture__Init(Capture, Client, Format))
    {
        IAudioClient_Release(Client);
        CoTaskMemFree(Format);
        return false;
    }

    return true;
}

static void WrecAudioCapture_StopThread(WrecAudioCapture* Capture)
{
    Capture->Stop = true;
    if (Capture->Event)
    {
        SetEvent(Capture->Event);
    }
    if (Capture->Thread)
    {
        WaitForSingleObject(Capture->Thread, INFINITE);
    }
}

static void WrecAudioCapture_FreeResources(WrecAudioCapture* Capture)
{
    if (Capture->Thread)
    {
        CloseHandle(Capture->Thread);
        Capture->Thread = NULL;
    }
    if (Capture->Event)
    {
        CloseHandle(Capture->Event);
        Capture->Event = NULL;
    }

    if (Capture->Buffer)
    {
        UnmapViewOfFile(Capture->Buffer);
        UnmapViewOfFile(Capture->Buffer + Capture->BufferSize);
        Capture->Buffer = NULL;
    }

    if (Capture->Format)
    {
        CoTaskMemFree(Capture->Format);
        Capture->Format = NULL;
    }

    if (Capture->PlayClient)
    {
        IAudioClient_Stop(Capture->PlayClient);
        IAudioClient_Release(Capture->PlayClient);
        Capture->PlayClient = NULL;
    }

    if (Capture->RecordClient)
    {
        // Останавливаем клиент ДО освобождения, чтобы WASAPI отпустил все внутренние буферы
        IAudioClient_Stop(Capture->RecordClient);
        IAudioClient_Release(Capture->RecordClient);
        Capture->RecordClient = NULL;
    }

    if (Capture->CaptureClient)
    {
        IAudioCaptureClient_Release(Capture->CaptureClient);
        Capture->CaptureClient = NULL;
    }

    if (Capture->Device)
    {
        IMMDevice_Release(Capture->Device);
        Capture->Device = NULL;
    }
}

static void WrecAudioCapture_Stop(WrecAudioCapture* Capture)
{
    WrecAudioCapture_StopThread(Capture);
    WrecAudioCapture_FreeResources(Capture);
}

static bool WrecAudioCapture_GetData(WrecAudioCapture* Capture, AudioData* Data, uint64_t ExpectedTimestamp)
{
    uint32_t Frames;
    uint64_t Position;
    uint64_t Timestamp;

    uint32_t BufferRead = atomic_load_explicit(&Capture->BufferRead, memory_order_relaxed);
    uint32_t AvailableSize = atomic_load_explicit(&Capture->BufferWrite, memory_order_acquire) - BufferRead;

    if (AvailableSize < sizeof(Frames) + sizeof(Position) + sizeof(Timestamp))
    {
        return false;
    }

    uint8_t* BufferPtr = Capture->Buffer + (BufferRead & (Capture->BufferSize - 1));
    CopyMemory(&Frames, BufferPtr, sizeof(Frames)); BufferPtr += sizeof(Frames);
    CopyMemory(&Position, BufferPtr, sizeof(Position)); BufferPtr += sizeof(Position);
    CopyMemory(&Timestamp, BufferPtr, sizeof(Timestamp)); BufferPtr += sizeof(Timestamp);

    uint32_t ReadSize = sizeof(Frames) + sizeof(Position) + sizeof(Timestamp) + Frames * Capture->Format->nBlockAlign;
    if (AvailableSize < ReadSize)
    {
        return false;
    }

    if (Capture->CheckDeviceTimestamp)
    {
        if (ExpectedTimestamp)
        {
            const int64_t MaxDelta = 5000000; // 500ms in 100ns units
            int64_t Delta = (int64_t)ExpectedTimestamp - (int64_t)Timestamp;

            if (Delta < -MaxDelta || Delta > +MaxDelta)
            {
                Capture->UseDeviceTimestamp = false;
            }
            Capture->StartPos = Position;
        }
        Capture->CheckDeviceTimestamp = false;
    }

    if (Capture->UseDeviceTimestamp)
    {
        Data->Time = Timestamp;
    }
    else
    {
        uint64_t StartHns = MFllMulDiv(Capture->StartQpc, MF_UNITS_PER_SECOND, Capture->Freq, 0);
        uint64_t OffsetHns = MFllMulDiv(Position - Capture->StartPos, MF_UNITS_PER_SECOND, Capture->Format->nSamplesPerSec, 0);
        Data->Time = StartHns + OffsetHns;
    }

    Data->Samples = BufferPtr;
    Data->Count = Frames;

    return true;
}

static void WrecAudioCapture_ReleaseData(WrecAudioCapture* Capture, AudioData* Data)
{
    uint32_t ReadSize = (uint32_t)(sizeof(uint32_t) + sizeof(uint64_t) + sizeof(uint64_t) + Data->Count * Capture->Format->nBlockAlign);
    atomic_fetch_add_explicit(&Capture->BufferRead, ReadSize, memory_order_release);
}
