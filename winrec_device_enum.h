#pragma once

#include "winrec.h"
#include <mmdeviceapi.h>

DEFINE_GUID(IID_IAudioMeterInformation, 0xc02216f6, 0x8c67, 0x4b5b, 0x9d, 0x00, 0xd0, 0x08, 0xe1, 0x37, 0x2a, 0x86);
DEFINE_GUID(IID_IMMEndpoint, 0x1be09788, 0x6894, 0x4089, 0x85, 0x86, 0x9a, 0x2a, 0x6c, 0x26, 0x5a, 0xc5);

typedef struct
{
    wchar_t Id[256];
    wchar_t Name[256];
    EDataFlow DataFlow;
    float PeakValue;
    bool IsActive;
}
WrecDeviceInfo;

typedef struct
{
    WrecDeviceInfo* Devices;
    DWORD Count;
    DWORD Capacity;
    IMMDeviceEnumerator* Enumerator;
}
WrecDeviceList;

static bool WrecDeviceList_Init(WrecDeviceList* List);
static void WrecDeviceList_Free(WrecDeviceList* List);
static bool WrecDeviceList_Refresh(WrecDeviceList* List);
static bool WrecDeviceList_GetPeakValues(WrecDeviceList* List);

bool WrecDeviceList_Init(WrecDeviceList* List)
{
    List->Devices = NULL;
    List->Count = 0;
    List->Capacity = 0;
    List->Enumerator = NULL;

    HR(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void**)&List->Enumerator));
    return true;
}

void WrecDeviceList_Free(WrecDeviceList* List)
{
    if (List->Devices)
    {
        HeapFree(GetProcessHeap(), 0, List->Devices);
        List->Devices = NULL;
    }
    if (List->Enumerator)
    {
        IMMDeviceEnumerator_Release(List->Enumerator);
        List->Enumerator = NULL;
    }
    List->Count = 0;
    List->Capacity = 0;
}

bool WrecDeviceList_Refresh(WrecDeviceList* List)
{
    List->Count = 0;

    IMMDeviceCollection* Collection;
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(List->Enumerator, eAll, DEVICE_STATE_ACTIVE, &Collection)))
    {
        return false;
    }

    UINT Count;
    IMMDeviceCollection_GetCount(Collection, &Count);

    if (Count > List->Capacity)
    {
        HeapFree(GetProcessHeap(), 0, List->Devices);
        List->Capacity = Count;
        List->Devices = HeapAlloc(GetProcessHeap(), 0, sizeof(WrecDeviceInfo) * List->Capacity);
        if (!List->Devices)
        {
            IMMDeviceCollection_Release(Collection);
            return false;
        }
    }

    for (UINT i = 0; i < Count; i++)
    {
        IMMDevice* Device;
        IMMDeviceCollection_Item(Collection, i, &Device);

        WrecDeviceInfo* Info = &List->Devices[List->Count];

        LPWSTR Id;
        IMMDevice_GetId(Device, &Id);
        wcscpy_s(Info->Id, ARRAYSIZE(Info->Id), Id);
        CoTaskMemFree(Id);

        IPropertyStore* Props;
        IMMDevice_OpenPropertyStore(Device, STGM_READ, &Props);

        PROPVARIANT Name;
        PropVariantInit(&Name);
        IPropertyStore_GetValue(Props, &PKEY_Device_FriendlyName, &Name);
        wcscpy_s(Info->Name, ARRAYSIZE(Info->Name), Name.vt == VT_LPWSTR ? Name.pwszVal : L"Unknown");
        PropVariantClear(&Name);
        IPropertyStore_Release(Props);

        IMMEndpoint* Endpoint;
        if (SUCCEEDED(IMMDevice_QueryInterface(Device, &IID_IMMEndpoint, (void**)&Endpoint)))
        {
            IMMEndpoint_GetDataFlow(Endpoint, &Info->DataFlow);
            IMMEndpoint_Release(Endpoint);
        }
        else
        {
            Info->DataFlow = eRender; // Fallback
        }
        Info->IsActive = true;
        Info->PeakValue = 0.0f;

        List->Count++;
        IMMDevice_Release(Device);
    }

    IMMDeviceCollection_Release(Collection);
    return true;
}

bool WrecDeviceList_GetPeakValues(WrecDeviceList* List)
{
    for (DWORD i = 0; i < List->Count; i++)
    {
        WrecDeviceInfo* Info = &List->Devices[i];

        IMMDevice* Device;
        if (FAILED(IMMDeviceEnumerator_GetDevice(List->Enumerator, Info->Id, &Device)))
        {
            Info->PeakValue = 0.0f;
            continue;
        }

        IAudioMeterInformation* Meter;
        if (FAILED(IMMDevice_Activate(Device, &IID_IAudioMeterInformation, CLSCTX_ALL, NULL, (void**)&Meter)))
        {
            IMMDevice_Release(Device);
            Info->PeakValue = 0.0f;
            continue;
        }

        IAudioMeterInformation_GetPeakValue(Meter, &Info->PeakValue);
        IAudioMeterInformation_Release(Meter);
        IMMDevice_Release(Device);
    }

    return true;
}
