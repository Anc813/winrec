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
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <avrt.h>
#include <mfapi.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <intrin.h>

#define MF_UNITS_PER_SECOND 10000000ULL

#define WREC_TITLE L"winrec"
#define WREC_VERSION L"1.0.0"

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
#define DIV_ROUND_UP(value, align) (((value) + (align) - 1) / (align))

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

// CRT-free memory helpers - inline to avoid linking CRT symbols (conflict with /GL)
__forceinline void WrecZeroMemory(void* dst, size_t len)
{
    unsigned char* d = (unsigned char*)dst;
    while (len--) *d++ = 0;
}
__forceinline void WrecCopyMemory(void* dst, const void* src, size_t len)
{
    unsigned char* d = (unsigned char*)dst;
    const unsigned char* s = (const unsigned char*)src;
    while (len--) *d++ = *s++;
}
__forceinline int WrecMemcmp(const void* a, const void* b, size_t len)
{
    const unsigned char* pa = (const unsigned char*)a;
    const unsigned char* pb = (const unsigned char*)b;
    while (len--) { int d = *pa++ - *pb++; if (d) return d; }
    return 0;
}

// Replace CRT-dependent macros with our inline versions
#undef ZeroMemory
#undef CopyMemory
#undef IsEqualGUID
#define ZeroMemory(dst, len)    WrecZeroMemory(dst, len)
#define CopyMemory(dst, src, len) WrecCopyMemory(dst, src, len)
#define IsEqualGUID(guid1, guid2) (!WrecMemcmp(guid1, guid2, sizeof(GUID)))

// Win32 string helpers (replace CRT wcscpy_s/wcscmp/wcsrchr/wcslen)
#define SAFE_WCSCOPY(dst, src) lstrcpyW(dst, src)
#define SAFE_WCSCMP(a, b) lstrcmpW(a, b)
#define SAFE_WCSLEN(s) lstrlenW(s)

void WrecDebugLog(const wchar_t* Msg);
#ifdef OutputDebugStringW
#undef OutputDebugStringW
#endif
#define OutputDebugStringW(msg) WrecDebugLog(msg)

#define WM_WREC_DEVICE_CHANGE (WM_USER + 2)
