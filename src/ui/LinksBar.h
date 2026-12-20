#pragma once
#include "..\Common.h"



class LinksBar {
public:
    LinksBar();
    ~LinksBar();

    HWND Create(HWND hwndParent, int id);
    HWND GetHwnd() const { return m_hwnd; }

    void LoadLinks();
    void SaveLinks();
    void AddLink(const std::wstring& name, const std::wstring& path);
    void AddLinkToGroup(const std::wstring& name, const std::wstring& path, const std::wstring& group);
    void RemoveLink(int index);
    void SetLinkColor(int index, COLORREF color);
    void SetLinkGroup(int index, const std::wstring& group);
    void RenameGroup(const std::wstring& oldName, const std::wstring& newName);
    void UngroupAll(const std::wstring& groupName);
    void RemoveGroup(const std::wstring& groupName);
    std::vector<std::wstring> GetGroupNames() const;
    const std::vector<LinkItem>& GetLinks() const { return m_links; }

    void UpdateLayout(int x, int y, int width, int height);

    std::function<void(const std::wstring& path)> onNavigate;
    std::function<void(const std::wstring& path)> onOpenNewTab;
    std::function<void(const std::wstring& path)> onOpenBgTab;
    std::function<void(const std::wstring& path)> onOpenSplit;
    std::function<std::wstring()> onGetCurrentPath;

private:
    struct DisplayEntry {
        bool isGroup = false;
        std::wstring groupName;
        int linkIndex = -1;            // valid when !isGroup
        std::vector<int> memberIndices; // valid when isGroup
        RECT rc = { 0 };
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void RebuildDisplayEntries();
    void UpdateTooltip(int displayIndex);
    void ShowGroupPopup(const DisplayEntry& entry, POINT ptScreen);
    bool PromptGroupName(const std::wstring& title, const std::wstring& initial, std::wstring& outName);
    void OpenPathWithTrigger(const std::wstring& path, bool isMiddle = false);

    HWND m_hwnd = nullptr;
    HWND m_hwndTooltip = nullptr;
    std::wstring m_tooltipText;
    std::vector<LinkItem> m_links;
    std::vector<DisplayEntry> m_entries;
    int m_hoverIndex = -1;   // index into m_entries, -2 = icon, -1 = none
    int m_pressedIndex = -1; // index into m_entries
    RECT m_rcIcon = { 0 };
    bool m_hoverIcon = false;
    bool m_dragging = false;
    bool m_dragPotential = false;
    int m_dragLinkIndex = -1;
    POINT m_dragStart = { 0, 0 };
    COLORREF m_customColors[16] = { 0 };

    int m_scrollOffset = 0;
    int m_maxScroll = 0;
    bool m_showScrollButtons = false;
    RECT m_rcScrollLeft = { 0 };
    RECT m_rcScrollRight = { 0 };
    bool m_hoverScrollLeft = false;
    bool m_hoverScrollRight = false;
    void ScrollBy(int delta);
};
