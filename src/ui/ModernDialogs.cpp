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

static const wchar_t* CURRENT_VERSION = L"v1.1.8";
static const wchar_t* REPO_URL = L"https://github.com/harry10086/NeoMDIE";
static const wchar_t* RELEASES_URL = L"https://github.com/harry10086/NeoMDIE/releases";
static const wchar_t* AUTHOR_URL = L"https://mianao.info";

static const wchar_t* ABOUT_CLASS = L"NeoMDIE_AboutDialog";
static const wchar_t* UPDATE_CLASS = L"NeoMDIE_UpdateDialog";

static const UINT WM_UPDATE_CHECK_DONE = WM_APP + 101;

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
        DrawTextW(memDC, L"v1.1.8 (x64)", -1, &rcPill, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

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
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsWindow(hwndDlg)) break;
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
    Error
};

struct UpdateCheckResult {
    UpdateCheckStatus status = UpdateCheckStatus::Error;
    std::wstring tagName;
    std::wstring htmlUrl = RELEASES_URL;
    std::wstring errorMsg;
};

struct UpdateDialogState {
    HWND hwndParent = nullptr;
    bool isAutoPrompt = false;
    UpdateCheckStatus status = UpdateCheckStatus::Checking;
    std::wstring tagName;
    std::wstring htmlUrl = RELEASES_URL;
    std::wstring detailMsg;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);

    HWND hBtnPrimary = nullptr;
    HWND hBtnSecondary = nullptr;
    HWND hBtnSkip = nullptr;
};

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
        }
        InternetCloseHandle(hUrl);
    }

    // Fallback: if GitHub API is rate-limited (403/429) or failed, resolve via github.com/releases/latest redirect
    if (res.tagName.empty()) {
        QueryLatestReleaseViaRedirect(hInternet, res.tagName, res.htmlUrl);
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
            int wDown = Theme::Get().Scale(112, hwnd);
            int totalW = wSkip + gap + wLater + gap + wDown;
            int startX = (cw - totalW) / 2;
            SetWindowTextW(st->hBtnSkip, i18n.Pick(L"跳过此版本", L"略過此版本", L"Skip Version", L"スキップ"));
            SetWindowTextW(st->hBtnSecondary, i18n.Pick(L"稍后提醒", L"稍後提醒", L"Remind Later", L"後で通知"));
            SetWindowTextW(st->hBtnPrimary, i18n.Pick(L"前往下载", L"前往下載", L"Download", L"ダウンロード"));
            MoveWindow(st->hBtnSkip, startX, btnY, wSkip, btnH, TRUE);
            MoveWindow(st->hBtnSecondary, startX + wSkip + gap, btnY, wLater, btnH, TRUE);
            MoveWindow(st->hBtnPrimary, startX + wSkip + gap + wLater + gap, btnY, wDown, btnH, TRUE);
        } else {
            ShowWindow(st->hBtnSecondary, SW_HIDE);
            ShowWindow(st->hBtnPrimary, SW_SHOW);
            int btnW = Theme::Get().Scale(136, hwnd);
            SetWindowTextW(st->hBtnPrimary, i18n.Pick(L"前往下载", L"前往下載", L"Download", L"ダウンロード"));
            MoveWindow(st->hBtnPrimary, (cw - btnW) / 2, btnY, btnW, btnH, TRUE);
        }
    } else { // Error: centered pair [Retry] [Open Releases]
        ShowWindow(st->hBtnSecondary, SW_SHOW);
        ShowWindow(st->hBtnPrimary, SW_SHOW);
        int w1 = Theme::Get().Scale(96, hwnd);
        int w2 = Theme::Get().Scale(132, hwnd);
        int startX = (cw - (w1 + gap + w2)) / 2;
        SetWindowTextW(st->hBtnSecondary, i18n.Pick(L"重试", L"重試", L"Retry", L"再試行"));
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
            st->status = pRes->status;
            st->tagName = pRes->tagName;
            st->htmlUrl = pRes->htmlUrl.empty() ? RELEASES_URL : pRes->htmlUrl;
            st->detailMsg = pRes->errorMsg;
            LayoutUpdateButtons(hwnd, st);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        delete pRes;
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
            subHeading = i18n.Pick(L"点击“前往下载”即可打开 GitHub 发布页获取最新版", L"點擊「前往下載」即可開啟 GitHub 發佈頁面取得最新版", L"Click Download to open the GitHub Release page", L"「ダウンロード」をクリックして GitHub ページを開きます");
        } else {
            glyph[0] = (wchar_t)0xE7BA;
            badgeClr = RGB(216, 128, 16);
            heading = i18n.Pick(L"检查更新失败", L"檢查更新失敗", L"Update Check Failed", L"更新の確認に失敗しました");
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
            if (st && (st->status == UpdateCheckStatus::UpdateAvailable || st->status == UpdateCheckStatus::Error)) {
                ShellExecuteW(nullptr, L"open", st->htmlUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == 2001 && st) {
            if (st->status == UpdateCheckStatus::Error) { // Retry
                st->status = UpdateCheckStatus::Checking;
                LayoutUpdateButtons(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
                StartAsyncUpdateCheck(hwnd, st->alive);
            } else if (st->status == UpdateCheckStatus::UpToDate) { // Open Releases
                ShellExecuteW(nullptr, L"open", RELEASES_URL, nullptr, nullptr, SW_SHOWNORMAL);
            } else if (st->status == UpdateCheckStatus::UpdateAvailable && st->isAutoPrompt) { // Remind later
                DestroyWindow(hwnd);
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
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsWindow(hwndDlg)) break;
        if (!IsDialogMessageW(hwndDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(hwndParent, TRUE);
    SetForegroundWindow(hwndParent);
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
    RunUpdateDialogModal(hwndParent, st,
        I18n::Get().Pick(L"发现新版本", L"發現新版本", L"Update Available", L"新しいバージョン"));
}

} // namespace ModernDialogs
