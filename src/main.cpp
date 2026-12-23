#include "Common.h"
#include "resource.h"
#include "core\Config.h"
#include "core\ShellUtils.h"
#include "ui\Theme.h"
#include "ui\MainWindow.h"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nCmdShow) {
    // 1. Enable Per-Monitor V2 DPI Awareness
    using fnSetProcessDpiAwarenessContext = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto pfnSetDpi = (fnSetProcessDpiAwarenessContext)GetProcAddress(
        GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext");
    if (pfnSetDpi) {
        pfnSetDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }

    // Clean up leftover .old backup from a previous in-app self-update
    {
        wchar_t selfPath[MAX_PATH] = { 0 };
        if (GetModuleFileNameW(nullptr, selfPath, MAX_PATH) > 0) {
            std::wstring oldBak = std::wstring(selfPath) + L".old";
            DeleteFileW(oldBak.c_str());
        }
    }

    // 2. Initialize OLE / COM
    HRESULT hr = OleInitialize(nullptr);
    if (FAILED(hr)) return 1;

    // 3. Load Configuration
    Config& cfg = Config::Get();
    cfg.Load();

    // Parse command line folder argument early
    std::wstring folderArg;
    std::wstring rawArg;
    int nArgs = 0;
    LPWSTR* szArglist = CommandLineToArgvW(GetCommandLineW(), &nArgs);
    if (szArglist && nArgs > 1) {
        for (int i = 1; i < nArgs; ++i) {
            std::wstring a = szArglist[i];
            while (!a.empty() && (a.front() == L' ' || a.front() == L'"')) a.erase(a.begin());
            while (!a.empty() && (a.back() == L' ' || a.back() == L'"')) a.pop_back();

            if (_wcsnicmp(a.c_str(), L"/select,", 8) == 0) {
                std::wstring sel = a.substr(8);
                while (!sel.empty() && (sel.front() == L' ' || sel.front() == L'"')) sel.erase(sel.begin());
                while (!sel.empty() && (sel.back() == L' ' || sel.back() == L'"')) sel.pop_back();
                if (!sel.empty()) {
                    rawArg = sel;
                } else if (i + 1 < nArgs) {
                    rawArg = szArglist[++i];
                }
            } else if (_wcsicmp(a.c_str(), L"/select") == 0) {
                if (i + 1 < nArgs) {
                    rawArg = szArglist[++i];
                }
            } else if (_wcsicmp(a.c_str(), L"/n") == 0 || _wcsicmp(a.c_str(), L"/e") == 0 ||
                       _wcsicmp(a.c_str(), L"/separate") == 0 || a == L",") {
                continue;
            } else if (!a.empty() && a.front() != L'/') {
                rawArg = a;
            }
        }
        LocalFree(szArglist);

        while (!rawArg.empty() && (rawArg.front() == L' ' || rawArg.front() == L'"')) rawArg.erase(rawArg.begin());
        while (!rawArg.empty() && (rawArg.back() == L' ' || rawArg.back() == L'"')) rawArg.pop_back();
        if (!rawArg.empty() && rawArg.find(L'%') != std::wstring::npos) {
            rawArg = Util::NormalizePath(rawArg);
        }

        if (PathFileExistsW(rawArg.c_str()) && !PathIsDirectoryW(rawArg.c_str())) {
            wchar_t dir[MAX_PATH];
            StringCchCopyW(dir, MAX_PATH, rawArg.c_str());
            PathRemoveFileSpecW(dir);
            folderArg = dir;
        } else {
            folderArg = rawArg;
        }
    }
    while (!folderArg.empty() && (folderArg.back() == L'"' || folderArg.back() == L' ')) folderArg.pop_back();
    while (!folderArg.empty() && folderArg.front() == L'"') folderArg.erase(folderArg.begin());
    if (folderArg.length() == 2 && folderArg[1] == L':') folderArg += L"\\";

    // Forward system settings, Control Panel applets, and non-file-manager invocations to system explorer
    if (ShellUtils::IsSystemSettingsOrControlPanel(rawArg) ||
        ShellUtils::IsSystemSettingsOrControlPanel(folderArg) ||
        (lpCmdLine && ShellUtils::IsSystemSettingsOrControlPanel(lpCmdLine))) {
        std::wstring forwardCmd = (lpCmdLine && wcslen(lpCmdLine) > 0) ? lpCmdLine : rawArg;
        ShellExecuteW(nullptr, L"open", L"explorer.exe", forwardCmd.c_str(), nullptr, SW_SHOWNORMAL);
        OleUninitialize();
        return 0;
    }

    if (!rawArg.empty()) {
        bool isDir = PathIsDirectoryW(rawArg.c_str()) != FALSE;
        bool isFile = (!isDir && PathFileExistsW(rawArg.c_str()) != FALSE);
        bool isSupported = (rawArg == L"This PC" || rawArg == L"此电脑" ||
                            rawArg.find(L"20D04FE0-3AEA-1069-A2D8-08002B30309D") != std::wstring::npos ||
                            rawArg.find(L"B2B4A4D1-2754-4140-A2EB-9A76D9D7CDC6") != std::wstring::npos ||
                            rawArg.find(L"\\\\") == 0 ||
                            ShellUtils::IsVirtualShellPath(rawArg));
        if (!isDir && !isFile && !isSupported) {
            std::wstring forwardCmd = (lpCmdLine && wcslen(lpCmdLine) > 0) ? lpCmdLine : rawArg;
            ShellExecuteW(nullptr, L"open", L"explorer.exe", forwardCmd.c_str(), nullptr, SW_SHOWNORMAL);
            OleUninitialize();
            return 0;
        }
    }

    if (folderArg.find(L"20D04FE0-3AEA-1069-A2D8-08002B30309D") != std::wstring::npos) {
        folderArg = L"This PC";
    }
    if (folderArg.find(L"B2B4A4D1-2754-4140-A2EB-9A76D9D7CDC6") != std::wstring::npos ||
        folderArg.find(L"b2b4a4d1-2754-4140-a2eb-9a76d9d7cdc6") != std::wstring::npos) {
        folderArg = L"\\\\wsl.localhost";
    }

    // 4. Single Instance / Explorer Replace Check & IPC
    HANDLE hMutex = nullptr;
    if (cfg.singleInstance || ShellUtils::IsExplorerReplaced()) {
        hMutex = CreateMutexW(nullptr, FALSE, L"Local\\NeoMDIE_SingleInstance_Mutex");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND hExisting = FindWindowW(L"NeoMDIE_MainWindow", nullptr);
            if (hExisting) {
                if (!folderArg.empty()) {
                    COPYDATASTRUCT cds;
                    cds.dwData = 1;
                    cds.cbData = (DWORD)((folderArg.length() + 1) * sizeof(wchar_t));
                    cds.lpData = (PVOID)folderArg.c_str();
                    SendMessageW(hExisting, WM_COPYDATA, 0, (LPARAM)&cds);
                } else {
                    SendMessageW(hExisting, WM_ACTIVATE_INSTANCE, 0, 0);
                }
                SetForegroundWindow(hExisting);
                if (hMutex) CloseHandle(hMutex);
                OleUninitialize();
                return 0;
            }
        }
    }

    // 5. Initialize Common Controls
    INITCOMMONCONTROLSEX icex = { sizeof(icex) };
    icex.dwICC = ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_COOL_CLASSES | ICC_USEREX_CLASSES;
    InitCommonControlsEx(&icex);

    // 6. Initialize Theme and Shell
    Theme::Get().Initialize();
    if (cfg.themeMode == 0) {
        Theme::Get().SetDarkMode(false);
    } else if (cfg.themeMode == 1) {
        Theme::Get().SetDarkMode(true);
    }
    ShellUtils::Initialize();
    if (ShellUtils::IsExplorerReplaced()) {
        ShellUtils::SetExplorerReplaced(true);
    }

    // 7. Create Main Window
    MainWindow mainWin;
    HWND hwnd = mainWin.Create(hInstance, nCmdShow, folderArg);
    if (!hwnd) {
        if (hMutex) CloseHandle(hMutex);
        OleUninitialize();
        return 1;
    }

    // 8. Dynamic Accelerators (Managed by MainWindow & Config)
    HACCEL hAccel = mainWin.GetAcceleratorTable();

    // 9. Message Loop
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        bool skipAccel = false;
        HWND hFocus = GetFocus();
        if (hFocus && msg.message >= WM_KEYFIRST && msg.message <= WM_KEYLAST) {
            WCHAR cls[32] = { 0 };
            GetClassNameW(hFocus, cls, 32);
            if (_wcsicmp(cls, L"Edit") == 0) {
                if (msg.wParam == VK_DELETE || msg.wParam == VK_BACK ||
                    msg.wParam == VK_LEFT || msg.wParam == VK_RIGHT ||
                    msg.wParam == VK_UP || msg.wParam == VK_DOWN ||
                    msg.wParam == VK_HOME || msg.wParam == VK_END ||
                    msg.wParam == VK_PRIOR || msg.wParam == VK_NEXT ||
                    msg.wParam == VK_ESCAPE || msg.wParam == VK_PROCESSKEY ||
                    (msg.wParam == VK_RETURN && GetKeyState(VK_MENU) >= 0)) {
                    skipAccel = true;
                } else if (GetKeyState(VK_CONTROL) < 0) {
                    if (msg.wParam == 'A' || msg.wParam == 'C' || msg.wParam == 'V' ||
                        msg.wParam == 'X' || msg.wParam == 'Z') {
                        skipAccel = true;
                    }
                }
            }
        }

        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && !skipAccel &&
            GetAncestor(msg.hwnd, GA_ROOT) == hwnd) {
            if (mainWin.DismissQuickPopupIfActive()) {
                continue;
            }
        }

        HACCEL curAccel = mainWin.GetAcceleratorTable();
        if (!curAccel) curAccel = hAccel;

        if (skipAccel || !curAccel || !TranslateAcceleratorW(hwnd, curAccel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (hMutex) CloseHandle(hMutex);
    Theme::Get().Shutdown();
    OleUninitialize();
    return (int)msg.wParam;
}
