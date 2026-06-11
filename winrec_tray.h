#pragma once

#include "winrec.h"
#include "winrec_config.h"

#define WREC_TRAY_ICON (WM_USER + 1)

typedef struct
{
    NOTIFYICONDATAW IconData;
    HWND Window;
    HMENU Menu;
    bool Visible;
}
WrecTray;

// Forward declarations of functions implemented in winrec.c
extern bool g_Running;
extern bool g_Recording;
bool StartRecording(void);
void StopRecording(void);

static LRESULT CALLBACK WrecTray__WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
static bool WrecTray_Init(WrecTray* Tray, HINSTANCE Instance);
static void WrecTray_Free(WrecTray* Tray);
static void WrecTray_Show(WrecTray* Tray);
static void WrecTray_Hide(WrecTray* Tray);
static void WrecTray_UpdateTooltip(WrecTray* Tray, const wchar_t* Text);

static LRESULT CALLBACK WrecTray__WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    WrecTray* Tray = (WrecTray*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);

    switch (Msg)
    {
    case WREC_TRAY_ICON:
        if (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP)
        {
            POINT p;
            GetCursorPos(&p);
            SetForegroundWindow(hWnd);

            HMENU SubMenu = Tray->Menu;
            
            // Enable/disable based on g_Recording
            EnableMenuItem(SubMenu, 1, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 2, MF_BYCOMMAND | (g_Recording ? MF_ENABLED : MF_GRAYED));
            EnableMenuItem(SubMenu, 10, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 11, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 12, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 13, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 14, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));

            // Set checkmarks
            CheckMenuItem(SubMenu, 10, MF_BYCOMMAND | (g_Config.RecordMode == WREC_MODE_SEPARATE ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 11, MF_BYCOMMAND | (g_Config.RecordMode == WREC_MODE_MULTITRACK ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 12, MF_BYCOMMAND | (g_Config.RecordMode == WREC_MODE_MIXED ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 13, MF_BYCOMMAND | (g_Config.RecordMode == WREC_MODE_MIXED_SPLIT ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 14, MF_BYCOMMAND | (g_Config.AutoStartRecord ? MF_CHECKED : MF_UNCHECKED));

            // Track popup menu
            TrackPopupMenu(SubMenu, TPM_LEFTALIGN | TPM_RIGHTBUTTON, p.x, p.y, 0, hWnd, NULL);
            PostMessageW(hWnd, WM_NULL, 0, 0);
        }
        break;

    case WM_WREC_DEVICE_CHANGE:
        SetTimer(hWnd, 1001, 200, NULL);
        break;

    case WM_TIMER:
        if (wParam == 1001)
        {
            KillTimer(hWnd, 1001);
            OnDeviceChange();
        }
        else if (wParam == 1002)
        {
            if (g_Recording)
            {
                ULONGLONG ElapsedMs = GetTickCount64() - g_StartTick;
                ULONGLONG TotalSecs = ElapsedMs / 1000;
                ULONGLONG Hours = TotalSecs / 3600;
                ULONGLONG Mins = (TotalSecs % 3600) / 60;
                ULONGLONG Secs = TotalSecs % 60;

                wchar_t TooltipText[128];
                _snwprintf_s(TooltipText, ARRAYSIZE(TooltipText), _TRUNCATE,
                    L"winrec (Recording: %02llu:%02llu:%02llu)", Hours, Mins, Secs);
                WrecTray_UpdateTooltip(Tray, TooltipText);
            }
            else
            {
                KillTimer(hWnd, 1002);
            }
        }
        break;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case 1: // Start Recording
            StartRecording();
            break;
        case 2: // Stop Recording
            StopRecording();
            break;
        case 10: // Mode: Separate
            g_Config.RecordMode = WREC_MODE_SEPARATE;
            WrecConfig_Save(&g_Config);
            break;
        case 11: // Mode: Multitrack
            g_Config.RecordMode = WREC_MODE_MULTITRACK;
            WrecConfig_Save(&g_Config);
            break;
        case 12: // Mode: Mixed
            g_Config.RecordMode = WREC_MODE_MIXED;
            WrecConfig_Save(&g_Config);
            break;
        case 13: // Mode: Mixed Split
            g_Config.RecordMode = WREC_MODE_MIXED_SPLIT;
            WrecConfig_Save(&g_Config);
            break;
        case 14: // Toggle AutoStartRecord
            g_Config.AutoStartRecord = !g_Config.AutoStartRecord;
            WrecConfig_Save(&g_Config);
            break;
        case 3: // Exit
            g_Running = false;
            break;
        }
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        break;
    }

    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static bool WrecTray_Init(WrecTray* Tray, HINSTANCE Instance)
{
    ZeroMemory(Tray, sizeof(*Tray));

    WNDCLASSW wc = {0};
    wc.lpfnWndProc = WrecTray__WndProc;
    wc.hInstance = Instance;
    wc.lpszClassName = L"WrecTrayWindowClass";

    if (!RegisterClassW(&wc))
    {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            return false;
        }
    }

    Tray->Window = CreateWindowExW(
        0,
        L"WrecTrayWindowClass",
        L"winrec tray window",
        0,
        0, 0, 0, 0,
        NULL,
        NULL,
        Instance,
        NULL
    );

    if (!Tray->Window)
    {
        return false;
    }

    SetWindowLongPtrW(Tray->Window, GWLP_USERDATA, (LONG_PTR)Tray);

    Tray->Menu = CreatePopupMenu();
    if (!Tray->Menu)
    {
        DestroyWindow(Tray->Window);
        return false;
    }

    AppendMenuW(Tray->Menu, MF_STRING, 1, L"Start Recording");
    AppendMenuW(Tray->Menu, MF_STRING, 2, L"Stop Recording");
    AppendMenuW(Tray->Menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(Tray->Menu, MF_STRING, 10, L"Mode: Separate Files (Debug)");
    AppendMenuW(Tray->Menu, MF_STRING, 11, L"Mode: Multitrack");
    AppendMenuW(Tray->Menu, MF_STRING, 12, L"Mode: Mixed Stereo");
    AppendMenuW(Tray->Menu, MF_STRING, 13, L"Mode: Mixed Split (Mic L / System R)");
    AppendMenuW(Tray->Menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(Tray->Menu, MF_STRING, 14, L"Auto-start recording on launch");
    AppendMenuW(Tray->Menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(Tray->Menu, MF_STRING, 3, L"Exit");

    Tray->IconData.cbSize = sizeof(NOTIFYICONDATAW);
    Tray->IconData.hWnd = Tray->Window;
    Tray->IconData.uID = 1;
    Tray->IconData.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    Tray->IconData.uCallbackMessage = WREC_TRAY_ICON;
    Tray->IconData.hIcon = LoadIconW(Instance, MAKEINTRESOURCEW(101));
    wcscpy_s(Tray->IconData.szTip, ARRAYSIZE(Tray->IconData.szTip), WREC_TITLE L" (Idle)");

    return true;
}

static void WrecTray_Free(WrecTray* Tray)
{
    if (Tray->Visible)
    {
        WrecTray_Hide(Tray);
    }
    if (Tray->Menu)
    {
        DestroyMenu(Tray->Menu);
        Tray->Menu = NULL;
    }
    if (Tray->Window)
    {
        DestroyWindow(Tray->Window);
        Tray->Window = NULL;
    }
}

static void WrecTray_Show(WrecTray* Tray)
{
    if (!Tray->Visible)
    {
        Shell_NotifyIconW(NIM_ADD, &Tray->IconData);
        Tray->Visible = true;
    }
}

static void WrecTray_Hide(WrecTray* Tray)
{
    if (Tray->Visible)
    {
        Shell_NotifyIconW(NIM_DELETE, &Tray->IconData);
        Tray->Visible = false;
    }
}

static void WrecTray_UpdateTooltip(WrecTray* Tray, const wchar_t* Text)
{
    wcscpy_s(Tray->IconData.szTip, ARRAYSIZE(Tray->IconData.szTip), Text);
    if (Tray->Visible)
    {
        Shell_NotifyIconW(NIM_MODIFY, &Tray->IconData);
    }
}
