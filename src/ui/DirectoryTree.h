#pragma once
#include "..\Common.h"
#include "..\core\ShellItem.h"

struct TreeNodeData {
    std::wstring path;
    bool isDrive = false;
    bool childrenLoaded = false;
};

class DirectoryTree {
public:
    DirectoryTree();
    ~DirectoryTree();

    HWND Create(HWND hwndParent, int id);
    HWND GetHwnd() const { return m_hwnd; }

    void Populate();
    void Refresh();
    void RefreshQuickAccess();
    void SelectPath(const std::wstring& path);
    void ApplyTheme();
    void ApplyViewMetrics();

    void UpdateLayout(int x, int y, int width, int height);

    std::function<void(const std::wstring& path)> onPathSelected;
    std::function<void(int cmd, const std::wstring& path)> onCustomCommand;

private:
    static LRESULT CALLBACK ParentSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    static LRESULT CALLBACK TreeSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    static LRESULT CALLBACK StickyWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void PopulateQuickAccess(HTREEITEM hParent);
    void PopulateThisPC(HTREEITEM hParent);
    void PopulateLinux(HTREEITEM hParent, const std::vector<NeoShellItem>& distros);
    void PopulateChildren(HTREEITEM hParent, const std::wstring& folderPath);
    void AddSpecialFolder(HTREEITEM hParent, const wchar_t* name, int csidl);
    void FreeAllNodeData();
    HTREEITEM FindOrLoadChildPath(HTREEITEM hParent, const std::wstring& targetPath);
    void UpdateStickyItems();
    void SyncStickyWindowGeometry();
    int GetStickyHeight() const;
    void PaintStickyHeader(HDC hdc);
    void OnStickyClick(int index);

    HWND m_hwndParent = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_hwndSticky = nullptr;
    int m_controlId = 0;
    int m_layoutX = 0;
    int m_layoutY = 0;
    int m_layoutW = 0;
    int m_layoutH = 0;
    bool m_syncing = false;
    std::vector<HTREEITEM> m_stickyItems;
    int m_stickyHoverIdx = -1;
    bool m_stickyTrackingMouse = false;

    HTREEITEM m_hQuickAccess = nullptr;
    HTREEITEM m_hThisPC = nullptr;
    HTREEITEM m_hLinux = nullptr;
    HTREEITEM m_hDropHighlight = nullptr;

    class DropTarget* m_pDropTarget = nullptr;
    void StartDragDrop(HTREEITEM hItem);
    std::vector<TreeNodeData*> m_nodeDataList;
    HFONT m_hFontDensity = nullptr;
    int m_thisPcGen = 0;
};
