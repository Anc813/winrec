#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef INITGUID
#define INITGUID
#endif

#include <windows.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <avrt.h>
#include <mfapi.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <shellapi.h>

#define MF_UNITS_PER_SECOND 10000000ULL

#define WREC_TITLE L"winrec"
#define WREC_VERSION L"0.1.0"

#define HR(hr) do { HRESULT __hr = (hr); if (FAILED(__hr)) { \
    OutputDebugStringW(L"WREC: HRESULT failure at " WREC__FILE__ WREC__LINE__); \
    return false; } } while(0)

#define WREC__STRINGIFY(x) #x
#define WREC__LINESTRING WREC__STRINGIFY(__LINE__)
#define WREC__FILE__ __FILE__ ":"
#define WREC__LINE__ WREC__LINESTRING " "

#ifndef ARRAYSIZE
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif

#define MUL_DIV_ROUND_UP(a, b, c) (((a) * (b) + (c) - 1) / (c))

typedef struct
{
    void* Samples;
    size_t Count;
    uint64_t Time;
}
AudioData;

extern bool g_Running;
extern bool g_Recording;
extern ULONGLONG g_StartTick;
extern wchar_t g_MappingFileName[256];
bool StartRecording(void);
void StopRecording(void);
void OnDeviceChange(void);

void WrecDebugLog(const wchar_t* Msg);
#ifdef OutputDebugStringW
#undef OutputDebugStringW
#endif
#define OutputDebugStringW(msg) WrecDebugLog(msg)

#define WM_WREC_DEVICE_CHANGE (WM_USER + 2)
