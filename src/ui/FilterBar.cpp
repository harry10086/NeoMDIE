#include "FilterBar.h"
#include "Theme.h"
#include "..\core\Config.h"
#include "..\core\I18n.h"

static std::wstring EscapeMenuAmpersands(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 4);
    for (wchar_t ch : s) {
        if (ch == L'&') out += L"&&";
        else out += ch;
    }
    return out;
}

static const wchar_t* FILTERBAR_CLASS = L"NeoMDIE_FilterBar";

FilterBar::FilterBar() {
}

FilterBar::~FilterBar() {
}

HWND FilterBar::Create(HWND hwndParent, int id) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = { sizeof(wc) };
    if (!GetClassInfoExW(hInst, FILTERBAR_CLASS, &wc)) {
        wc.lpfnWndProc = FilterBar::WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = FILTERBAR_CLASS;
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&wc);
    }

    m_hwnd = CreateWindowExW(
        0, FILTERBAR_CLASS, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 220, 30,
        hwndParent, (HMENU)(INT_PTR)id, hInst, this
    );

    m_hwndEdit = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        0, 0, 180, 22,
        m_hwnd, (HMENU)101, hInst, nullptr
    );

    m_hwndClearBtn = CreateWindowExW(
        0, L"BUTTON", L"",
        WS_CHILD | BS_OWNERDRAW,
        0, 0, 20, 22,
        m_hwnd, (HMENU)103, hInst, nullptr
    );

    m_hwndOptBtn = CreateWindowExW(
        0, L"BUTTON", L"⚙",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
        0, 0, 24, 22,
        m_hwnd, (HMENU)102, hInst, nullptr
    );

    Theme::Get().ApplyToWindow(m_hwndClearBtn);
    Theme::Get().ApplyToWindow(m_hwndOptBtn);
    SendMessageW(m_hwndOptBtn, WM_SETFONT, (WPARAM)Theme::Get().GetUIFont(m_hwnd), TRUE);

    SetWindowSubclass(m_hwndEdit, FilterBar::EditSubclassProc, 1, (DWORD_PTR)this);
    UpdateLanguage();
    SendMessageW(m_hwndEdit, WM_SETFONT, (WPARAM)Theme::Get().GetUIFont(m_hwnd), TRUE);

    return m_hwnd;
}

void FilterBar::UpdateLanguage() {
    if (m_hwndEdit) {
        SendMessageW(m_hwndEdit, EM_SETCUEBANNER, TRUE, (LPARAM)I18n::Get().Pick(L"搜索过滤...", L"搜尋篩選...", L"Search & Filter...", L"検索・フィルター..."));
    }
}

void FilterBar::UpdateClearButton() {
    if (!m_hwnd || !m_hwndEdit || !m_hwndClearBtn) return;
    bool hasText = !GetText().empty();
    if (hasText != m_hasText) {
        m_hasText = hasText;
        ShowWindow(m_hwndClearBtn, hasText ? SW_SHOW : SW_HIDE);
        RECT rc;
        GetClientRect(m_hwnd, &rc);
        int width = rc.right - rc.left;
        int height = rc.bottom - rc.top;
        if (width > 0 && height > 0) {
            int optW = Theme::Get().Scale(24, m_hwnd);
            int clearW = hasText ? Theme::Get().Scale(20, m_hwnd) : 0;
            int padLeft = Theme::Get().Scale(28, m_hwnd);
            int rightPad = Theme::Get().Scale(6, m_hwnd) + (hasText ? Theme::Get().Scale(2, m_hwnd) : 0);
            int editW = (std::max)(20, width - optW - clearW - padLeft - rightPad);
            RECT rcEdit;
            GetWindowRect(m_hwndEdit, &rcEdit);
            MapWindowPoints(nullptr, m_hwnd, (LPPOINT)&rcEdit, 2);
            MoveWindow(m_hwndEdit, padLeft, rcEdit.top, editW, rcEdit.bottom - rcEdit.top, TRUE);
        }
    }
}

void FilterBar::ScheduleFilterNotify() {
    if (!m_hwnd) return;
    KillTimer(m_hwnd, TIMER_DEBOUNCE);
    SetTimer(m_hwnd, TIMER_DEBOUNCE, 200, nullptr);
}

void FilterBar::FlushFilterNotify() {
    if (!m_hwnd) return;
    KillTimer(m_hwnd, TIMER_DEBOUNCE);
    if (onFilterChanged) {
        onFilterChanged(GetText(), m_searchSubfolders, m_matchCase);
    }
}

void FilterBar::Clear() {
    if (m_hwnd) KillTimer(m_hwnd, TIMER_DEBOUNCE);
    SetWindowTextW(m_hwndEdit, L"");
    UpdateClearButton();
}

void FilterBar::SetText(const std::wstring& text) {
    if (m_hwndEdit) {
        m_suppressNotify = true;
        SetWindowTextW(m_hwndEdit, text.c_str());
        m_suppressNotify = false;
        UpdateClearButton();
    }
}

void FilterBar::SetFocus() {
    ::SetFocus(m_hwndEdit);
    SendMessageW(m_hwndEdit, EM_SETSEL, 0, -1);
}

std::wstring FilterBar::GetText() const {
    wchar_t buf[256];
    GetWindowTextW(m_hwndEdit, buf, 256);
    return buf;
}

void FilterBar::UpdateLayout(int x, int y, int width, int height) {
    if (m_hwnd) {
        MoveWindow(m_hwnd, x, y, width, height, TRUE);
        int insetY = Theme::Get().Scale(2, m_hwnd);
        int optW = Theme::Get().Scale(24, m_hwnd);
        m_hasText = !GetText().empty();
        int clearW = Theme::Get().Scale(20, m_hwnd);
        int padLeft = Theme::Get().Scale(28, m_hwnd);
        int editW = (std::max)(20, width - optW - (m_hasText ? clearW + Theme::Get().Scale(2, m_hwnd) : 0) - padLeft - Theme::Get().Scale(6, m_hwnd));

        int fontH = Theme::Get().Scale(16, m_hwnd);
        if (m_hwndEdit) {
            HDC hdc = GetDC(m_hwndEdit);
            HFONT hFont = (HFONT)SendMessageW(m_hwndEdit, WM_GETFONT, 0, 0);
            if (!hFont) hFont = Theme::Get().GetUIFont(m_hwnd);
            HGDIOBJ oldFont = SelectObject(hdc, hFont);
            TEXTMETRIC tm;
            if (GetTextMetrics(hdc, &tm)) {
                fontH = tm.tmHeight;
            }
            SelectObject(hdc, oldFont);
            ReleaseDC(m_hwndEdit, hdc);
        }

        int editH = fontH;
        int editY = (height - editH) / 2;
        if (m_hwndEdit) {
            MoveWindow(m_hwndEdit, padLeft, editY, editW, editH, TRUE);
        }
        int optH = height - insetY * 2 - Theme::Get().Scale(4, m_hwnd);
        int optY = (height - optH) / 2;
        if (m_hwndClearBtn) {
            MoveWindow(m_hwndClearBtn, width - optW - clearW - Theme::Get().Scale(6, m_hwnd),
                       optY, clearW, optH, TRUE);
            ShowWindow(m_hwndClearBtn, m_hasText ? SW_SHOW : SW_HIDE);
        }
        if (m_hwndOptBtn) {
            MoveWindow(m_hwndOptBtn, width - optW - Theme::Get().Scale(4, m_hwnd),
                       optY, optW, optH, TRUE);
        }
        InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

void FilterBar::RecordCurrentQuery() {
    if (!m_hwndEdit) return;
    std::wstring q = GetText();
    if (Config::Get().AddSearchHistory(q)) {
        Config::Get().Save();
    }
}

void FilterBar::ApplyHistoryQuery(const std::wstring& query) {
    if (!m_hwndEdit) return;
    m_suppressNotify = true;
    SetWindowTextW(m_hwndEdit, query.c_str());
    m_suppressNotify = false;
    UpdateClearButton();
    if (Config::Get().AddSearchHistory(query)) {
        Config::Get().Save();
    }
    if (onFilterChanged) {
        onFilterChanged(query, m_searchSubfolders, m_matchCase);
    }
    ::SetFocus(m_hwndEdit);
    int len = GetWindowTextLengthW(m_hwndEdit);
    SendMessageW(m_hwndEdit, EM_SETSEL, len, len);
}

void FilterBar::ShowHistoryMenu() {
    auto& i18n = I18n::Get();
    const auto& hist = Config::Get().searchHistory;
    HMENU hMenu = CreatePopupMenu();

    if (hist.empty()) {
        AppendMenuW(hMenu, MF_STRING | MF_GRAYED, 0,
                    i18n.Pick(L"暂无搜索历史", L"暫無搜尋歷史", L"No recent searches", L"検索履歴はありません"));
    } else {
        for (size_t i = 0; i < hist.size() && i < Config::kMaxSearchHistory; ++i) {
            std::wstring label = EscapeMenuAmpersands(hist[i]);
            AppendMenuW(hMenu, MF_STRING, 100 + (UINT)i, label.c_str());
        }
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, 200,
                    i18n.Pick(L"清空搜索历史", L"清空搜尋歷史", L"Clear Search History", L"検索履歴を消去"));
    }

    RECT rcBar;
    GetWindowRect(m_hwnd, &rcBar);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, rcBar.left, rcBar.bottom, 0, m_hwnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd >= 100 && cmd < 100 + (int)hist.size()) {
        ApplyHistoryQuery(hist[cmd - 100]);
    } else if (cmd == 200) {
        Config::Get().ClearSearchHistory();
        Config::Get().Save();
    }
}

void FilterBar::ShowOptionsMenu() {
    auto& i18n = I18n::Get();
    HMENU hMenu = CreatePopupMenu();

    AppendMenuW(hMenu, MF_STRING | (m_searchSubfolders ? MF_CHECKED : MF_UNCHECKED),
                1, i18n.Pick(L"包含子文件夹 (递归搜索)", L"包含子資料夾 (遞迴搜尋)", L"Include Subfolders (Recursive)", L"サブフォルダーを含める (再帰検索)"));
    AppendMenuW(hMenu, MF_STRING | (m_matchCase ? MF_CHECKED : MF_UNCHECKED),
                2, i18n.Pick(L"区分大小写", L"區分大小寫", L"Match Case", L"大文字と小文字を区別する"));

    const auto& hist = Config::Get().searchHistory;
    if (!hist.empty()) {
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | MF_GRAYED, 0,
                    i18n.Pick(L"最近搜索", L"最近搜尋", L"Recent Searches", L"最近の検索"));
        for (size_t i = 0; i < hist.size() && i < Config::kMaxSearchHistory; ++i) {
            std::wstring label = EscapeMenuAmpersands(hist[i]);
            AppendMenuW(hMenu, MF_STRING, 100 + (UINT)i, label.c_str());
        }
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, 200,
                    i18n.Pick(L"清空搜索历史", L"清空搜尋歷史", L"Clear Search History", L"検索履歴を消去"));
    }

    RECT rcBtn;
    GetWindowRect(m_hwndOptBtn, &rcBtn);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, rcBtn.left, rcBtn.bottom, 0, m_hwnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd == 1) {
        m_searchSubfolders = !m_searchSubfolders;
        if (onFilterChanged) {
            onFilterChanged(GetText(), m_searchSubfolders, m_matchCase);
        }
    } else if (cmd == 2) {
        m_matchCase = !m_matchCase;
        if (onFilterChanged) {
            onFilterChanged(GetText(), m_searchSubfolders, m_matchCase);
        }
    } else if (cmd >= 100 && cmd < 100 + (int)hist.size()) {
        ApplyHistoryQuery(hist[cmd - 100]);
    } else if (cmd == 200) {
        Config::Get().ClearSearchHistory();
        Config::Get().Save();
    }
}

LRESULT CALLBACK FilterBar::EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    FilterBar* pThis = (FilterBar*)dwRefData;
    switch (msg) {
    case WM_SETFOCUS:
        pThis->m_isFocused = true;
        InvalidateRect(pThis->m_hwnd, nullptr, TRUE);
        break;
    case WM_KILLFOCUS:
        pThis->m_isFocused = false;
        pThis->RecordCurrentQuery();
        InvalidateRect(pThis->m_hwnd, nullptr, TRUE);
        break;
    case WM_KEYDOWN:
        if (wParam == VK_RETURN) {
            pThis->RecordCurrentQuery();
            pThis->FlushFilterNotify();
            return 0;
        }
        break;
    case WM_CHAR:
        if (wParam == L'\r') {
            return 0; // Suppress beep on Enter in single-line edit
        }
        break;
    case WM_KEYUP: {
        if (wParam == VK_ESCAPE) {
            pThis->Clear();
            if (pThis->onEscapePressed) pThis->onEscapePressed();
            return 0;
        }
        if (wParam == VK_RETURN) {
            return 0;
        }
        break;
    }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK FilterBar::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    FilterBar* pThis = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCT* cs = (CREATESTRUCT*)lParam;
        pThis = (FilterBar*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)pThis);
        pThis->m_hwnd = hwnd;
    } else {
        pThis = (FilterBar*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }

    switch (msg) {
    case WM_LBUTTONDOWN: {
        if (pThis) {
            int x = GET_X_LPARAM(lParam);
            if (x < Theme::Get().Scale(28, hwnd)) {
                pThis->ShowHistoryMenu();
                return 0;
            }
            if (pThis->m_hwndEdit) {
                ::SetFocus(pThis->m_hwndEdit);
                return 0;
            }
        }
        break;
    }
    case WM_TIMER: {
        if (wParam == TIMER_DEBOUNCE && pThis) {
            pThis->FlushFilterNotify();
            return 0;
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id == 102 && pThis) {
            pThis->ShowOptionsMenu();
            return 0;
        } else if (id == 103 && pThis) {
            pThis->Clear();
            if (pThis->onFilterChanged) {
                pThis->onFilterChanged(L"", pThis->m_searchSubfolders, pThis->m_matchCase);
            }
            pThis->SetFocus();
            return 0;
        } else if (id == 101 && code == EN_CHANGE && pThis) {
            pThis->UpdateClearButton();
            if (!pThis->m_suppressNotify) {
                pThis->ScheduleFilterNotify();
            }
            return 0;
        }
        break;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* pdis = (DRAWITEMSTRUCT*)lParam;
        if (pdis && pdis->CtlID == 103) {
            bool isDown = (pdis->itemState & ODS_SELECTED);
            COLORREF boxBg = Theme::Get().IsDarkMode() ? RGB(32, 33, 36) : RGB(241, 243, 244);
            HBRUSH hClearBg = CreateSolidBrush(boxBg);
            FillRect(pdis->hDC, &pdis->rcItem, hClearBg);
            DeleteObject(hClearBg);

            if (isDown) {
                int rad = Theme::Get().Scale(6, hwnd);
                Theme::Get().DrawSmoothRoundRect(pdis->hDC, pdis->rcItem, rad, Theme::Get().ClrSelected(), Theme::Get().ClrBorder(), 1.0f);
            }

            SetBkMode(pdis->hDC, TRANSPARENT);
            SetTextColor(pdis->hDC, Theme::Get().ClrTextSecondary());
            HFONT hIconFont = Theme::Get().GetIconFont(10, hwnd);
            HGDIOBJ oldFont = SelectObject(pdis->hDC, hIconFont);
            wchar_t xGlyph[2] = { (wchar_t)0xE711, 0 };
            DrawTextW(pdis->hDC, xGlyph, 1, &pdis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(pdis->hDC, oldFont);
            DeleteObject(hIconFont);
            return TRUE;
        }
        if (pdis && pdis->CtlID == 102) {
            bool isDown = (pdis->itemState & ODS_SELECTED);
            COLORREF boxBg = Theme::Get().IsDarkMode() ? RGB(32, 33, 36) : RGB(241, 243, 244);
            HBRUSH hClearBg = CreateSolidBrush(boxBg);
            FillRect(pdis->hDC, &pdis->rcItem, hClearBg);
            DeleteObject(hClearBg);

            if (isDown) {
                int rad = Theme::Get().Scale(6, hwnd);
                Theme::Get().DrawSmoothRoundRect(pdis->hDC, pdis->rcItem, rad, Theme::Get().ClrSelected(), Theme::Get().ClrBorder(), 1.0f);
            }

            SetBkMode(pdis->hDC, TRANSPARENT);
            SetTextColor(pdis->hDC, Theme::Get().ClrTextPrimary());
            HFONT hFont = Theme::Get().GetUIFont(hwnd);
            HGDIOBJ oldFont = SelectObject(pdis->hDC, hFont);

            DrawTextW(pdis->hDC, L"⚙", -1, &pdis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            SelectObject(pdis->hDC, oldFont);
            return TRUE;
        }
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hbm = CreateCompatibleBitmap(hdc, w, h);
        HGDIOBJ oldBm = SelectObject(hdcMem, hbm);

        FillRect(hdcMem, &rc, Theme::Get().BrushSurface());

        int insetY = Theme::Get().Scale(2, hwnd);
        int rad = Theme::Get().Scale(6, hwnd);
        RECT rcBox = { 0, insetY, rc.right, rc.bottom - insetY };
        COLORREF boxBg = Theme::Get().IsDarkMode() ? RGB(32, 33, 36) : RGB(241, 243, 244);
        COLORREF borderClr = pThis->m_isFocused ? Theme::Get().ClrAccent() : Theme::Get().ClrBorder();
        float borderW = 1.0f;
        Theme::Get().DrawSmoothRoundRect(hdcMem, rcBox, rad, boxBg, borderClr, borderW);

        // Draw crisp modern Search magnifying glass icon (Segoe Fluent / MDL2: 0xE721)
        int iconX = Theme::Get().Scale(8, hwnd);
        int iconW = Theme::Get().Scale(16, hwnd);
        RECT rcIcon = { iconX, insetY, iconX + iconW, rc.bottom - insetY };
        HFONT hIconFont = Theme::Get().GetIconFont(12, hwnd);
        HGDIOBJ oldIconFont = SelectObject(hdcMem, hIconFont);
        SetBkMode(hdcMem, TRANSPARENT);
        SetTextColor(hdcMem, pThis->m_isFocused ? Theme::Get().ClrAccent() : Theme::Get().ClrTextSecondary());
        wchar_t searchGlyph[2] = { (wchar_t)0xE721, 0 };
        DrawTextW(hdcMem, searchGlyph, 1, &rcIcon, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdcMem, oldIconFont);
        DeleteObject(hIconFont);

        BitBlt(hdc, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, oldBm);
        DeleteObject(hbm);
        DeleteDC(hdcMem);

        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        HDC hdcEdit = (HDC)wParam;
        COLORREF boxBg = Theme::Get().IsDarkMode() ? RGB(32, 33, 36) : RGB(241, 243, 244);
        SetTextColor(hdcEdit, Theme::Get().ClrTextPrimary());
        SetBkColor(hdcEdit, boxBg);
        static HBRUSH s_hbrSearchEdit = nullptr;
        if (s_hbrSearchEdit) DeleteObject(s_hbrSearchEdit);
        s_hbrSearchEdit = CreateSolidBrush(boxBg);
        return (INT_PTR)s_hbrSearchEdit;
    }
    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, Theme::Get().BrushSurface());
        return 1;
    }
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
