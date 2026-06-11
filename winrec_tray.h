#pragma once

#include "winrec.h"

#define WREC_TRAY_ICON WM_USER + 1

typedef struct
{
    NOTIFYICONDATAW IconData;
    HWND Window;
    HMENU Menu;
    bool Visible;
}
WrecTray;

static LRESULT CALLBACK WrecTray__WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
static bool WrecTray_Init(WrecTray* Tray, HINSTANCE Instance);
static void WrecTray_Free(WrecTray* Tray);
static void WrecTray_Show(WrecTray* Tray);
static void WrecTray_Hide(WrecTray* Tray);
static void WrecTray_UpdateTooltip(WrecTray* Tray, const wchar_t* Text);
