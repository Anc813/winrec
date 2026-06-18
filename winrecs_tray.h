#pragma once

#include "winrec.h"
#include "winrec_config.h"

#define WREC_TRAY_ICON (WM_USER + 1)

typedef struct
{
    NOTIFYICONDATAW IconData;
    HWND Window;
    HMENU Menu;
    HMENU VideoSettingsMenu;
    HMENU ResolutionMenu;
    bool Visible;
    HICON IdleIcon;
    HICON RecordIcon;
}
WrecTray;

// Forward declarations of functions implemented in winrec.c
extern bool g_Running;
extern bool g_Recording;
bool StartRecording(void);
void StopRecording(void);

typedef struct {
    HMONITOR Handle;
    RECT Rect;
    wchar_t DeviceName[32];
    bool Primary;
} WrecDisplay;

extern WrecDisplay g_Displays[16];
extern int g_DisplayCount;
extern int g_SelectedDisplay;
extern void RefreshDisplays(void);

static HICON CreateDynamicIcon(bool Recording);
static LRESULT CALLBACK WrecTray__WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
static bool WrecTray_Init(WrecTray* Tray, HINSTANCE Instance);
static void WrecTray_Free(WrecTray* Tray);
static void WrecTray_Show(WrecTray* Tray);
static void WrecTray_Hide(WrecTray* Tray);
static void WrecTray_UpdateTooltip(WrecTray* Tray, const wchar_t* Text);
static bool IsAutoStartEnabled(void);
static void SetAutoStart(bool Enable);

static bool IsAutoStartEnabled(void)
{
    HKEY Key;
    bool Enabled = false;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &Key) == ERROR_SUCCESS)
    {
        if (RegQueryValueExW(Key, L"winrec", NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
        {
            Enabled = true;
        }
        RegCloseKey(Key);
    }
    return Enabled;
}

static void SetAutoStart(bool Enable)
{
    HKEY Key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        if (Enable)
        {
            wchar_t Path[MAX_PATH];
            GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
            wchar_t QuotedPath[MAX_PATH + 2];
            wnsprintfW(QuotedPath, (int)ARRAYSIZE(QuotedPath), L"\"%s\"", Path);

            RegSetValueExW(Key, L"winrec", 0, REG_SZ, (const BYTE*)QuotedPath, (DWORD)(SAFE_WCSLEN(QuotedPath) + 1) * sizeof(wchar_t));
        }
        else
        {
            RegDeleteValueW(Key, L"winrec");
        }
        RegCloseKey(Key);
    }
}

static void GetRecentRecordsFolder(wchar_t* OutFolder, DWORD FolderMaxLen,
                                   wchar_t* OutFile,   DWORD FileMaxLen)
{
    lstrcpyW(OutFolder, L".");
    if (OutFile) OutFile[0] = L'\0';

    FILETIME latestTime = {0};

    const wchar_t* patterns[] = {
        L"mixed\\winrec_*.m4a", L"mixed\\winrec_*.flac",
        L"multitrack\\winrec_*.m4a", L"multitrack\\winrec_*.flac",
        L"separate\\winrec_*.m4a", L"separate\\winrec_*.flac",
        L"winrec_*.m4a", L"winrec_*.flac"
    };
    const wchar_t* folders[] = {
        L"mixed", L"mixed",
        L"multitrack", L"multitrack",
        L"separate", L"separate",
        L".", L"."
    };

    for (int i = 0; i < 8; i++)
    {
        WIN32_FIND_DATAW fd;
        HANDLE hFind = FindFirstFileW(patterns[i], &fd);
        if (hFind != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    continue;

                if (CompareFileTime(&fd.ftLastWriteTime, &latestTime) > 0)
                {
                    latestTime = fd.ftLastWriteTime;
                    lstrcpynW(OutFolder, folders[i], FolderMaxLen);
                    if (OutFile)
                        lstrcpynW(OutFile, fd.cFileName, FileMaxLen);
                }
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);
        }
    }
}

static LRESULT CALLBACK WrecTray__WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    WrecTray* Tray = (WrecTray*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);

    switch (Msg)
    {
    case WREC_TRAY_ICON:
        if (lParam == WM_RBUTTONUP)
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
            EnableMenuItem(SubMenu, 15, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 17, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            
            // Video Settings submenus
            EnableMenuItem(SubMenu, 301, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 303, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 305, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 310, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 315, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 330, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 360, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));

            EnableMenuItem(SubMenu, 410, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 430, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 450, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 470, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 490, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));
            EnableMenuItem(SubMenu, 499, MF_BYCOMMAND | (g_Recording ? MF_GRAYED : MF_ENABLED));

            // Set checkmarks
            CheckMenuItem(SubMenu, 10, MF_BYCOMMAND | (g_Config.RecordMode == WREC_MODE_SEPARATE ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 11, MF_BYCOMMAND | (g_Config.RecordMode == WREC_MODE_MULTITRACK ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 12, MF_BYCOMMAND | (g_Config.RecordMode == WREC_MODE_MIXED ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 13, MF_BYCOMMAND | (g_Config.RecordMode == WREC_MODE_MIXED_SPLIT ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 14, MF_BYCOMMAND | (g_Config.AutoStartRecord ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 15, MF_BYCOMMAND | (IsAutoStartEnabled() ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 17, MF_BYCOMMAND | (g_Config.RecordDefaultOnly ? MF_CHECKED : MF_UNCHECKED));

            CheckMenuItem(SubMenu, 301, MF_BYCOMMAND | (g_Config.VideoFps == 1 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 303, MF_BYCOMMAND | (g_Config.VideoFps == 3 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 305, MF_BYCOMMAND | (g_Config.VideoFps == 5 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 310, MF_BYCOMMAND | (g_Config.VideoFps == 10 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 315, MF_BYCOMMAND | (g_Config.VideoFps == 15 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 330, MF_BYCOMMAND | (g_Config.VideoFps == 30 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 360, MF_BYCOMMAND | (g_Config.VideoFps == 60 ? MF_CHECKED : MF_UNCHECKED));

            CheckMenuItem(SubMenu, 410, MF_BYCOMMAND | (g_Config.VideoQuality == 10 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 430, MF_BYCOMMAND | (g_Config.VideoQuality == 30 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 450, MF_BYCOMMAND | (g_Config.VideoQuality == 50 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 470, MF_BYCOMMAND | (g_Config.VideoQuality == 70 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 490, MF_BYCOMMAND | (g_Config.VideoQuality == 90 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(SubMenu, 499, MF_BYCOMMAND | (g_Config.VideoQuality == 100 ? MF_CHECKED : MF_UNCHECKED));

            HMENU VidMenu = Tray->VideoSettingsMenu;
            HMENU ResMenu = Tray->ResolutionMenu;

            // Update Resolution menu
            RefreshDisplays();
            
            int DispW = 1920;
            int DispH = 1080;
            if (g_SelectedDisplay >= 0 && g_SelectedDisplay < g_DisplayCount) {
                DispW = g_Displays[g_SelectedDisplay].Rect.right - g_Displays[g_SelectedDisplay].Rect.left;
                DispH = g_Displays[g_SelectedDisplay].Rect.bottom - g_Displays[g_SelectedDisplay].Rect.top;
            } else if (g_DisplayCount > 0) {
                DispW = g_Displays[0].Rect.right - g_Displays[0].Rect.left;
                DispH = g_Displays[0].Rect.bottom - g_Displays[0].Rect.top;
            }

            while (GetMenuItemCount(ResMenu) > 0) {
                DeleteMenu(ResMenu, 0, MF_BYPOSITION);
            }

            wchar_t ResBuf[64];
            wnsprintfW(ResBuf, ARRAYSIZE(ResBuf), L"Native (%dx%d)", DispW, DispH);
            UINT rflags = MF_STRING | (g_Config.VideoHeightLimit == 0 ? MF_CHECKED : MF_UNCHECKED);
            if (g_Recording) rflags |= MF_GRAYED;
            AppendMenuW(ResMenu, rflags, 500, ResBuf);
            AppendMenuW(ResMenu, MF_SEPARATOR, 0, NULL);

            int limits[] = { 2160, 1440, 1080, 720 };
            LPCWSTR limitNames[] = { L"4K (3840x2160)", L"2K (2560x1440)", L"1080p (1920x1080)", L"720p (1280x720)" };
            for (int i = 0; i < 4; i++) {
                if (DispH > limits[i]) {
                    rflags = MF_STRING | (g_Config.VideoHeightLimit == limits[i] ? MF_CHECKED : MF_UNCHECKED);
                    if (g_Recording) rflags |= MF_GRAYED;
                    AppendMenuW(ResMenu, rflags, 501 + i, limitNames[i]);
                }
            }

            // Delete old items 100-115
            for (int i = 0; i < 16; i++) {
                DeleteMenu(VidMenu, 100 + i, MF_BYCOMMAND);
            }
            
            for (int i = 0; i < g_DisplayCount; i++) {
                wchar_t NameBuf[128];
                wnsprintfW(NameBuf, ARRAYSIZE(NameBuf), L"Display %d (%dx%d)%s", i + 1,
                    g_Displays[i].Rect.right - g_Displays[i].Rect.left,
                    g_Displays[i].Rect.bottom - g_Displays[i].Rect.top,
                    g_Displays[i].Primary ? L" [Primary]" : L"");
                
                UINT flags = MF_STRING | (g_SelectedDisplay == i ? MF_CHECKED : MF_UNCHECKED);
                if (g_Recording) flags |= MF_GRAYED;
                
                InsertMenuW(VidMenu, i, MF_BYPOSITION | flags, 100 + i, NameBuf);
            }
            // Add separator if we have displays
            if (g_DisplayCount > 0) {
                InsertMenuW(VidMenu, g_DisplayCount, MF_BYPOSITION | MF_SEPARATOR, (UINT_PTR)-1, NULL);
            }
            
            TrackPopupMenu(SubMenu, TPM_LEFTALIGN | TPM_RIGHTBUTTON, p.x, p.y, 0, hWnd, NULL);
            PostMessageW(hWnd, WM_NULL, 0, 0);
            
            if (g_DisplayCount > 0) {
                DeleteMenu(VidMenu, g_DisplayCount, MF_BYPOSITION); // delete separator
                for (int i = 0; i < g_DisplayCount; i++) {
                    DeleteMenu(VidMenu, 100 + i, MF_BYCOMMAND);
                }
            }
        }
        else if (lParam == WM_LBUTTONUP)
        {
            if (g_Recording)
            {
                StopRecording();
            }
            else
            {
                StartRecording();
            }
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
                wnsprintfW(TooltipText, (int)ARRAYSIZE(TooltipText),
                    L"winrec (Recording: %02u:%02u:%02u)", (DWORD)Hours, (DWORD)Mins, (DWORD)Secs);
                WrecTray_UpdateTooltip(Tray, TooltipText);
            }
            else
            {
                KillTimer(hWnd, 1002);
            }
        }
        break;

    case WM_COMMAND:
        {
            int id = LOWORD(wParam);
            
            switch (id)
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
            case 15: // Toggle auto-start with Windows
                SetAutoStart(!IsAutoStartEnabled());
                break;
            case 17: // Toggle RecordDefaultOnly
                g_Config.RecordDefaultOnly = !g_Config.RecordDefaultOnly;
                WrecConfig_Save(&g_Config);
                break;
            case 301: g_Config.VideoFps = 1; WrecConfig_Save(&g_Config); break;
            case 303: g_Config.VideoFps = 3; WrecConfig_Save(&g_Config); break;
            case 305: g_Config.VideoFps = 5; WrecConfig_Save(&g_Config); break;
            case 310: g_Config.VideoFps = 10; WrecConfig_Save(&g_Config); break;
            case 315: g_Config.VideoFps = 15; WrecConfig_Save(&g_Config); break;
            case 330: g_Config.VideoFps = 30; WrecConfig_Save(&g_Config); break;
            case 360: g_Config.VideoFps = 60; WrecConfig_Save(&g_Config); break;

            case 410: g_Config.VideoQuality = 10; WrecConfig_Save(&g_Config); break;
            case 430: g_Config.VideoQuality = 30; WrecConfig_Save(&g_Config); break;
            case 450: g_Config.VideoQuality = 50; WrecConfig_Save(&g_Config); break;
            case 470: g_Config.VideoQuality = 70; WrecConfig_Save(&g_Config); break;
            case 490: g_Config.VideoQuality = 90; WrecConfig_Save(&g_Config); break;
            case 499: g_Config.VideoQuality = 100; WrecConfig_Save(&g_Config); break;

            case 500: g_Config.VideoHeightLimit = 0; WrecConfig_Save(&g_Config); break;
            case 501: g_Config.VideoHeightLimit = 2160; WrecConfig_Save(&g_Config); break;
            case 502: g_Config.VideoHeightLimit = 1440; WrecConfig_Save(&g_Config); break;
            case 503: g_Config.VideoHeightLimit = 1080; WrecConfig_Save(&g_Config); break;
            case 504: g_Config.VideoHeightLimit = 720; WrecConfig_Save(&g_Config); break;
            case 16: // Open Last Recording
                {
                    wchar_t RecentFolder[MAX_PATH];
                    wchar_t RecentFile[MAX_PATH];
                    GetRecentRecordsFolder(RecentFolder, ARRAYSIZE(RecentFolder),
                                           RecentFile,   ARRAYSIZE(RecentFile));

                    // Build full path to the file
                    wchar_t FullPath[MAX_PATH];
                    if (RecentFile[0] != L'\0')
                    {
                        if (lstrcmpW(RecentFolder, L".") == 0)
                            wnsprintfW(FullPath, ARRAYSIZE(FullPath), L"%s", RecentFile);
                        else
                            wnsprintfW(FullPath, ARRAYSIZE(FullPath), L"%s\\%s", RecentFolder, RecentFile);

                        // Get absolute path (SHParseDisplayName requires it)
                        wchar_t AbsPath[MAX_PATH];
                        GetFullPathNameW(FullPath, ARRAYSIZE(AbsPath), AbsPath, NULL);

                        PIDLIST_ABSOLUTE pidl = NULL;
                        SFGAOF sfgao = 0;
                        if (SUCCEEDED(SHParseDisplayName(AbsPath, NULL, &pidl, 0, &sfgao)))
                        {
                            SHOpenFolderAndSelectItems(pidl, 0, NULL, 0);
                            CoTaskMemFree(pidl);
                        }
                        else
                        {
                            // File not found — just open the folder
                            ShellExecuteW(NULL, L"open", RecentFolder, NULL, NULL, SW_SHOWNORMAL);
                        }
                    }
                    else
                    {
                        ShellExecuteW(NULL, L"open", RecentFolder, NULL, NULL, SW_SHOWNORMAL);
                    }
                }
                break;
            default:
                if (id >= 100 && id < 116)
                {
                    if (!g_Recording)
                    {
                        g_SelectedDisplay = id - 100;
                    }
                }
                break;
            case 3: // Exit
                g_Running = false;
                break;
            }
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

    AppendMenuW(Tray->Menu, MF_GRAYED | MF_DISABLED, 0, L"winrec v" WREC_VERSION);
    AppendMenuW(Tray->Menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(Tray->Menu, MF_STRING, 10, L"Mode: Separate Files (Debug)");
    AppendMenuW(Tray->Menu, MF_STRING, 11, L"Mode: Multitrack");
    AppendMenuW(Tray->Menu, MF_STRING, 12, L"Mode: Mixed Stereo");
    AppendMenuW(Tray->Menu, MF_STRING, 13, L"Mode: Mixed Split (Mic L / System R)");
    AppendMenuW(Tray->Menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(Tray->Menu, MF_STRING, 14, L"Auto-start recording on launch");
    AppendMenuW(Tray->Menu, MF_STRING, 15, L"Start winrec with Windows");
    AppendMenuW(Tray->Menu, MF_STRING, 17, L"Record default devices only");
    AppendMenuW(Tray->Menu, MF_SEPARATOR, 0, NULL);

    HMENU VideoSettingsMenu = CreatePopupMenu();
    Tray->VideoSettingsMenu = VideoSettingsMenu;

    HMENU FpsMenu = CreatePopupMenu();
    AppendMenuW(FpsMenu, MF_STRING, 301, L"1 FPS");
    AppendMenuW(FpsMenu, MF_STRING, 303, L"3 FPS");
    AppendMenuW(FpsMenu, MF_STRING, 305, L"5 FPS");
    AppendMenuW(FpsMenu, MF_STRING, 310, L"10 FPS");
    AppendMenuW(FpsMenu, MF_STRING, 315, L"15 FPS");
    AppendMenuW(FpsMenu, MF_STRING, 330, L"30 FPS");
    AppendMenuW(FpsMenu, MF_STRING, 360, L"60 FPS");
    
    HMENU QualityMenu = CreatePopupMenu();
    AppendMenuW(QualityMenu, MF_STRING, 410, L"Very Low (Smallest File)");
    AppendMenuW(QualityMenu, MF_STRING, 430, L"Low");
    AppendMenuW(QualityMenu, MF_STRING, 450, L"Medium");
    AppendMenuW(QualityMenu, MF_STRING, 470, L"High");
    AppendMenuW(QualityMenu, MF_STRING, 490, L"Very High (Default)");
    AppendMenuW(QualityMenu, MF_STRING, 499, L"Ultra (Lossless-ish)");

    HMENU ResolutionMenu = CreatePopupMenu();
    Tray->ResolutionMenu = ResolutionMenu;

    AppendMenuW(VideoSettingsMenu, MF_POPUP, (UINT_PTR)ResolutionMenu, L"Resolution");
    AppendMenuW(VideoSettingsMenu, MF_POPUP, (UINT_PTR)FpsMenu, L"FPS");
    AppendMenuW(VideoSettingsMenu, MF_POPUP, (UINT_PTR)QualityMenu, L"Quality (VBR)");

    AppendMenuW(Tray->Menu, MF_POPUP, (UINT_PTR)VideoSettingsMenu, L"Video Settings");
    AppendMenuW(Tray->Menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(Tray->Menu, MF_STRING, 1, L"Start Recording");
    AppendMenuW(Tray->Menu, MF_STRING, 2, L"Stop Recording");
    AppendMenuW(Tray->Menu, MF_STRING, 16, L"Open Last Recording");
    AppendMenuW(Tray->Menu, MF_STRING, 3, L"Exit");

    Tray->IdleIcon = CreateDynamicIcon(false);
    Tray->RecordIcon = CreateDynamicIcon(true);

    Tray->IconData.cbSize = sizeof(NOTIFYICONDATAW);
    Tray->IconData.hWnd = Tray->Window;
    Tray->IconData.uID = 1;
    Tray->IconData.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    Tray->IconData.uCallbackMessage = WREC_TRAY_ICON;
    Tray->IconData.hIcon = Tray->IdleIcon;
    SAFE_WCSCOPY(Tray->IconData.szTip, WREC_TITLE L" (Idle)");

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
    if (Tray->IdleIcon)
    {
        DestroyIcon(Tray->IdleIcon);
        Tray->IdleIcon = NULL;
    }
    if (Tray->RecordIcon)
    {
        DestroyIcon(Tray->RecordIcon);
        Tray->RecordIcon = NULL;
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
    SAFE_WCSCOPY(Tray->IconData.szTip, Text);
    if (Tray->Visible)
    {
        Shell_NotifyIconW(NIM_MODIFY, &Tray->IconData);
    }
}

static HICON CreateDynamicIcon(bool Recording)
{
    int Width = GetSystemMetrics(SM_CXSMICON);
    int Height = GetSystemMetrics(SM_CYSMICON);

    HDC hdc = GetDC(NULL);
    HDC hMemDC = CreateCompatibleDC(hdc);
    HBITMAP hColorBmp = CreateCompatibleBitmap(hdc, Width, Height);
    HBITMAP hMonoMask = CreateBitmap(Width, Height, 1, 1, NULL);

    // 1. Draw color bitmap (XOR mask)
    HGDIOBJ hOldBmp = SelectObject(hMemDC, hColorBmp);
    RECT rc = {0, 0, Width, Height};
    HBRUSH hBgBrush = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(hMemDC, &rc, hBgBrush);
    DeleteObject(hBgBrush);

    HBRUSH hShapeBrush;
    if (Recording)
    {
        // Red square
        hShapeBrush = CreateSolidBrush(RGB(230, 20, 20));
        RECT sqRc = {2, 2, Width - 2, Height - 2};
        FillRect(hMemDC, &sqRc, hShapeBrush);
    }
    else
    {
        // Dark green circle
        hShapeBrush = CreateSolidBrush(RGB(0, 100, 0));
        HGDIOBJ hOldBrush = SelectObject(hMemDC, hShapeBrush);
        HPEN hPen = CreatePen(PS_SOLID, 1, RGB(0, 100, 0));
        HGDIOBJ hOldPen = SelectObject(hMemDC, hPen);
        Ellipse(hMemDC, 2, 2, Width - 2, Height - 2);
        SelectObject(hMemDC, hOldBrush);
        SelectObject(hMemDC, hOldPen);
        DeleteObject(hPen);
    }
    DeleteObject(hShapeBrush);

    // 2. Draw mask bitmap (AND mask: 1/white for transparent, 0/black for solid)
    SelectObject(hMemDC, hMonoMask);
    HBRUSH hWhiteBrush = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(hMemDC, &rc, hWhiteBrush);
    DeleteObject(hWhiteBrush);

    HBRUSH hBlackBrush = CreateSolidBrush(RGB(0, 0, 0));
    if (Recording)
    {
        RECT sqRc = {2, 2, Width - 2, Height - 2};
        FillRect(hMemDC, &sqRc, hBlackBrush);
    }
    else
    {
        HGDIOBJ hOldBrush = SelectObject(hMemDC, hBlackBrush);
        HPEN hBlackPen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
        HGDIOBJ hOldPen = SelectObject(hMemDC, hBlackPen);
        Ellipse(hMemDC, 2, 2, Width - 2, Height - 2);
        SelectObject(hMemDC, hOldBrush);
        SelectObject(hMemDC, hOldPen);
        DeleteObject(hBlackPen);
    }
    DeleteObject(hBlackBrush);

    SelectObject(hMemDC, hOldBmp);
    DeleteDC(hMemDC);
    ReleaseDC(NULL, hdc);

    ICONINFO ii = {0};
    ii.fIcon = TRUE;
    ii.xHotspot = 0;
    ii.yHotspot = 0;
    ii.hbmMask = hMonoMask;
    ii.hbmColor = hColorBmp;

    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hColorBmp);
    DeleteObject(hMonoMask);

    return hIcon;
}
