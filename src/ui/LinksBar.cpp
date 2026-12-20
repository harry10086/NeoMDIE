#include "LinksBar.h"
#include <commdlg.h>
#include "Theme.h"
#include "..\core\Config.h"
#include "..\core\I18n.h"
#include "..\core\ShellUtils.h"

static const wchar_t* LINKSBAR_CLASS = L"NeoMDIE_LinksBar";
static const wchar_t* LINK_GROUP_PROMPT_CLASS = L"NeoMDIE_GroupPrompt";

struct GroupPromptState {
    std::wstring text;
    bool accepted = false;
    bool done = false;
    HWND hwndEdit = nullptr;
};

static LRESULT CALLBACK GroupPromptWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = (GroupPromptState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_NCCREATE: {
        auto* cs = (CREATESTRUCTW*)lParam;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Theme::Get().ClrTextPrimary());
        return (LRESULT)Theme::Get().BrushBackground();
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetBkColor(hdc, Theme::Get().ClrSurface());
        SetTextColor(hdc, Theme::Get().ClrTextPrimary());
        return (LRESULT)Theme::Get().BrushSurface();
    }
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wParam, &rc, Theme::Get().BrushBackground());
        return 1;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDOK && st && st->hwndEdit) {
            int len = GetWindowTextLengthW(st->hwndEdit);
            std::wstring buf(len + 1, L'\0');
            GetWindowTextW(st->hwndEdit, &buf[0], len + 1);
            buf.resize(wcslen(buf.c_str()));
            // Trim whitespace
            while (!buf.empty() && (buf.front() == L' ' || buf.front() == L'\t')) buf.erase(buf.begin());
            while (!buf.empty() && (buf.back() == L' ' || buf.back() == L'\t')) buf.pop_back();
            st->text = buf;
            st->accepted = !buf.empty();
            st->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL && st) {
            st->accepted = false;
            st->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        if (st) {
            st->accepted = false;
            st->done = true;
        }
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK GroupPromptEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    HWND hwndDlg = (HWND)dwRefData;
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            PostMessageW(hwndDlg, WM_COMMAND, IDOK, 0);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            PostMessageW(hwndDlg, WM_COMMAND, IDCANCEL, 0);
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

bool LinksBar::PromptGroupName(const std::wstring& title, const std::wstring& initial, std::wstring& outName) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = { sizeof(wc) };
    if (!GetClassInfoExW(hInst, LINK_GROUP_PROMPT_CLASS, &wc)) {
        wc.lpfnWndProc = GroupPromptWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = LINK_GROUP_PROMPT_CLASS;
        RegisterClassExW(&wc);
    }

    HWND hwndOwner = GetAncestor(m_hwnd, GA_ROOT);
    int dlgW = Theme::Get().Scale(340, hwndOwner);
    int dlgH = Theme::Get().Scale(155, hwndOwner);
    RECT rcOwner = { 0 };
    GetWindowRect(hwndOwner ? hwndOwner : GetDesktopWindow(), &rcOwner);
    int x = rcOwner.left + ((rcOwner.right - rcOwner.left) - dlgW) / 2;
    int y = rcOwner.top + ((rcOwner.bottom - rcOwner.top) - dlgH) / 2;

    GroupPromptState st;
    HWND hwndDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, LINK_GROUP_PROMPT_CLASS, title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlgW, dlgH,
        hwndOwner, nullptr, hInst, &st);
    if (!hwndDlg) return false;

    Theme::Get().ApplyToWindow(hwndDlg);
    HFONT hFont = Theme::Get().GetUIFont(hwndDlg);
    int pad = Theme::Get().Scale(16, hwndDlg);
    int clientW = dlgW - Theme::Get().Scale(16, hwndDlg);
    auto& i18n = I18n::Get();

    HWND hLbl = CreateWindowExW(0, L"STATIC",
        i18n.Pick(L"请输入分组名称：", L"請輸入群組名稱：", L"Enter group name:", L"グループ名を入力してください:"),
        WS_CHILD | WS_VISIBLE,
        pad, Theme::Get().Scale(14, hwndDlg), clientW - pad * 2, Theme::Get().Scale(20, hwndDlg),
        hwndDlg, nullptr, hInst, nullptr);
    SendMessageW(hLbl, WM_SETFONT, (WPARAM)hFont, TRUE);

    HWND hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", initial.c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        pad, Theme::Get().Scale(40, hwndDlg), clientW - pad * 2, Theme::Get().Scale(26, hwndDlg),
        hwndDlg, (HMENU)1001, hInst, nullptr);
    SendMessageW(hEdit, WM_SETFONT, (WPARAM)hFont, TRUE);
    Theme::Get().ApplyToWindow(hEdit);
    SetWindowSubclass(hEdit, GroupPromptEditProc, 1, (DWORD_PTR)hwndDlg);
    st.hwndEdit = hEdit;

    int btnW = Theme::Get().Scale(78, hwndDlg);
    int btnH = Theme::Get().Scale(28, hwndDlg);
    int btnY = Theme::Get().Scale(78, hwndDlg);
    HWND hBtnCancel = CreateWindowExW(0, L"BUTTON", i18n.Pick(L"取消", L"取消", L"Cancel", L"キャンセル"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        clientW - pad - btnW, btnY, btnW, btnH,
        hwndDlg, (HMENU)IDCANCEL, hInst, nullptr);
    HWND hBtnOk = CreateWindowExW(0, L"BUTTON", i18n.Pick(L"确定", L"確定", L"OK", L"OK"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        clientW - pad - btnW * 2 - Theme::Get().Scale(8, hwndDlg), btnY, btnW, btnH,
        hwndDlg, (HMENU)IDOK, hInst, nullptr);
    SendMessageW(hBtnOk, WM_SETFONT, (WPARAM)hFont, TRUE);
    SendMessageW(hBtnCancel, WM_SETFONT, (WPARAM)hFont, TRUE);
    Theme::Get().ApplyToWindow(hBtnOk);
    Theme::Get().ApplyToWindow(hBtnCancel);

    if (hwndOwner) EnableWindow(hwndOwner, FALSE);
    ShowWindow(hwndDlg, SW_SHOW);
    UpdateWindow(hwndDlg);
    SetFocus(hEdit);
    SendMessageW(hEdit, EM_SETSEL, 0, -1);

    MSG msg;
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(hwndDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (hwndOwner) {
        EnableWindow(hwndOwner, TRUE);
        SetForegroundWindow(hwndOwner);
    }

    if (st.accepted && !st.text.empty()) {
        outName = st.text;
        return true;
    }
    return false;
}

LinksBar::LinksBar() {
}

LinksBar::~LinksBar() {
    if (m_hwndTooltip && IsWindow(m_hwndTooltip)) {
        DestroyWindow(m_hwndTooltip);
        m_hwndTooltip = nullptr;
    }
}

HWND LinksBar::Create(HWND hwndParent, int id) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    WNDCLASSEXW wc = { sizeof(wc) };
    if (!GetClassInfoExW(hInst, LINKSBAR_CLASS, &wc)) {
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = LinksBar::WndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = Theme::Get().BrushSurface();
        wc.lpszClassName = LINKSBAR_CLASS;
        RegisterClassExW(&wc);
    }

    m_hwnd = CreateWindowExW(
        0, LINKSBAR_CLASS, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 100, 32,
        hwndParent, (HMENU)(INT_PTR)id, hInst, this
    );

    m_hwndTooltip = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASS, nullptr,
        WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        m_hwnd, nullptr, hInst, nullptr
    );
    SetWindowPos(m_hwndTooltip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    LoadLinks();
    return m_hwnd;
}

void LinksBar::RebuildDisplayEntries() {
    m_entries.clear();
    std::unordered_map<std::wstring, size_t> groupEntryIdx;

    // 1. Groups first (preserving first-seen order)
    for (size_t i = 0; i < m_links.size(); ++i) {
        if (!m_links[i].group.empty()) {
            auto it = groupEntryIdx.find(m_links[i].group);
            if (it == groupEntryIdx.end()) {
                DisplayEntry de;
                de.isGroup = true;
                de.groupName = m_links[i].group;
                de.memberIndices.push_back((int)i);
                groupEntryIdx[m_links[i].group] = m_entries.size();
                m_entries.push_back(std::move(de));
            } else {
                m_entries[it->second].memberIndices.push_back((int)i);
            }
        }
    }

    // 2. Ungrouped top-level links
    for (size_t i = 0; i < m_links.size(); ++i) {
        if (m_links[i].group.empty()) {
            DisplayEntry de;
            de.isGroup = false;
            de.linkIndex = (int)i;
            m_entries.push_back(std::move(de));
        }
    }
}

void LinksBar::LoadLinks() {
    m_links = Config::Get().links;
    RebuildDisplayEntries();
}

void LinksBar::SaveLinks() {
    Config::Get().links = m_links;
    Config::Get().Save();
    RebuildDisplayEntries();
}

void LinksBar::AddLink(const std::wstring& name, const std::wstring& path) {
    AddLinkToGroup(name, path, L"");
}

void LinksBar::AddLinkToGroup(const std::wstring& name, const std::wstring& path, const std::wstring& group) {
    if (path.empty()) return;
    std::wstring displayName = name;
    if (displayName.empty()) {
        displayName = ShellUtils::GetDisplayName(path);
    }
    m_links.push_back({ displayName, path, 0, group });
    SaveLinks();
    if (m_hwnd) InvalidateRect(m_hwnd, nullptr, TRUE);
}

void LinksBar::RemoveLink(int index) {
    if (index >= 0 && index < (int)m_links.size()) {
        m_links.erase(m_links.begin() + index);
        SaveLinks();
        if (m_hwnd) InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

void LinksBar::SetLinkColor(int index, COLORREF color) {
    if (index >= 0 && index < (int)m_links.size()) {
        m_links[index].color = color;
        SaveLinks();
        if (m_hwnd) InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

void LinksBar::SetLinkGroup(int index, const std::wstring& group) {
    if (index >= 0 && index < (int)m_links.size()) {
        m_links[index].group = group;
        SaveLinks();
        m_hoverIndex = -1;
        if (m_hwnd) InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

void LinksBar::RenameGroup(const std::wstring& oldName, const std::wstring& newName) {
    if (oldName.empty() || newName.empty() || oldName == newName) return;
    bool changed = false;
    for (auto& lk : m_links) {
        if (lk.group == oldName) {
            lk.group = newName;
            changed = true;
        }
    }
    if (changed) {
        SaveLinks();
        if (m_hwnd) InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

void LinksBar::UngroupAll(const std::wstring& groupName) {
    bool changed = false;
    for (auto& lk : m_links) {
        if (lk.group == groupName) {
            lk.group.clear();
            changed = true;
        }
    }
    if (changed) {
        SaveLinks();
        m_hoverIndex = -1;
        if (m_hwnd) InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

void LinksBar::RemoveGroup(const std::wstring& groupName) {
    size_t oldSz = m_links.size();
    m_links.erase(std::remove_if(m_links.begin(), m_links.end(),
        [&](const LinkItem& lk) { return lk.group == groupName; }), m_links.end());
    if (m_links.size() != oldSz) {
        SaveLinks();
        m_hoverIndex = -1;
        if (m_hwnd) InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

std::vector<std::wstring> LinksBar::GetGroupNames() const {
    std::vector<std::wstring> groups;
    for (const auto& lk : m_links) {
        if (!lk.group.empty() && std::find(groups.begin(), groups.end(), lk.group) == groups.end()) {
            groups.push_back(lk.group);
        }
    }
    return groups;
}

void LinksBar::UpdateLayout(int x, int y, int width, int height) {
    if (m_hwnd) {
        MoveWindow(m_hwnd, x, y, width, height, TRUE);
    }
}

void LinksBar::ScrollBy(int delta) {
    int oldOffset = m_scrollOffset;
    m_scrollOffset = std::clamp(m_scrollOffset + delta, 0, m_maxScroll);
    if (m_scrollOffset != oldOffset && m_hwnd) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void LinksBar::OpenPathWithTrigger(const std::wstring& path, bool isMiddle) {
    ActionTrigger trigger = GetCurrentTrigger(isMiddle, false);
    WindowAction act = Config::Get().actionLinks.ResolveAction(trigger);
    if (act == WindowAction::CurrentPane && onNavigate) onNavigate(path);
    else if (act == WindowAction::OtherPane && onOpenSplit) onOpenSplit(path);
    else if (act == WindowAction::NewTab && onOpenNewTab) onOpenNewTab(path);
    else if (act == WindowAction::BgTab && onOpenBgTab) onOpenBgTab(path);
    else if (act == WindowAction::Explorer) ShellUtils::OpenInExplorer(path);
}

void LinksBar::UpdateTooltip(int displayIndex) {
    if (!m_hwndTooltip) return;

    TOOLINFOW ti = { sizeof(ti) };
    ti.hwnd = m_hwnd;
    ti.uId = 1;

    if (displayIndex == -2) {
        ti.uFlags = TTF_SUBCLASS;
        m_tooltipText = I18n::Get().Pick(L"快捷链接", L"快速連結", L"Quick Links", L"クイック リンク");
        ti.lpszText = (LPWSTR)m_tooltipText.c_str();
        ti.rect = m_rcIcon;

        SendMessageW(m_hwndTooltip, TTM_DELTOOLW, 0, (LPARAM)&ti);
        SendMessageW(m_hwndTooltip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    } else if (displayIndex >= 0 && displayIndex < (int)m_entries.size()) {
        const auto& de = m_entries[displayIndex];
        ti.uFlags = TTF_SUBCLASS;
        if (de.isGroup) {
            m_tooltipText = I18n::Get().Pick(L"分组: ", L"群組: ", L"Group: ", L"グループ: ") +
                            de.groupName + L" (" + std::to_wstring(de.memberIndices.size()) + L")";
        } else if (de.linkIndex >= 0 && de.linkIndex < (int)m_links.size()) {
            m_tooltipText = m_links[de.linkIndex].path;
        } else {
            m_tooltipText.clear();
        }
        ti.lpszText = (LPWSTR)m_tooltipText.c_str();
        ti.rect = de.rc;

        SendMessageW(m_hwndTooltip, TTM_DELTOOLW, 0, (LPARAM)&ti);
        SendMessageW(m_hwndTooltip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    } else {
        SendMessageW(m_hwndTooltip, TTM_DELTOOLW, 0, (LPARAM)&ti);
    }
}

void LinksBar::ShowGroupPopup(const DisplayEntry& entry, POINT ptScreen) {
    auto& i18n = I18n::Get();
    HMENU hMenu = CreatePopupMenu();

    for (size_t i = 0; i < entry.memberIndices.size(); ++i) {
        int li = entry.memberIndices[i];
        if (li >= 0 && li < (int)m_links.size()) {
            AppendMenuW(hMenu, MF_STRING, 1000 + (UINT)i, m_links[li].name.c_str());
        }
    }
    if (!entry.memberIndices.empty()) {
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(hMenu, MF_STRING, 2001, i18n.Pick(L"添加当前目录到此分组(&A)", L"將目前目錄加入此群組(&A)", L"Add Current Folder Here(&A)", L"現在のフォルダーをこのグループに追加(&A)"));
    AppendMenuW(hMenu, MF_STRING, 2002, i18n.Pick(L"在新标签页打开全部(&T)", L"在新分頁開啟全部(&T)", L"Open All in New Tabs(&T)", L"すべてを新しいタブで開く(&T)"));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 2003, i18n.Pick(L"重命名分组(&R)...", L"重新命名群組(&R)...", L"Rename Group(&R)...", L"グループ名の変更(&R)..."));
    AppendMenuW(hMenu, MF_STRING, 2004, i18n.Pick(L"解散分组(&U)", L"解散群組(&U)", L"Ungroup Links(&U)", L"グループ解除(&U)"));

    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, ptScreen.x, ptScreen.y, 0, m_hwnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd >= 1000 && cmd < 1000 + (int)entry.memberIndices.size()) {
        int li = entry.memberIndices[cmd - 1000];
        if (li >= 0 && li < (int)m_links.size()) {
            OpenPathWithTrigger(m_links[li].path, false);
        }
    } else if (cmd == 2001) {
        std::wstring cur = onGetCurrentPath ? onGetCurrentPath() : L"";
        if (!cur.empty()) {
            AddLinkToGroup(L"", cur, entry.groupName);
        }
    } else if (cmd == 2002) {
        for (int li : entry.memberIndices) {
            if (li >= 0 && li < (int)m_links.size() && onOpenNewTab) {
                onOpenNewTab(m_links[li].path);
            }
        }
    } else if (cmd == 2003) {
        std::wstring newName;
        if (PromptGroupName(i18n.Pick(L"重命名分组", L"重新命名群組", L"Rename Group", L"グループ名の変更"), entry.groupName, newName)) {
            RenameGroup(entry.groupName, newName);
        }
    } else if (cmd == 2004) {
        UngroupAll(entry.groupName);
    }
}

LRESULT LinksBar::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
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

        HBRUSH hbrBg = Theme::Get().BrushSurface();
        FillRect(hdcMem, &rc, hbrBg);

        HPEN hPen = Theme::Get().PenBorder();
        HGDIOBJ oldPen = SelectObject(hdcMem, hPen);
        MoveToEx(hdcMem, 0, rc.bottom - 1, nullptr);
        LineTo(hdcMem, rc.right, rc.bottom - 1);
        SelectObject(hdcMem, oldPen);

        SetBkMode(hdcMem, TRANSPARENT);
        HFONT hFont = Theme::Get().GetUIFont(hwnd);
        HGDIOBJ oldFont = SelectObject(hdcMem, hFont);

        // Shortcut Links icon
        int iconW = Theme::Get().Scale(30, hwnd);
        m_rcIcon = { Theme::Get().Scale(6, hwnd), 0, Theme::Get().Scale(6, hwnd) + iconW, rc.bottom - 1 };

        if (m_hoverIcon) {
            RECT rcHover = { m_rcIcon.left, Theme::Get().Scale(2, hwnd), m_rcIcon.right, m_rcIcon.bottom - Theme::Get().Scale(2, hwnd) };
            int rad = Theme::Get().Scale(6, hwnd);
            Theme::Get().FillSmoothRoundRect(hdcMem, rcHover, rad, Theme::Get().ClrHover());
        }

        HFONT hIconFont = Theme::Get().GetIconFont(16, hwnd);
        HGDIOBJ oldIconFont = SelectObject(hdcMem, hIconFont);
        SetTextColor(hdcMem, m_hoverIcon ? Theme::Get().ClrAccent() : Theme::Get().ClrTextSecondary());
        wchar_t linkIcon[2] = { (wchar_t)0xE71B, 0 };
        DrawTextW(hdcMem, linkIcon, 1, &m_rcIcon, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdcMem, oldIconFont);
        DeleteObject(hIconFont);

        HFONT hSmallIconFont = Theme::Get().GetIconFont(11, hwnd);
        HFONT hChevronFont = Theme::Get().GetIconFont(9, hwnd);

        int startX = m_rcIcon.right + Theme::Get().Scale(4, hwnd);
        int padX = Theme::Get().Scale(11, hwnd);
        int spacing = Theme::Get().Scale(4, hwnd);
        int grpIconW = Theme::Get().Scale(15, hwnd);
        int grpChevW = Theme::Get().Scale(12, hwnd);
        int divGap = Theme::Get().Scale(10, hwnd);

        bool hasGroups = false;
        bool hasUngrouped = false;
        for (const auto& de : m_entries) {
            if (de.isGroup) hasGroups = true;
            else hasUngrouped = true;
        }
        bool showGroupDivider = (hasGroups && hasUngrouped);

        // Pre-measure all display entry widths
        int totalContentW = 0;
        std::vector<int> itemWidths(m_entries.size(), 0);
        bool passedLastGroup = false;
        for (size_t i = 0; i < m_entries.size(); ++i) {
            const auto& de = m_entries[i];
            if (showGroupDivider && !de.isGroup && !passedLastGroup) {
                passedLastGroup = true;
                totalContentW += divGap;
            }
            const std::wstring& label = de.isGroup ? de.groupName : m_links[de.linkIndex].name;
            SIZE sz = { 0 };
            GetTextExtentPoint32W(hdcMem, label.c_str(), (int)label.size(), &sz);
            if (de.isGroup) {
                itemWidths[i] = padX + grpIconW + sz.cx + grpChevW + padX;
            } else {
                itemWidths[i] = sz.cx + padX * 2;
            }
            totalContentW += itemWidths[i] + spacing;
        }

        int btnW = Theme::Get().Scale(26, hwnd);
        int btnH = h - Theme::Get().Scale(4, hwnd);
        int btnY = Theme::Get().Scale(2, hwnd);

        int rightReservedW = 0;
        int availableW = w - startX;

        if (totalContentW > availableW) {
            m_showScrollButtons = true;
            rightReservedW = btnW * 2 + Theme::Get().Scale(10, hwnd);
            int visibleRight = w - rightReservedW;
            m_maxScroll = (std::max)(0, totalContentW - (visibleRight - startX));
            m_scrollOffset = std::clamp(m_scrollOffset, 0, m_maxScroll);

            m_rcScrollRight = { w - btnW - Theme::Get().Scale(4, hwnd), btnY, w - Theme::Get().Scale(4, hwnd), btnY + btnH };
            m_rcScrollLeft = { m_rcScrollRight.left - btnW - Theme::Get().Scale(2, hwnd), btnY, m_rcScrollRight.left - Theme::Get().Scale(2, hwnd), btnY + btnH };
        } else {
            m_showScrollButtons = false;
            m_scrollOffset = 0;
            m_maxScroll = 0;
            SetRectEmpty(&m_rcScrollLeft);
            SetRectEmpty(&m_rcScrollRight);
        }

        int visibleRight = w - rightReservedW;

        HRGN hClip = CreateRectRgn(startX, 0, visibleRight, h);
        SelectClipRgn(hdcMem, hClip);
        DeleteObject(hClip);

        int curX = startX - m_scrollOffset;
        bool drewDivider = false;
        int rad = Theme::Get().Scale(7, hwnd);

        for (size_t i = 0; i < m_entries.size(); ++i) {
            auto& de = m_entries[i];
            if (showGroupDivider && !de.isGroup && !drewDivider) {
                drewDivider = true;
                int divX = curX + divGap / 2 - spacing / 2;
                HPEN hDivPen = Theme::Get().PenBorder();
                HGDIOBJ oldDP = SelectObject(hdcMem, hDivPen);
                MoveToEx(hdcMem, divX, Theme::Get().Scale(7, hwnd), nullptr);
                LineTo(hdcMem, divX, h - Theme::Get().Scale(7, hwnd));
                SelectObject(hdcMem, oldDP);
                curX += divGap;
            }

            int itemW = itemWidths[i];
            RECT rcItem = { curX, Theme::Get().Scale(2, hwnd), curX + itemW, rc.bottom - Theme::Get().Scale(3, hwnd) };
            de.rc = rcItem;

            bool isPressed = ((int)i == m_pressedIndex) || (!de.isGroup && m_dragging && de.linkIndex == m_dragLinkIndex);
            bool isHover = ((int)i == m_hoverIndex);

            if (de.isGroup) {
                bool isDark = Theme::Get().IsDarkMode();
                COLORREF grpBg = isPressed ? Theme::Get().ClrSelected()
                               : isHover   ? Theme::Get().ClrHover()
                                           : (isDark ? RGB(52, 52, 58) : RGB(230, 234, 240));
                Theme::Get().DrawSmoothRoundRect(hdcMem, rcItem, rad, grpBg, Theme::Get().ClrBorder(), 1.0f);

                // Folder glyph
                HGDIOBJ prevF = SelectObject(hdcMem, hSmallIconFont);
                SetTextColor(hdcMem, isHover ? Theme::Get().ClrAccent() : Theme::Get().ClrTextSecondary());
                RECT rcFld = { rcItem.left + padX - Theme::Get().Scale(2, hwnd), rcItem.top, rcItem.left + padX + grpIconW - Theme::Get().Scale(2, hwnd), rcItem.bottom };
                wchar_t fldGlyph[2] = { (wchar_t)0xE8B7, 0 };
                DrawTextW(hdcMem, fldGlyph, 1, &rcFld, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                // Group name
                SelectObject(hdcMem, hFont);
                SetTextColor(hdcMem, Theme::Get().ClrTextPrimary());
                RECT rcTxt = { rcItem.left + padX + grpIconW, rcItem.top, rcItem.right - padX - grpChevW + Theme::Get().Scale(2, hwnd), rcItem.bottom };
                DrawTextW(hdcMem, de.groupName.c_str(), -1, &rcTxt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                // Down chevron
                SelectObject(hdcMem, hChevronFont);
                SetTextColor(hdcMem, Theme::Get().ClrTextSecondary());
                RECT rcChev = { rcItem.right - padX - grpChevW + Theme::Get().Scale(3, hwnd), rcItem.top, rcItem.right - padX + Theme::Get().Scale(4, hwnd), rcItem.bottom };
                wchar_t chevGlyph[2] = { (wchar_t)0xE70D, 0 };
                DrawTextW(hdcMem, chevGlyph, 1, &rcChev, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                SelectObject(hdcMem, prevF);
            } else {
                if (isPressed) {
                    Theme::Get().DrawSmoothRoundRect(hdcMem, rcItem, rad, Theme::Get().ClrSelected(), Theme::Get().ClrBorder(), 1.0f);
                } else if (isHover) {
                    Theme::Get().DrawSmoothRoundRect(hdcMem, rcItem, rad, Theme::Get().ClrHover(), Theme::Get().ClrBorder(), 1.0f);
                }
                COLORREF textColor = (m_links[de.linkIndex].color != 0) ? m_links[de.linkIndex].color : Theme::Get().ClrTextPrimary();
                SetTextColor(hdcMem, textColor);
                DrawTextW(hdcMem, m_links[de.linkIndex].name.c_str(), -1, &rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            curX += itemW + spacing;
        }

        DeleteObject(hSmallIconFont);
        DeleteObject(hChevronFont);

        SelectClipRgn(hdcMem, nullptr);

        if (m_showScrollButtons) {
            RECT rcScrollBg = { visibleRight, 0, w, h - 1 };
            FillRect(hdcMem, &rcScrollBg, Theme::Get().BrushSurface());

            HPEN hPenSep = Theme::Get().PenBorder();
            HGDIOBJ oldPSep = SelectObject(hdcMem, hPenSep);
            MoveToEx(hdcMem, rcScrollBg.left, Theme::Get().Scale(4, hwnd), nullptr);
            LineTo(hdcMem, rcScrollBg.left, h - Theme::Get().Scale(4, hwnd));
            SelectObject(hdcMem, oldPSep);

            HFONT hScrollFont = Theme::Get().GetIconFont(11, hwnd);
            HGDIOBJ oldIconF = SelectObject(hdcMem, hScrollFont);

            bool leftCanScroll = (m_scrollOffset > 0);
            if (m_hoverScrollLeft && leftCanScroll) {
                Theme::Get().FillSmoothRoundRect(hdcMem, m_rcScrollLeft, Theme::Get().Scale(4, hwnd), Theme::Get().ClrHover());
            }
            SetTextColor(hdcMem, leftCanScroll ? (m_hoverScrollLeft ? Theme::Get().ClrAccent() : Theme::Get().ClrTextPrimary())
                                               : Theme::Get().ClrTextSecondary());
            wchar_t leftGlyph[2] = { 0xE76B, 0 };
            DrawTextW(hdcMem, leftGlyph, 1, &m_rcScrollLeft, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            bool rightCanScroll = (m_scrollOffset < m_maxScroll);
            if (m_hoverScrollRight && rightCanScroll) {
                Theme::Get().FillSmoothRoundRect(hdcMem, m_rcScrollRight, Theme::Get().Scale(4, hwnd), Theme::Get().ClrHover());
            }
            SetTextColor(hdcMem, rightCanScroll ? (m_hoverScrollRight ? Theme::Get().ClrAccent() : Theme::Get().ClrTextPrimary())
                                                 : Theme::Get().ClrTextSecondary());
            wchar_t rightGlyph[2] = { 0xE76C, 0 };
            DrawTextW(hdcMem, rightGlyph, 1, &m_rcScrollRight, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdcMem, oldIconF);
            DeleteObject(hScrollFont);
        }

        BitBlt(hdc, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);

        SelectObject(hdcMem, oldFont);
        SelectObject(hdcMem, oldBm);
        DeleteObject(hbm);
        DeleteDC(hdcMem);

        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEWHEEL: {
        if (!m_showScrollButtons) return 0;
        short delta = GET_WHEEL_DELTA_WPARAM(wParam);
        int step = Theme::Get().Scale(60, hwnd);
        ScrollBy(delta < 0 ? step : -step);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        POINT pt = { x, y };

        if (m_showScrollButtons) {
            if (PtInRect(&m_rcScrollLeft, pt)) {
                ScrollBy(-Theme::Get().Scale(80, hwnd));
                return 0;
            }
            if (PtInRect(&m_rcScrollRight, pt)) {
                ScrollBy(Theme::Get().Scale(80, hwnd));
                return 0;
            }
        }

        int visibleRight = m_showScrollButtons ? m_rcScrollLeft.left - Theme::Get().Scale(4, hwnd) : 100000;
        if (x < visibleRight) {
            for (size_t i = 0; i < m_entries.size(); ++i) {
                if (PtInRect(&m_entries[i].rc, pt)) {
                    m_pressedIndex = (int)i;
                    if (!m_entries[i].isGroup) {
                        m_dragPotential = true;
                        m_dragging = false;
                        m_dragLinkIndex = m_entries[i].linkIndex;
                        m_dragStart = pt;
                    } else {
                        m_dragPotential = false;
                        m_dragging = false;
                        m_dragLinkIndex = -1;
                    }
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, &m_entries[i].rc, TRUE);
                    return 0;
                }
            }
        }
        break;
    }

    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        POINT pt = { x, y };

        if (m_showScrollButtons) {
            bool oldHoverL = m_hoverScrollLeft;
            bool oldHoverR = m_hoverScrollRight;
            m_hoverScrollLeft = PtInRect(&m_rcScrollLeft, pt);
            m_hoverScrollRight = PtInRect(&m_rcScrollRight, pt);
            if (oldHoverL != m_hoverScrollLeft || oldHoverR != m_hoverScrollRight) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }

        if (m_dragPotential && (wParam & MK_LBUTTON)) {
            int dx = abs(x - m_dragStart.x);
            int dy = abs(y - m_dragStart.y);
            if (dx > 5 || dy > 5) {
                m_dragging = true;
                m_dragPotential = false;
            }
        }

        int visibleRight = m_showScrollButtons ? m_rcScrollLeft.left - Theme::Get().Scale(4, hwnd) : 100000;

        if (m_dragging && (wParam & MK_LBUTTON) && m_dragLinkIndex >= 0) {
            int targetLinkIdx = -1;
            int targetEntryIdx = -1;
            if (x < visibleRight) {
                for (size_t i = 0; i < m_entries.size(); ++i) {
                    if (!m_entries[i].isGroup && PtInRect(&m_entries[i].rc, pt)) {
                        targetLinkIdx = m_entries[i].linkIndex;
                        targetEntryIdx = (int)i;
                        break;
                    }
                }
            }

            if (targetLinkIdx != -1 && targetLinkIdx != m_dragLinkIndex &&
                targetLinkIdx < (int)m_links.size() && m_dragLinkIndex < (int)m_links.size()) {
                std::swap(m_links[m_dragLinkIndex], m_links[targetLinkIdx]);
                m_dragLinkIndex = targetLinkIdx;
                m_hoverIndex = targetEntryIdx;
                SaveLinks();
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        }

        bool isIconHover = PtInRect(&m_rcIcon, pt);
        if (isIconHover != m_hoverIcon) {
            m_hoverIcon = isIconHover;
            InvalidateRect(hwnd, &m_rcIcon, FALSE);
        }

        int newHover = -1;
        if (isIconHover) {
            newHover = -2;
        } else if (x < visibleRight) {
            for (size_t i = 0; i < m_entries.size(); ++i) {
                if (PtInRect(&m_entries[i].rc, pt)) {
                    newHover = (int)i;
                    break;
                }
            }
        }

        if (newHover != m_hoverIndex) {
            m_hoverIndex = newHover;
            UpdateTooltip(newHover);
            InvalidateRect(hwnd, nullptr, FALSE);

            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
        }
        return 0;
    }

    case WM_MOUSELEAVE: {
        m_hoverScrollLeft = false;
        m_hoverScrollRight = false;
        if (m_hoverIcon) {
            m_hoverIcon = false;
            InvalidateRect(hwnd, &m_rcIcon, FALSE);
        }
        if (!m_dragging) {
            m_hoverIndex = -1;
            UpdateTooltip(-1);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_CAPTURECHANGED: {
        m_dragging = false;
        m_dragPotential = false;
        m_dragLinkIndex = -1;
        m_pressedIndex = -1;
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }

    case WM_LBUTTONUP: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        POINT pt = { x, y };

        bool wasDragging = m_dragging;
        int pressedEntry = m_pressedIndex;
        if (GetCapture() == hwnd) {
            ReleaseCapture();
        }
        m_dragging = false;
        m_dragPotential = false;
        m_pressedIndex = -1;
        m_dragLinkIndex = -1;

        if (wasDragging) {
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }

        int visibleRight = m_showScrollButtons ? m_rcScrollLeft.left - Theme::Get().Scale(4, hwnd) : 100000;
        if (x < visibleRight) {
            for (size_t i = 0; i < m_entries.size(); ++i) {
                if (PtInRect(&m_entries[i].rc, pt)) {
                    if (m_entries[i].isGroup && (int)i == pressedEntry) {
                        POINT ptPop = { m_entries[i].rc.left, m_entries[i].rc.bottom };
                        ClientToScreen(hwnd, &ptPop);
                        ShowGroupPopup(m_entries[i], ptPop);
                    } else if (!m_entries[i].isGroup && m_entries[i].linkIndex >= 0 && m_entries[i].linkIndex < (int)m_links.size()) {
                        OpenPathWithTrigger(m_links[m_entries[i].linkIndex].path, false);
                    }
                    return 0;
                }
            }
        }
        return 0;
    }

    case WM_MBUTTONUP: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);

        int visibleRight = m_showScrollButtons ? m_rcScrollLeft.left - Theme::Get().Scale(4, hwnd) : 100000;
        if (x < visibleRight) {
            for (size_t i = 0; i < m_entries.size(); ++i) {
                if (PtInRect(&m_entries[i].rc, { x, y }) && !m_entries[i].isGroup) {
                    int li = m_entries[i].linkIndex;
                    if (li >= 0 && li < (int)m_links.size()) {
                        OpenPathWithTrigger(m_links[li].path, true);
                    }
                    return 0;
                }
            }
        }
        return 0;
    }

    case WM_RBUTTONUP: {
        if (GetCapture() == hwnd) ReleaseCapture();
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        POINT ptScreen = { x, y };
        ClientToScreen(hwnd, &ptScreen);

        int visibleRight = m_showScrollButtons ? m_rcScrollLeft.left - Theme::Get().Scale(4, hwnd) : 100000;
        int hitEntry = -1;
        if (x < visibleRight) {
            for (size_t i = 0; i < m_entries.size(); ++i) {
                if (PtInRect(&m_entries[i].rc, { x, y })) {
                    hitEntry = (int)i;
                    break;
                }
            }
        }

        auto& i18n = I18n::Get();
        HMENU hMenu = CreatePopupMenu();
        std::vector<std::wstring> existingGroups = GetGroupNames();

        if (hitEntry >= 0 && m_entries[hitEntry].isGroup) {
            const auto& de = m_entries[hitEntry];
            AppendMenuW(hMenu, MF_STRING, 101, i18n.Pick(L"添加当前目录到此分组(&A)", L"將目前目錄加入此群組(&A)", L"Add Current Folder to Group(&A)", L"現在のフォルダーをこのグループに追加(&A)"));
            AppendMenuW(hMenu, MF_STRING, 102, i18n.Pick(L"在新标签页打开组内全部(&T)", L"在新分頁開啟群組全部(&T)", L"Open All in New Tabs(&T)", L"グループ内すべてを新しいタブで開く(&T)"));
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMenu, MF_STRING, 103, i18n.Pick(L"重命名分组(&R)...", L"重新命名群組(&R)...", L"Rename Group(&R)...", L"グループ名の変更(&R)..."));
            AppendMenuW(hMenu, MF_STRING, 104, i18n.Pick(L"解散分组 (移至顶层)(&U)", L"解散群組 (移至頂層)(&U)", L"Ungroup to Top Level(&U)", L"グループを解除してトップへ移動(&U)"));
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMenu, MF_STRING, 105, i18n.Pick(L"删除分组及组内所有链接(&D)", L"刪除群組及群組內所有連結(&D)", L"Delete Group and All Links(&D)", L"グループとすべてのリンクを削除(&D)"));

            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, ptScreen.x, ptScreen.y, 0, hwnd, nullptr);
            DestroyMenu(hMenu);

            if (cmd == 101) {
                std::wstring cur = onGetCurrentPath ? onGetCurrentPath() : L"";
                if (!cur.empty()) AddLinkToGroup(L"", cur, de.groupName);
            } else if (cmd == 102) {
                for (int li : de.memberIndices) {
                    if (li >= 0 && li < (int)m_links.size() && onOpenNewTab) {
                        onOpenNewTab(m_links[li].path);
                    }
                }
            } else if (cmd == 103) {
                std::wstring newName;
                if (PromptGroupName(i18n.Pick(L"重命名分组", L"重新命名群組", L"Rename Group", L"グループ名の変更"), de.groupName, newName)) {
                    RenameGroup(de.groupName, newName);
                }
            } else if (cmd == 104) {
                UngroupAll(de.groupName);
            } else if (cmd == 105) {
                int ans = MessageBoxW(hwnd,
                    i18n.Pick(L"确定要删除此分组及其中的所有快捷链接吗？",
                              L"確定要刪除此群組及其中的所有快速連結嗎？",
                              L"Delete this group and all links inside it?",
                              L"このグループと中のすべてのリンクを削除しますか？"),
                    L"NeoMDIE", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
                if (ans == IDYES) {
                    RemoveGroup(de.groupName);
                }
            }
            return 0;
        }

        if (hitEntry >= 0 && !m_entries[hitEntry].isGroup) {
            int hitIndex = m_entries[hitEntry].linkIndex;
            AppendMenuW(hMenu, MF_STRING, 1, i18n.Pick(L"打开(&O)", L"開啟(&O)", L"Open(&O)", L"開く(&O)"));
            AppendMenuW(hMenu, MF_STRING, 2, i18n.Pick(L"在新标签页中打开(&T)", L"在新分頁中開啟(&T)", L"Open in New Tab(&T)", L"新しいタブで開く(&T)"));
            AppendMenuW(hMenu, MF_STRING, 7, i18n.Pick(L"在后台新标签页中打开(&B)", L"在背景新分頁中開啟(&B)", L"Open in Background Tab(&B)", L"バックグラウンド タブで開く(&B)"));
            AppendMenuW(hMenu, MF_STRING, 3, i18n.Pick(L"在新栏中打开(&S)", L"在新窗格中開啟(&S)", L"Open in New Pane(&S)", L"新しいペインで開く(&S)"));
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

            HMENU hMoveSub = CreatePopupMenu();
            AppendMenuW(hMoveSub, MF_STRING | (m_links[hitIndex].group.empty() ? MF_CHECKED : 0), 200,
                        i18n.Pick(L"无分组 (顶层)", L"無群組 (頂層)", L"Ungrouped (Top Level)", L"グループなし (トップ)"));
            if (!existingGroups.empty()) {
                AppendMenuW(hMoveSub, MF_SEPARATOR, 0, nullptr);
                for (size_t g = 0; g < existingGroups.size(); ++g) {
                    UINT flags = MF_STRING | (m_links[hitIndex].group == existingGroups[g] ? MF_CHECKED : 0);
                    AppendMenuW(hMoveSub, flags, 201 + (UINT)g, existingGroups[g].c_str());
                }
            }
            AppendMenuW(hMoveSub, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMoveSub, MF_STRING, 299, i18n.Pick(L"新建分组(&N)...", L"新增群組(&N)...", L"New Group(&N)...", L"新しいグループ(&N)..."));
            AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hMoveSub, i18n.Pick(L"移动到分组(&G)", L"移動至群組(&G)", L"Move to Group(&G)", L"グループへ移動(&G)"));

            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMenu, MF_STRING, 4, i18n.Pick(L"复制路径(&C)", L"複製路徑(&C)", L"Copy Path(&C)", L"パスをコピー(&C)"));
            AppendMenuW(hMenu, MF_STRING, 6, i18n.Pick(L"自定义文字颜色(&K)...", L"自訂文字顏色(&K)...", L"Set Custom Color(&K)...", L"文字色を設定(&K)..."));
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMenu, MF_STRING, 5, i18n.Pick(L"从链接栏移除(&D)", L"從連結列移除(&D)", L"Remove from Links Bar(&D)", L"リンク バーから削除(&D)"));

            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, ptScreen.x, ptScreen.y, 0, hwnd, nullptr);
            DestroyMenu(hMenu);

            if (cmd == 1 && onNavigate) onNavigate(m_links[hitIndex].path);
            else if (cmd == 2 && onOpenNewTab) onOpenNewTab(m_links[hitIndex].path);
            else if (cmd == 7 && onOpenBgTab) onOpenBgTab(m_links[hitIndex].path);
            else if (cmd == 3 && onOpenSplit) onOpenSplit(m_links[hitIndex].path);
            else if (cmd == 4) ShellUtils::CopyToClipboard(m_links[hitIndex].path);
            else if (cmd == 5) RemoveLink(hitIndex);
            else if (cmd == 6) {
                CHOOSECOLORW cc = { sizeof(cc) };
                cc.hwndOwner = hwnd;
                cc.lpCustColors = m_customColors;
                cc.rgbResult = m_links[hitIndex].color;
                cc.Flags = CC_FULLOPEN | CC_RGBINIT;
                if (ChooseColorW(&cc)) {
                    SetLinkColor(hitIndex, cc.rgbResult);
                }
            } else if (cmd == 200) {
                SetLinkGroup(hitIndex, L"");
            } else if (cmd >= 201 && cmd < 201 + (int)existingGroups.size()) {
                SetLinkGroup(hitIndex, existingGroups[cmd - 201]);
            } else if (cmd == 299) {
                std::wstring newGrp;
                if (PromptGroupName(i18n.Pick(L"新建分组", L"新增群組", L"New Group", L"新しいグループ"), L"", newGrp)) {
                    SetLinkGroup(hitIndex, newGrp);
                }
            }
            return 0;
        }

        // Empty space context menu
        AppendMenuW(hMenu, MF_STRING, 10, i18n.Pick(L"添加当前目录到链接栏(&A)", L"將目前目錄加入連結列(&A)", L"Add Current Folder(&A)", L"現在のフォルダーを追加(&A)"));
        AppendMenuW(hMenu, MF_STRING, 12, i18n.Pick(L"添加当前目录到新分组(&G)...", L"將目前目錄加入新群組(&G)...", L"Add Current Folder to New Group(&G)...", L"現在のフォルダーを新しいグループに追加(&G)..."));
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, 11, i18n.Pick(L"重置为默认链接(&R)", L"重設為預設連結(&R)", L"Reset to Default Links(&R)", L"既定のリンクにリセット(&R)"));

        int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, ptScreen.x, ptScreen.y, 0, hwnd, nullptr);
        DestroyMenu(hMenu);

        switch (cmd) {
        case 10:
            SendMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(9901, 0), 0);
            break;
        case 12: {
            std::wstring cur = onGetCurrentPath ? onGetCurrentPath() : L"";
            if (!cur.empty()) {
                std::wstring newGrp;
                if (PromptGroupName(i18n.Pick(L"新建分组", L"新增群組", L"New Group", L"新しいグループ"), L"", newGrp)) {
                    AddLinkToGroup(L"", cur, newGrp);
                }
            }
            break;
        }
        case 11: {
            Config::Get().links.clear();
            wchar_t userProfile[MAX_PATH];
            if (GetEnvironmentVariableW(L"USERPROFILE", userProfile, MAX_PATH) > 0) {
                Config::Get().links.push_back({ I18n::Get().T(StringId::Desktop), std::wstring(userProfile) + L"\\Desktop", 0, L"" });
                Config::Get().links.push_back({ I18n::Get().T(StringId::Downloads), std::wstring(userProfile) + L"\\Downloads", 0, L"" });
                Config::Get().links.push_back({ I18n::Get().T(StringId::Documents), std::wstring(userProfile) + L"\\Documents", 0, L"" });
                Config::Get().links.push_back({ I18n::Get().T(StringId::Pictures), std::wstring(userProfile) + L"\\Pictures", 0, L"" });
            }
            Config::Get().Save();
            m_links = Config::Get().links;
            RebuildDisplayEntries();
            InvalidateRect(hwnd, nullptr, TRUE);
            break;
        }
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK LinksBar::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LinksBar* pThis = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCT* cs = (CREATESTRUCT*)lParam;
        pThis = (LinksBar*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)pThis);
        pThis->m_hwnd = hwnd;
    } else {
        pThis = (LinksBar*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (pThis) {
        return pThis->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
