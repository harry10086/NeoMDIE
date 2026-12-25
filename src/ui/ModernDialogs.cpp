#include "ModernDialogs.h"
#include "Theme.h"
#include "..\core\I18n.h"
#include "..\core\Config.h"
#include "..\resource.h"
#include <wininet.h>
#include <shellapi.h>
#include <windowsx.h>
#include <thread>
#include <atomic>
#include <memory>
#include <string>
#include <ctime>

#pragma comment(lib, "wininet.lib")

namespace ModernDialogs {

static const wchar_t* CURRENT_VERSION = L"v1.2.3";
static const wchar_t* REPO_URL = L"https://github.com/harry10086/NeoMDIE";
static const wchar_t* RELEASES_URL = L"https://github.com/harry10086/NeoMDIE/releases";
static const wchar_t* AUTHOR_URL = L"https://mianao.info";

static const wchar_t* ABOUT_CLASS = L"NeoMDIE_AboutDialog";
static const wchar_t* UPDATE_CLASS = L"NeoMDIE_UpdateDialog";

static const UINT WM_UPDATE_CHECK_DONE = WM_APP + 101;
static const UINT WM_UPDATE_DL_PROGRESS = WM_APP + 102;
static const UINT WM_UPDATE_DL_DONE = WM_APP + 103;

// Helper: Draw modern rounded button (supports Primary Accent style or Secondary Surface style)
static void DrawModernButton(LPDRAWITEMSTRUCT pdis, HWND hwndDlg, bool isPrimary) {
    if (!pdis) return;
    bool isDown = (pdis->itemState & ODS_SELECTED) != 0;
    bool isFocus = (pdis->itemState & ODS_FOCUS) != 0;
    bool isDark = Theme::Get().IsDarkMode();

    FillRect(pdis->hDC, &pdis->rcItem, Theme::Get().BrushBackground());

    COLORREF fillClr, borderClr, textClr;
    if (isPrimary) {
        COLORREF accent = Theme::Get().ClrAccent();
        fillClr = isDown ? RGB(
            (std::max)(0, (int)GetRValue(accent) - 25),
            (std::max)(0, (int)GetGValue(accent) - 25),
            (std::max)(0, (int)GetBValue(accent) - 25)) : accent;
        borderClr = fillClr;
        textClr = RGB(255, 255, 255);
    } else {
        fillClr = isDark ? (isDown ? RGB(58, 60, 66) : RGB(44, 46, 51))
                         : (isDown ? RGB(224, 228, 235) : RGB(243, 245, 248));
        borderClr = isDark ? (isFocus ? Theme::Get().ClrAccent() : RGB(70, 72, 78))
                           : (isFocus ? Theme::Get().ClrAccent() : RGB(208, 212, 220));
        textClr = Theme::Get().ClrTextPrimary();
    }

    int rad = Theme::Get().Scale(6, hwndDlg);
    Theme::DrawSmoothRoundRect(pdis->hDC, pdis->rcItem, rad, fillClr, borderClr, 1.0f);

    wchar_t btnText[128] = { 0 };
    GetWindowTextW(pdis->hwndItem, btnText, 128);
    SetBkMode(pdis->hDC, TRANSPARENT);
    SetTextColor(pdis->hDC, textClr);
    HFONT hFont = isPrimary ? Theme::Get().GetUIFontBold(hwndDlg) : Theme::Get().GetUIFont(hwndDlg);
    HGDIOBJ oldFont = SelectObject(pdis->hDC, hFont);
    DrawTextW(pdis->hDC, btnText, -1, &pdis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(pdis->hDC, oldFont);
}

static HWND CreateModernButton(HWND hwndParent, int id, const wchar_t* text, int x, int y, int w, int h) {
    return CreateWindowExW(
        0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
        x, y, w, h, hwndParent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
}

static void SizeAndCenterDialog(HWND hwndDlg, HWND hwndParent, int clientW, int clientH) {
    RECT rcWin = { 0, 0, clientW, clientH };
    DWORD style = (DWORD)GetWindowLongW(hwndDlg, GWL_STYLE);
    DWORD exStyle = (DWORD)GetWindowLongW(hwndDlg, GWL_EXSTYLE);
    AdjustWindowRectEx(&rcWin, style, FALSE, exStyle);
    int w = rcWin.right - rcWin.left;
    int h = rcWin.bottom - rcWin.top;

    RECT rcParent = { 0 };
    if (hwndParent && GetWindowRect(hwndParent, &rcParent)) {
        int px = rcParent.left + (rcParent.right - rcParent.left - w) / 2;
        int py = rcParent.top + (rcParent.bottom - rcParent.top - h) / 2;
        SetWindowPos(hwndDlg, nullptr, px, py, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
        int sx = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        int sy = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
        SetWindowPos(hwndDlg, nullptr, sx, sy, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

// ============================================================================
// 1. Modern About Dialog (Minimal & Clean: no redundant bottom buttons)
// ============================================================================
struct AboutState {
    HWND hwndParent = nullptr;
    HICON hAppIcon = nullptr;
    RECT rcAuthorLink = { 0 };
    RECT rcRepoLink = { 0 };
    bool hoverAuthor = false;
    bool hoverRepo = false;
};

static LRESULT CALLBACK AboutWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AboutState* st = (AboutState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_CREATE: {
        LPCREATESTRUCTW pcs = (LPCREATESTRUCTW)lParam;
        st = (AboutState*)pcs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);

        Theme::Get().ApplyToWindow(hwnd);
        int iconSz = Theme::Get().Scale(48, hwnd);
        st->hAppIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP_ICON),
                                         IMAGE_ICON, iconSz, iconSz, LR_DEFAULTCOLOR);
        return 0;
    }
    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, Theme::Get().BrushBackground());
        return 1;
    }
    case WM_MOUSEMOVE: {
        if (!st) break;
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        bool hA = PtInRect(&st->rcAuthorLink, pt) != FALSE;
        bool hR = PtInRect(&st->rcRepoLink, pt) != FALSE;
        if (hA != st->hoverAuthor || hR != st->hoverRepo) {
            st->hoverAuthor = hA;
            st->hoverRepo = hR;
            InvalidateRect(hwnd, &st->rcAuthorLink, FALSE);
            InvalidateRect(hwnd, &st->rcRepoLink, FALSE);
        }
        SetCursor(LoadCursorW(nullptr, (hA || hR) ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_LBUTTONUP: {
        if (!st) break;
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (PtInRect(&st->rcAuthorLink, pt)) {
            ShellExecuteW(nullptr, L"open", AUTHOR_URL, nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (PtInRect(&st->rcRepoLink, pt)) {
            ShellExecuteW(nullptr, L"open", REPO_URL, nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rcClient = { 0 };
        GetClientRect(hwnd, &rcClient);

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBM = CreateCompatibleBitmap(hdc, rcClient.right, rcClient.bottom);
        HGDIOBJ oldBM = SelectObject(memDC, memBM);

        FillRect(memDC, &rcClient, Theme::Get().BrushBackground());
        SetBkMode(memDC, TRANSPARENT);

        auto& i18n = I18n::Get();
        bool isDark = Theme::Get().IsDarkMode();
        int pad = Theme::Get().Scale(22, hwnd);
        int iconSz = Theme::Get().Scale(48, hwnd);

        // 1. Header: App Icon + Title + Subtitle + Version Pill
        if (st && st->hAppIcon) {
            DrawIconEx(memDC, pad, pad, st->hAppIcon, iconSz, iconSz, 0, nullptr, DI_NORMAL);
        }

        int textX = pad + iconSz + Theme::Get().Scale(16, hwnd);
        HFONT hTitleFont = CreateFontW(-Theme::Get().Scale(20, hwnd), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
        HFONT hUiFont = Theme::Get().GetUIFont(hwnd);
        HFONT hBoldFont = Theme::Get().GetUIFontBold(hwnd);

        HGDIOBJ oldFont = SelectObject(memDC, hTitleFont);
        SetTextColor(memDC, Theme::Get().ClrTextPrimary());
        RECT rcTitle = { textX, pad - Theme::Get().Scale(2, hwnd), rcClient.right - pad, pad + Theme::Get().Scale(26, hwnd) };
        DrawTextW(memDC, L"NeoMDIE", -1, &rcTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // Version pill right next to NeoMDIE
        SIZE szTitle = { 0 };
        GetTextExtentPoint32W(memDC, L"NeoMDIE", 7, &szTitle);
        int pillX = textX + szTitle.cx + Theme::Get().Scale(10, hwnd);
        int pillW = Theme::Get().Scale(104, hwnd);
        int pillH = Theme::Get().Scale(22, hwnd);
        int pillY = pad + Theme::Get().Scale(2, hwnd);
        RECT rcPill = { pillX, pillY, pillX + pillW, pillY + pillH };
        COLORREF pillBg = isDark ? RGB(28, 52, 78) : RGB(229, 241, 251);
        Theme::DrawSmoothRoundRect(memDC, rcPill, Theme::Get().Scale(11, hwnd), pillBg, Theme::Get().ClrAccent(), 1.0f);
        SelectObject(memDC, hBoldFont);
        SetTextColor(memDC, Theme::Get().ClrAccent());
        DrawTextW(memDC, L"v1.2.3 (x64)", -1, &rcPill, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        // Subtitle
        SelectObject(memDC, hUiFont);
        SetTextColor(memDC, Theme::Get().ClrTextSecondary());
        RECT rcSub = { textX, pad + Theme::Get().Scale(28, hwnd), rcClient.right - pad, pad + Theme::Get().Scale(48, hwnd) };
        DrawTextW(memDC, i18n.Pick(L"现代化原生 Win32 多标签多栏文件管理器",
                                   L"現代化原生 Win32 多分頁多欄檔案管理員",
                                   L"Modern Native Win32 Tabbed & Multi-Pane File Manager",
                                   L"モダン ネイティブ Win32 タブ＆マルチペイン ファイラー"),
                  -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // 2. Rounded Info Card (cleanly encloses all 5 rows)
        int cardTop = pad + iconSz + Theme::Get().Scale(18, hwnd);
        int cardBottom = rcClient.bottom - pad;
        RECT rcCard = { pad, cardTop, rcClient.right - pad, cardBottom };
        Theme::DrawSmoothRoundRect(memDC, rcCard, Theme::Get().Scale(8, hwnd),
                                   Theme::Get().ClrSurface(), Theme::Get().ClrBorder(), 1.0f);

        int innerX = rcCard.left + Theme::Get().Scale(16, hwnd);
        int valX = rcCard.left + Theme::Get().Scale(104, hwnd);
        int rowY = rcCard.top + Theme::Get().Scale(12, hwnd);
        int rowH = Theme::Get().Scale(28, hwnd);

        auto drawRow = [&](const wchar_t* label, const wchar_t* value, bool isLink, bool isHovered, RECT* outLinkRc) {
            SelectObject(memDC, hBoldFont);
            SetTextColor(memDC, Theme::Get().ClrTextSecondary());
            RECT rcLbl = { innerX, rowY, valX - Theme::Get().Scale(8, hwnd), rowY + rowH };
            DrawTextW(memDC, label, -1, &rcLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(memDC, hUiFont);
            SetTextColor(memDC, isLink ? Theme::Get().ClrAccent() : Theme::Get().ClrTextPrimary());
            RECT rcVal = { valX, rowY, rcCard.right - Theme::Get().Scale(16, hwnd), rowY + rowH };
            DrawTextW(memDC, value, -1, &rcVal, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            if (outLinkRc) {
                SIZE szVal = { 0 };
                GetTextExtentPoint32W(memDC, value, (int)wcslen(value), &szVal);
                *outLinkRc = { valX, rowY + Theme::Get().Scale(4, hwnd),
                               (std::min)((int)(valX + szVal.cx), (int)rcVal.right), rowY + rowH - Theme::Get().Scale(4, hwnd) };
                if (isHovered) {
                    HPEN hPen = CreatePen(PS_SOLID, 1, Theme::Get().ClrAccent());
                    HGDIOBJ oldP = SelectObject(memDC, hPen);
                    int lineY = rowY + rowH - Theme::Get().Scale(5, hwnd);
                    MoveToEx(memDC, outLinkRc->left, lineY, nullptr);
                    LineTo(memDC, outLinkRc->right, lineY);
                    SelectObject(memDC, oldP);
                    DeleteObject(hPen);
                }
            }
            rowY += rowH;
        };

        drawRow(i18n.Pick(L"作    者", L"作    者", L"Author", L"作者"), L"Harry (https://mianao.info)", true, st ? st->hoverAuthor : false, st ? &st->rcAuthorLink : nullptr);
        drawRow(i18n.Pick(L"开源仓库", L"開源倉庫", L"GitHub", L"GitHub"), L"https://github.com/harry10086/NeoMDIE", true, st ? st->hoverRepo : false, st ? &st->rcRepoLink : nullptr);
        drawRow(i18n.Pick(L"致敬经典", L"致敬經典", L"Inspired", L"リスペクト"), L"MDIE (Multiple Document Interface Explorer)", false, false, nullptr);
        drawRow(i18n.Pick(L"技术架构", L"技術架構", L"Tech", L"技術構成"), L"Pure C++17 / Native Win32 / Shell COM", false, false, nullptr);
        drawRow(i18n.Pick(L"开源协议", L"開源授權", L"License", L"ライセンス"), L"GNU General Public License v3 (GPLv3)", false, false, nullptr);

        SelectObject(memDC, oldFont);
        DeleteObject(hTitleFont);

        BitBlt(hdc, 0, 0, rcClient.right, rcClient.bottom, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBM);
        DeleteObject(memBM);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_KEYDOWN: {
        if (wParam == VK_ESCAPE || wParam == VK_RETURN) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (st && st->hAppIcon) {
            DestroyIcon(st->hAppIcon);
            st->hAppIcon = nullptr;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowAbout(HWND hwndParent) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = { sizeof(wc) };
    if (!GetClassInfoExW(hInst, ABOUT_CLASS, &wc)) {
        wc.lpfnWndProc = AboutWndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = ABOUT_CLASS;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = Theme::Get().BrushBackground();
        RegisterClassExW(&wc);
    }

    AboutState st;
    st.hwndParent = hwndParent;

    int clientW = Theme::Get().Scale(464, hwndParent);
    // 22 top + 48 header + 18 gap + (12 + 5*28 + 12 = 164) card + 22 bottom = 274
    int clientH = Theme::Get().Scale(274, hwndParent);

    HWND hwndDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, ABOUT_CLASS,
        I18n::Get().Pick(L"关于 NeoMDIE", L"關於 NeoMDIE", L"About NeoMDIE", L"NeoMDIE について"),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        0, 0, 100, 100, hwndParent, nullptr, hInst, &st);
    if (!hwndDlg) return;

    SizeAndCenterDialog(hwndDlg, hwndParent, clientW, clientH);
    EnableWindow(hwndParent, FALSE);
    ShowWindow(hwndDlg, SW_SHOW);
    UpdateWindow(hwndDlg);

    MSG msg;
    while (IsWindow(hwndDlg)) {
        BOOL gm = GetMessageW(&msg, nullptr, 0, 0);
        if (gm <= 0) {
            if (gm == 0) PostQuitMessage((int)msg.wParam);
            break;
        }
        if (!IsDialogMessageW(hwndDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(hwndParent, TRUE);
    SetForegroundWindow(hwndParent);
}

// ============================================================================
// 2. Modern Check for Updates Dialog (Minimal & Clean)
// ============================================================================
enum class UpdateCheckStatus {
    Checking,
    UpToDate,
    UpdateAvailable,
    Downloading,
    Error
};

struct UpdateCheckResult {
    UpdateCheckStatus status = UpdateCheckStatus::Error;
    std::wstring tagName;
    std::wstring htmlUrl = RELEASES_URL;
    std::wstring downloadUrl;
    std::wstring errorMsg;
};

struct UpdateDownloadProgress {
    int percent = -1;
    uint64_t downloaded = 0;
    uint64_t total = 0;
};

struct UpdateDownloadResult {
    bool success = false;
    bool cancelled = false;
    std::wstring tempExePath;
    std::wstring errorMsg;
};

struct UpdateDialogState {
    HWND hwndParent = nullptr;
    bool isAutoPrompt = false;
    bool isDownloadError = false;
    bool shouldExitForUpdate = false;
    UpdateCheckStatus status = UpdateCheckStatus::Checking;
    std::wstring tagName;
    std::wstring htmlUrl = RELEASES_URL;
    std::wstring downloadUrl;
    std::wstring detailMsg;
    int dlPercent = -1;
    uint64_t dlBytes = 0;
    uint64_t dlTotalBytes = 0;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
    std::shared_ptr<std::atomic<bool>> cancelDownload = std::make_shared<std::atomic<bool>>(false);

    HWND hBtnPrimary = nullptr;
    HWND hBtnSecondary = nullptr;
    HWND hBtnSkip = nullptr;
};

static std::wstring BuildDefaultExeDownloadUrl(const std::wstring& tagName) {
    if (tagName.empty()) return L"";
    return L"https://github.com/harry10086/NeoMDIE/releases/download/" + tagName + L"/NeoMDIE.exe";
}

static std::string ExtractExeDownloadUrlFromJson(const std::string& json) {
    const std::string key = "\"browser_download_url\":";
    size_t pos = 0;
    while ((pos = json.find(key, pos)) != std::string::npos) {
        size_t start = json.find('"', pos + key.size());
        if (start == std::string::npos) break;
        size_t end = json.find('"', start + 1);
        if (end == std::string::npos) break;
        std::string url = json.substr(start + 1, end - start - 1);
        std::string lower = url;
        for (char& c : lower) {
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        }
        const std::string suffix = "/neomdie.exe";
        if (lower.size() >= suffix.size() &&
            lower.compare(lower.size() - suffix.size(), suffix.size(), suffix) == 0) {
            return url;
        }
        pos = end + 1;
    }
    return "";
}

static bool ParseSemVer(const std::wstring& tag, int& maj, int& min, int& pat) {
    maj = min = pat = 0;
    if (tag.empty()) return false;
    size_t i = 0;
    while (i < tag.size() && (tag[i] == L'v' || tag[i] == L'V' || tag[i] == L' ')) ++i;
    int parts[3] = { 0, 0, 0 };
    int p = 0;
    bool anyDigit = false;
    for (; i < tag.size() && p < 3; ++i) {
        wchar_t ch = tag[i];
        if (ch >= L'0' && ch <= L'9') {
            parts[p] = parts[p] * 10 + (ch - L'0');
            anyDigit = true;
        } else if (ch == L'.') {
            ++p;
        } else {
            break;
        }
    }
    maj = parts[0];
    min = parts[1];
    pat = parts[2];
    return anyDigit;
}

static bool IsRemoteVersionNewer(const std::wstring& remoteTag, const std::wstring& currentTag) {
    int rMaj = 0, rMin = 0, rPat = 0;
    int cMaj = 0, cMin = 0, cPat = 0;
    if (!ParseSemVer(remoteTag, rMaj, rMin, rPat) || !ParseSemVer(currentTag, cMaj, cMin, cPat)) {
        return !remoteTag.empty() && remoteTag != currentTag;
    }
    if (rMaj != cMaj) return rMaj > cMaj;
    if (rMin != cMin) return rMin > cMin;
    return rPat > cPat;
}

static bool QueryLatestReleaseViaRedirect(HINTERNET hInternet, std::wstring& outTag, std::wstring& outUrl) {
    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE;
    HINTERNET hUrl = InternetOpenUrlW(hInternet,
        L"https://github.com/harry10086/NeoMDIE/releases/latest",
        L"User-Agent: NeoMDIE-UpdateChecker\r\n",
        (DWORD)-1, flags, 0);
    if (!hUrl) return false;

    wchar_t finalUrl[1024] = { 0 };
    DWORD urlLen = sizeof(finalUrl);
    bool ok = false;
    if (InternetQueryOptionW(hUrl, INTERNET_OPTION_URL, finalUrl, &urlLen) && finalUrl[0] != L'\0') {
        std::wstring urlStr(finalUrl);
        const std::wstring marker = L"/releases/tag/";
        size_t pos = urlStr.find(marker);
        if (pos != std::wstring::npos) {
            size_t start = pos + marker.size();
            size_t end = urlStr.find_first_of(L"?#/", start);
            std::wstring tag = (end == std::wstring::npos) ? urlStr.substr(start) : urlStr.substr(start, end - start);
            if (!tag.empty()) {
                outTag = tag;
                outUrl = urlStr;
                ok = true;
            }
        }
    }
    InternetCloseHandle(hUrl);
    return ok;
}

static UpdateCheckResult QueryLatestReleaseFromGitHub(const std::wstring& errInit, const std::wstring& errConnect) {
    UpdateCheckResult res;
    HINTERNET hInternet = InternetOpenW(L"NeoMDIE-UpdateChecker", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!hInternet) {
        res.status = UpdateCheckStatus::Error;
        res.errorMsg = errInit;
        return res;
    }
    DWORD timeoutMs = 8000;
    InternetSetOptionW(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
    InternetSetOptionW(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeoutMs, sizeof(timeoutMs));

    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE;
    HINTERNET hUrl = InternetOpenUrlW(hInternet,
        L"https://api.github.com/repos/harry10086/NeoMDIE/releases/latest",
        L"User-Agent: NeoMDIE-UpdateChecker\r\nAccept: application/vnd.github.v3+json\r\n",
        (DWORD)-1, flags, 0);
    if (hUrl) {
        DWORD statusCode = 0;
        DWORD statusLen = sizeof(statusCode);
        HttpQueryInfoW(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &statusCode, &statusLen, nullptr);
        if (statusCode == 200) {
            std::string json;
            char buffer[2048];
            DWORD bytesRead = 0;
            while (InternetReadFile(hUrl, buffer, sizeof(buffer) - 1, &bytesRead) && bytesRead > 0) {
                buffer[bytesRead] = '\0';
                json.append(buffer, bytesRead);
            }

            std::string tagName;
            size_t tagPos = json.find("\"tag_name\":");
            if (tagPos != std::string::npos) {
                size_t start = json.find("\"", tagPos + 11);
                if (start != std::string::npos) {
                    size_t end = json.find("\"", start + 1);
                    if (end != std::string::npos) {
                        tagName = json.substr(start + 1, end - start - 1);
                    }
                }
            }

            std::string htmlUrl = "https://github.com/harry10086/NeoMDIE/releases";
            size_t urlPos = json.find("\"html_url\":");
            if (urlPos != std::string::npos) {
                size_t start = json.find("\"", urlPos + 11);
                if (start != std::string::npos) {
                    size_t end = json.find("\"", start + 1);
                    if (end != std::string::npos) {
                        htmlUrl = json.substr(start + 1, end - start - 1);
                    }
                }
            }

            res.tagName = Util::Utf8ToWide(tagName);
            res.htmlUrl = Util::Utf8ToWide(htmlUrl);
            std::string exeUrl = ExtractExeDownloadUrlFromJson(json);
            if (!exeUrl.empty()) {
                res.downloadUrl = Util::Utf8ToWide(exeUrl);
            }
        }
        InternetCloseHandle(hUrl);
    }

    // Fallback: if GitHub API is rate-limited (403/429) or failed, resolve via github.com/releases/latest redirect
    if (res.tagName.empty()) {
        QueryLatestReleaseViaRedirect(hInternet, res.tagName, res.htmlUrl);
    }
    if (res.downloadUrl.empty() && !res.tagName.empty()) {
        res.downloadUrl = BuildDefaultExeDownloadUrl(res.tagName);
    }
    InternetCloseHandle(hInternet);

    if (res.tagName.empty()) {
        res.status = UpdateCheckStatus::Error;
        res.errorMsg = errConnect;
    } else if (IsRemoteVersionNewer(res.tagName, CURRENT_VERSION)) {
        res.status = UpdateCheckStatus::UpdateAvailable;
    } else {
        res.status = UpdateCheckStatus::UpToDate;
    }
    return res;
}

static void StartAsyncUpdateCheck(HWND hwndDlg, std::shared_ptr<std::atomic<bool>> alive) {
    std::wstring errInit = I18n::Get().Pick(
        L"无法初始化网络连接，请检查系统网络设置。",
        L"無法初始化網路連線，請檢查系統網路設定。",
        L"Failed to initialize internet connection.",
        L"ネットワーク接続の初期化に失敗しました。");
    std::wstring errConnect = I18n::Get().Pick(
        L"无法连接到 GitHub 服务器，请稍后重试或访问 Releases。",
        L"無法連線至 GitHub 伺服器，請稍後重試或前往 Releases。",
        L"Unable to connect to GitHub. Retry or open Releases.",
        L"GitHub サーバーに接続できません。後でもう一度お試しください。");
    std::thread([hwndDlg, alive, errInit, errConnect]() {
        auto* pRes = new UpdateCheckResult(QueryLatestReleaseFromGitHub(errInit, errConnect));
        if (alive->load() && IsWindow(hwndDlg)) {
            PostMessageW(hwndDlg, WM_UPDATE_CHECK_DONE, 0, (LPARAM)pRes);
        } else {
            delete pRes;
        }
    }).detach();
}

static bool VerifyDownloadedPE(const std::wstring& filePath) {
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER fileSize = { 0 };
    bool ok = false;
    if (GetFileSizeEx(hFile, &fileSize) && fileSize.QuadPart >= 200 * 1024 && fileSize.QuadPart <= 100 * 1024 * 1024) {
        IMAGE_DOS_HEADER dosHdr = { 0 };
        DWORD bytesRead = 0;
        if (ReadFile(hFile, &dosHdr, sizeof(dosHdr), &bytesRead, nullptr) &&
            bytesRead == sizeof(dosHdr) &&
            dosHdr.e_magic == IMAGE_DOS_SIGNATURE &&
            dosHdr.e_lfanew >= (LONG)sizeof(IMAGE_DOS_HEADER) &&
            (LONGLONG)dosHdr.e_lfanew + 4 <= fileSize.QuadPart) {
            LARGE_INTEGER pos = { 0 };
            pos.QuadPart = dosHdr.e_lfanew;
            DWORD peSig = 0;
            if (SetFilePointerEx(hFile, pos, nullptr, FILE_BEGIN) &&
                ReadFile(hFile, &peSig, sizeof(peSig), &bytesRead, nullptr) &&
                bytesRead == sizeof(peSig) &&
                peSig == IMAGE_NT_SIGNATURE) {
                ok = true;
            }
        }
    }
    CloseHandle(hFile);
    return ok;
}

static std::wstring EscapePowerShellSingleQuoted(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 8);
    for (wchar_t ch : s) {
        if (ch == L'\'') out += L"''";
        else out += ch;
    }
    return out;
}

static bool ApplyUpdateAndTriggerRestart(const std::wstring& tempExePath, std::wstring& outErr) {
    auto& i18n = I18n::Get();
    wchar_t curExeBuf[MAX_PATH] = { 0 };
    if (GetModuleFileNameW(nullptr, curExeBuf, MAX_PATH) == 0) {
        outErr = i18n.Pick(L"无法获取当前程序路径。", L"無法取得目前程式路徑。", L"Failed to resolve current executable path.", L"実行ファイルのパスを取得できませんでした。");
        return false;
    }
    std::wstring curExe(curExeBuf);
    std::wstring oldExe = curExe + L".old";

    // Exit-first + retry-replace via a hidden helper process:
    // Avoids MoveFileExW failures when Windows Defender / AV / shell holds a non-delete-shared handle
    // on the running NeoMDIE.exe. The current process exits immediately after spawning the helper;
    // the helper waits for this PID to exit, retries replacing curExe with tempExePath, and relaunches curExe.
    DWORD pid = GetCurrentProcessId();
    std::wstring psCur = EscapePowerShellSingleQuoted(curExe);
    std::wstring psTmp = EscapePowerShellSingleQuoted(tempExePath);
    std::wstring psOld = EscapePowerShellSingleQuoted(oldExe);

    std::wstring psScript =
        L"$cur='" + psCur + L"';$tmp='" + psTmp + L"';$old='" + psOld + L"';"
        L"$dir=Split-Path -Parent $cur;"
        L"Wait-Process -Id " + std::to_wstring(pid) + L" -Timeout 30 -ErrorAction SilentlyContinue;"
        L"Start-Sleep -Milliseconds 300;"
        L"Remove-Item -LiteralPath $old -Force -ErrorAction SilentlyContinue;"
        L"for($i=0;$i -lt 30;$i++){"
            L"try{"
                L"if(Test-Path -LiteralPath $cur){try{(Get-Item -LiteralPath $cur -Force).Attributes='Normal'}catch{}}"
                L"Move-Item -LiteralPath $tmp -Destination $cur -Force -ErrorAction Stop;"
                L"break"
            L"}catch{"
                L"try{"
                    L"Copy-Item -LiteralPath $tmp -Destination $cur -Force -ErrorAction Stop;"
                    L"Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue;"
                    L"break"
                L"}catch{"
                    L"Start-Sleep -Milliseconds 300"
                L"}"
            L"}"
        L"};"
        L"Start-Process -FilePath $cur -WorkingDirectory $dir";

    std::wstring cmdLine = L"powershell.exe -NoProfile -NonInteractive -WindowStyle Hidden -Command \"" + psScript + L"\"";

    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = { 0 };
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');
    if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }

    // Fallback to a temporary .cmd helper script if PowerShell is unavailable
    wchar_t tempDir[MAX_PATH] = { 0 };
    if (GetTempPathW(MAX_PATH, tempDir) > 0) {
        std::wstring batPath = std::wstring(tempDir) + L"neomdie_update_" + std::to_wstring(pid) + L".cmd";
        HANDLE hBat = CreateFileW(batPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hBat != INVALID_HANDLE_VALUE) {
            std::wstring scriptW =
                L"@echo off\r\n"
                L"chcp 65001 >nul\r\n"
                L"set PID=" + std::to_wstring(pid) + L"\r\n"
                L"set TMPEXE=" + tempExePath + L"\r\n"
                L"set CUREXE=" + curExe + L"\r\n"
                L"for /L %%i in (1,1,60) do (\r\n"
                L"  tasklist /FI \"PID eq %PID%\" 2>nul | find \"%PID%\" >nul || goto replace\r\n"
                L"  ping -n 2 127.0.0.1 >nul\r\n"
                L")\r\n"
                L":replace\r\n"
                L"del /f /q \"%CUREXE%.old\" >nul 2>&1\r\n"
                L"for /L %%j in (1,1,30) do (\r\n"
                L"  attrib -r \"%CUREXE%\" >nul 2>&1\r\n"
                L"  move /y \"%TMPEXE%\" \"%CUREXE%\" >nul 2>&1 && goto launch\r\n"
                L"  copy /y \"%TMPEXE%\" \"%CUREXE%\" >nul 2>&1 && (del /f /q \"%TMPEXE%\" >nul 2>&1 & goto launch)\r\n"
                L"  ping -n 2 127.0.0.1 >nul\r\n"
                L")\r\n"
                L":launch\r\n"
                L"start \"\" \"%CUREXE%\"\r\n"
                L"del \"%~f0\" >nul 2>&1\r\n";
            std::string scriptA = Util::WideToUtf8(scriptW);
            DWORD written = 0;
            WriteFile(hBat, scriptA.data(), (DWORD)scriptA.size(), &written, nullptr);
            CloseHandle(hBat);

            std::wstring fallbackCmd = L"cmd.exe /c \"" + batPath + L"\"";
            std::vector<wchar_t> fbBuf(fallbackCmd.begin(), fallbackCmd.end());
            fbBuf.push_back(L'\0');
            if (CreateProcessW(nullptr, fbBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                return true;
            }
        }
    }

    outErr = i18n.Pick(L"无法启动更新替换进程，请前往 Releases 手动下载替换。", L"無法啟動更新取代程序，請前往 Releases 手動下載取代。", L"Failed to launch updater helper. Please download manually from Releases.", L"更新置換プロセスを起動できませんでした。Releases から手動で更新してください。");
    return false;
}

static void StartAsyncUpdateDownload(HWND hwndDlg,
                                     const std::wstring& downloadUrl,
                                     std::shared_ptr<std::atomic<bool>> alive,
                                     std::shared_ptr<std::atomic<bool>> cancelToken) {
    auto& i18n = I18n::Get();
    std::wstring errNoWrite = i18n.Pick(
        L"程序目录无写入权限，无法自动覆盖更新，请手动下载。",
        L"程式目錄無寫入權限，無法自動覆蓋更新，請手動下載。",
        L"No write permission in app directory. Please download manually.",
        L"アプリ フォルダーに書き込み権限がありません。手動でダウンロードしてください。");
    std::wstring errNet = i18n.Pick(
        L"下载更新失败，请检查网络后重试或前往 Releases 手动下载。",
        L"下載更新失敗，請檢查網路後重試或前往 Releases 手動下載。",
        L"Download failed. Retry or open Releases to download manually.",
        L"ダウンロードに失敗しました。再試行するか Releases から手動取得してください。");
    std::wstring errInvalid = i18n.Pick(
        L"下载的文件校验失败，已自动丢弃，请重试或手动下载。",
        L"下載的檔案驗證失敗，已自動丟棄，請重試或手動下載。",
        L"Downloaded file failed integrity check. Please retry or download manually.",
        L"ダウンロードしたファイルの検証に失敗しました。再試行してください。");

    std::thread([hwndDlg, downloadUrl, alive, cancelToken, errNoWrite, errNet, errInvalid]() {
        auto* pDone = new UpdateDownloadResult();

        wchar_t curExeBuf[MAX_PATH] = { 0 };
        if (GetModuleFileNameW(nullptr, curExeBuf, MAX_PATH) == 0) {
            pDone->errorMsg = errNoWrite;
            if (alive->load() && IsWindow(hwndDlg)) {
                PostMessageW(hwndDlg, WM_UPDATE_DL_DONE, 0, (LPARAM)pDone);
            } else {
                delete pDone;
            }
            return;
        }
        std::wstring tempPath = std::wstring(curExeBuf) + L".update";
        DeleteFileW(tempPath.c_str());

        HANDLE hFile = CreateFileW(tempPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) {
            pDone->errorMsg = errNoWrite;
            if (alive->load() && IsWindow(hwndDlg)) {
                PostMessageW(hwndDlg, WM_UPDATE_DL_DONE, 0, (LPARAM)pDone);
            } else {
                delete pDone;
            }
            return;
        }

        HINTERNET hInternet = InternetOpenW(L"NeoMDIE-Updater", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
        if (!hInternet) {
            CloseHandle(hFile);
            DeleteFileW(tempPath.c_str());
            pDone->errorMsg = errNet;
            if (alive->load() && IsWindow(hwndDlg)) {
                PostMessageW(hwndDlg, WM_UPDATE_DL_DONE, 0, (LPARAM)pDone);
            } else {
                delete pDone;
            }
            return;
        }

        DWORD timeoutMs = 15000;
        InternetSetOptionW(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
        InternetSetOptionW(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeoutMs, sizeof(timeoutMs));

        DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE;
        HINTERNET hUrl = InternetOpenUrlW(hInternet, downloadUrl.c_str(),
            L"User-Agent: NeoMDIE-Updater\r\n", (DWORD)-1, flags, 0);
        bool downloadOk = false;
        if (hUrl) {
            DWORD statusCode = 0;
            DWORD statusLen = sizeof(statusCode);
            HttpQueryInfoW(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &statusCode, &statusLen, nullptr);
            if (statusCode == 200) {
                uint64_t totalBytes = 0;
                wchar_t lenBuf[64] = { 0 };
                DWORD lenBufSize = sizeof(lenBuf);
                if (HttpQueryInfoW(hUrl, HTTP_QUERY_CONTENT_LENGTH, lenBuf, &lenBufSize, nullptr)) {
                    totalBytes = _wcstoui64(lenBuf, nullptr, 10);
                }

                std::vector<char> chunk(32768);
                uint64_t downloaded = 0;
                ULONGLONG lastUiTick = 0;
                bool writeErr = false;

                while (!cancelToken->load()) {
                    DWORD bytesRead = 0;
                    if (!InternetReadFile(hUrl, chunk.data(), (DWORD)chunk.size(), &bytesRead)) {
                        writeErr = true;
                        break;
                    }
                    if (bytesRead == 0) {
                        downloadOk = true;
                        break;
                    }
                    DWORD written = 0;
                    if (!WriteFile(hFile, chunk.data(), bytesRead, &written, nullptr) || written != bytesRead) {
                        writeErr = true;
                        break;
                    }
                    downloaded += bytesRead;

                    ULONGLONG now = GetTickCount64();
                    if (now - lastUiTick >= 80 || (totalBytes > 0 && downloaded >= totalBytes)) {
                        lastUiTick = now;
                        if (alive->load() && IsWindow(hwndDlg)) {
                            auto* prog = new UpdateDownloadProgress();
                            prog->downloaded = downloaded;
                            prog->total = totalBytes;
                            prog->percent = (totalBytes > 0) ? (int)((downloaded * 100) / totalBytes) : -1;
                            if (prog->percent > 100) prog->percent = 100;
                            if (!PostMessageW(hwndDlg, WM_UPDATE_DL_PROGRESS, 0, (LPARAM)prog)) {
                                delete prog;
                            }
                        }
                    }
                }
                if (writeErr) downloadOk = false;
            }
            InternetCloseHandle(hUrl);
        }
        InternetCloseHandle(hInternet);
        CloseHandle(hFile);

        if (cancelToken->load()) {
            DeleteFileW(tempPath.c_str());
            pDone->cancelled = true;
        } else if (!downloadOk) {
            DeleteFileW(tempPath.c_str());
            pDone->errorMsg = errNet;
        } else if (!VerifyDownloadedPE(tempPath)) {
            DeleteFileW(tempPath.c_str());
            pDone->errorMsg = errInvalid;
        } else {
            pDone->success = true;
            pDone->tempExePath = tempPath;
        }

        if (alive->load() && IsWindow(hwndDlg)) {
            if (!PostMessageW(hwndDlg, WM_UPDATE_DL_DONE, 0, (LPARAM)pDone)) {
                delete pDone;
            }
        } else {
            if (!pDone->tempExePath.empty()) {
                DeleteFileW(pDone->tempExePath.c_str());
            }
            delete pDone;
        }
    }).detach();
}

static void LayoutUpdateButtons(HWND hwnd, UpdateDialogState* st) {
    if (!st) return;
    auto& i18n = I18n::Get();
    RECT rcClient = { 0 };
    GetClientRect(hwnd, &rcClient);
    int cw = rcClient.right - rcClient.left;
    int pad = Theme::Get().Scale(22, hwnd);
    int btnH = Theme::Get().Scale(32, hwnd);
    int btnY = rcClient.bottom - pad - btnH;
    int gap = Theme::Get().Scale(10, hwnd);

    if (st->hBtnSkip) {
        ShowWindow(st->hBtnSkip, SW_HIDE);
    }

    if (st->status == UpdateCheckStatus::Checking) {
        ShowWindow(st->hBtnSecondary, SW_HIDE);
        ShowWindow(st->hBtnPrimary, SW_HIDE);
    } else if (st->status == UpdateCheckStatus::Downloading) {
        ShowWindow(st->hBtnPrimary, SW_HIDE);
        ShowWindow(st->hBtnSecondary, SW_SHOW);
        int btnW = Theme::Get().Scale(116, hwnd);
        SetWindowTextW(st->hBtnSecondary, i18n.Pick(L"取消下载", L"取消下載", L"Cancel", L"キャンセル"));
        MoveWindow(st->hBtnSecondary, (cw - btnW) / 2, btnY, btnW, btnH, TRUE);
    } else if (st->status == UpdateCheckStatus::UpToDate) {
        ShowWindow(st->hBtnPrimary, SW_HIDE);
        ShowWindow(st->hBtnSecondary, SW_SHOW);
        int btnW = Theme::Get().Scale(136, hwnd);
        SetWindowTextW(st->hBtnSecondary, i18n.Pick(L"访问 Releases", L"前往 Releases", L"Open Releases", L"Releases を開く"));
        MoveWindow(st->hBtnSecondary, (cw - btnW) / 2, btnY, btnW, btnH, TRUE);
    } else if (st->status == UpdateCheckStatus::UpdateAvailable) {
        if (st->isAutoPrompt && st->hBtnSkip) {
            ShowWindow(st->hBtnSkip, SW_SHOW);
            ShowWindow(st->hBtnSecondary, SW_SHOW);
            ShowWindow(st->hBtnPrimary, SW_SHOW);
            int wSkip = Theme::Get().Scale(116, hwnd);
            int wLater = Theme::Get().Scale(102, hwnd);
            int wDown = Theme::Get().Scale(116, hwnd);
            int totalW = wSkip + gap + wLater + gap + wDown;
            int startX = (cw - totalW) / 2;
            SetWindowTextW(st->hBtnSkip, i18n.Pick(L"跳过此版本", L"略過此版本", L"Skip Version", L"スキップ"));
            SetWindowTextW(st->hBtnSecondary, i18n.Pick(L"稍后提醒", L"稍後提醒", L"Remind Later", L"後で通知"));
            SetWindowTextW(st->hBtnPrimary, i18n.Pick(L"立即更新", L"立即更新", L"Update Now", L"今すぐ更新"));
            MoveWindow(st->hBtnSkip, startX, btnY, wSkip, btnH, TRUE);
            MoveWindow(st->hBtnSecondary, startX + wSkip + gap, btnY, wLater, btnH, TRUE);
            MoveWindow(st->hBtnPrimary, startX + wSkip + gap + wLater + gap, btnY, wDown, btnH, TRUE);
        } else {
            ShowWindow(st->hBtnSecondary, SW_SHOW);
            ShowWindow(st->hBtnPrimary, SW_SHOW);
            int w1 = Theme::Get().Scale(128, hwnd);
            int w2 = Theme::Get().Scale(128, hwnd);
            int startX = (cw - (w1 + gap + w2)) / 2;
            SetWindowTextW(st->hBtnSecondary, i18n.Pick(L"打开 Releases", L"開啟 Releases", L"Open Releases", L"Releases を開く"));
            MoveWindow(st->hBtnSecondary, startX, btnY, w1, btnH, TRUE);
            SetWindowTextW(st->hBtnPrimary, i18n.Pick(L"立即更新", L"立即更新", L"Update Now", L"今すぐ更新"));
            MoveWindow(st->hBtnPrimary, startX + w1 + gap, btnY, w2, btnH, TRUE);
        }
    } else { // Error: centered pair [Retry] [Open Releases]
        ShowWindow(st->hBtnSecondary, SW_SHOW);
        ShowWindow(st->hBtnPrimary, SW_SHOW);
        int w1 = Theme::Get().Scale(108, hwnd);
        int w2 = Theme::Get().Scale(132, hwnd);
        int startX = (cw - (w1 + gap + w2)) / 2;
        SetWindowTextW(st->hBtnSecondary, st->isDownloadError
            ? i18n.Pick(L"重试更新", L"重試更新", L"Retry Update", L"再試行")
            : i18n.Pick(L"重试", L"重試", L"Retry", L"再試行"));
        MoveWindow(st->hBtnSecondary, startX, btnY, w1, btnH, TRUE);
        SetWindowTextW(st->hBtnPrimary, i18n.Pick(L"打开 Releases", L"開啟 Releases", L"Open Releases", L"Releases を開く"));
        MoveWindow(st->hBtnPrimary, startX + w1 + gap, btnY, w2, btnH, TRUE);
    }
}

static LRESULT CALLBACK UpdateWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    UpdateDialogState* st = (UpdateDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_CREATE: {
        LPCREATESTRUCTW pcs = (LPCREATESTRUCTW)lParam;
        st = (UpdateDialogState*)pcs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);

        Theme::Get().ApplyToWindow(hwnd);
        st->hBtnSkip = CreateModernButton(hwnd, 2002, L"", 0, 0, 0, 0);
        st->hBtnSecondary = CreateModernButton(hwnd, 2001, L"", 0, 0, 0, 0);
        st->hBtnPrimary = CreateModernButton(hwnd, IDOK, L"", 0, 0, 0, 0);
        LayoutUpdateButtons(hwnd, st);
        if (!st->isAutoPrompt) {
            StartAsyncUpdateCheck(hwnd, st->alive);
        }
        return 0;
    }
    case WM_SIZE: {
        LayoutUpdateButtons(hwnd, st);
        return 0;
    }
    case WM_UPDATE_CHECK_DONE: {
        UpdateCheckResult* pRes = (UpdateCheckResult*)lParam;
        if (pRes && st) {
            st->isDownloadError = false;
            st->status = pRes->status;
            st->tagName = pRes->tagName;
            st->htmlUrl = pRes->htmlUrl.empty() ? RELEASES_URL : pRes->htmlUrl;
            st->downloadUrl = pRes->downloadUrl.empty() ? BuildDefaultExeDownloadUrl(pRes->tagName) : pRes->downloadUrl;
            st->detailMsg = pRes->errorMsg;
            LayoutUpdateButtons(hwnd, st);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        delete pRes;
        return 0;
    }
    case WM_UPDATE_DL_PROGRESS: {
        auto* pProg = (UpdateDownloadProgress*)lParam;
        if (pProg && st && st->status == UpdateCheckStatus::Downloading) {
            st->dlPercent = pProg->percent;
            st->dlBytes = pProg->downloaded;
            st->dlTotalBytes = pProg->total;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        delete pProg;
        return 0;
    }
    case WM_UPDATE_DL_DONE: {
        auto* pDone = (UpdateDownloadResult*)lParam;
        if (pDone && st) {
            if (pDone->cancelled) {
                st->status = UpdateCheckStatus::UpdateAvailable;
                st->isDownloadError = false;
                LayoutUpdateButtons(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (pDone->success) {
                std::wstring applyErr;
                if (ApplyUpdateAndTriggerRestart(pDone->tempExePath, applyErr)) {
                    st->shouldExitForUpdate = true;
                    DestroyWindow(hwnd);
                } else {
                    DeleteFileW(pDone->tempExePath.c_str());
                    st->status = UpdateCheckStatus::Error;
                    st->isDownloadError = true;
                    st->detailMsg = applyErr;
                    LayoutUpdateButtons(hwnd, st);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else {
                st->status = UpdateCheckStatus::Error;
                st->isDownloadError = true;
                st->detailMsg = pDone->errorMsg;
                LayoutUpdateButtons(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        } else if (pDone && !pDone->tempExePath.empty()) {
            DeleteFileW(pDone->tempExePath.c_str());
        }
        delete pDone;
        return 0;
    }
    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, Theme::Get().BrushBackground());
        return 1;
    }
    case WM_DRAWITEM: {
        LPDRAWITEMSTRUCT pdis = (LPDRAWITEMSTRUCT)lParam;
        if (pdis) {
            DrawModernButton(pdis, hwnd, pdis->CtlID == IDOK);
            return TRUE;
        }
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rcClient = { 0 };
        GetClientRect(hwnd, &rcClient);

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBM = CreateCompatibleBitmap(hdc, rcClient.right, rcClient.bottom);
        HGDIOBJ oldBM = SelectObject(memDC, memBM);

        FillRect(memDC, &rcClient, Theme::Get().BrushBackground());
        SetBkMode(memDC, TRANSPARENT);

        auto& i18n = I18n::Get();
        bool isDark = Theme::Get().IsDarkMode();
        int pad = Theme::Get().Scale(22, hwnd);

        int badgeSz = Theme::Get().Scale(44, hwnd);
        RECT rcBadge = { pad, pad, pad + badgeSz, pad + badgeSz };
        COLORREF badgeClr = Theme::Get().ClrAccent();
        wchar_t glyph[2] = { 0xE895, 0 };
        std::wstring heading;
        std::wstring subHeading;

        UpdateCheckStatus curStatus = st ? st->status : UpdateCheckStatus::Checking;
        if (curStatus == UpdateCheckStatus::Checking) {
            glyph[0] = (wchar_t)0xE895;
            badgeClr = Theme::Get().ClrAccent();
            heading = i18n.Pick(L"正在检查更新...", L"正在檢查更新...", L"Checking for Updates...", L"更新を確認中...");
            subHeading = i18n.Pick(L"正在连接 GitHub 获取最新发布版本信息", L"正在連線至 GitHub 取得最新版本資訊", L"Connecting to GitHub Releases API", L"GitHub Releases API に接続しています");
        } else if (curStatus == UpdateCheckStatus::UpToDate) {
            glyph[0] = (wchar_t)0xE73E;
            badgeClr = RGB(16, 152, 72);
            heading = i18n.Pick(L"当前已是最新版本", L"目前已是最新版本", L"You Are Up to Date", L"最新バージョンです");
            subHeading = i18n.Pick(L"您的 NeoMDIE 已是官方最新稳定版本，无需更新", L"您的 NeoMDIE 已是官方最新穩定版本，無需更新", L"No newer updates are currently available", L"お使いの NeoMDIE は最新バージョンです");
        } else if (curStatus == UpdateCheckStatus::UpdateAvailable) {
            glyph[0] = (wchar_t)0xE896;
            badgeClr = Theme::Get().ClrAccent();
            heading = std::wstring(i18n.Pick(L"发现新版本: ", L"發現新版本: ", L"New Version Available: ", L"新しいバージョン: ")) + st->tagName;
            subHeading = i18n.Pick(L"点击“立即更新”自动下载并覆盖升级，完成后自动重启", L"點擊「立即更新」自動下載並覆蓋升級，完成後自動重啟", L"Click Update Now to download, replace and restart automatically", L"「今すぐ更新」で自動ダウンロード・置換・再起動します");
        } else if (curStatus == UpdateCheckStatus::Downloading) {
            glyph[0] = (wchar_t)0xE896;
            badgeClr = Theme::Get().ClrAccent();
            heading = std::wstring(i18n.Pick(L"正在更新至 ", L"正在更新至 ", L"Updating to ", L"更新中: ")) + (st ? st->tagName : L"");
            subHeading = i18n.Pick(L"正在下载最新版 NeoMDIE.exe，完成后将自动覆盖并重启", L"正在下載最新版 NeoMDIE.exe，完成後將自動覆蓋並重啟", L"Downloading NeoMDIE.exe; app will restart automatically", L"NeoMDIE.exe をダウンロードしています...");
        } else {
            glyph[0] = (wchar_t)0xE7BA;
            badgeClr = RGB(216, 128, 16);
            heading = (st && st->isDownloadError)
                ? i18n.Pick(L"自动更新失败", L"自動更新失敗", L"Auto Update Failed", L"自動更新に失敗しました")
                : i18n.Pick(L"检查更新失败", L"檢查更新失敗", L"Update Check Failed", L"更新の確認に失敗しました");
            subHeading = (st && !st->detailMsg.empty()) ? st->detailMsg
                       : i18n.Pick(L"无法连接到 GitHub 服务器", L"無法連線至 GitHub 伺服器", L"Unable to connect to GitHub", L"GitHub サーバーに接続できません");
        }

        COLORREF badgeBg = isDark ? RGB(
            (GetRValue(badgeClr) + 40) / 3,
            (GetGValue(badgeClr) + 40) / 3,
            (GetBValue(badgeClr) + 40) / 3)
            : RGB(
            (GetRValue(badgeClr) + 255 * 4) / 5,
            (GetGValue(badgeClr) + 255 * 4) / 5,
            (GetBValue(badgeClr) + 255 * 4) / 5);
        Theme::DrawSmoothRoundRect(memDC, rcBadge, Theme::Get().Scale(10, hwnd), badgeBg, badgeClr, 1.0f);

        HFONT hIconFont = Theme::Get().GetIconFont(Theme::Get().Scale(22, hwnd), hwnd);
        HGDIOBJ oldFont = SelectObject(memDC, hIconFont);
        SetTextColor(memDC, badgeClr);
        DrawTextW(memDC, glyph, 1, &rcBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        DeleteObject(hIconFont);

        int textX = pad + badgeSz + Theme::Get().Scale(14, hwnd);
        HFONT hTitleFont = CreateFontW(-Theme::Get().Scale(16, hwnd), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
        SelectObject(memDC, hTitleFont);
        SetTextColor(memDC, Theme::Get().ClrTextPrimary());
        RECT rcHead = { textX, pad, rcClient.right - pad, pad + Theme::Get().Scale(24, hwnd) };
        DrawTextW(memDC, heading.c_str(), -1, &rcHead, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        DeleteObject(hTitleFont);

        HFONT hUiFont = Theme::Get().GetUIFont(hwnd);
        HFONT hBoldFont = Theme::Get().GetUIFontBold(hwnd);
        SelectObject(memDC, hUiFont);
        SetTextColor(memDC, Theme::Get().ClrTextSecondary());
        RECT rcSub = { textX, pad + Theme::Get().Scale(25, hwnd), rcClient.right - pad, pad + Theme::Get().Scale(46, hwnd) };
        DrawTextW(memDC, subHeading.c_str(), -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Version Info Card (cleanly encloses both rows with balanced margin above button)
        int cardTop = pad + badgeSz + Theme::Get().Scale(16, hwnd);
        int btnAreaH = Theme::Get().Scale(32, hwnd) + Theme::Get().Scale(18, hwnd);
        int cardBottom = rcClient.bottom - pad - btnAreaH;
        RECT rcCard = { pad, cardTop, rcClient.right - pad, cardBottom };
        Theme::DrawSmoothRoundRect(memDC, rcCard, Theme::Get().Scale(8, hwnd),
                                   Theme::Get().ClrSurface(), Theme::Get().ClrBorder(), 1.0f);

        int innerX = rcCard.left + Theme::Get().Scale(16, hwnd);
        int valX = rcCard.left + Theme::Get().Scale(108, hwnd);
        int rowH = Theme::Get().Scale(26, hwnd);
        int rowY = rcCard.top + (cardBottom - cardTop - rowH * 2) / 2;

        auto drawInfo = [&](const wchar_t* lbl, const std::wstring& val, COLORREF valClr) {
            SelectObject(memDC, hBoldFont);
            SetTextColor(memDC, Theme::Get().ClrTextSecondary());
            RECT rcL = { innerX, rowY, valX - Theme::Get().Scale(8, hwnd), rowY + rowH };
            DrawTextW(memDC, lbl, -1, &rcL, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(memDC, hUiFont);
            SetTextColor(memDC, valClr);
            RECT rcV = { valX, rowY, rcCard.right - Theme::Get().Scale(16, hwnd), rowY + rowH };
            DrawTextW(memDC, val.c_str(), -1, &rcV, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            rowY += rowH;
        };

        if (curStatus == UpdateCheckStatus::Downloading && st) {
            int barMarginX = Theme::Get().Scale(16, hwnd);
            int barH = Theme::Get().Scale(8, hwnd);
            int textH = Theme::Get().Scale(22, hwnd);
            int blockH = textH + Theme::Get().Scale(10, hwnd) + barH;
            int topY = rcCard.top + (cardBottom - cardTop - blockH) / 2;

            std::wstring progText;
            if (st->dlTotalBytes > 0) {
                wchar_t buf[128];
                StringCchPrintfW(buf, 128, L"%s / %s (%d%%)",
                    Util::FormatBytes(st->dlBytes).c_str(),
                    Util::FormatBytes(st->dlTotalBytes).c_str(),
                    st->dlPercent >= 0 ? st->dlPercent : 0);
                progText = buf;
            } else if (st->dlBytes > 0) {
                progText = std::wstring(i18n.Pick(L"已下载: ", L"已下載: ", L"Downloaded: ", L"ダウンロード済み: ")) + Util::FormatBytes(st->dlBytes);
            } else {
                progText = i18n.Pick(L"正在连接下载服务器...", L"正在連線下載伺服器...", L"Connecting to download server...", L"ダウンロード サーバーに接続中...");
            }

            SelectObject(memDC, hUiFont);
            SetTextColor(memDC, Theme::Get().ClrTextPrimary());
            RECT rcProgTxt = { rcCard.left + barMarginX, topY, rcCard.right - barMarginX, topY + textH };
            DrawTextW(memDC, progText.c_str(), -1, &rcProgTxt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            int barY = topY + textH + Theme::Get().Scale(10, hwnd);
            RECT rcTrack = { rcCard.left + barMarginX, barY, rcCard.right - barMarginX, barY + barH };
            COLORREF trackClr = isDark ? RGB(54, 58, 66) : RGB(224, 228, 234);
            Theme::DrawSmoothRoundRect(memDC, rcTrack, barH / 2, trackClr, trackClr, 0.0f);

            int pct = (st->dlPercent >= 0) ? st->dlPercent : (st->dlBytes > 0 ? 25 : 8);
            int fillW = (int)((int64_t)(rcTrack.right - rcTrack.left) * pct / 100);
            if (fillW < barH && pct > 0) fillW = barH;
            if (fillW > (rcTrack.right - rcTrack.left)) fillW = rcTrack.right - rcTrack.left;
            if (fillW > 0) {
                RECT rcFill = { rcTrack.left, rcTrack.top, rcTrack.left + fillW, rcTrack.bottom };
                COLORREF accClr = Theme::Get().ClrAccent();
                Theme::DrawSmoothRoundRect(memDC, rcFill, barH / 2, accClr, accClr, 0.0f);
            }
        } else {
            drawInfo(i18n.Pick(L"当前版本", L"目前版本", L"Current", L"現在の版"), std::wstring(CURRENT_VERSION) + L" (x64 Release)", Theme::Get().ClrTextPrimary());
            if (curStatus == UpdateCheckStatus::Checking) {
                drawInfo(i18n.Pick(L"最新版本", L"最新版本", L"Latest", L"最新版"), i18n.Pick(L"正在查询...", L"正在查詢...", L"Checking...", L"確認中..."), Theme::Get().ClrTextSecondary());
            } else if (curStatus == UpdateCheckStatus::UpToDate) {
                drawInfo(i18n.Pick(L"最新版本", L"最新版本", L"Latest", L"最新版"), st->tagName.empty() ? std::wstring(CURRENT_VERSION) : st->tagName, RGB(16, 152, 72));
            } else if (curStatus == UpdateCheckStatus::UpdateAvailable) {
                drawInfo(i18n.Pick(L"最新版本", L"最新版本", L"Latest", L"最新版"), st->tagName, Theme::Get().ClrAccent());
            } else {
                drawInfo(i18n.Pick(L"发布地址", L"發佈位址", L"Releases", L"配布先"), RELEASES_URL, Theme::Get().ClrTextSecondary());
            }
        }

        SelectObject(memDC, oldFont);

        BitBlt(hdc, 0, 0, rcClient.right, rcClient.bottom, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBM);
        DeleteObject(memBM);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDCANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDOK) {
            if (st && st->status == UpdateCheckStatus::UpdateAvailable) {
                std::wstring dlUrl = st->downloadUrl.empty() ? BuildDefaultExeDownloadUrl(st->tagName) : st->downloadUrl;
                if (!dlUrl.empty()) {
                    st->downloadUrl = dlUrl;
                    st->status = UpdateCheckStatus::Downloading;
                    st->isDownloadError = false;
                    st->dlPercent = -1;
                    st->dlBytes = 0;
                    st->dlTotalBytes = 0;
                    st->cancelDownload = std::make_shared<std::atomic<bool>>(false);
                    LayoutUpdateButtons(hwnd, st);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    StartAsyncUpdateDownload(hwnd, dlUrl, st->alive, st->cancelDownload);
                    return 0;
                }
                ShellExecuteW(nullptr, L"open", st->htmlUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            } else if (st && st->status == UpdateCheckStatus::Error) {
                ShellExecuteW(nullptr, L"open", st->htmlUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == 2001 && st) {
            if (st->status == UpdateCheckStatus::Downloading) { // Cancel download
                if (st->cancelDownload) st->cancelDownload->store(true);
                st->status = UpdateCheckStatus::UpdateAvailable;
                LayoutUpdateButtons(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (st->status == UpdateCheckStatus::Error) { // Retry check or retry download
                if (st->isDownloadError && !st->downloadUrl.empty()) {
                    st->status = UpdateCheckStatus::Downloading;
                    st->isDownloadError = false;
                    st->dlPercent = -1;
                    st->dlBytes = 0;
                    st->dlTotalBytes = 0;
                    st->cancelDownload = std::make_shared<std::atomic<bool>>(false);
                    LayoutUpdateButtons(hwnd, st);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    StartAsyncUpdateDownload(hwnd, st->downloadUrl, st->alive, st->cancelDownload);
                } else {
                    st->isDownloadError = false;
                    st->status = UpdateCheckStatus::Checking;
                    LayoutUpdateButtons(hwnd, st);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    StartAsyncUpdateCheck(hwnd, st->alive);
                }
            } else if (st->status == UpdateCheckStatus::UpToDate) { // Open Releases
                ShellExecuteW(nullptr, L"open", RELEASES_URL, nullptr, nullptr, SW_SHOWNORMAL);
            } else if (st->status == UpdateCheckStatus::UpdateAvailable) {
                if (st->isAutoPrompt) { // Remind later
                    DestroyWindow(hwnd);
                } else { // Open Releases (manual check dialog secondary button)
                    ShellExecuteW(nullptr, L"open", st->htmlUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
            }
            return 0;
        }
        if (id == 2002 && st) { // Skip this version
            if (!st->tagName.empty()) {
                Config::Get().skippedUpdateVersion = st->tagName;
                Config::Get().Save();
            }
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_KEYDOWN: {
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (st) {
            st->alive->store(false);
            if (st->cancelDownload) st->cancelDownload->store(true);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void RunUpdateDialogModal(HWND hwndParent, UpdateDialogState& st, const wchar_t* title) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = { sizeof(wc) };
    if (!GetClassInfoExW(hInst, UPDATE_CLASS, &wc)) {
        wc.lpfnWndProc = UpdateWndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = UPDATE_CLASS;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = Theme::Get().BrushBackground();
        RegisterClassExW(&wc);
    }

    int clientW = Theme::Get().Scale(st.isAutoPrompt ? 456 : 432, hwndParent);
    // 22 top + 44 header + 16 gap + 76 card + 18 gap + 32 btn + 22 bottom = 230
    int clientH = Theme::Get().Scale(230, hwndParent);

    HWND hwndDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, UPDATE_CLASS, title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        0, 0, 100, 100, hwndParent, nullptr, hInst, &st);
    if (!hwndDlg) return;

    SizeAndCenterDialog(hwndDlg, hwndParent, clientW, clientH);
    EnableWindow(hwndParent, FALSE);
    ShowWindow(hwndDlg, SW_SHOW);
    UpdateWindow(hwndDlg);

    MSG msg;
    while (IsWindow(hwndDlg)) {
        BOOL gm = GetMessageW(&msg, nullptr, 0, 0);
        if (gm <= 0) {
            if (gm == 0) PostQuitMessage((int)msg.wParam);
            break;
        }
        if (!IsDialogMessageW(hwndDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(hwndParent, TRUE);
    SetForegroundWindow(hwndParent);

    if (st.shouldExitForUpdate && hwndParent && IsWindow(hwndParent)) {
        // Post forced exit outside the modal loop so it can never be swallowed
        PostMessageW(hwndParent, WM_COMMAND, ID_FILE_EXIT, 0);
    }
}

void ShowCheckUpdates(HWND hwndParent) {
    UpdateDialogState st;
    st.hwndParent = hwndParent;
    st.isAutoPrompt = false;
    RunUpdateDialogModal(hwndParent, st,
        I18n::Get().Pick(L"检查更新", L"檢查更新", L"Check for Updates", L"アップデートの確認"));
}

void StartAutoUpdateCheck(HWND hwndNotify, UINT msgNotify) {
    auto& cfg = Config::Get();
    if (!cfg.autoCheckUpdates || !hwndNotify) return;

    int64_t nowTs = (int64_t)std::time(nullptr);
    int64_t cooldownSec = (int64_t)std::max<int>(1, cfg.autoCheckIntervalHours) * 3600;
    if (cfg.lastUpdateCheckTime > 0 && (nowTs - cfg.lastUpdateCheckTime) < cooldownSec) {
        return;
    }

    std::wstring skippedVer = cfg.skippedUpdateVersion;
    std::wstring iniPath = cfg.GetIniPath();
    std::thread([hwndNotify, msgNotify, skippedVer, iniPath]() {
        Sleep(2000);
        if (!IsWindow(hwndNotify)) return;
        UpdateCheckResult res = QueryLatestReleaseFromGitHub(L"", L"");
        if (res.status == UpdateCheckStatus::UpToDate || res.status == UpdateCheckStatus::UpdateAvailable) {
            int64_t checkedAt = (int64_t)std::time(nullptr);
            Config::Get().lastUpdateCheckTime = checkedAt;
            std::wstring tsStr = std::to_wstring(checkedAt);
            WritePrivateProfileStringW(L"General", L"LastUpdateCheckTime", tsStr.c_str(), iniPath.c_str());
        }
        if (res.status == UpdateCheckStatus::UpdateAvailable &&
            !res.tagName.empty() &&
            res.tagName != skippedVer &&
            IsWindow(hwndNotify)) {
            auto* pNotif = new AutoUpdateNotification{ res.tagName, res.htmlUrl };
            if (!PostMessageW(hwndNotify, msgNotify, 0, (LPARAM)pNotif)) {
                delete pNotif;
            }
        }
    }).detach();
}

void ShowAutoUpdatePrompt(HWND hwndParent, const std::wstring& tagName, const std::wstring& htmlUrl) {
    UpdateDialogState st;
    st.hwndParent = hwndParent;
    st.isAutoPrompt = true;
    st.status = UpdateCheckStatus::UpdateAvailable;
    st.tagName = tagName;
    st.htmlUrl = htmlUrl.empty() ? RELEASES_URL : htmlUrl;
    st.downloadUrl = BuildDefaultExeDownloadUrl(tagName);
    RunUpdateDialogModal(hwndParent, st,
        I18n::Get().Pick(L"发现新版本", L"發現新版本", L"Update Available", L"新しいバージョン"));
}

} // namespace ModernDialogs
