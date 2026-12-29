#include "..\core\Config.h"
#include "FileListView.h"
#include "resource.h"
#include <unordered_set>
#include <list>
#include <propkey.h>
#include <propsys.h>
#include <gdiplus.h>
#include <imm.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "propsys.lib")
#include "Theme.h"
#include "FolderIconDialog.h"
#include "..\core\I18n.h"
#include "..\core\ShellUtils.h"

const UINT FileListView::WM_NOTIFY_DIR_CHANGED;
const UINT FileListView::WM_NOTIFY_FOLDER_SIZE;

namespace {
class SharedThumbnailCache {
public:
    static constexpr size_t kMaxThumbEntries = 400;
    static constexpr size_t kMaxThumbBytes = 48ULL * 1024 * 1024; // 48 MB memory budget across all tabs/panes
    static constexpr size_t kMaxDimEntries = 600;

    static SharedThumbnailCache& Get() {
        static SharedThumbnailCache instance;
        return instance;
    }

    static size_t ComputeBitmapBytes(HBITMAP hbmp) {
        if (!hbmp) return 0;
        BITMAP bm = { 0 };
        if (GetObjectW(hbmp, sizeof(bm), &bm) == sizeof(bm) && bm.bmHeight > 0 && bm.bmWidthBytes > 0) {
            return (size_t)bm.bmWidthBytes * (size_t)bm.bmHeight;
        }
        return 256ULL * 256ULL * 4ULL;
    }

    std::shared_ptr<FileListView::SharedThumbBitmap> GetThumb(const std::wstring& path, FILETIME modTime, uint64_t fileSize) {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_thumbMap.find(path);
        if (it == m_thumbMap.end()) return nullptr;
        if (it->second.modTime.dwLowDateTime != modTime.dwLowDateTime ||
            it->second.modTime.dwHighDateTime != modTime.dwHighDateTime ||
            it->second.fileSize != fileSize) {
            m_totalThumbBytes = (m_totalThumbBytes >= it->second.bytes) ? (m_totalThumbBytes - it->second.bytes) : 0;
            m_thumbLru.erase(it->second.lruIt);
            m_thumbMap.erase(it);
            return nullptr;
        }
        m_thumbLru.splice(m_thumbLru.begin(), m_thumbLru, it->second.lruIt);
        return it->second.bmp;
    }

    bool HasThumb(const std::wstring& path, FILETIME modTime, uint64_t fileSize) {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_thumbMap.find(path);
        if (it == m_thumbMap.end()) return false;
        return (it->second.modTime.dwLowDateTime == modTime.dwLowDateTime &&
                it->second.modTime.dwHighDateTime == modTime.dwHighDateTime &&
                it->second.fileSize == fileSize);
    }

    void PutThumb(const std::wstring& path, FILETIME modTime, uint64_t fileSize, std::shared_ptr<FileListView::SharedThumbBitmap> bmp) {
        if (!bmp || !bmp->hbmp) return;
        size_t bytes = ComputeBitmapBytes(bmp->hbmp);
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_thumbMap.find(path);
        if (it != m_thumbMap.end()) {
            m_totalThumbBytes = (m_totalThumbBytes >= it->second.bytes) ? (m_totalThumbBytes - it->second.bytes) : 0;
            it->second.bmp = std::move(bmp);
            it->second.modTime = modTime;
            it->second.fileSize = fileSize;
            it->second.bytes = bytes;
            m_totalThumbBytes += bytes;
            m_thumbLru.splice(m_thumbLru.begin(), m_thumbLru, it->second.lruIt);
        } else {
            m_thumbLru.push_front(path);
            m_thumbMap[path] = { std::move(bmp), modTime, fileSize, bytes, m_thumbLru.begin() };
            m_totalThumbBytes += bytes;
        }
        while ((m_thumbMap.size() > kMaxThumbEntries || m_totalThumbBytes > kMaxThumbBytes) && !m_thumbLru.empty()) {
            const std::wstring& oldestKey = m_thumbLru.back();
            auto oldIt = m_thumbMap.find(oldestKey);
            if (oldIt != m_thumbMap.end()) {
                m_totalThumbBytes = (m_totalThumbBytes >= oldIt->second.bytes) ? (m_totalThumbBytes - oldIt->second.bytes) : 0;
                m_thumbMap.erase(oldIt);
            }
            m_thumbLru.pop_back();
        }
    }

    std::wstring GetDim(const std::wstring& path) {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_dimMap.find(path);
        if (it == m_dimMap.end()) return L"";
        m_dimLru.splice(m_dimLru.begin(), m_dimLru, it->second.lruIt);
        return it->second.dim;
    }

    void PutDim(const std::wstring& path, const std::wstring& dim) {
        if (dim.empty()) return;
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_dimMap.find(path);
        if (it != m_dimMap.end()) {
            it->second.dim = dim;
            m_dimLru.splice(m_dimLru.begin(), m_dimLru, it->second.lruIt);
            return;
        }
        m_dimLru.push_front(path);
        m_dimMap[path] = { dim, m_dimLru.begin() };
        while (m_dimMap.size() > kMaxDimEntries && !m_dimLru.empty()) {
            const std::wstring& oldestKey = m_dimLru.back();
            m_dimMap.erase(oldestKey);
            m_dimLru.pop_back();
        }
    }

private:
    struct ThumbNode {
        std::shared_ptr<FileListView::SharedThumbBitmap> bmp;
        FILETIME modTime{ 0, 0 };
        uint64_t fileSize = 0;
        size_t bytes = 0;
        std::list<std::wstring>::iterator lruIt;
    };
    struct DimNode {
        std::wstring dim;
        std::list<std::wstring>::iterator lruIt;
    };

    std::mutex m_mutex;
    size_t m_totalThumbBytes = 0;
    std::list<std::wstring> m_thumbLru;
    std::unordered_map<std::wstring, ThumbNode> m_thumbMap;
    std::list<std::wstring> m_dimLru;
    std::unordered_map<std::wstring, DimNode> m_dimMap;
};
} // namespace

static void DrawDriveCapacityBar(HDC hdc, const RECT& barRc, uint64_t freeBytes, uint64_t totalBytes) {
    if (totalBytes == 0 || barRc.right <= barRc.left || barRc.bottom <= barRc.top) return;
    HBRUSH hbrTrack = CreateSolidBrush(Theme::Get().IsDarkMode() ? RGB(60, 62, 68) : RGB(224, 226, 230));
    FillRect(hdc, &barRc, hbrTrack);
    DeleteObject(hbrTrack);

    uint64_t used = (totalBytes >= freeBytes) ? (totalBytes - freeBytes) : 0;
    int barW = barRc.right - barRc.left;
    int fillW = (int)((used * (uint64_t)barW) / totalBytes);
    if (fillW > 0) {
        RECT fillRc = barRc;
        fillRc.right = fillRc.left + fillW;
        bool warning = (used * 100 / totalBytes) >= 90;
        COLORREF barClr = warning ? RGB(232, 17, 35) : Theme::Get().ClrAccent();
        HBRUSH hbrFill = CreateSolidBrush(barClr);
        FillRect(hdc, &fillRc, hbrFill);
        DeleteObject(hbrFill);
    }
}

static bool DetectBitmapHasAlpha(HBITMAP hbmp) {
    if (!hbmp) return false;
    DIBSECTION ds = { 0 };
    if (GetObject(hbmp, sizeof(ds), &ds) == sizeof(ds) && ds.dsBm.bmBits && ds.dsBm.bmBitsPixel == 32) {
        const uint32_t* pPixels = (const uint32_t*)ds.dsBm.bmBits;
        int totalPixels = ds.dsBm.bmWidth * ds.dsBm.bmHeight;
        int step = (totalPixels > 1024) ? (totalPixels / 512) : 1;
        for (int i = 0; i < totalPixels; i += step) {
            if (((pPixels[i] >> 24) & 0xFF) > 0) {
                return true;
            }
        }
    }
    return false;
}

static void DrawThumbnail(HDC hdc, const RECT& rcIcon, HBITMAP hbmp, bool hasAlpha, bool isSelected, bool isHot, HWND hwnd) {
    BITMAP bm;
    if (!GetObject(hbmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return;

    int iconW = rcIcon.right - rcIcon.left;
    int iconH = rcIcon.bottom - rcIcon.top;
    if (iconW <= 0 || iconH <= 0) return;

    // Aspect ratio fit inside rcIcon
    int drawW = iconW;
    int drawH = iconH;
    if ((int64_t)bm.bmWidth * iconH > (int64_t)bm.bmHeight * iconW) {
        drawW = iconW;
        drawH = (int)((int64_t)bm.bmHeight * iconW / bm.bmWidth);
    } else {
        drawH = iconH;
        drawW = (int)((int64_t)bm.bmWidth * iconH / bm.bmHeight);
    }
    if (drawW < 1) drawW = 1;
    if (drawH < 1) drawH = 1;

    int posX = rcIcon.left + (iconW - drawW) / 2;
    int posY = rcIcon.top + (iconH - drawH) / 2;

    // Erase default system icon behind thumbnail
    HBRUSH hbrBg = isSelected ? Theme::Get().BrushSelected() : (isHot ? Theme::Get().BrushHover() : Theme::Get().BrushBackground());
    FillRect(hdc, &rcIcon, hbrBg);

    if (hasAlpha) {
        DIBSECTION ds = { 0 };
        if (GetObject(hbmp, sizeof(ds), &ds) == sizeof(ds) && ds.dsBm.bmBits && ds.dsBm.bmBitsPixel == 32) {
            Gdiplus::Graphics g(hdc);
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            Gdiplus::Bitmap gpBmp(ds.dsBm.bmWidth, ds.dsBm.bmHeight, ds.dsBm.bmWidthBytes, PixelFormat32bppPARGB, (BYTE*)ds.dsBm.bmBits);
            g.DrawImage(&gpBmp, posX, posY, drawW, drawH);
            return;
        }
    }

    // Fast GDI HALFTONE path for opaque thumbnails (JPG/video/etc.)
    HDC hdcMem = CreateCompatibleDC(hdc);
    if (hdcMem) {
        HGDIOBJ oldBmp = SelectObject(hdcMem, hbmp);
        int oldMode = SetStretchBltMode(hdc, HALFTONE);
        POINT oldOrg = { 0 };
        SetBrushOrgEx(hdc, 0, 0, &oldOrg);
        StretchBlt(hdc, posX, posY, drawW, drawH, hdcMem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
        SetBrushOrgEx(hdc, oldOrg.x, oldOrg.y, nullptr);
        SetStretchBltMode(hdc, oldMode);
        SelectObject(hdcMem, oldBmp);
        DeleteDC(hdcMem);
    }
}

static void DrawSmoothCheckmark(HDC hdc, const RECT& rcBox, HWND hwnd) {
    int iconH = Theme::Get().Scale(10, hwnd);
    LOGFONTW lf = { 0 };
    lf.lfHeight = -iconH;
    lf.lfWeight = FW_BOLD;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    StringCchCopyW(lf.lfFaceName, LF_FACESIZE, Theme::Get().GetIconFontFace());
    HFONT hFont = CreateFontIndirectW(&lf);
    HGDIOBJ oldFont = SelectObject(hdc, hFont);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));

    wchar_t glyph[2] = { (wchar_t)0xE73E, 0 };
    RECT rcDraw = rcBox;
    DrawTextW(hdc, glyph, 1, &rcDraw, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, oldFont);
    DeleteObject(hFont);
}

static void DrawItemCheckBox(HDC hdc, const RECT& rcBox, bool isChecked, HWND hwnd) {
    int rad = Theme::Get().Scale(3, hwnd);
    bool isDark = Theme::Get().IsDarkMode();
    COLORREF boxBg = isChecked ? Theme::Get().ClrAccent() : (isDark ? RGB(45, 45, 45) : RGB(255, 255, 255));
    COLORREF boxBorder = isChecked ? Theme::Get().ClrAccent() : (isDark ? RGB(130, 130, 130) : RGB(150, 150, 150));

    HBRUSH hbrBox = CreateSolidBrush(boxBg);
    HPEN hpenBox = CreatePen(PS_SOLID, 1, boxBorder);
    HGDIOBJ oldBrush = SelectObject(hdc, hbrBox);
    HGDIOBJ oldPen = SelectObject(hdc, hpenBox);
    RoundRect(hdc, rcBox.left, rcBox.top, rcBox.right, rcBox.bottom, rad, rad);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hbrBox);
    DeleteObject(hpenBox);

    if (isChecked) {
        DrawSmoothCheckmark(hdc, rcBox, hwnd);
    }
}

static RECT GetIconViewCheckBoxRect(const RECT& rcCell, HWND hwnd) {
    int boxSize = Theme::Get().Scale(15, hwnd);
    int pad = Theme::Get().Scale(6, hwnd);
    return { rcCell.left + pad, rcCell.top + pad, rcCell.left + pad + boxSize, rcCell.top + pad + boxSize };
}

struct ContentViewLayout {
    bool showChk = false;
    RECT rcChk = { 0 };
    int iconSize = 32;
    int iconX = 0;
    int col1Left = 0;
    int col1Right = 0;
    int col2Left = 0;
    int col2Right = 0;
    int col3Left = 0;
    int col3Right = 0;
    int dateLeft = 0;
    int dateRight = 0;
};

static ContentViewLayout ComputeContentViewLayout(HWND hwnd, const RECT& rcItem, bool hasCol2) {
    ContentViewLayout l;
    l.showChk = Config::Get().showItemCheckBoxes;
    l.iconSize = Theme::Get().Scale(32, hwnd);
    int pad = Theme::Get().Scale(12, hwnd);
    if (l.showChk) {
        int boxSize = Theme::Get().Scale(14, hwnd);
        int chkX = rcItem.left + Theme::Get().Scale(10, hwnd);
        int chkY = rcItem.top + (rcItem.bottom - rcItem.top - boxSize) / 2;
        l.rcChk = { chkX, chkY, chkX + boxSize, chkY + boxSize };
        l.iconX = l.rcChk.right + Theme::Get().Scale(10, hwnd);
    } else {
        l.iconX = rcItem.left + Theme::Get().Scale(12, hwnd);
    }
    l.col1Left = l.iconX + l.iconSize + pad;

    int colGap = Theme::Get().Scale(16, hwnd);
    int rightPad = Theme::Get().Scale(16, hwnd);
    int availW = (std::max)(Theme::Get().Scale(260, hwnd), (int)(rcItem.right - l.col1Left - rightPad));

    // Compact, balanced columns: cap Col 1 & Col 2 so filenames and modified dates
    // stay comfortably close even on wide / maximized monitors.
    int col1W = std::clamp(availW * 38 / 100, Theme::Get().Scale(140, hwnd), Theme::Get().Scale(300, hwnd));
    int col2W = std::clamp(availW * 24 / 100, Theme::Get().Scale(120, hwnd), Theme::Get().Scale(195, hwnd));

    l.col1Right = l.col1Left + col1W;
    l.col2Left = l.col1Right + colGap;
    l.col2Right = l.col2Left + col2W;
    l.col3Left = l.col2Right + colGap;
    l.col3Right = rcItem.right - rightPad;

    // When a directory contains ONLY folders (Col 2 is empty on every row),
    // place the date column right next to the filename column with no blank gap!
    l.dateLeft = hasCol2 ? l.col3Left : l.col2Left;
    l.dateRight = l.col3Right;
    return l;
}

FileListView::FileListView() {
    m_foldersFirst = Config::Get().foldersFirst;
    m_hideDotFiles = Config::Get().hideDotFiles;
    m_activeColumns = { ColumnId::Name, ColumnId::DateModified, ColumnId::Type, ColumnId::Size };
}

FileListView::~FileListView() {
    SaveColumnWidths();
    ClearThumbnails();
    if (m_hFontText) {
        DeleteObject(m_hFontText);
        m_hFontText = nullptr;
    }
    if (m_hFontRowMetric) {
        DeleteObject(m_hFontRowMetric);
        m_hFontRowMetric = nullptr;
    }
    CancelSearch();
    ReapLocalRefreshJobs(true);
    if (m_pDropTarget && m_hwnd) {
        RevokeDragDrop(m_hwnd);
        m_pDropTarget->Release();
        m_pDropTarget = nullptr;
    }
    m_calcSize.CancelAll();
    CancelCustomIconLoader();
    m_watcher.Stop();
    m_gesture.Detach();
}

HWND FileListView::Create(HWND hwndParent, int id) {
    m_hwndParent = hwndParent;
    m_controlId = id;
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS |
                  LVS_REPORT | LVS_OWNERDATA | LVS_SHAREIMAGELISTS | LVS_SHOWSELALWAYS | LVS_EDITLABELS;

    m_hwnd = CreateWindowExW(
        0, WC_LISTVIEWW, L"", style,
        0, 0, 400, 300,
        hwndParent, (HMENU)(INT_PTR)id, hInst, nullptr
    );

    DWORD exStyle = LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP | LVS_EX_SUBITEMIMAGES | LVS_EX_INFOTIP;
    if (Config::Get().showItemCheckBoxes) {
        exStyle |= LVS_EX_CHECKBOXES;
    }
    ListView_SetExtendedListViewStyle(m_hwnd, exStyle);
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_LABELTIP, 0);
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_INFOTIP, LVS_EX_INFOTIP);

    HWND hTip = ListView_GetToolTips(m_hwnd);
    if (hTip) {
        SendMessageW(hTip, WM_SETFONT, (WPARAM)Theme::Get().GetUIFont(m_hwnd), TRUE);
        SendMessageW(hTip, TTM_SETMAXTIPWIDTH, 0, 500);
    }

    HIMAGELIST himlSmall = ShellUtils::GetSystemImageList(false);
    HIMAGELIST himlLarge = ShellUtils::GetSystemImageList(true);
    ListView_SetImageList(m_hwnd, himlSmall, LVSIL_SMALL);
    ListView_SetImageList(m_hwnd, himlLarge, LVSIL_NORMAL);

    Theme::Get().ApplyToWindow(m_hwnd);
    SendMessageW(m_hwnd, WM_SETFONT, (WPARAM)Theme::Get().GetUIFont(m_hwnd), TRUE);

    InitColumns();
    ApplyTheme();
    ApplyDensity(Config::Get().listDensity);
    UpdateHeaderCheckBox();

    SetWindowSubclass(hwndParent, FileListView::ParentSubclassProc, (UINT_PTR)this, (DWORD_PTR)this);
    SetWindowSubclass(m_hwnd, FileListView::ListSubclassProc, (UINT_PTR)this, (DWORD_PTR)this);

    // Register OLE Drag & Drop target
    m_pDropTarget = new DropTarget(m_hwnd, [this](POINT ptScreen, bool& outIsSubFolder) -> std::wstring {
        POINT ptClient = ptScreen;
        ScreenToClient(m_hwnd, &ptClient);
        LVHITTESTINFO lvhti = { 0 };
        lvhti.pt = ptClient;
        int hitIndex = ListView_HitTest(m_hwnd, &lvhti);
        if (hitIndex >= 0 && hitIndex < (int)m_filteredIndices.size()) {
            int idx = m_filteredIndices[hitIndex];
            if (m_allItems[idx].isFolder && !m_allItems[idx].isDrive) {
                outIsSubFolder = true;
                return m_allItems[idx].fullPath;
            }
        }
        outIsSubFolder = false;
        return m_currentPath;
    });

    m_pDropTarget->onDragHover = [this](POINTL pt) {
        POINT ptClient = { pt.x, pt.y };
        ScreenToClient(m_hwnd, &ptClient);
        LVHITTESTINFO lvhti = { 0 };
        lvhti.pt = ptClient;
        int hitIndex = ListView_HitTest(m_hwnd, &lvhti);
        int newHighlight = -1;
        if (hitIndex >= 0 && hitIndex < (int)m_filteredIndices.size()) {
            int idx = m_filteredIndices[hitIndex];
            if (m_allItems[idx].isFolder && !m_allItems[idx].isDrive) {
                newHighlight = hitIndex;
            }
        }
        if (m_dropHighlightItem != newHighlight) {
            if (m_dropHighlightItem != -1) {
                ListView_SetItemState(m_hwnd, m_dropHighlightItem, 0, LVIS_DROPHILITED);
            }
            m_dropHighlightItem = newHighlight;
            if (m_dropHighlightItem != -1) {
                ListView_SetItemState(m_hwnd, m_dropHighlightItem, LVIS_DROPHILITED, LVIS_DROPHILITED);
            }
        }
    };

    m_pDropTarget->onDragLeave = [this]() {
        if (m_dropHighlightItem != -1) {
            ListView_SetItemState(m_hwnd, m_dropHighlightItem, 0, LVIS_DROPHILITED);
            m_dropHighlightItem = -1;
        }
    };

    m_pDropTarget->onFilesDropped = [this](const std::wstring& targetDir, const std::vector<std::wstring>& files, bool isMove) {
        if (ShellUtils::CopyOrMoveFiles(m_hwnd, targetDir, files, isMove)) {
            Refresh();
        }
    };

    RegisterDragDrop(m_hwnd, m_pDropTarget);
    m_gesture.Attach(m_hwnd);

    return m_hwnd;
}

static std::wstring GetColumnTitle(ColumnId id) {
    auto& i18n = I18n::Get();
    switch (id) {
    case ColumnId::Name:         return i18n.Pick(L"名称", L"名稱", L"Name", L"名前");
    case ColumnId::DateModified: return i18n.Pick(L"修改日期", L"修改日期", L"Date modified", L"更新日時");
    case ColumnId::Type:         return i18n.Pick(L"类型", L"類型", L"Type", L"種類");
    case ColumnId::Size:         return i18n.Pick(L"大小", L"大小", L"Size", L"サイズ");
    case ColumnId::DateCreated:  return i18n.Pick(L"创建日期", L"建立日期", L"Date created", L"作成日時");
    case ColumnId::Attributes:   return i18n.Pick(L"属性", L"屬性", L"Attributes", L"属性");
    case ColumnId::Authors:      return i18n.Pick(L"作者", L"作者", L"Authors", L"作成者");
    case ColumnId::Title:        return i18n.Pick(L"标题", L"標題", L"Title", L"タイトル");
    case ColumnId::Tags:         return i18n.Pick(L"标记", L"標記", L"Tags", L"タグ");
    case ColumnId::Path:         return i18n.Pick(L"文件夹路径", L"資料夾路徑", L"Folder path", L"フォルダー パス");
    default:                     return L"";
    }
}

static int GetDefaultColumnWidth(ColumnId id) {
    switch (id) {
    case ColumnId::Name:         return 300;
    case ColumnId::DateModified: return 160;
    case ColumnId::Type:         return 130;
    case ColumnId::Size:         return 120;
    case ColumnId::DateCreated:  return 160;
    case ColumnId::Attributes:   return 90;
    case ColumnId::Authors:      return 110;
    case ColumnId::Title:        return 130;
    case ColumnId::Tags:         return 110;
    case ColumnId::Path:         return 260;
    default:                     return 120;
    }
}

struct ChooseDetailsData {
    std::vector<ColumnId> activeCols;
    bool confirmed = false;
};

static LRESULT CALLBACK ChooseDetailsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ChooseDetailsData* pData = (ChooseDetailsData*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_NCCREATE: {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lParam;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    case WM_CREATE: {
        auto& i18n = I18n::Get();
        HFONT hFont = Theme::Get().GetUIFont(hwnd);

        HWND hLabel = CreateWindowExW(0, WC_STATICW,
            i18n.Pick(L"选择要在该文件夹中为此窗口显示的详细信息(&S):",
                      L"選擇要在此資料夾中為此視窗顯示的詳細資料(&S):",
                      L"Select the details you want to display for the items in this folder(&S):",
                      L"このフォルダーの項目に表示する詳細を選択してください(&S):"),
            WS_CHILD | WS_VISIBLE, 15, 15, 340, 20, hwnd, nullptr, nullptr, nullptr);
        SendMessageW(hLabel, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SINGLESEL,
            15, 40, 340, 320, hwnd, (HMENU)1001, nullptr, nullptr);
        ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
        SendMessageW(hList, WM_SETFONT, (WPARAM)hFont, TRUE);

        LVCOLUMNW lvc = { 0 };
        lvc.mask = LVCF_WIDTH;
        lvc.cx = 310;
        ListView_InsertColumn(hList, 0, &lvc);

        for (int i = 0; i < (int)ColumnId::Count; ++i) {
            ColumnId cid = (ColumnId)i;
            std::wstring title = GetColumnTitle(cid);
            LVITEMW lvi = { 0 };
            lvi.mask = LVIF_TEXT;
            lvi.iItem = i;
            lvi.pszText = (LPWSTR)title.c_str();
            ListView_InsertItem(hList, &lvi);

            bool checked = false;
            if (pData) {
                for (auto c : pData->activeCols) {
                    if (c == cid) { checked = true; break; }
                }
            }
            if (cid == ColumnId::Name) checked = true;
            ListView_SetCheckState(hList, i, checked ? TRUE : FALSE);
        }

        HWND hBtnOk = CreateWindowExW(0, WC_BUTTONW, i18n.T(StringId::SettingsBtnOK),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            185, 375, 80, 28, hwnd, (HMENU)IDOK, nullptr, nullptr);
        SendMessageW(hBtnOk, WM_SETFONT, (WPARAM)hFont, TRUE);

        HWND hBtnCancel = CreateWindowExW(0, WC_BUTTONW, i18n.T(StringId::SettingsBtnCancel),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            275, 375, 80, 28, hwnd, (HMENU)IDCANCEL, nullptr, nullptr);
        SendMessageW(hBtnCancel, WM_SETFONT, (WPARAM)hFont, TRUE);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDOK) {
            HWND hList = GetDlgItem(hwnd, 1001);
            if (pData && hList) {
                pData->activeCols.clear();
                pData->activeCols.push_back(ColumnId::Name);
                for (int i = 1; i < (int)ColumnId::Count; ++i) {
                    if (ListView_GetCheckState(hList, i)) {
                        pData->activeCols.push_back((ColumnId)i);
                    }
                }
                pData->confirmed = true;
            }
            DestroyWindow(hwnd);
            return 0;
        } else if (id == IDCANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void FileListView::ShowChooseColumnsDialog() {
    WNDCLASSEXW wc = { sizeof(wc) };
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!GetClassInfoExW(hInst, L"NeoMDIE_ChooseDetails", &wc)) {
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = ChooseDetailsWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"NeoMDIE_ChooseDetails";
        RegisterClassExW(&wc);
    }

    ChooseDetailsData data;
    data.activeCols = m_activeColumns;

    RECT rcParent = { 0 };
    GetWindowRect(m_hwndParent ? m_hwndParent : m_hwnd, &rcParent);
    int dlgW = 385;
    int dlgH = 455;
    int x = rcParent.left + ((rcParent.right - rcParent.left) - dlgW) / 2;
    int y = rcParent.top + ((rcParent.bottom - rcParent.top) - dlgH) / 2;

    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, L"NeoMDIE_ChooseDetails",
        I18n::Get().Pick(L"选择详细信息", L"選擇詳細資料", L"Choose Details", L"詳細表示の設定"),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, dlgW, dlgH,
        m_hwndParent ? m_hwndParent : m_hwnd,
        nullptr, hInst, &data
    );

    if (!hDlg) return;

    HWND hTopParent = GetAncestor(m_hwnd, GA_ROOT);
    EnableWindow(hTopParent, FALSE);

    MSG msg;
    while (IsWindow(hDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(hTopParent, TRUE);
    SetForegroundWindow(hTopParent);

    if (data.confirmed) {
        m_activeColumns = std::move(data.activeCols);
        RebuildColumns();
    }
}

void FileListView::RebuildColumns() {
    HWND hHeader = ListView_GetHeader(m_hwnd);
    if (hHeader) {
        int cnt = Header_GetItemCount(hHeader);
        for (int i = cnt - 1; i >= 0; --i) {
            ListView_DeleteColumn(m_hwnd, i);
        }
    }

    for (size_t i = 0; i < m_activeColumns.size(); ++i) {
        LVCOLUMNW lvc = { 0 };
        lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM | LVCF_FMT;
        lvc.fmt = LVCFMT_LEFT;
        lvc.iSubItem = (int)i;
        int defW = GetDefaultColumnWidth(m_activeColumns[i]);
        int savedW = !m_currentPath.empty() 
            ? Config::Get().GetFolderColumnWidth(m_currentPath, (int)m_activeColumns[i], defW)
            : Config::Get().GetColumnWidth((int)m_activeColumns[i], defW);
        lvc.cx = Theme::Get().Scale(savedW, m_hwnd);
        std::wstring title = GetColumnTitle(m_activeColumns[i]);
        lvc.pszText = (LPWSTR)title.c_str();
        ListView_InsertColumn(m_hwnd, (int)i, &lvc);
    }

    if (m_viewMode == 5) {
        SendMessageW(m_hwnd, WM_HSCROLL, SB_LEFT, 0);
        ListView_EnsureVisible(m_hwnd, 0, FALSE);
        SendMessageW(m_hwnd, WM_HSCROLL, SB_LEFT, 0);
    }

    UpdateHeaderSortArrow();
    UpdateHeaderCheckBox();
    if (m_layoutW > 0 && m_layoutH > 0) {
        UpdateLayout(m_layoutX, m_layoutY, m_layoutW, m_layoutH);
        FitColumnsToWidth(m_layoutW);
    }
    InvalidateRect(m_hwnd, nullptr, TRUE);
}

void FileListView::FitColumnsToWidth(int paneWidth) {
    if (!m_hwnd || m_viewMode != 0 || m_activeColumns.empty() || paneWidth <= 0) return;

    int scrollReserve = GetSystemMetrics(SM_CXVSCROLL) + Theme::Get().Scale(6, m_hwnd);
    int availW = paneWidth - scrollReserve;
    if (availW <= 0) return;

    size_t n = m_activeColumns.size();
    std::vector<int> baseW(n, 0);
    std::vector<int> minW(n, 0);
    long long totalBase = 0;
    long long totalMin = 0;

    for (size_t i = 0; i < n; ++i) {
        ColumnId cid = m_activeColumns[i];
        int defW = GetDefaultColumnWidth(cid);
        int savedW = !m_currentPath.empty()
            ? Config::Get().GetFolderColumnWidth(m_currentPath, (int)cid, defW)
            : Config::Get().GetColumnWidth((int)cid, defW);
        baseW[i] = (std::max)(Theme::Get().Scale(40, m_hwnd), Theme::Get().Scale(savedW, m_hwnd));

        int m = 60;
        if (cid == ColumnId::Name) m = 115;
        else if (cid == ColumnId::DateModified || cid == ColumnId::DateCreated) m = 92;
        else if (cid == ColumnId::Size) m = 68;
        else if (cid == ColumnId::Type) m = 68;
        minW[i] = (std::min)(baseW[i], Theme::Get().Scale(m, m_hwnd));

        totalBase += baseW[i];
        totalMin += minW[i];
    }

    std::vector<int> targetW(n, 0);
    if (totalBase <= availW) {
        if (!m_columnsAutoScaled) return;
        targetW = baseW;
        m_columnsAutoScaled = false;
    } else {
        m_columnsAutoScaled = true;
        if (totalMin <= availW) {
            long long extraAvail = availW - totalMin;
            long long extraBase = totalBase - totalMin;
            int assigned = 0;
            for (size_t i = 0; i < n; ++i) {
                if (i + 1 == n) {
                    targetW[i] = (std::max)(minW[i], availW - assigned);
                } else {
                    int add = (extraBase > 0) ? (int)((long long)(baseW[i] - minW[i]) * extraAvail / extraBase) : 0;
                    targetW[i] = minW[i] + add;
                    assigned += targetW[i];
                }
            }
        } else {
            int floorW = Theme::Get().Scale(36, m_hwnd);
            int assigned = 0;
            for (size_t i = 0; i < n; ++i) {
                if (i + 1 == n) {
                    targetW[i] = (std::max)(floorW, availW - assigned);
                } else {
                    int w = (totalMin > 0) ? (int)((long long)minW[i] * availW / totalMin) : (availW / (int)n);
                    targetW[i] = (std::max)(floorW, w);
                    assigned += targetW[i];
                }
            }
        }
    }

    m_isAutoFittingColumns = true;
    for (size_t i = 0; i < n; ++i) {
        if (ListView_GetColumnWidth(m_hwnd, (int)i) != targetW[i]) {
            ListView_SetColumnWidth(m_hwnd, (int)i, targetW[i]);
        }
    }
    m_isAutoFittingColumns = false;
}

void FileListView::SaveColumnWidths() {
    if (!m_hwnd || m_viewMode != 0 || m_isAutoFittingColumns || m_columnsAutoScaled) return;
    for (size_t i = 0; i < m_activeColumns.size(); ++i) {
        int w = ListView_GetColumnWidth(m_hwnd, (int)i);
        if (w > 20) {
            int unscaled = Theme::Get().Unscale(w, m_hwnd);
            if (!m_currentPath.empty()) {
                Config::Get().SetFolderColumnWidth(m_currentPath, (int)m_activeColumns[i], unscaled);
            } else {
                Config::Get().SetColumnWidth((int)m_activeColumns[i], unscaled);
            }
        }
    }
}

void FileListView::ToggleColumn(ColumnId id) {
    if (id == ColumnId::Name) return;
    auto it = std::find(m_activeColumns.begin(), m_activeColumns.end(), id);
    if (it != m_activeColumns.end()) {
        m_activeColumns.erase(it);
    } else {
        m_activeColumns.push_back(id);
    }
    RebuildColumns();
}

void FileListView::InitColumns() {
    HWND hHeader = ListView_GetHeader(m_hwnd);
    if (hHeader) {
        Theme::Get().ApplyToWindow(hHeader);
        SetWindowSubclass(hHeader, FileListView::HeaderSubclassProc, 1, (DWORD_PTR)this);
    }
    RebuildColumns();
}

void FileListView::UpdateHeaderSortArrow() {
    HWND hHeader = ListView_GetHeader(m_hwnd);
    if (!hHeader) return;
    int colCount = Header_GetItemCount(hHeader);
    for (int i = 0; i < colCount; ++i) {
        HDITEMW hdi = { sizeof(hdi) };
        hdi.mask = HDI_FORMAT;
        Header_GetItem(hHeader, i, &hdi);
        hdi.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
        if (i < (int)m_activeColumns.size()) {
            ColumnId cid = m_activeColumns[i];
            bool match = false;
            switch (cid) {
            case ColumnId::Name:         match = (m_sortCol == SortColumn::Name); break;
            case ColumnId::DateModified: match = (m_sortCol == SortColumn::DateModified); break;
            case ColumnId::Type:         match = (m_sortCol == SortColumn::Type); break;
            case ColumnId::Size:         match = (m_sortCol == SortColumn::Size); break;
            case ColumnId::DateCreated:  match = (m_sortCol == SortColumn::DateCreated); break;
            case ColumnId::Attributes:   match = (m_sortCol == SortColumn::Attributes); break;
            case ColumnId::Authors:      match = (m_sortCol == SortColumn::Authors); break;
            case ColumnId::Title:        match = (m_sortCol == SortColumn::Title); break;
            default:                     match = false; break;
            }
            if (match) {
                hdi.fmt |= (m_sortAsc ? HDF_SORTUP : HDF_SORTDOWN);
            }
        }
        Header_SetItem(hHeader, i, &hdi);
    }
}

void FileListView::UpdateHeaderCheckBox() {
    HWND hHeader = ListView_GetHeader(m_hwnd);
    if (!hHeader) return;
    HDITEMW hdi = { sizeof(hdi) };
    hdi.mask = HDI_FORMAT;
    if (Header_GetItem(hHeader, 0, &hdi)) {
        if (Config::Get().showItemCheckBoxes) {
            hdi.fmt |= HDF_CHECKBOX;
            int selCount = ListView_GetSelectedCount(m_hwnd);
            int totalCount = (int)m_filteredIndices.size();
            if (totalCount > 0 && selCount == totalCount) {
                hdi.fmt |= HDF_CHECKED;
            } else {
                hdi.fmt &= ~HDF_CHECKED;
            }
        } else {
            hdi.fmt &= ~(HDF_CHECKBOX | HDF_CHECKED);
        }
        Header_SetItem(hHeader, 0, &hdi);
    }
    InvalidateRect(hHeader, nullptr, TRUE);
}

void FileListView::ApplyItemCheckBoxes() {
    if (!m_hwnd) return;
    bool enable = Config::Get().showItemCheckBoxes;
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_CHECKBOXES, enable ? LVS_EX_CHECKBOXES : 0);
    UpdateHeaderCheckBox();
    InvalidateRect(m_hwnd, nullptr, TRUE);
}

void FileListView::ShowColumnHeaderMenu(POINT ptScreen) {
    auto& i18n = I18n::Get();
    HMENU hMenu = CreatePopupMenu();

    for (int i = 0; i < (int)ColumnId::Count; ++i) {
        ColumnId cid = (ColumnId)i;
        std::wstring title = GetColumnTitle(cid);
        UINT flags = MF_STRING;

        bool active = false;
        for (auto c : m_activeColumns) {
            if (c == cid) { active = true; break; }
        }
        if (active) flags |= MF_CHECKED;
        if (cid == ColumnId::Name) flags |= MF_GRAYED;

        AppendMenuW(hMenu, flags, 100 + i, title.c_str());
    }

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 10, i18n.Pick(L"自动调整所有列宽(&A)", L"自動調整所有欄寬(&A)", L"Size All Columns to Fit(&A)", L"すべての列のサイズを合わせる(&A)"));
    AppendMenuW(hMenu, MF_STRING, 20, i18n.Pick(L"其他(&M)...", L"其他(&M)...", L"More(&M)...", L"その他(&M)..."));

    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, ptScreen.x, ptScreen.y, 0, m_hwnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd >= 100 && cmd < 100 + (int)ColumnId::Count) {
        ColumnId cid = (ColumnId)(cmd - 100);
        if (cid != ColumnId::Name) {
            ToggleColumn(cid);
        }
    } else if (cmd == 10) {
        HWND hHeader = ListView_GetHeader(m_hwnd);
        int cnt = Header_GetItemCount(hHeader);
        for (int i = 0; i < cnt; ++i) {
            ListView_SetColumnWidth(m_hwnd, i, LVSCW_AUTOSIZE_USEHEADER);
        }
    } else if (cmd == 20) {
        ShowChooseColumnsDialog();
    }
}

LRESULT CALLBACK FileListView::HeaderSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    FileListView* pThis = (FileListView*)dwRefData;
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) {
        if (Config::Get().showItemCheckBoxes && pThis) {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            RECT rcItem0;
            if (Header_GetItemRect(hwnd, 0, &rcItem0)) {
                RECT rcChkZone = rcItem0;
                rcChkZone.right = rcItem0.left + Theme::Get().Scale(26, hwnd);
                if (PtInRect(&rcChkZone, pt)) {
                    if (msg == WM_LBUTTONUP) {
                        int selCount = ListView_GetSelectedCount(pThis->m_hwnd);
                        int totalCount = (int)pThis->m_filteredIndices.size();
                        if (totalCount > 0 && selCount == totalCount) {
                            ListView_SetItemState(pThis->m_hwnd, -1, 0, LVIS_SELECTED);
                        } else {
                            pThis->SelectAll();
                        }
                        pThis->UpdateHeaderCheckBox();
                        pThis->NotifyStatus();
                        InvalidateRect(hwnd, nullptr, TRUE);
                    }
                    return 0; // Handled checkbox click, avoid sorting
                }
            }
        }
    }
    if (msg == WM_LBUTTONUP) {
        LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (pThis) pThis->SaveColumnWidths();
        return res;
    }
    if (msg == WM_SETFONT) {
        HFONT hFontArg = (HFONT)wParam;
        if (pThis && (hFontArg == pThis->m_hFontRowMetric || hFontArg == nullptr)) {
            wParam = (WPARAM)Theme::Get().GetUIFont(hwnd);
        }
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }
    if (msg == WM_RBUTTONUP || msg == WM_CONTEXTMENU) {
        POINT pt;
        GetCursorPos(&pt);
        if (pThis) pThis->ShowColumnHeaderMenu(pt);
        return 0;
    }

    bool customHeader = true; // Always custom-draw header for consistent fonts, alignment, and borders
    if (customHeader) {
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_PAINT) {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rcClient;
            GetClientRect(hwnd, &rcClient);

            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP memBM = CreateCompatibleBitmap(hdc, rcClient.right, rcClient.bottom);
            HGDIOBJ oldBM = SelectObject(memDC, memBM);

            bool isDark = Theme::Get().IsDarkMode();
            HBRUSH hbrBg = isDark ? Theme::Get().BrushSurface() : CreateSolidBrush(RGB(246, 246, 248));
            FillRect(memDC, &rcClient, hbrBg);
            if (!isDark) DeleteObject(hbrBg);

            HFONT hFont = Theme::Get().GetUIFont(hwnd);
            HGDIOBJ oldFont = SelectObject(memDC, hFont);
            SetBkMode(memDC, TRANSPARENT);
            SetTextColor(memDC, isDark ? Theme::Get().ClrTextPrimary() : RGB(30, 30, 30));

            COLORREF borderClr = isDark ? Theme::Get().ClrBorder() : RGB(218, 220, 224);
            HPEN hPenBorder = CreatePen(PS_SOLID, 1, borderClr);
            HGDIOBJ oldPen = SelectObject(memDC, hPenBorder);

            int count = Header_GetItemCount(hwnd);
            for (int i = 0; i < count; ++i) {
                RECT rcItem;
                if (!Header_GetItemRect(hwnd, i, &rcItem)) continue;

                // Column divider: in dark mode uxtheme's Explorer/DarkMode_Explorer draws the
                // bright vertical highlight at rcItem.right - 2 (shadow at -1), so align the
                // header divider to the same X coordinate for a straight line top-to-bottom.
                int divX = isDark ? (rcItem.right - 2) : (rcItem.right - 1);
                MoveToEx(memDC, divX, rcItem.top + 3, nullptr);
                LineTo(memDC, divX, rcItem.bottom - 3);

                wchar_t text[256] = { 0 };
                HDITEMW hdi = { sizeof(hdi) };
                hdi.mask = HDI_TEXT | HDI_FORMAT;
                hdi.pszText = text;
                hdi.cchTextMax = 256;
                if (Header_GetItem(hwnd, i, &hdi)) {
                    RECT rcText = rcItem;
                    if (i == 0 && !Config::Get().showItemCheckBoxes) {
                        // Match Details row iIndent=1 so "名称" aligns right above the folder icon
                        // while the header bar itself stays flush edge-to-edge!
                        rcText.left += Theme::Get().Scale(18, hwnd);
                    } else {
                        rcText.left += Theme::Get().Scale(6, hwnd);
                    }
                    rcText.right -= Theme::Get().Scale(6, hwnd);

                    // Master checkbox for Column 0
                    if (i == 0 && Config::Get().showItemCheckBoxes) {
                        int boxSize = Theme::Get().Scale(14, hwnd);
                        int boxY = rcItem.top + (rcItem.bottom - rcItem.top - boxSize) / 2;
                        int rad = Theme::Get().Scale(3, hwnd);

                        // Align header checkbox with row checkbox
                        int boxLeft = rcItem.left + Theme::Get().Scale(3, hwnd);
                        if (pThis && pThis->m_hwnd && ListView_GetItemCount(pThis->m_hwnd) > 0) {
                            RECT rcIcon = {0};
                            if (ListView_GetItemRect(pThis->m_hwnd, 0, &rcIcon, LVIR_ICON)) {
                                int slotW = rcIcon.left - rcItem.left;
                                if (slotW > boxSize) {
                                    boxLeft = rcItem.left + (slotW - boxSize) / 2;
                                }
                            }
                        }

                        RECT rcBox = { boxLeft, boxY, boxLeft + boxSize, boxY + boxSize };

                        bool isChecked = (hdi.fmt & HDF_CHECKED) != 0;
                        COLORREF boxBgUnchecked = isDark ? RGB(45, 45, 45) : RGB(255, 255, 255);
                        COLORREF boxBorderUnchecked = isDark ? RGB(110, 110, 110) : RGB(160, 160, 160);
                        COLORREF accentClr = Theme::Get().ClrAccent();

                        HBRUSH hbrBox = CreateSolidBrush(isChecked ? accentClr : boxBgUnchecked);
                        HPEN hPenBox = CreatePen(PS_SOLID, 1, isChecked ? accentClr : boxBorderUnchecked);
                        HGDIOBJ oldBrush = SelectObject(memDC, hbrBox);
                        HGDIOBJ oldPen = SelectObject(memDC, hPenBox);

                        RoundRect(memDC, rcBox.left, rcBox.top, rcBox.right, rcBox.bottom, rad, rad);

                        SelectObject(memDC, oldBrush);
                        SelectObject(memDC, oldPen);
                        DeleteObject(hbrBox);
                        DeleteObject(hPenBox);

                        if (isChecked) {
                            DrawSmoothCheckmark(memDC, rcBox, hwnd);
                        }
                        rcText.left = rcBox.right + Theme::Get().Scale(6, hwnd);
                    }

                    std::wstring displayText = text;

                    bool hasSort = (hdi.fmt & (HDF_SORTUP | HDF_SORTDOWN)) != 0;
                    int gap = Theme::Get().Scale(11, hwnd);  // Clear breathing room between column title and sort chevron
                    int halfW = Theme::Get().Scale(4, hwnd); // Chevron half width
                    int halfH = Theme::Get().Scale(3, hwnd); // Chevron half height
                    int sortArrowSpace = hasSort ? (gap + halfW * 2 + Theme::Get().Scale(4, hwnd)) : 0;

                    RECT rcDrawText = rcText;
                    if (hasSort && !(hdi.fmt & HDF_RIGHT)) {
                        rcDrawText.right -= sortArrowSpace;
                    }

                    UINT format = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
                    if (hdi.fmt & HDF_RIGHT) format |= DT_RIGHT;
                    else if (hdi.fmt & HDF_CENTER) format |= DT_CENTER;
                    else format |= DT_LEFT;

                    DrawTextW(memDC, displayText.c_str(), -1, &rcDrawText, format);

                    // Draw clean modern Fluent/Explorer line chevron for sort direction
                    if (hasSort) {
                        SIZE szText = { 0 };
                        GetTextExtentPoint32W(memDC, displayText.c_str(), (int)displayText.length(), &szText);

                        int arrowCenterX = 0;
                        if (hdi.fmt & HDF_RIGHT) {
                            arrowCenterX = rcText.right - szText.cx - gap - halfW;
                        } else if (hdi.fmt & HDF_CENTER) {
                            int textLeft = rcDrawText.left + (rcDrawText.right - rcDrawText.left - szText.cx) / 2;
                            arrowCenterX = textLeft + szText.cx + gap + halfW;
                        } else {
                            int textRight = (std::min)(rcDrawText.left + szText.cx, rcDrawText.right);
                            arrowCenterX = textRight + gap + halfW;
                        }

                        int arrowCenterY = rcItem.top + (rcItem.bottom - rcItem.top) / 2;

                        if (arrowCenterX - halfW >= rcItem.left && arrowCenterX + halfW <= rcItem.right - 2) {
                            Gdiplus::Graphics g(memDC);
                            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

                            COLORREF arrowClr = isDark ? RGB(170, 170, 170) : RGB(100, 100, 100);
                            Gdiplus::Color gdiClr(255, GetRValue(arrowClr), GetGValue(arrowClr), GetBValue(arrowClr));
                            float penWidth = (float)Theme::Get().Scale(13, hwnd) / 10.0f;
                            if (penWidth < 1.2f) penWidth = 1.2f;

                            Gdiplus::Pen pen(gdiClr, penWidth);
                            pen.SetStartCap(Gdiplus::LineCapRound);
                            pen.SetEndCap(Gdiplus::LineCapRound);
                            pen.SetLineJoin(Gdiplus::LineJoinRound);

                            Gdiplus::PointF pts[3];
                            if (hdi.fmt & HDF_SORTUP) {
                                // Upward chevron (线形折线 ^)
                                pts[0] = Gdiplus::PointF((float)(arrowCenterX - halfW), (float)(arrowCenterY + halfH));
                                pts[1] = Gdiplus::PointF((float)arrowCenterX, (float)(arrowCenterY - halfH));
                                pts[2] = Gdiplus::PointF((float)(arrowCenterX + halfW), (float)(arrowCenterY + halfH));
                            } else {
                                // Downward chevron (线形折线 v)
                                pts[0] = Gdiplus::PointF((float)(arrowCenterX - halfW), (float)(arrowCenterY - halfH));
                                pts[1] = Gdiplus::PointF((float)arrowCenterX, (float)(arrowCenterY + halfH));
                                pts[2] = Gdiplus::PointF((float)(arrowCenterX + halfW), (float)(arrowCenterY - halfH));
                            }
                            g.DrawLines(&pen, pts, 3);
                        }
                    }
                }
            }

            // Bottom border
            MoveToEx(memDC, 0, rcClient.bottom - 1, nullptr);
            LineTo(memDC, rcClient.right, rcClient.bottom - 1);

            SelectObject(memDC, oldPen);
            DeleteObject(hPenBorder);
            SelectObject(memDC, oldFont);

            BitBlt(hdc, 0, 0, rcClient.right, rcClient.bottom, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, oldBM);
            DeleteObject(memBM);
            DeleteDC(memDC);

            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void FileListView::ApplyTheme() {
    if (!m_hwnd) return;
    bool isDark = Theme::Get().IsDarkMode();
    Theme::Get().ApplyToWindow(m_hwnd);
    SetWindowTheme(m_hwnd, isDark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    COLORREF bg = Theme::Get().ClrBackground();
    COLORREF text = Theme::Get().ClrTextPrimary();
    ListView_SetBkColor(m_hwnd, bg);
    ListView_SetTextBkColor(m_hwnd, m_viewMode == 0 ? bg : CLR_NONE);
    ListView_SetTextColor(m_hwnd, text);

    HWND hHeader = ListView_GetHeader(m_hwnd);
    if (hHeader) {
        Theme::Get().ApplyToWindow(hHeader);
        SetWindowTheme(hHeader, isDark ? L"DarkMode_ItemsView" : L"Explorer", nullptr);
    }
    InvalidateRect(m_hwnd, nullptr, TRUE);
}

void FileListView::UpdateColumnsLanguage() {
    HWND hHeader = ListView_GetHeader(m_hwnd);
    if (!hHeader) return;
    for (size_t i = 0; i < m_activeColumns.size(); ++i) {
        std::wstring title = GetColumnTitle(m_activeColumns[i]);
        LVCOLUMNW lvc = { 0 };
        lvc.mask = LVCF_TEXT;
        lvc.pszText = (LPWSTR)title.c_str();
        ListView_SetColumn(m_hwnd, (int)i, &lvc);
    }
}

bool FileListView::NavigateTo(const std::wstring& path, bool recordHistory, const PaneViewState* pRestoreState) {
    if (path.find(L"645FF040-5081-101B-9F08-00AA002F954E") != std::wstring::npos ||
        path.find(L"RecycleBinFolder") != std::wstring::npos) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", L"::{645FF040-5081-101B-9F08-00AA002F954E}", nullptr, SW_SHOWNORMAL);
        return false;
    }
    std::wstring normalized = Util::NormalizePath(path);
    if (!m_currentPath.empty()) {
        SaveColumnWidths();
        // Save current view state before leaving this folder
        if (m_historyIndex >= 0 && m_historyIndex < (int)m_historyStates.size()) {
            m_historyStates[m_historyIndex] = GetViewState();
        }
    }

    CancelSearch();
    m_calcSize.CancelAll();
    CancelCustomIconLoader();
    ClearThumbnails();
    m_currentPath = normalized;
    m_hoverItem = -1;
    m_typeSearchBuf.clear();
    m_typeSearchLastTick = 0;

    if (pRestoreState) {
        m_pendingRestoreState = *pRestoreState;
        m_hasPendingRestore = true;
    } else {
        m_hasPendingRestore = false;
    }

    if (recordHistory) {
        if (m_historyIndex >= 0 && m_historyIndex + 1 < (int)m_history.size()) {
            m_history.erase(m_history.begin() + m_historyIndex + 1, m_history.end());
            m_historyStates.erase(m_historyStates.begin() + m_historyIndex + 1, m_historyStates.end());
        }
        m_history.push_back(normalized);
        m_historyStates.push_back(PaneViewState{});
        m_historyIndex = (int)m_history.size() - 1;
    }

    // Suppress redraw and clear previous folder's items BEFORE switching view mode
    // so folder A is never briefly repainted using folder B's icon/tile layout.
    SendMessageW(m_hwnd, WM_SETREDRAW, FALSE, 0);
    struct NavRedrawGuard {
        HWND hwnd;
        bool active = true;
        void Release(bool erase) {
            if (active && hwnd) {
                active = false;
                SendMessageW(hwnd, WM_SETREDRAW, TRUE, 0);
                RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | (erase ? RDW_ERASE : 0) | RDW_ALLCHILDREN);
            }
        }
        ~NavRedrawGuard() { Release(true); }
    } navRedrawGuard{ m_hwnd };

    m_allItems.clear();
    m_filteredIndices.clear();
    ListView_SetItemCountEx(m_hwnd, 0, 0);
    ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);

    // Restore per-folder view settings (Sort column, sort direction, view mode, foldersFirst, column widths)
    FolderViewSettings fvs = Config::Get().GetFolderView(normalized);
    if (fvs.foldersFirst >= 0) {
        m_foldersFirst = (fvs.foldersFirst != 0);
    } else {
        m_foldersFirst = Config::Get().foldersFirst;
    }
    if (fvs.sortCol >= 0) {
        m_sortCol = (SortColumn)fvs.sortCol;
        m_sortAsc = fvs.sortAsc;
    } else {
        m_sortCol = SortColumn::Name;
        m_sortAsc = true;
    }
    if (fvs.viewMode >= 0 && fvs.viewMode != m_viewMode) {
        SetViewMode(fvs.viewMode, true);
    } else if (fvs.viewMode < 0 && m_viewMode != Config::Get().viewMode) {
        SetViewMode(Config::Get().viewMode, true);
    } else if (m_viewMode == 0) {
        RebuildColumns();
    }

    bool isNetworkPath = (normalized.length() >= 2 && normalized[0] == L'\\' && normalized[1] == L'\\');
    bool isRemovableDrive = false;
    bool isDisconnectedDrive = false;
    if (!isNetworkPath && normalized.length() >= 2 && normalized[1] == L':') {
        wchar_t dRoot[4] = { normalized[0], L':', L'\\', L'\0' };
        UINT dt = GetDriveTypeW(dRoot);
        if (dt == DRIVE_REMOTE) {
            isNetworkPath = true;
        } else if (dt == DRIVE_NO_ROOT_DIR) {
            isDisconnectedDrive = true;
        } else if (dt == DRIVE_REMOVABLE || dt == DRIVE_CDROM) {
            isRemovableDrive = true;
            DWORD dummyFlags = 0;
            if (!GetVolumeInformationW(dRoot, nullptr, 0, nullptr, nullptr, &dummyFlags, nullptr, 0)) {
                DWORD err = GetLastError();
                if (err == ERROR_NOT_READY || err == ERROR_DEVICE_NOT_CONNECTED ||
                    err == ERROR_PATH_NOT_FOUND || err == ERROR_INVALID_DRIVE) {
                    isDisconnectedDrive = true;
                }
            }
        }
    }
    if (isDisconnectedDrive) {
        ++m_navGeneration;
        m_isNavLoading = false;
        m_showNavLoadingCard = false;
        KillTimer(m_hwnd, 706);
        m_allItems.clear();
        m_filteredIndices.clear();
        ListView_SetItemCountEx(m_hwnd, 0, 0);
        ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        ApplyFilter();
        if (onStatusText) {
            onStatusText(I18n::Get().Pick(
                L"设备已断开或不可用",
                L"裝置已中斷連線或無法使用",
                L"Device disconnected or unavailable",
                L"デバイスが切断されたか利用できません"));
        }
        if (onPathChanged) {
            onPathChanged(m_currentPath);
        }
        InvalidateRect(m_hwnd, nullptr, TRUE);
        return true;
    }
    bool isVirtual = ShellUtils::IsVirtualShellPath(normalized);
    bool isSlowPath = isNetworkPath || isVirtual || isRemovableDrive;

    if (isSlowPath) {
        std::vector<NeoShellItem> cachedItems;
        if (isVirtual && ShellUtils::GetCachedShellNamespace(normalized, m_showHidden, cachedItems, m_hideDotFiles)) {
            // Instant cache hit! No UI freeze, no repeated USB MTP queries
            m_isNavLoading = false;
            m_showNavLoadingCard = false;
            KillTimer(m_hwnd, 706);
            m_allItems = std::move(cachedItems);
            SortItems();
            UpdateHeaderSortArrow();
            ListView_SetItemCountEx(m_hwnd, 0, 0);
            ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
            ApplyFilter();
            if (m_hasPendingRestore) {
                RestoreViewState(m_pendingRestoreState);
                m_hasPendingRestore = false;
            }
            if (!m_pendingSelectPath.empty()) {
                std::wstring target = m_pendingSelectPath;
                m_pendingSelectPath.clear();
                bool doRename = m_pendingRenameAfterSelect;
                m_pendingRenameAfterSelect = false;
                SelectItemByPath(target);
                if (doRename) StartRename();
            }
            StartCustomIconLoader();
            StartThumbnailLoader();
            if (onPathChanged) {
                onPathChanged(m_currentPath);
            }
            return true;
        }

        m_isNavLoading = true;
        m_showNavLoadingCard = false;
        SetTimer(m_hwnd, 706, 250, nullptr);
        m_allItems.clear();
        m_filteredIndices.clear();
        ListView_SetItemCountEx(m_hwnd, 0, 0);
        ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);

        if (onStatusText) {
            auto& i18n = I18n::Get();
            onStatusText(isVirtual
                ? i18n.Pick(L"正在读取便携设备...", L"正在讀取可攜式裝置...", L"Reading portable device...", L"ポータブル デバイスを読み取り中...")
                : i18n.Pick(L"正在连接网络共享目录...", L"正在連線網路共用目錄...", L"Connecting to network share...", L"ネットワーク共有に接続中..."));
        }

        if (onPathChanged) {
            onPathChanged(m_currentPath);
        }

        InvalidateRect(m_hwnd, nullptr, TRUE);

        int gen = ++m_navGeneration;
        std::thread([hwnd = m_hwnd, path = normalized, showHidden = m_showHidden, hideDot = m_hideDotFiles, gen]() {
            HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::vector<NeoShellItem> items;
            bool ok = ShellUtils::EnumerateDirectory(path, showHidden, items, hideDot);
            if (IsWindow(hwnd)) {
                auto* pRes = new AsyncNavResult{ gen, path, ok, std::move(items) };
                if (!PostMessageW(hwnd, WM_ASYNC_NAV_COMPLETE, 0, (LPARAM)pRes)) {
                    delete pRes;
                }
            }
            if (SUCCEEDED(hrCom)) {
                CoUninitialize();
            }
        }).detach();

        return true;
    }

    m_isNavLoading = false;
    m_showNavLoadingCard = false;
    KillTimer(m_hwnd, 706);

    std::vector<NeoShellItem> items;
    bool isThisPC = (normalized == L"This PC" || normalized == L"此电脑" ||
                     _wcsicmp(normalized.c_str(), L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") == 0);
    if (isThisPC) {
        if (!ShellUtils::EnumerateDirectory(normalized, m_showHidden, items, m_hideDotFiles)) {
            return false;
        }
    } else {
        // Hybrid fast-sync + automatic async spillover:
        // Small/normal local folders finish within a few ms with zero flicker;
        // huge directories or busy HDDs (>45ms) spill seamlessly to background async loading.
        struct LocalNavShared {
            std::mutex mtx;
            std::condition_variable cv;
            bool done = false;
            bool ok = false;
            bool handedOff = false;
            std::vector<NeoShellItem> items;
        };
        auto shared = std::make_shared<LocalNavShared>();
        int gen = ++m_navGeneration;

        std::thread([shared, hwnd = m_hwnd, path = normalized, showHidden = m_showHidden, hideDot = m_hideDotFiles, gen]() {
            HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::vector<NeoShellItem> localItems;
            bool ok = ShellUtils::EnumerateDirectory(path, showHidden, localItems, hideDot);
            bool postAsync = false;
            {
                std::lock_guard<std::mutex> lock(shared->mtx);
                if (shared->handedOff) {
                    postAsync = true;
                } else {
                    shared->ok = ok;
                    shared->items = std::move(localItems);
                    shared->done = true;
                }
            }
            if (!postAsync) {
                shared->cv.notify_one();
            } else if (IsWindow(hwnd)) {
                auto* pRes = new AsyncNavResult{ gen, path, ok, std::move(localItems) };
                if (!PostMessageW(hwnd, WM_ASYNC_NAV_COMPLETE, 0, (LPARAM)pRes)) {
                    delete pRes;
                }
            }
            if (SUCCEEDED(hrCom)) {
                CoUninitialize();
            }
        }).detach();

        bool finishedInTime = false;
        bool enumOk = false;
        {
            std::unique_lock<std::mutex> lock(shared->mtx);
            if (shared->cv.wait_for(lock, std::chrono::milliseconds(45), [&shared]() { return shared->done; })) {
                finishedInTime = true;
                enumOk = shared->ok;
                items = std::move(shared->items);
            } else {
                shared->handedOff = true;
            }
        }

        if (!finishedInTime) {
            m_isNavLoading = true;
            m_showNavLoadingCard = false;
            SetTimer(m_hwnd, 706, 250, nullptr);
            m_allItems.clear();
            m_filteredIndices.clear();
            ListView_SetItemCountEx(m_hwnd, 0, 0);
            ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
            if (onStatusText) {
                auto& i18n = I18n::Get();
                onStatusText(i18n.Pick(L"正在加载目录...", L"正在載入目錄...", L"Loading folder...", L"フォルダーを読み込み中..."));
            }
            if (onPathChanged) {
                onPathChanged(m_currentPath);
            }
            InvalidateRect(m_hwnd, nullptr, TRUE);
            return true;
        }
        if (!enumOk) {
            return false;
        }
    }

    m_allItems = std::move(items);

    SortItems();
    UpdateHeaderSortArrow();
    ListView_SetItemCountEx(m_hwnd, 0, 0);
    ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ApplyFilter();
    ValidateRect(m_hwnd, nullptr);

    // Perform scroll restoration while redraw is still suppressed so Win11 cannot animate intermediate frames
    if (m_hasPendingRestore) {
        RestoreViewState(m_pendingRestoreState);
        m_hasPendingRestore = false;
    } else if (m_viewMode == 5 && m_pendingSelectPath.empty()) {
        SendMessageW(m_hwnd, WM_HSCROLL, SB_LEFT, 0);
    }
    bool doPendingRename = false;
    if (!m_pendingSelectPath.empty()) {
        std::wstring target = m_pendingSelectPath;
        m_pendingSelectPath.clear();
        doPendingRename = m_pendingRenameAfterSelect;
        m_pendingRenameAfterSelect = false;
        SelectItemByPath(target);
    }
    navRedrawGuard.Release(true);
    if (doPendingRename) {
        StartRename();
    }

    if (!ShellUtils::IsVirtualShellPath(normalized)) {
        m_watcher.Watch(normalized, m_hwnd, WM_NOTIFY_DIR_CHANGED);

        if (m_calcFolderSize && normalized != L"此电脑" && normalized != L"This PC") {
            bool anyCached = false;
            for (auto& item : m_allItems) {
                if (item.isFolder && !item.isDrive) {
                    uint64_t cachedSz = 0;
                    if (FolderSizeCalculator::TryGetCachedSize(item.fullPath, item.modifiedTime, cachedSz)) {
                        item.size = cachedSz;
                        item.isSizeCalculated = true;
                        item.cachedSizeValid = false;
                        anyCached = true;
                    } else {
                        m_calcSize.RequestFolderSize(item.fullPath, m_hwnd, WM_NOTIFY_FOLDER_SIZE, item.modifiedTime);
                    }
                }
            }
            if (anyCached) NotifyStatus();
        }
    }

    StartCustomIconLoader();
    StartThumbnailLoader();

    if (onPathChanged) {
        onPathChanged(m_currentPath);
    }
    return true;
}

void FileListView::ReapLocalRefreshJobs(bool joinAll) {
    for (auto it = m_localRefreshJobs.begin(); it != m_localRefreshJobs.end(); ) {
        if (*it && (joinAll || (*it)->done.load())) {
            if ((*it)->worker.joinable()) {
                (*it)->worker.join();
            }
            it = m_localRefreshJobs.erase(it);
        } else {
            ++it;
        }
    }
}

void FileListView::Refresh() {
    PaneViewState savedState = GetViewState();
    std::vector<std::wstring> savedSelectedPaths;
    std::wstring savedFocusedPath;
    if (m_pendingSelectPath.empty()) {
        int sel = -1;
        while ((sel = ListView_GetNextItem(m_hwnd, sel, LVNI_SELECTED)) != -1) {
            if (sel >= 0 && sel < (int)m_filteredIndices.size()) {
                int idx = m_filteredIndices[sel];
                if (idx >= 0 && idx < (int)m_allItems.size()) {
                    savedSelectedPaths.push_back(m_allItems[idx].fullPath);
                }
            }
        }
        int foc = ListView_GetNextItem(m_hwnd, -1, LVNI_FOCUSED);
        if (foc >= 0 && foc < (int)m_filteredIndices.size()) {
            int idx = m_filteredIndices[foc];
            if (idx >= 0 && idx < (int)m_allItems.size()) {
                savedFocusedPath = m_allItems[idx].fullPath;
            }
        }
    }
    CancelSearch();
    m_calcSize.CancelAll();
    CancelCustomIconLoader();
    ClearThumbnails();

    bool isNetworkPath = (m_currentPath.length() >= 2 && m_currentPath[0] == L'\\' && m_currentPath[1] == L'\\');
    if (!isNetworkPath && m_currentPath.length() >= 2 && m_currentPath[1] == L':') {
        wchar_t dRoot[4] = { m_currentPath[0], L':', L'\\', L'\0' };
        if (GetDriveTypeW(dRoot) == DRIVE_REMOTE) {
            isNetworkPath = true;
        }
    }
    bool isVirtual = ShellUtils::IsVirtualShellPath(m_currentPath);
    bool isThisPC = (m_currentPath == L"This PC" || m_currentPath == L"此电脑" ||
                     _wcsicmp(m_currentPath.c_str(), L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") == 0);
    bool isSlowPath = isNetworkPath || isVirtual || isThisPC;
    if (isSlowPath) {
        if (isVirtual) {
            ShellUtils::InvalidateVirtualShellCache(m_currentPath);
        }
        if (!m_hasPendingRestore) {
            m_pendingRestoreState = savedState;
            m_hasPendingRestore = true;
        }
        m_isNavLoading = true;
        m_showNavLoadingCard = false;
        SetTimer(m_hwnd, 706, 250, nullptr);
        if (onStatusText) {
            auto& i18n = I18n::Get();
            onStatusText(isVirtual
                ? i18n.Pick(L"正在刷新便携设备...", L"正在重新整理可攜式裝置...", L"Refreshing portable device...", L"ポータブル デバイスを更新中...")
                : i18n.Pick(L"正在刷新网络共享目录...", L"正在重新整理網路共用目錄...", L"Refreshing network share...", L"ネットワーク共有を更新中..."));
        }
        int gen = ++m_navGeneration;
        std::thread([hwnd = m_hwnd, path = m_currentPath, showHidden = m_showHidden, hideDot = m_hideDotFiles, gen]() {
            HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::vector<NeoShellItem> items;
            bool ok = ShellUtils::EnumerateDirectory(path, showHidden, items, hideDot);
            auto* pRes = new AsyncNavResult();
            pRes->generation = gen;
            pRes->path = path;
            pRes->success = ok;
            pRes->isRefresh = true;
            pRes->isSlowPath = true;
            pRes->items = std::move(items);
            if (!PostMessageW(hwnd, WM_ASYNC_NAV_COMPLETE, 0, (LPARAM)pRes)) {
                delete pRes;
            }
            if (SUCCEEDED(hrCom)) {
                CoUninitialize();
            }
        }).detach();
        return;
    }

    // Async local directory refresh (reuses WM_ASYNC_NAV_COMPLETE with a tracked joinable thread)
    ReapLocalRefreshJobs(false);
    int gen = ++m_navGeneration;
    auto job = std::make_unique<LocalRefreshJob>();
    LocalRefreshJob* pJob = job.get();
    job->worker = std::thread([pJob, hwnd = m_hwnd, path = m_currentPath, showHidden = m_showHidden, hideDot = m_hideDotFiles, gen,
                               savedState = std::move(savedState),
                               savedSelectedPaths = std::move(savedSelectedPaths),
                               savedFocusedPath = std::move(savedFocusedPath)]() mutable {
        HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::vector<NeoShellItem> items;
        bool ok = ShellUtils::EnumerateDirectory(path, showHidden, items, hideDot);
        auto* pRes = new AsyncNavResult();
        pRes->generation = gen;
        pRes->path = std::move(path);
        pRes->success = ok;
        pRes->isRefresh = true;
        pRes->isSlowPath = false;
        pRes->savedState = std::move(savedState);
        pRes->savedSelectedPaths = std::move(savedSelectedPaths);
        pRes->savedFocusedPath = std::move(savedFocusedPath);
        pRes->items = std::move(items);
        if (!PostMessageW(hwnd, WM_ASYNC_NAV_COMPLETE, 0, (LPARAM)pRes)) {
            delete pRes;
        }
        if (SUCCEEDED(hrCom)) {
            CoUninitialize();
        }
        pJob->done.store(true);
    });
    m_localRefreshJobs.push_back(std::move(job));
}

void FileListView::GoBack() {
    if (CanGoBack()) {
        if (m_historyIndex >= 0 && m_historyIndex < (int)m_historyStates.size()) {
            m_historyStates[m_historyIndex] = GetViewState();
        }
        m_historyIndex--;
        PaneViewState targetState = m_historyStates[m_historyIndex];
        NavigateTo(m_history[m_historyIndex], false, &targetState);
    }
}

void FileListView::GoForward() {
    if (CanGoForward()) {
        if (m_historyIndex >= 0 && m_historyIndex < (int)m_historyStates.size()) {
            m_historyStates[m_historyIndex] = GetViewState();
        }
        m_historyIndex++;
        PaneViewState targetState = m_historyStates[m_historyIndex];
        NavigateTo(m_history[m_historyIndex], false, &targetState);
    }
}

void FileListView::GoUp() {
    std::wstring prevFolder = m_currentPath;
    std::wstring parent = ShellUtils::GetParentPath(m_currentPath);
    if (parent.empty() || parent == m_currentPath) return;

    if (m_historyIndex >= 0 && m_historyIndex < (int)m_historyStates.size()) {
        m_historyStates[m_historyIndex] = GetViewState();
    }

    // Check if parent path was recorded previously in history (case-insensitive)
    std::wstring normParent = Util::NormalizePath(parent);
    const PaneViewState* pFoundState = nullptr;
    PaneViewState foundState;
    for (int i = m_historyIndex - 1; i >= 0; --i) {
        if (i < (int)m_history.size() && _wcsicmp(Util::NormalizePath(m_history[i]).c_str(), normParent.c_str()) == 0) {
            foundState = m_historyStates[i];
            pFoundState = &foundState;
            break;
        }
    }

    m_pendingSelectPath = prevFolder;
    NavigateTo(parent, true, pFoundState);
}

void FileListView::CancelSearch() {
    if (m_searchCancelToken) {
        m_searchCancelToken->store(true);
        m_searchCancelToken.reset();
    }
    m_searchGeneration++;
    m_searchFlushPending = false;
    if (m_hwnd) {
        KillTimer(m_hwnd, 707);
    }
    if (m_searchThread.joinable()) {
        m_searchThread.detach();
    }
}

void FileListView::SetFilter(const std::wstring& query, bool subfolders, bool matchCase) {
    CancelSearch();

    if (m_filterQuery == query && !subfolders) {
        return;
    }

    std::vector<std::wstring> savedSelected;
    std::wstring savedFocused;
    CaptureSelectionPaths(savedSelected, savedFocused);

    m_filterQuery = query;
    if (subfolders && !query.empty() && m_currentPath != L"This PC" && m_currentPath != L"此电脑") {
        m_allItems.clear();
        m_filteredIndices.clear();
        ListView_SetItemCountEx(m_hwnd, 0, 0);
        InvalidateRect(m_hwnd, nullptr, TRUE);
        SearchRecursive(m_currentPath, query, matchCase);
    } else {
        if (m_allItems.empty()) {
            Refresh();
        } else {
            SendMessageW(m_hwnd, WM_SETREDRAW, FALSE, 0);
            ApplyFilter();
            RestoreSelectionPaths(savedSelected, savedFocused);
            SendMessageW(m_hwnd, WM_SETREDRAW, TRUE, 0);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            NotifyStatus();
        }
    }
}

void FileListView::SearchRecursive(const std::wstring& rootDir, const std::wstring& query, bool matchCase) {
    HWND hwndTarget = m_hwnd; // Post directly to this pane's ListView so ListSubclassProc handles it
    auto cancelToken = std::make_shared<std::atomic<bool>>(false);
    m_searchCancelToken = cancelToken;
    int searchGen = ++m_searchGeneration;

    m_searchThread = std::thread([rootDir, query, matchCase, hwndTarget, cancelToken, searchGen]() {
        std::vector<std::wstring> dirsToSearch = { rootDir };
        std::wstring lowerQuery = query;
        if (!matchCase) {
            std::transform(lowerQuery.begin(), lowerQuery.end(), lowerQuery.begin(), ::towlower);
        }

        std::vector<NeoShellItem>* pBatch = new std::vector<NeoShellItem>();
        int totalFound = 0;

        while (!dirsToSearch.empty() && !cancelToken->load() && totalFound < 2000) {
            std::wstring curDir = std::move(dirsToSearch.back());
            dirsToSearch.pop_back();

            std::wstring searchPattern = Util::CombinePath(curDir, L"*");
            WIN32_FIND_DATAW fd;
            HANDLE hFind = FindFirstFileExW(searchPattern.c_str(), FindExInfoBasic, &fd,
                                            FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
            if (hFind != INVALID_HANDLE_VALUE) {
                do {
                    if (cancelToken->load()) break;
                    if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
                    std::wstring name = fd.cFileName;
                    std::wstring full = Util::CombinePath(curDir, name);
                    bool isFolder = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

                    std::wstring checkName = name;
                    if (!matchCase) {
                        std::transform(checkName.begin(), checkName.end(), checkName.begin(), ::towlower);
                    }

                    if (checkName.find(lowerQuery) != std::wstring::npos) {
                        NeoShellItem item;
                        item.name = name;
                        item.fullPath = full;
                        item.attributes = fd.dwFileAttributes;
                        item.isFolder = isFolder;
                        item.modifiedTime = fd.ftLastWriteTime;
                        ULARGE_INTEGER uli;
                        uli.LowPart = fd.nFileSizeLow;
                        uli.HighPart = fd.nFileSizeHigh;
                        item.size = uli.QuadPart;
                        item.isSizeCalculated = true;
                        item.iconIndex = ShellUtils::GetItemIconIndex(full, fd.dwFileAttributes, isFolder, true);
                        item.typeName = isFolder ? I18n::Get().T(StringId::Folder) : ShellUtils::GetItemTypeName(full, fd.dwFileAttributes);
                        pBatch->push_back(std::move(item));
                        totalFound++;

                        if (pBatch->size() >= 60) {
                            if (!cancelToken->load() && IsWindow(hwndTarget) &&
                                PostMessageW(hwndTarget, WM_SEARCH_BATCH, (WPARAM)searchGen, (LPARAM)pBatch)) {
                                pBatch = new std::vector<NeoShellItem>();
                            } else {
                                pBatch->clear();
                                break;
                            }
                            Sleep(10);
                        }
                    }

                    if (isFolder && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                        dirsToSearch.push_back(std::move(full));
                    }
                } while (FindNextFileW(hFind, &fd));
                FindClose(hFind);
            }
        }

        if (pBatch->empty() || cancelToken->load() || !IsWindow(hwndTarget) ||
            !PostMessageW(hwndTarget, WM_SEARCH_BATCH, (WPARAM)searchGen, (LPARAM)pBatch)) {
            delete pBatch;
        }
        if (!cancelToken->load() && IsWindow(hwndTarget)) {
            PostMessageW(hwndTarget, WM_SEARCH_COMPLETE, (WPARAM)searchGen, (LPARAM)totalFound);
        }
    });
}

void FileListView::ApplyFilter() {
    m_filteredIndices.clear();
    m_contentHasCol2 = false;
    uint64_t totalSize = 0;

    for (size_t i = 0; i < m_allItems.size(); ++i) {
        if (m_allItems[i].MatchesFilter(m_filterQuery)) {
            if (!m_allItems[i].isFolder || m_allItems[i].isDrive) {
                m_contentHasCol2 = true;
            }
            m_filteredIndices.push_back((int)i);
            totalSize += m_allItems[i].size;
        }
    }

    ListView_SetItemCountEx(m_hwnd, (int)m_filteredIndices.size(), LVSICF_NOSCROLL);
    if (!m_filteredIndices.empty()) {
        ListView_RedrawItems(m_hwnd, 0, (int)m_filteredIndices.size() - 1);
    }
    InvalidateRect(m_hwnd, nullptr, TRUE);
    UpdateWindow(m_hwnd);

    if (onStatusUpdated) {
        onStatusUpdated((int)m_filteredIndices.size(), totalSize);
    }
}

void FileListView::SortItems() {
    std::sort(m_allItems.begin(), m_allItems.end(),
        [this](const NeoShellItem& a, const NeoShellItem& b) {
            return CompareShellItems(a, b, m_sortCol, m_sortAsc, m_foldersFirst);
        });
    m_pathIndexDirty = true;
}

void FileListView::CaptureSelectionPaths(std::vector<std::wstring>& outSelected, std::wstring& outFocused) const {
    outSelected.clear();
    outFocused.clear();
    if (!m_hwnd) return;
    int sel = -1;
    while ((sel = ListView_GetNextItem(m_hwnd, sel, LVNI_SELECTED)) != -1) {
        if (sel >= 0 && sel < (int)m_filteredIndices.size()) {
            int idx = m_filteredIndices[sel];
            if (idx >= 0 && idx < (int)m_allItems.size()) {
                outSelected.push_back(m_allItems[idx].fullPath);
            }
        }
    }
    int foc = ListView_GetNextItem(m_hwnd, -1, LVNI_FOCUSED);
    if (foc >= 0 && foc < (int)m_filteredIndices.size()) {
        int idx = m_filteredIndices[foc];
        if (idx >= 0 && idx < (int)m_allItems.size()) {
            outFocused = m_allItems[idx].fullPath;
        }
    }
}

void FileListView::RestoreSelectionPaths(const std::vector<std::wstring>& savedSelected, const std::wstring& savedFocused) {
    if (!m_hwnd) return;
    // Always clear stale row-index selection first so virtual list items NEVER shift selection to another file!
    ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    if (savedSelected.empty() && savedFocused.empty()) return;

    int firstSelected = -1;
    for (int row = 0; row < (int)m_filteredIndices.size(); ++row) {
        int idx = m_filteredIndices[row];
        if (idx < 0 || idx >= (int)m_allItems.size()) continue;
        const std::wstring& fp = m_allItems[idx].fullPath;
        UINT state = 0;
        for (const auto& sp : savedSelected) {
            if (_wcsicmp(fp.c_str(), sp.c_str()) == 0) {
                state |= LVIS_SELECTED;
                if (firstSelected < 0) firstSelected = row;
                break;
            }
        }
        if (!savedFocused.empty() && _wcsicmp(fp.c_str(), savedFocused.c_str()) == 0) {
            state |= LVIS_FOCUSED;
        }
        if (state != 0) {
            ListView_SetItemState(m_hwnd, row, state, LVIS_SELECTED | LVIS_FOCUSED);
        }
    }
}

void FileListView::ReSort() {
    std::vector<std::wstring> savedSelected;
    std::wstring savedFocused;
    CaptureSelectionPaths(savedSelected, savedFocused);

    SendMessageW(m_hwnd, WM_SETREDRAW, FALSE, 0);
    SortItems();
    ApplyFilter();
    RestoreSelectionPaths(savedSelected, savedFocused);
    SendMessageW(m_hwnd, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    UpdateHeaderSortArrow();
    NotifyStatus();
}

void FileListView::SetViewMode(int mode, bool deferLoad) {
    m_viewMode = std::clamp(mode, 0, 7);
    if (!m_currentPath.empty()) {
        Config::Get().SetFolderViewMode(m_currentPath, m_viewMode);
    }
    DWORD style = GetWindowLongW(m_hwnd, GWL_STYLE) & ~LVS_TYPEMASK;
    DWORD lvView = LV_VIEW_DETAILS;
    HIMAGELIST himlNormal = ShellUtils::GetSystemImageList(SHIL_LARGE);
    HIMAGELIST himlSmall = ShellUtils::GetSystemImageList(SHIL_SMALL);

    switch (m_viewMode) {
    case 0: // Details (详细信息)
        style |= LVS_REPORT;
        lvView = LV_VIEW_DETAILS;
        break;
    case 1: // Extra Large Icons (超大图标 256x256)
        style |= LVS_ICON | LVS_AUTOARRANGE;
        lvView = LV_VIEW_ICON;
        himlNormal = ShellUtils::GetSystemImageList(SHIL_JUMBO);
        break;
    case 2: // Large Icons (大图标 96x96)
        style |= LVS_ICON | LVS_AUTOARRANGE;
        lvView = LV_VIEW_ICON;
        himlNormal = ShellUtils::GetSystemImageList(SHIL_EXTRALARGE);
        break;
    case 3: // Medium Icons (中等图标 48x48)
        style |= LVS_ICON | LVS_AUTOARRANGE;
        lvView = LV_VIEW_ICON;
        himlNormal = ShellUtils::GetSystemImageList(SHIL_EXTRALARGE);
        break;
    case 4: // Small Icons (小图标 16x16)
        style |= LVS_ICON;
        lvView = LV_VIEW_TILE;
        himlNormal = ShellUtils::GetSystemImageList(SHIL_SMALL);
        break;
    case 5: // List (列表)
        style |= LVS_LIST;
        lvView = LV_VIEW_LIST;
        break;
    case 6: // Tiles (平铺)
        style |= LVS_ICON;
        lvView = LV_VIEW_TILE;
        himlNormal = ShellUtils::GetSystemImageList(SHIL_EXTRALARGE);
        break;
    case 7: // Content (内容)
        style |= LVS_ICON;
        lvView = LV_VIEW_TILE;
        himlNormal = ShellUtils::GetSystemImageList(SHIL_LARGE);
        break;
    default:
        style |= LVS_REPORT;
        lvView = LV_VIEW_DETAILS;
        break;
    }

    ListView_SetImageList(m_hwnd, himlNormal, LVSIL_NORMAL);
    ListView_SetImageList(m_hwnd, himlSmall, LVSIL_SMALL);
    SetWindowLongW(m_hwnd, GWL_STYLE, style);
    SendMessageW(m_hwnd, LVM_SETVIEW, lvView, 0);

    if (m_viewMode == 0) {
        ListView_SetTextBkColor(m_hwnd, Theme::Get().ClrBackground());
    } else {
        ListView_SetTextBkColor(m_hwnd, CLR_NONE);
    }

    ApplyViewMetrics();

    m_hoverItem = -1;
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_LABELTIP, 0);
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_INFOTIP, LVS_EX_INFOTIP);
    HWND hTip = ListView_GetToolTips(m_hwnd);
    if (hTip) {
        SendMessageW(hTip, WM_SETFONT, (WPARAM)Theme::Get().GetUIFont(m_hwnd), TRUE);
        SendMessageW(hTip, TTM_SETMAXTIPWIDTH, 0, 500);
    }

    if (!deferLoad) {
        if (m_viewMode == 1 || m_viewMode == 2 || m_viewMode == 3 || m_viewMode == 6 || m_viewMode == 7) {
            StartThumbnailLoader();
        } else {
            CancelThumbnailLoader();
        }

        if (m_viewMode == 5) {
            SendMessageW(m_hwnd, WM_HSCROLL, SB_LEFT, 0);
            ListView_EnsureVisible(m_hwnd, 0, FALSE);
            SendMessageW(m_hwnd, WM_HSCROLL, SB_LEFT, 0);
        }
    } else {
        CancelThumbnailLoader();
    }

    UpdateHeaderSortArrow();
    UpdateHeaderCheckBox();
    if (m_layoutW > 0 && m_layoutH > 0) {
        UpdateLayout(m_layoutX, m_layoutY, m_layoutW, m_layoutH);
    }
    if (!deferLoad) {
        InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

void FileListView::SetShowHidden(bool show) {
    if (m_showHidden != show) {
        m_showHidden = show;
        Refresh();
    }
}

void FileListView::SetHideDotFiles(bool hide) {
    if (m_hideDotFiles != hide) {
        m_hideDotFiles = hide;
        Refresh();
    }
}

int FileListView::GetDesiredRowHeight() const {
    int dpi = (int)Theme::Get().GetDpi(m_hwnd);
    int density = Config::Get().listDensity; // 0: 紧凑, 1: 适中, 2: 宽松
    int scale = Config::Get().listScale;     // 0: 偏小, 1: 标准, 2: 放大

    int baseFontPt = (scale == 0) ? 9 : ((scale == 2) ? 12 : 10);
    int fontPx = MulDiv(baseFontPt * 4 / 3, dpi, 96);

    int padPx = (density == 0) ? 4 : ((density == 2) ? 16 : 9);
    int desiredH = fontPx + MulDiv(padPx, dpi, 96);
    int minH = MulDiv(18, dpi, 96);
    if (desiredH < minH) desiredH = minH;
    return desiredH;
}

void FileListView::ApplyDensity(int density) {
    Config::Get().listDensity = density;
    ApplyViewMetrics();

    m_hoverItem = -1;
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_LABELTIP, 0);
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_INFOTIP, LVS_EX_INFOTIP);
    HWND hTip = ListView_GetToolTips(m_hwnd);
    if (hTip) {
        SendMessageW(hTip, WM_SETFONT, (WPARAM)Theme::Get().GetUIFont(m_hwnd), TRUE);
        SendMessageW(hTip, TTM_SETMAXTIPWIDTH, 0, 500);
    }
}

void FileListView::ApplyScale(int scale) {
    Config::Get().listScale = scale;
    ApplyViewMetrics();

    m_hoverItem = -1;
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_LABELTIP, 0);
    ListView_SetExtendedListViewStyleEx(m_hwnd, LVS_EX_INFOTIP, LVS_EX_INFOTIP);
    HWND hTip = ListView_GetToolTips(m_hwnd);
    if (hTip) {
        SendMessageW(hTip, WM_SETFONT, (WPARAM)Theme::Get().GetUIFont(m_hwnd), TRUE);
        SendMessageW(hTip, TTM_SETMAXTIPWIDTH, 0, 500);
    }
}

void FileListView::ApplyViewMetrics() {
    if (!m_hwnd) return;

    int scale = Config::Get().listScale;
    int density = Config::Get().listDensity;

    int currentDpi = (int)Theme::Get().GetDpi(m_hwnd);

    // 1. Text display font (controlled by listScale: 偏小 9pt, 标准 10pt, 放大 12pt)
    int fontSizePt = 10;
    if (scale == 0) fontSizePt = 9;       // 偏小
    else if (scale == 2) fontSizePt = 12; // 放大

    int fontHeight = -MulDiv(fontSizePt, currentDpi, 72);

    LOGFONTW lf = { 0 };
    if (!SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(LOGFONTW), &lf, 0)) {
        StringCchCopyW(lf.lfFaceName, LF_FACESIZE, L"Microsoft YaHei UI");
    }
    lf.lfHeight = fontHeight;
    lf.lfWeight = FW_NORMAL;
    lf.lfQuality = CLEARTYPE_QUALITY;

    HFONT hNewTextFont = CreateFontIndirectW(&lf);
    if (m_hFontText) {
        DeleteObject(m_hFontText);
    }
    m_hFontText = hNewTextFont;

    // 2. Row metric font (controlled by listDensity: 紧凑 ~20-22px, 适中 ~28-30px, 宽松 ~38-42px)
    // SysListView32 uses the font assigned via WM_SETFONT to determine line height in Report/Details view
    int baseMetric = (density == 0) ? 14 : ((density == 2) ? 27 : 20);
    if (scale == 0) baseMetric -= 1;
    else if (scale == 2) baseMetric += 2;
    int metricH = MulDiv(baseMetric, currentDpi, 96);

    LOGFONTW lfMetric = lf;
    lfMetric.lfHeight = -metricH;
    HFONT hNewMetricFont = CreateFontIndirectW(&lfMetric);

    // Set font on ListView control:
    // IMPORTANT: Details view (0) uses m_hFontRowMetric to control row height,
    // while all other views (Extra Large, Large, Medium, Small, List, Tiles, Content)
    // MUST use m_hFontText so labels and filenames match Windows Explorer standard size!
    if (m_viewMode == 0) {
        SendMessageW(m_hwnd, WM_SETFONT, (WPARAM)hNewMetricFont, TRUE);
    } else if (m_viewMode == 1 || m_viewMode == 2 || m_viewMode == 3) {
        // Reserve enough vertical metric height for 2-3 wrapped label lines + bottom padding
        // so SysListView32 scroll range does not clip the bottom row in Medium/Large/Extra Large views
        int iconMetricH = MulDiv(34, currentDpi, 96);
        LOGFONTW lfIconMetric = lf;
        lfIconMetric.lfHeight = -iconMetricH;
        HFONT hIconMetric = CreateFontIndirectW(&lfIconMetric);
        SendMessageW(m_hwnd, WM_SETFONT, (WPARAM)hIconMetric, TRUE);
        DeleteObject(hNewMetricFont);
        hNewMetricFont = hIconMetric;
    } else {
        SendMessageW(m_hwnd, WM_SETFONT, (WPARAM)hNewTextFont, TRUE);
    }

    if (m_hFontRowMetric) {
        DeleteObject(m_hFontRowMetric);
    }
    m_hFontRowMetric = hNewMetricFont;

    // Keep header font at clean standard size
    HWND hHeader = ListView_GetHeader(m_hwnd);
    if (hHeader) {
        SendMessageW(hHeader, WM_SETFONT, (WPARAM)Theme::Get().GetUIFont(m_hwnd), TRUE);
    }

    // 3. Spacing & layout metrics based on view mode (matching Windows Explorer)
    if (m_viewMode == 1) { // Extra Large Icons (256x256 Jumbo)
        int spX = 280;
        int spY = 345;
        if (scale == 2) { spX = spX * 5 / 4; spY = spY * 5 / 4; }
        else if (scale == 0) { spX = spX * 9 / 10; spY = spY * 9 / 10; }
        ListView_SetIconSpacing(m_hwnd, Theme::Get().Scale(spX, m_hwnd), Theme::Get().Scale(spY, m_hwnd));
        SendMessageW(m_hwnd, LVM_ARRANGE, LVA_DEFAULT, 0);
    } else if (m_viewMode == 2) { // Large Icons (96x96)
        int spX = (density == 0) ? 130 : ((density == 2) ? 165 : 145);
        int spY = (density == 0) ? 150 : ((density == 2) ? 190 : 170);
        if (scale == 2) { spX = spX * 5 / 4; spY = spY * 5 / 4; }
        else if (scale == 0) { spX = spX * 9 / 10; spY = spY * 9 / 10; }
        ListView_SetIconSpacing(m_hwnd, Theme::Get().Scale(spX, m_hwnd), Theme::Get().Scale(spY, m_hwnd));
        SendMessageW(m_hwnd, LVM_ARRANGE, LVA_DEFAULT, 0);
    } else if (m_viewMode == 3) { // Medium Icons (48x48)
        int spX = (density == 0) ? 110 : ((density == 2) ? 140 : 124);
        int spY = (density == 0) ? 115 : ((density == 2) ? 145 : 130);
        if (scale == 2) { spX = spX * 5 / 4; spY = spY * 5 / 4; }
        else if (scale == 0) { spX = spX * 9 / 10; spY = spY * 9 / 10; }
        ListView_SetIconSpacing(m_hwnd, Theme::Get().Scale(spX, m_hwnd), Theme::Get().Scale(spY, m_hwnd));
        SendMessageW(m_hwnd, LVM_ARRANGE, LVA_DEFAULT, 0);
    } else if (m_viewMode == 4) { // Small Icons (小图标 16x16)
        int tileW = Theme::Get().Scale((density == 0) ? 220 : ((density == 2) ? 320 : 260), m_hwnd);
        int tileH = Theme::Get().Scale((density == 0) ? 26 : ((density == 2) ? 32 : 28), m_hwnd);
        if (scale == 2) { tileW = tileW * 5 / 4; tileH = tileH * 5 / 4; }
        else if (scale == 0) { tileW = tileW * 9 / 10; tileH = tileH * 9 / 10; }
        LVTILEVIEWINFO tvi = { 0 };
        tvi.cbSize = sizeof(LVTILEVIEWINFO);
        tvi.dwMask = LVTVIM_TILESIZE | LVTVIM_COLUMNS | LVTVIM_LABELMARGIN;
        tvi.dwFlags = LVTVIF_FIXEDSIZE;
        tvi.sizeTile.cx = tileW;
        tvi.sizeTile.cy = tileH;
        tvi.cLines = 0; // Single line, filename only without truncation!
        tvi.rcLabelMargin.left = Theme::Get().Scale(4, m_hwnd);
        tvi.rcLabelMargin.top = Theme::Get().Scale(2, m_hwnd);
        tvi.rcLabelMargin.right = Theme::Get().Scale(4, m_hwnd);
        tvi.rcLabelMargin.bottom = Theme::Get().Scale(5, m_hwnd);
        SendMessageW(m_hwnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&tvi);
    } else if (m_viewMode == 5) { // List (列表 16x16)
        int colW = Theme::Get().Scale((density == 0) ? 220 : ((density == 2) ? 320 : 260), m_hwnd);
        if (scale == 2) { colW = colW * 5 / 4; }
        else if (scale == 0) { colW = colW * 9 / 10; }
        ListView_SetColumnWidth(m_hwnd, 0, colW);
    } else if (m_viewMode == 6) { // Tiles (平铺)
        int tileW = Theme::Get().Scale((density == 0) ? 240 : ((density == 2) ? 320 : 280), m_hwnd);
        int tileH = Theme::Get().Scale((density == 0) ? 50 : ((density == 2) ? 64 : 56), m_hwnd);
        if (scale == 2) { tileW = tileW * 5 / 4; tileH = tileH * 5 / 4; }
        else if (scale == 0) { tileW = tileW * 9 / 10; tileH = tileH * 9 / 10; }
        LVTILEVIEWINFO tvi = { 0 };
        tvi.cbSize = sizeof(LVTILEVIEWINFO);
        tvi.dwMask = LVTVIM_TILESIZE | LVTVIM_COLUMNS | LVTVIM_LABELMARGIN;
        tvi.dwFlags = LVTVIF_FIXEDSIZE;
        tvi.sizeTile.cx = tileW;
        tvi.sizeTile.cy = tileH;
        tvi.cLines = 2; // Show 2 extra lines under title (Type and Size)
        tvi.rcLabelMargin.left = Theme::Get().Scale(6, m_hwnd);
        tvi.rcLabelMargin.top = Theme::Get().Scale(2, m_hwnd);
        tvi.rcLabelMargin.right = Theme::Get().Scale(6, m_hwnd);
        tvi.rcLabelMargin.bottom = Theme::Get().Scale(2, m_hwnd);
        SendMessageW(m_hwnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&tvi);
    } else if (m_viewMode == 7) { // Content (内容)
        RECT rcClient = { 0 };
        GetClientRect(m_hwnd, &rcClient);
        int clientW = rcClient.right - rcClient.left;
        int tileW = clientW - GetSystemMetrics(SM_CXVSCROLL) - Theme::Get().Scale(16, m_hwnd);
        if (tileW < Theme::Get().Scale(300, m_hwnd)) tileW = Theme::Get().Scale(300, m_hwnd);
        int tileH = Theme::Get().Scale((density == 0) ? 46 : ((density == 2) ? 58 : 52), m_hwnd);
        if (scale == 2) { tileH = tileH * 5 / 4; }
        else if (scale == 0) { tileH = tileH * 9 / 10; }

        LVTILEVIEWINFO tvi = { 0 };
        tvi.cbSize = sizeof(LVTILEVIEWINFO);
        tvi.dwMask = LVTVIM_TILESIZE;
        tvi.dwFlags = LVTVIF_FIXEDSIZE;
        tvi.sizeTile.cx = tileW;
        tvi.sizeTile.cy = tileH;
        SendMessageW(m_hwnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&tvi);
    }

    InvalidateRect(m_hwnd, nullptr, TRUE);
}

void FileListView::SetCalcFolderSize(bool calc) {
    if (m_calcFolderSize != calc) {
        m_calcFolderSize = calc;
        Refresh();
    }
}

std::vector<std::wstring> FileListView::GetSelectedPaths() const {
    std::vector<std::wstring> paths;
    int index = -1;
    while ((index = ListView_GetNextItem(m_hwnd, index, LVNI_SELECTED)) != -1) {
        if (index >= 0 && index < (int)m_filteredIndices.size()) {
            int itemIdx = m_filteredIndices[index];
            paths.push_back(m_allItems[itemIdx].fullPath);
        }
    }
    return paths;
}

void FileListView::SelectAll() {
    ListView_SetItemState(m_hwnd, -1, LVIS_SELECTED, LVIS_SELECTED);
}

void FileListView::InvertSelection() {
    int count = (int)m_filteredIndices.size();
    for (int i = 0; i < count; ++i) {
        UINT state = ListView_GetItemState(m_hwnd, i, LVIS_SELECTED);
        ListView_SetItemState(m_hwnd, i, (state & LVIS_SELECTED) ? 0 : LVIS_SELECTED, LVIS_SELECTED);
    }
}

void FileListView::ClearSelection() {
    ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
}

void FileListView::SetSelectedPaths(const std::vector<std::wstring>& paths) {
    ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    if (paths.empty()) return;

    std::unordered_set<std::wstring> selSet;
    for (const auto& p : paths) {
        std::wstring lower = p;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
        selSet.insert(lower);
    }

    bool focusedSet = false;
    for (int row = 0; row < (int)m_filteredIndices.size(); ++row) {
        int idx = m_filteredIndices[row];
        if (idx >= 0 && idx < (int)m_allItems.size()) {
            std::wstring lower = m_allItems[idx].fullPath;
            std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
            if (selSet.count(lower)) {
                UINT state = LVIS_SELECTED;
                if (!focusedSet) {
                    state |= LVIS_FOCUSED;
                    focusedSet = true;
                    ListView_EnsureVisible(m_hwnd, row, FALSE);
                }
                ListView_SetItemState(m_hwnd, row, state, state);
            }
        }
    }
}

void FileListView::CopySelected(bool isCut) {
    auto sel = GetSelectedPaths();
    if (!sel.empty()) {
        ShellUtils::CopyFilesToClipboard(m_hwnd, sel, isCut);
        InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

PaneViewState FileListView::GetViewState() const {
    PaneViewState state;
    if (!m_hwnd) return state;

    state.selectedPaths = GetSelectedPaths();
    state.sortCol = (int)m_sortCol;
    state.sortAsc = m_sortAsc;
    state.viewMode = m_viewMode;
    state.foldersFirst = m_foldersFirst ? 1 : 0;

    int focusedRow = ListView_GetNextItem(m_hwnd, -1, LVNI_FOCUSED);
    if (focusedRow >= 0 && focusedRow < (int)m_filteredIndices.size()) {
        int idx = m_filteredIndices[focusedRow];
        if (idx >= 0 && idx < (int)m_allItems.size()) {
            state.focusedPath = m_allItems[idx].fullPath;
        }
    }

    state.topIndex = ListView_GetTopIndex(m_hwnd);
    SCROLLINFO siH = { sizeof(SCROLLINFO), SIF_POS };
    if (GetScrollInfo(m_hwnd, SB_HORZ, &siH)) {
        state.scrollPosX = siH.nPos;
    }
    SCROLLINFO siV = { sizeof(SCROLLINFO), SIF_POS };
    if (GetScrollInfo(m_hwnd, SB_VERT, &siV)) {
        state.scrollPosY = siV.nPos;
    }
    if (state.topIndex >= 0 && state.topIndex < (int)m_filteredIndices.size()) {
        int idx = m_filteredIndices[state.topIndex];
        if (idx >= 0 && idx < (int)m_allItems.size()) {
            state.topItemPath = m_allItems[idx].fullPath;
        }
    }
    return state;
}

void FileListView::RestoreViewState(const PaneViewState& state) {
    if (!m_hwnd) return;

    // 0. Restore view mode & sort column first (before matching rows and scroll)
    if (state.viewMode >= 0 && m_viewMode != state.viewMode) {
        SetViewMode(state.viewMode);
    }
    if (state.foldersFirst >= 0 && m_foldersFirst != (state.foldersFirst != 0)) {
        m_foldersFirst = (state.foldersFirst != 0);
        SortItems();
        ApplyFilter();
    }
    if (state.sortCol >= 0 && ((int)m_sortCol != state.sortCol || m_sortAsc != state.sortAsc)) {
        m_sortCol = (SortColumn)state.sortCol;
        m_sortAsc = state.sortAsc;
        SortItems();
        ApplyFilter();
        UpdateHeaderSortArrow();
    }

    // 1. Clear previous selection & focus
    ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);

    // 2. Restore selected items
    std::unordered_set<std::wstring> selSet;
    for (const auto& p : state.selectedPaths) {
        std::wstring lower = p;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
        selSet.insert(lower);
    }

    int focusedRow = -1;
    std::wstring lowerFocused = state.focusedPath;
    std::transform(lowerFocused.begin(), lowerFocused.end(), lowerFocused.begin(), ::towlower);

    int targetTopRow = -1;
    std::wstring lowerTop = state.topItemPath;
    std::transform(lowerTop.begin(), lowerTop.end(), lowerTop.begin(), ::towlower);

    for (int row = 0; row < (int)m_filteredIndices.size(); ++row) {
        int idx = m_filteredIndices[row];
        if (idx >= 0 && idx < (int)m_allItems.size()) {
            std::wstring lower = m_allItems[idx].fullPath;
            std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);

            if (selSet.count(lower)) {
                ListView_SetItemState(m_hwnd, row, LVIS_SELECTED, LVIS_SELECTED);
            }
            if (!lowerFocused.empty() && lower == lowerFocused) {
                focusedRow = row;
            }
            if (!lowerTop.empty() && lower == lowerTop) {
                targetTopRow = row;
            }
        }
    }

    // If focusedRow wasn't matched by path, but we have selected items, focus the first selected
    if (focusedRow == -1 && !state.selectedPaths.empty()) {
        focusedRow = ListView_GetNextItem(m_hwnd, -1, LVNI_SELECTED);
    }
    if (focusedRow >= 0 && focusedRow < (int)m_filteredIndices.size()) {
        ListView_SetItemState(m_hwnd, focusedRow, LVIS_FOCUSED, LVIS_FOCUSED);
    }

    // 3. Restore scroll position / top visible item
    if (targetTopRow == -1) {
        targetTopRow = state.topIndex;
    }
    int totalCount = (int)m_filteredIndices.size();
    if (totalCount > 0) {
        targetTopRow = std::clamp(targetTopRow, 0, totalCount - 1);
        if (m_viewMode == 0) {
            // Details view (vertical report scrolling):
            // NEVER use relative ListView_Scroll while WM_SETREDRAW is FALSE (ListView_GetTopIndex
            // is stale until redraw resumes). Use absolute EnsureVisible(last) + EnsureVisible(top)!
            int desiredTop = -1;
            if (!state.topItemPath.empty() && targetTopRow >= 0) {
                desiredTop = targetTopRow;
            } else if (state.scrollPosY >= 0) {
                desiredTop = std::clamp(state.scrollPosY, 0, totalCount - 1);
            } else if (targetTopRow >= 0) {
                desiredTop = targetTopRow;
            }
            if (desiredTop >= 0) {
                desiredTop = std::clamp(desiredTop, 0, totalCount - 1);
                ListView_EnsureVisible(m_hwnd, totalCount - 1, FALSE);
                ListView_EnsureVisible(m_hwnd, desiredTop, FALSE);
            } else if (focusedRow >= 0) {
                int perPage = (std::max)(1, ListView_GetCountPerPage(m_hwnd));
                int centeredTop = std::clamp(focusedRow - perPage / 2, 0, totalCount - 1);
                ListView_EnsureVisible(m_hwnd, totalCount - 1, FALSE);
                ListView_EnsureVisible(m_hwnd, centeredTop, FALSE);
            } else {
                ListView_EnsureVisible(m_hwnd, 0, FALSE);
            }
        } else if (m_viewMode == 5) {
            // List view (horizontal multi-column scrolling):
            // Note: GetScrollPos(SB_HORZ) is in columns, while ListView_Scroll dx is in pixels!
            int colW = ListView_GetColumnWidth(m_hwnd, 0);
            if (colW <= 0) colW = Theme::Get().Scale(260, m_hwnd);
            if (state.scrollPosX >= 0) {
                RECT rc0 = { 0 };
                if (ListView_GetItemRect(m_hwnd, 0, &rc0, LVIR_BOUNDS) && ((-rc0.left) % colW != 0)) {
                    SendMessageW(m_hwnd, WM_HSCROLL, SB_LEFT, 0);
                }
                int curX = GetScrollPos(m_hwnd, SB_HORZ);
                int dCols = state.scrollPosX - curX;
                if (dCols != 0) {
                    ListView_Scroll(m_hwnd, dCols * colW, 0);
                }
            } else {
                SendMessageW(m_hwnd, WM_HSCROLL, SB_LEFT, 0);
                int rowToEnsure = (focusedRow >= 0) ? focusedRow : ((targetTopRow > 0) ? targetTopRow : 0);
                ListView_EnsureVisible(m_hwnd, rowToEnsure, FALSE);
                // Re-align leftmost visible column cleanly if EnsureVisible left it partially clipped
                RECT rcItem = { 0 };
                if (ListView_GetItemRect(m_hwnd, rowToEnsure, &rcItem, LVIR_BOUNDS) && rcItem.left < 0) {
                    ListView_Scroll(m_hwnd, -colW, 0);
                }
            }
        } else {
            // Icon / Tile / Content views: restore exact pixel scroll position if recorded
            if (state.scrollPosY >= 0) {
                int curY = GetScrollPos(m_hwnd, SB_VERT);
                int dy = state.scrollPosY - curY;
                if (dy != 0) {
                    ListView_Scroll(m_hwnd, 0, dy);
                }
            } else if (focusedRow >= 0) {
                ListView_EnsureVisible(m_hwnd, focusedRow, FALSE);
            } else if (targetTopRow > 0) {
                ListView_EnsureVisible(m_hwnd, targetTopRow, FALSE);
            } else {
                ListView_EnsureVisible(m_hwnd, 0, FALSE);
            }
        }
    }

    if (!m_filteredIndices.empty()) {
        ListView_RedrawItems(m_hwnd, 0, (int)m_filteredIndices.size() - 1);
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void FileListView::NotifyStatus() {
    if (m_isNavLoading) {
        if (onStatusText) {
            auto& i18n = I18n::Get();
            bool isVirt = ShellUtils::IsVirtualShellPath(m_currentPath);
            onStatusText(isVirt
                ? i18n.Pick(L"正在读取便携设备...", L"正在讀取可攜式裝置...", L"Reading portable device...", L"ポータブル デバイスを読み取り中...")
                : i18n.Pick(L"正在连接网络共享目录...", L"正在連線網路共用目錄...", L"Connecting to network share...", L"ネットワーク共有に接続中..."));
        }
        return;
    }
    if (onStatusUpdated) {
        int selCount = (m_hwnd) ? (int)ListView_GetSelectedCount(m_hwnd) : 0;
        uint64_t totalSize = 0;
        if (selCount > 0) {
            int item = -1;
            while ((item = ListView_GetNextItem(m_hwnd, item, LVNI_SELECTED)) != -1) {
                if (item >= 0 && item < (int)m_filteredIndices.size()) {
                    int idx = m_filteredIndices[item];
                    if (idx >= 0 && idx < (int)m_allItems.size()) {
                        totalSize += m_allItems[idx].size;
                    }
                }
            }
            onStatusUpdated(selCount, totalSize);
        } else {
            for (int idx : m_filteredIndices) {
                if (idx >= 0 && idx < (int)m_allItems.size()) {
                    totalSize += m_allItems[idx].size;
                }
            }
            onStatusUpdated((int)m_filteredIndices.size(), totalSize);
        }
    }
    UpdateHeaderCheckBox();
}

void FileListView::PasteToCurrent() {
    if (m_currentPath != L"此电脑" && m_currentPath != L"This PC") {
        if (ShellUtils::PasteFilesFromClipboard(m_hwnd, m_currentPath)) {
            Refresh();
            // In case of async virtual stream drop (UU remote / RDP etc.), trigger delayed catch-up refreshes
            SetTimer(m_hwnd, 701, 300, nullptr);
            SetTimer(m_hwnd, 702, 1200, nullptr);
        }
    }
}

void FileListView::PasteShortcut() {
    if (m_currentPath != L"此电脑" && m_currentPath != L"This PC") {
        if (ShellUtils::PasteShortcut(m_hwnd, m_currentPath)) {
            Refresh();
        }
    }
}

void FileListView::SetSort(SortColumn col, bool ascending) {
    std::vector<std::wstring> savedSelected;
    std::wstring savedFocused;
    CaptureSelectionPaths(savedSelected, savedFocused);

    m_sortCol = col;
    m_sortAsc = ascending;
    if (!m_currentPath.empty()) {
        Config::Get().SetFolderSort(m_currentPath, (int)m_sortCol, m_sortAsc);
    }
    SendMessageW(m_hwnd, WM_SETREDRAW, FALSE, 0);
    SortItems();
    ApplyFilter();
    RestoreSelectionPaths(savedSelected, savedFocused);
    SendMessageW(m_hwnd, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    UpdateHeaderSortArrow();
    NotifyStatus();
}

void FileListView::SetFoldersFirst(bool foldersFirst) {
    std::vector<std::wstring> savedSelected;
    std::wstring savedFocused;
    CaptureSelectionPaths(savedSelected, savedFocused);

    m_foldersFirst = foldersFirst;
    Config::Get().foldersFirst = foldersFirst;
    if (!m_currentPath.empty()) {
        Config::Get().SetFolderFoldersFirst(m_currentPath, foldersFirst);
    }
    Config::Get().Save();
    SendMessageW(m_hwnd, WM_SETREDRAW, FALSE, 0);
    SortItems();
    ApplyFilter();
    RestoreSelectionPaths(savedSelected, savedFocused);
    SendMessageW(m_hwnd, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    NotifyStatus();
}

void FileListView::DeleteSelected(bool permanent) {
    auto sel = GetSelectedPaths();
    if (!sel.empty()) {
        if (onBeforeDelete) onBeforeDelete();
        if (ShellUtils::DeleteFiles(m_hwnd, sel, permanent)) {
            Refresh();
        }
    }
}

void FileListView::StartRename() {
    int selected = ListView_GetNextItem(m_hwnd, -1, LVNI_SELECTED);
    if (selected != -1) {
        m_preventRenameOnActivate = false;
        m_lastDoubleClickTick = 0;
        KillRenameTimer();
        SetFocus(m_hwnd);
        ListView_EditLabel(m_hwnd, selected);
    }
}

void FileListView::QueueSelectAndRename(const std::wstring& path) {
    m_pendingSelectPath = path;
    m_pendingRenameAfterSelect = !path.empty();
}

void FileListView::HandleTypeSearchString(const std::wstring& input) {
    if (input.empty() || !m_hwnd || m_filteredIndices.empty()) return;

    ULONGLONG now = GetTickCount64();
    if (now - m_typeSearchLastTick > 1000) {
        m_typeSearchBuf.clear();
    }
    m_typeSearchLastTick = now;

    int count = (int)m_filteredIndices.size();
    int curFocus = ListView_GetNextItem(m_hwnd, -1, LVNI_FOCUSED);
    if (curFocus < 0) curFocus = ListView_GetNextItem(m_hwnd, -1, LVNI_SELECTED);

    bool cycleSameSingleChar = (input.size() == 1 && m_typeSearchBuf.size() == 1 &&
                                towlower(m_typeSearchBuf[0]) == towlower(input[0]));
    int startRow = 0;
    if (cycleSameSingleChar) {
        startRow = (curFocus >= 0) ? ((curFocus + 1) % count) : 0;
    } else if (m_typeSearchBuf.empty()) {
        m_typeSearchBuf = input;
        // If current focused item already starts with this query, jump to next match (like Explorer)
        if (curFocus >= 0 && curFocus < count) {
            int curIdx = m_filteredIndices[curFocus];
            if (curIdx >= 0 && curIdx < (int)m_allItems.size() &&
                _wcsnicmp(m_allItems[curIdx].name.c_str(), m_typeSearchBuf.c_str(), m_typeSearchBuf.size()) == 0) {
                startRow = (curFocus + 1) % count;
            } else {
                startRow = curFocus;
            }
        }
    } else {
        m_typeSearchBuf += input;
        startRow = (curFocus >= 0) ? curFocus : 0;
    }

    auto findMatch = [&](const std::wstring& query, int start) -> int {
        size_t qLen = query.size();
        for (int i = start; i < count; ++i) {
            int idx = m_filteredIndices[i];
            if (idx >= 0 && idx < (int)m_allItems.size() &&
                _wcsnicmp(m_allItems[idx].name.c_str(), query.c_str(), qLen) == 0) {
                return i;
            }
        }
        for (int i = 0; i < start; ++i) {
            int idx = m_filteredIndices[i];
            if (idx >= 0 && idx < (int)m_allItems.size() &&
                _wcsnicmp(m_allItems[idx].name.c_str(), query.c_str(), qLen) == 0) {
                return i;
            }
        }
        return -1;
    };

    int matchRow = findMatch(m_typeSearchBuf, startRow);
    // If multi-char buffer failed, fall back to matching just the newly typed input
    if (matchRow < 0 && m_typeSearchBuf.size() > input.size()) {
        m_typeSearchBuf = input;
        startRow = (curFocus >= 0) ? ((curFocus + 1) % count) : 0;
        matchRow = findMatch(m_typeSearchBuf, startRow);
    }

    if (matchRow >= 0) {
        ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_SetItemState(m_hwnd, matchRow, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_SetSelectionMark(m_hwnd, matchRow);
        ListView_EnsureVisible(m_hwnd, matchRow, FALSE);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        NotifyStatus();
    }
}

void FileListView::ScrollToTop() {
    if (m_hwnd) {
        SetFocus(m_hwnd);
        int count = ListView_GetItemCount(m_hwnd);
        if (count > 0) {
            ListView_SetItemState(m_hwnd, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(m_hwnd, 0, FALSE);
        }
        SendMessageW(m_hwnd, WM_VSCROLL, SB_TOP, 0);
    }
}

void FileListView::ScrollToBottom() {
    if (m_hwnd) {
        SetFocus(m_hwnd);
        int count = ListView_GetItemCount(m_hwnd);
        if (count > 0) {
            ListView_SetItemState(m_hwnd, count - 1, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(m_hwnd, count - 1, FALSE);
        }
        SendMessageW(m_hwnd, WM_VSCROLL, SB_BOTTOM, 0);
    }
}

void FileListView::ScrollPageUp() {
    if (m_hwnd) {
        SendMessageW(m_hwnd, WM_VSCROLL, SB_PAGEUP, 0);
    }
}

void FileListView::ScrollPageDown() {
    if (m_hwnd) {
        SendMessageW(m_hwnd, WM_VSCROLL, SB_PAGEDOWN, 0);
    }
}

void FileListView::UpdateLayout(int x, int y, int width, int height) {
    m_layoutX = x;
    m_layoutY = y;
    m_layoutW = width;
    m_layoutH = height;
    if (m_hwnd) {
        // Details view (0) stays flush (0,0) so its header bar aligns edge-to-edge cleanly
        // (left gutter is added inside column 0 via iIndent + header text offset).
        // Headerless views: Small Icons (4), List (5), and Tiles (6) get comfortable padding.
        bool isPaddedView = (m_viewMode == 4 || m_viewMode == 5 || m_viewMode == 6);
        int leftPad = isPaddedView ? Theme::Get().Scale(12, m_hwnd) : 0;
        int topPad = isPaddedView ? Theme::Get().Scale(10, m_hwnd) : 0;
        int targetX = x + leftPad;
        int targetY = y + topPad;
        int targetW = (std::max)(0, width - leftPad);
        int targetH = (std::max)(0, height - topPad);
        RECT rcCur = { 0 };
        if (GetWindowRect(m_hwnd, &rcCur)) {
            HWND hParent = GetParent(m_hwnd);
            if (hParent) MapWindowPoints(nullptr, hParent, (LPPOINT)&rcCur, 2);
            if (rcCur.left == targetX && rcCur.top == targetY &&
                (rcCur.right - rcCur.left) == targetW && (rcCur.bottom - rcCur.top) == targetH) {
                return;
            }
        }
        MoveWindow(m_hwnd, targetX, targetY, targetW, targetH, TRUE);
        FitColumnsToWidth(targetW);
    }
}

void FileListView::OnItemDoubleClicked(int itemIndex) {
    KillRenameTimer();
    m_lastDoubleClickTick = GetTickCount64();
    if (m_hwnd && ListView_GetEditControl(m_hwnd) != nullptr) {
        ListView_CancelEditLabel(m_hwnd);
    }
    if (itemIndex < 0 || itemIndex >= (int)m_filteredIndices.size()) return;
    int idx = m_filteredIndices[itemIndex];
    const auto& item = m_allItems[idx];

    if (item.isFolder) {
        bool ctrl = (GetKeyState(VK_CONTROL) < 0);
        bool shift = (GetKeyState(VK_SHIFT) < 0);
        if (ctrl && shift) {
            if (onCustomCommand) onCustomCommand(CMD_NEOMDIE_OPEN_BG_TAB, item.fullPath);
        } else if (ctrl) {
            if (onCustomCommand) onCustomCommand(CMD_NEOMDIE_OPEN_NEW_TAB, item.fullPath);
        } else if (shift) {
            if (onCustomCommand) onCustomCommand(CMD_NEOMDIE_OPEN_SPLIT, item.fullPath);
        } else {
            NavigateTo(item.fullPath, true);
        }
    } else {
        ShellUtils::OpenItem(m_hwnd, item.fullPath);
    }
}

void FileListView::OnItemRightClicked(POINT ptScreen) {
    auto handleNeoCmd = [this](int cmd, const std::wstring& targetPath) {
        if (cmd >= CMD_FOLDER_ICON_DIALOG && cmd <= CMD_FOLDER_ICON_COLOR_MAX) {
            std::vector<std::wstring> folders;
            for (const auto& p : GetSelectedPaths()) {
                if (FolderIconCustomizer::CanCustomizeFolder(p)) {
                    folders.push_back(p);
                }
            }
            if (folders.empty() && FolderIconCustomizer::CanCustomizeFolder(targetPath)) {
                folders.push_back(targetPath);
            }
            if (!folders.empty()) {
                bool changed = false;
                if (cmd == CMD_FOLDER_ICON_DIALOG) {
                    HWND hTop = GetAncestor(m_hwnd, GA_ROOT);
                    changed = FolderIconCustomizer::ShowCustomizeDialog(hTop ? hTop : m_hwnd, folders);
                } else if (cmd == CMD_FOLDER_ICON_RESTORE) {
                    changed = (FolderIconCustomizer::RestoreDefaultIconForFolders(folders) > 0);
                } else if (cmd >= CMD_FOLDER_ICON_COLOR_BASE && cmd <= CMD_FOLDER_ICON_COLOR_MAX) {
                    size_t ci = (size_t)(cmd - CMD_FOLDER_ICON_COLOR_BASE);
                    const auto& qColors = FolderIconCustomizer::GetQuickColors();
                    if (ci < qColors.size()) {
                        changed = (FolderIconCustomizer::ApplyCustomIconToFolders(folders, qColors[ci].color) > 0);
                    }
                }
                if (changed) {
                    Refresh();
                    HWND hTop = GetAncestor(m_hwnd, GA_ROOT);
                    if (hTop) {
                        SendMessageW(hTop, WM_COMMAND, ID_VIEW_REFRESH, 0);
                    }
                }
            }
            return;
        }

        if (cmd >= CMD_BG_NEW_DYNAMIC_BASE && cmd <= CMD_BG_NEW_DYNAMIC_MAX) {
            size_t idx = (size_t)(cmd - CMD_BG_NEW_DYNAMIC_BASE);
            const auto& items = ShellUtils::GetShellNewItems();
            if (idx < items.size()) {
                std::wstring newFilePath;
                if (ShellUtils::CreateShellNewFile(items[idx], m_currentPath, newFilePath)) {
                    Refresh();
                    SelectItemByPath(newFilePath);
                    StartRename();
                }
            }
            return;
        }

        switch (cmd) {
        case CMD_NEOMDIE_OPEN_EXPLORER:
            ShellUtils::OpenInExplorer(targetPath);
            break;
        case CMD_NEOMDIE_COPY_PATH:
            ShellUtils::CopyToClipboard(targetPath);
            break;
        case CMD_NEOMDIE_TERMINAL:
            ShellUtils::LaunchTerminal(targetPath);
            break;
        case CMD_NEOMDIE_POWERSHELL:
            ShellUtils::LaunchPowerShell(targetPath);
            break;
        case CMD_NEOMDIE_CMD:
            ShellUtils::LaunchCmd(targetPath);
            break;

        case CMD_BG_VIEW_DETAILS: SetViewMode(0); break;
        case CMD_BG_VIEW_XLARGE:  SetViewMode(1); break;
        case CMD_BG_VIEW_LARGE:   SetViewMode(2); break;
        case CMD_BG_VIEW_MEDIUM:  SetViewMode(3); break;
        case CMD_BG_VIEW_SMALL:   SetViewMode(4); break;
        case CMD_BG_VIEW_LIST:    SetViewMode(5); break;
        case CMD_BG_VIEW_TILES:   SetViewMode(6); break;
        case CMD_BG_VIEW_CONTENT: SetViewMode(7); break;
        case CMD_BG_VIEW_ITEM_CHECKBOXES:
            if (onCustomCommand) {
                onCustomCommand(CMD_BG_VIEW_ITEM_CHECKBOXES, L"");
            }
            break;

        case CMD_BG_SORT_NAME:
            SetSort(SortColumn::Name, m_sortAsc);
            break;
        case CMD_BG_SORT_DATE:
            SetSort(SortColumn::DateModified, m_sortAsc);
            break;
        case CMD_BG_SORT_TYPE:
            SetSort(SortColumn::Type, m_sortAsc);
            break;
        case CMD_BG_SORT_SIZE:
            SetSort(SortColumn::Size, m_sortAsc);
            break;
        case CMD_BG_SORT_ASCENDING:
            SetSort(m_sortCol, true);
            break;
        case CMD_BG_SORT_DESCENDING:
            SetSort(m_sortCol, false);
            break;
        case CMD_BG_SORT_FOLDERS_FIRST:
            SetFoldersFirst(true);
            break;
        case CMD_BG_SORT_FILES_FIRST:
            SetFoldersFirst(false);
            break;

        case CMD_BG_REFRESH: {
            Refresh();
            HWND hTop = GetAncestor(m_hwnd, GA_ROOT);
            SendMessageW(hTop, WM_COMMAND, ID_VIEW_REFRESH, 0);
            break;
        }
        case CMD_BG_PASTE: PasteToCurrent(); break;
        case CMD_BG_PASTE_SHORTCUT: PasteShortcut(); break;
        case CMD_BG_PROPERTIES: ShellUtils::ShowItemProperties(m_hwnd, targetPath); break;
        case CMD_THISPC_MAP_DRIVE: {
            if (ShellUtils::MapNetworkDriveDialog(m_hwnd)) {
                HWND hTop = GetAncestor(m_hwnd, GA_ROOT);
                if (hTop) SendMessageW(hTop, WM_COMMAND, ID_VIEW_REFRESH, 0);
                else Refresh();
            }
            break;
        }
        case CMD_THISPC_DISCONNECT_DRIVE: {
            if (ShellUtils::DisconnectNetworkDriveDialog(m_hwnd)) {
                HWND hTop = GetAncestor(m_hwnd, GA_ROOT);
                if (hTop) SendMessageW(hTop, WM_COMMAND, ID_VIEW_REFRESH, 0);
                else Refresh();
            }
            break;
        }
        case CMD_THISPC_ADD_NET_LOC:
            ShellUtils::AddNetworkLocationWizard(m_hwnd);
            break;
        case CMD_THISPC_MEDIA_SERVER:
            ShellUtils::ConnectMediaServerDialog(m_hwnd);
            break;
        case CMD_BG_NEW_SHORTCUT: {
            if (m_currentPath.empty() || m_currentPath == L"This PC" || m_currentPath == L"此电脑") {
                break;
            }
            std::wstring targetDir = m_currentPath;
            while (targetDir.length() > 3 && (targetDir.back() == L'\\' || targetDir.back() == L'/')) {
                targetDir.pop_back();
            }
            std::wstring args = L"appwiz.cpl,NewLinkHere " + targetDir;
            ShellExecuteW(nullptr, L"open", L"rundll32.exe", args.c_str(), targetDir.c_str(), SW_SHOWNORMAL);
            break;
        }
        case CMD_BG_NEW_FOLDER: {
            std::wstring newDir;
            if (ShellUtils::CreateNewFolder(m_hwnd, m_currentPath, I18n::Get().T(StringId::NewFolder), newDir)) {
                QueueSelectAndRename(newDir);
                Refresh();
            }
            break;
        }
        case CMD_BG_NEW_FILE: {
            auto& i18n = I18n::Get();
            std::wstring baseName = i18n.Pick(L"新建 TXT 文档.txt", L"新增文字文件.txt", L"New TXT Document.txt", L"新しいテキスト ドキュメント.txt");
            std::wstring prefix = i18n.Pick(L"新建 TXT 文档 (", L"新增文字文件 (", L"New TXT Document (", L"新しいテキスト ドキュメント (");
            std::wstring newFile = Util::CombinePath(m_currentPath, baseName);
            int idx = 2;
            while (PathFileExistsW(newFile.c_str())) {
                newFile = Util::CombinePath(m_currentPath, prefix + std::to_wstring(idx++) + L").txt");
            }
            HANDLE hF = CreateFileW(newFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hF != INVALID_HANDLE_VALUE) {
                CloseHandle(hF);
                QueueSelectAndRename(newFile);
                Refresh();
            }
            break;
        }
        case CMD_BG_NEW_MD: {
            auto& i18n = I18n::Get();
            std::wstring baseName = i18n.Pick(L"新建 Markdown 文档.md", L"新增 Markdown 文件.md", L"New Markdown Document.md", L"新しい Markdown ドキュメント.md");
            std::wstring prefix = i18n.Pick(L"新建 Markdown 文档 (", L"新增 Markdown 文件 (", L"New Markdown Document (", L"新しい Markdown ドキュメント (");
            std::wstring newMd = Util::CombinePath(m_currentPath, baseName);
            int idx = 2;
            while (PathFileExistsW(newMd.c_str())) {
                newMd = Util::CombinePath(m_currentPath, prefix + std::to_wstring(idx++) + L").md");
            }
            HANDLE hF = CreateFileW(newMd.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hF != INVALID_HANDLE_VALUE) {
                const char* initContent = "# Title\n\n";
                DWORD written = 0;
                WriteFile(hF, initContent, (DWORD)strlen(initContent), &written, nullptr);
                CloseHandle(hF);
                QueueSelectAndRename(newMd);
                Refresh();
            }
            break;
        }
        case CMD_BG_NEW_CSV: {
            auto& i18n = I18n::Get();
            std::wstring baseName = i18n.Pick(L"新建表格.csv", L"新增表格.csv", L"New Spreadsheet.csv", L"新しいスプレッドシート.csv");
            std::wstring prefix = i18n.Pick(L"新建表格 (", L"新增表格 (", L"New Spreadsheet (", L"新しいスプレッドシート (");
            std::wstring newCsv = Util::CombinePath(m_currentPath, baseName);
            int idx = 2;
            while (PathFileExistsW(newCsv.c_str())) {
                newCsv = Util::CombinePath(m_currentPath, prefix + std::to_wstring(idx++) + L").csv");
            }
            HANDLE hF = CreateFileW(newCsv.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hF != INVALID_HANDLE_VALUE) {
                const unsigned char bom[] = { 0xEF, 0xBB, 0xBF };
                DWORD written = 0;
                WriteFile(hF, bom, sizeof(bom), &written, nullptr);
                std::string header = Util::WideToUtf8(i18n.Pick(
                    L"序号,项目名称,创建时间,备注\r\n",
                    L"序號,項目名稱,建立時間,備註\r\n",
                    L"ID,Name,CreatedTime,Notes\r\n",
                    L"番号,項目名,作成日時,備考\r\n"));
                WriteFile(hF, header.c_str(), (DWORD)header.length(), &written, nullptr);
                CloseHandle(hF);
                QueueSelectAndRename(newCsv);
                Refresh();
            }
            break;
        }
        case CMD_BG_NEW_RTF: {
            auto& i18n = I18n::Get();
            std::wstring baseName = i18n.Pick(L"新建富文本文档.rtf", L"新增 RTF 文件.rtf", L"New Rich Text.rtf", L"新しいリッチ テキスト.rtf");
            std::wstring prefix = i18n.Pick(L"新建富文本文档 (", L"新增 RTF 文件 (", L"New Rich Text (", L"新しいリッチ テキスト (");
            std::wstring newRtf = Util::CombinePath(m_currentPath, baseName);
            int idx = 2;
            while (PathFileExistsW(newRtf.c_str())) {
                newRtf = Util::CombinePath(m_currentPath, prefix + std::to_wstring(idx++) + L").rtf");
            }
            HANDLE hF = CreateFileW(newRtf.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hF != INVALID_HANDLE_VALUE) {
                const char* rtfHeader = "{\\rtf1\\ansi\\ansicpg936\\deff0\\nouicompat\\deflang1033\\deflangfe2052{\\fonttbl{\\f0\\fnil\\fcharset134 \\'cb\\'ce\\'cc\\'e5;}}\r\n{\\*\\generator NeoMDIE}\\viewkind4\\uc1 \r\n\\pard\\lang2052\\f0\\fs22\\par\r\n}\r\n";
                DWORD written = 0;
                WriteFile(hF, rtfHeader, (DWORD)strlen(rtfHeader), &written, nullptr);
                CloseHandle(hF);
                QueueSelectAndRename(newRtf);
                Refresh();
            }
            break;
        }
        default:
            if (onCustomCommand) {
                onCustomCommand(cmd, targetPath);
            }
            break;
        }
    };

    std::vector<std::wstring> paths = GetSelectedPaths();
    if (!paths.empty()) {
        ShellUtils::ShowContextMenu(m_hwnd, paths, ptScreen, handleNeoCmd);
    } else {
        ShellUtils::ShowBackgroundContextMenu(m_hwnd, m_currentPath, ptScreen,
                                              m_viewMode, (int)m_sortCol, m_sortAsc, m_foldersFirst, handleNeoCmd);
    }
}

void FileListView::SelectItemByPath(const std::wstring& path) {
    if (path.empty() || m_filteredIndices.empty()) return;

    ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);

    std::wstring normTarget = Util::NormalizePath(path);
    while (!normTarget.empty() && (normTarget.back() == L'\\' || normTarget.back() == L'/')) {
        normTarget.pop_back();
    }
    std::wstring targetName = PathFindFileNameW(normTarget.c_str());

    int targetRow = -1;
    for (int row = 0; row < (int)m_filteredIndices.size(); ++row) {
        int idx = m_filteredIndices[row];
        if (idx >= 0 && idx < (int)m_allItems.size()) {
            const auto& item = m_allItems[idx];
            std::wstring normItem = Util::NormalizePath(item.fullPath);
            while (!normItem.empty() && (normItem.back() == L'\\' || normItem.back() == L'/')) {
                normItem.pop_back();
            }

            if (_wcsicmp(item.fullPath.c_str(), path.c_str()) == 0 ||
                _wcsicmp(normItem.c_str(), normTarget.c_str()) == 0 ||
                (!targetName.empty() && _wcsicmp(item.name.c_str(), targetName.c_str()) == 0)) {
                targetRow = row;
                break;
            }
        }
    }

    if (targetRow >= 0) {
        ListView_SetItemState(m_hwnd, targetRow, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        int totalCount = (int)m_filteredIndices.size();
        if (totalCount > 0) {
            if (m_viewMode == 0) {
                // Details view: check row visibility via top index + page size.
                // When scrolling IS needed, use absolute EnsureVisible(last) + EnsureVisible(centeredTop)
                // so it works reliably even while WM_SETREDRAW is FALSE and never pins target to bottom!
                int top = ListView_GetTopIndex(m_hwnd);
                int perPage = (std::max)(1, ListView_GetCountPerPage(m_hwnd));
                if (targetRow < top || targetRow >= top + perPage) {
                    int desiredTop = std::clamp(targetRow - perPage / 2, 0, totalCount - 1);
                    ListView_EnsureVisible(m_hwnd, totalCount - 1, FALSE);
                    ListView_EnsureVisible(m_hwnd, desiredTop, FALSE);
                }
            } else if (m_viewMode == 5) {
                // List view (horizontal multi-column scrolling)
                RECT rcItem = { 0 }, rcClient = { 0 };
                GetClientRect(m_hwnd, &rcClient);
                bool needScroll = !ListView_GetItemRect(m_hwnd, targetRow, &rcItem, LVIR_BOUNDS) ||
                                  rcItem.left < rcClient.left || rcItem.left >= rcClient.right;
                if (needScroll) {
                    ListView_EnsureVisible(m_hwnd, targetRow, FALSE);
                    RECT rcAfter = { 0 };
                    if (ListView_GetItemRect(m_hwnd, targetRow, &rcAfter, LVIR_BOUNDS) && rcAfter.left < 0) {
                        int colW = ListView_GetColumnWidth(m_hwnd, 0);
                        if (colW <= 0) colW = Theme::Get().Scale(260, m_hwnd);
                        ListView_Scroll(m_hwnd, -colW, 0);
                    }
                }
            } else {
                // Icon / Tile / Content views: only check VERTICAL visibility; if scrolling is needed,
                // center vertically instead of slamming the item to the very bottom edge.
                RECT rcItem = { 0 }, rcClient = { 0 };
                GetClientRect(m_hwnd, &rcClient);
                bool needScroll = !ListView_GetItemRect(m_hwnd, targetRow, &rcItem, LVIR_BOUNDS) ||
                                  rcItem.top < rcClient.top || rcItem.bottom > rcClient.bottom;
                if (needScroll) {
                    ListView_EnsureVisible(m_hwnd, targetRow, FALSE);
                    RECT rcAfter = { 0 };
                    if (ListView_GetItemRect(m_hwnd, targetRow, &rcAfter, LVIR_BOUNDS)) {
                        int viewH = rcClient.bottom - rcClient.top;
                        int itemMid = (rcAfter.top + rcAfter.bottom) / 2;
                        int dy = itemMid - viewH / 2;
                        if (abs(dy) > 4) {
                            ListView_Scroll(m_hwnd, 0, dy);
                        }
                    }
                }
            }
        }
    }
}

void FileListView::OnFolderSizeReady(FolderSizeResult* pRes) {
    if (!pRes) return;
    if (m_pathIndexDirty) {
        m_pathToItemIndex.clear();
        m_pathToItemIndex.reserve(m_allItems.size());
        for (size_t i = 0; i < m_allItems.size(); ++i) {
            if (m_allItems[i].isFolder && !m_allItems[i].isDrive) {
                m_pathToItemIndex[m_allItems[i].fullPath] = i;
            }
        }
        m_pathIndexDirty = false;
    }
    auto it = m_pathToItemIndex.find(pRes->folderPath);
    if (it != m_pathToItemIndex.end() && it->second < m_allItems.size() &&
        m_allItems[it->second].fullPath == pRes->folderPath) {
        NeoShellItem& item = m_allItems[it->second];
        item.size = pRes->totalSize;
        item.isSizeCalculated = true;
        item.cachedSizeValid = false;
        if (!m_statusFlushPending && m_hwnd) {
            m_statusFlushPending = true;
            SetTimer(m_hwnd, 709, 120, nullptr);
        }
    }
    delete pRes;
}

void FileListView::GetVisibleRowRange(int& outFirst, int& outLast) const {
    outFirst = 0;
    outLast = -1;
    int count = (int)m_filteredIndices.size();
    if (!m_hwnd || count <= 0) return;

    if (m_viewMode == 0 || m_viewMode == 5) {
        int top = ListView_GetTopIndex(m_hwnd);
        int perPage = ListView_GetCountPerPage(m_hwnd);
        if (top < 0) top = 0;
        if (perPage < 1) perPage = 30;
        outFirst = (top < count) ? top : (count - 1);
        outLast = (std::min)(count - 1, outFirst + perPage);
        return;
    }

    RECT rcClient = { 0 };
    GetClientRect(m_hwnd, &rcClient);
    if (rcClient.bottom <= rcClient.top) {
        outFirst = 0;
        outLast = (std::min)(count - 1, 40);
        return;
    }

    // Binary search first item with rc.bottom > rcClient.top
    int lo = 0, hi = count - 1, firstVis = count;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        RECT rc = { 0 };
        if (ListView_GetItemRect(m_hwnd, mid, &rc, LVIR_BOUNDS)) {
            if (rc.bottom > rcClient.top) {
                firstVis = mid;
                hi = mid - 1;
            } else {
                lo = mid + 1;
            }
        } else {
            break;
        }
    }

    if (firstVis >= count) {
        outFirst = 0;
        outLast = (std::min)(count - 1, 40);
        return;
    }

    // Walk back slightly for multi-column icon rows sharing the same vertical band
    int startRow = (std::max)(0, firstVis - 16);
    int endRow = firstVis;
    for (int i = firstVis; i < count; ++i) {
        RECT rc = { 0 };
        if (!ListView_GetItemRect(m_hwnd, i, &rc, LVIR_BOUNDS)) break;
        if (rc.top > rcClient.bottom) break;
        endRow = i;
    }
    outFirst = startRow;
    outLast = endRow;
}

void FileListView::ScheduleViewportRefresh() {
    if (!m_hwnd || m_filteredIndices.empty()) return;
    KillTimer(m_hwnd, 708);
    SetTimer(m_hwnd, 708, 90, nullptr);
}

void FileListView::CancelCustomIconLoader() {
    if (m_iconNavGeneration) {
        (*m_iconNavGeneration)++;
    }
    if (m_iconThread.joinable()) {
        m_iconThread.detach();
    }
}

void FileListView::StartCustomIconLoader() {
    int count = (int)m_filteredIndices.size();
    if (count <= 0) {
        CancelCustomIconLoader();
        return;
    }

    struct CustomIconTask {
        std::wstring fullPath;
        DWORD attributes;
        bool isFolder;
    };
    std::vector<CustomIconTask> tasks;

    int visFirst = 0, visLast = -1;
    GetVisibleRowRange(visFirst, visLast);
    int bufFirst = (std::max)(0, visFirst - 40);
    int bufLast = (std::min)(count - 1, visLast + 80);

    auto tryAddRow = [&](int row) {
        if (row < 0 || row >= count) return;
        const auto& item = m_allItems[m_filteredIndices[row]];
        if (item.isFolder) {
            if (!item.isDrive && !ShellUtils::IsVirtualShellPath(item.fullPath) &&
                (item.attributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM))) {
                if (ShellUtils::GetCustomPathIcon(item.fullPath) < 0) {
                    tasks.push_back({ item.fullPath, item.attributes, true });
                }
            }
        } else {
            const std::wstring& ext = item.ext;
            if (ext == L".exe" || ext == L".lnk" || ext == L".ico" || ext == L".cur" || ext == L".scr") {
                if (ShellUtils::GetCustomPathIcon(item.fullPath) < 0) {
                    tasks.push_back({ item.fullPath, item.attributes, false });
                }
            }
        }
    };

    // Tier 1: visible rows first
    for (int r = visFirst; r <= visLast; ++r) tryAddRow(r);
    // Tier 2: preload buffer around viewport
    for (int r = visLast + 1; r <= bufLast; ++r) tryAddRow(r);
    for (int r = visFirst - 1; r >= bufFirst; --r) tryAddRow(r);

    if (tasks.empty()) return;

    CancelCustomIconLoader();

    auto iconGen = m_iconNavGeneration;
    int curGen = iconGen->load();
    HWND hwnd = m_hwnd;

    m_iconThread = std::thread([hwnd, curGen, iconGen, tasks = std::move(tasks)]() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        bool updatedAny = false;
        DWORD lastNotify = GetTickCount();

        for (size_t i = 0; i < tasks.size(); ++i) {
            if (iconGen->load() != curGen) {
                CoUninitialize();
                return;
            }

            int icon = ShellUtils::GetItemIconIndex(tasks[i].fullPath, tasks[i].attributes, tasks[i].isFolder, false);
            if (icon >= 0) {
                updatedAny = true;
            }

            DWORD now = GetTickCount();
            if (updatedAny && (now - lastNotify >= 250 || i == tasks.size() - 1)) {
                if (iconGen->load() == curGen && IsWindow(hwnd)) {
                    PostMessageW(hwnd, WM_REFRESH_ICONS, (WPARAM)curGen, 0);
                }
                lastNotify = now;
                updatedAny = false;
            }
        }
        CoUninitialize();
    });
}

void FileListView::CancelThumbnailLoader() {
    if (m_thumbNavGeneration) {
        (*m_thumbNavGeneration)++;
    }
    if (m_hwnd) {
        KillTimer(m_hwnd, 708);
    }
    if (m_thumbThread.joinable()) {
        m_thumbThread.detach();
    }
}

void FileListView::ClearThumbnails() {
    CancelThumbnailLoader();
}

std::shared_ptr<FileListView::SharedThumbBitmap> FileListView::GetThumbnail(const std::wstring& path, FILETIME modTime, uint64_t fileSize) {
    return SharedThumbnailCache::Get().GetThumb(path, modTime, fileSize);
}

std::wstring FileListView::GetDimensions(const std::wstring& path) {
    return SharedThumbnailCache::Get().GetDim(path);
}

void FileListView::StartThumbnailLoader() {
    // Only load thumbnails for icon, tiles, and content view modes
    if (m_viewMode != 1 && m_viewMode != 2 && m_viewMode != 3 && m_viewMode != 6 && m_viewMode != 7) {
        CancelThumbnailLoader();
        return;
    }

    int count = (int)m_filteredIndices.size();
    if (count <= 0) {
        CancelThumbnailLoader();
        return;
    }

    struct ThumbTask {
        std::wstring fullPath;
        FILETIME modTime;
        uint64_t fileSize;
        bool isFolder;
    };
    std::vector<ThumbTask> tasks;

    int visFirst = 0, visLast = -1;
    GetVisibleRowRange(visFirst, visLast);
    int bufFirst = (std::max)(0, visFirst - 36);
    int bufLast = (std::min)(count - 1, visLast + 60);

    auto& cache = SharedThumbnailCache::Get();
    bool isContentView = (m_viewMode == 7);

    auto tryAddRow = [&](int row) {
        if (row < 0 || row >= count) return;
        const auto& item = m_allItems[m_filteredIndices[row]];
        if (item.isDrive || item.isFolder) return; // Folders must always use system folder icons
        if (ShellUtils::IsVirtualShellPath(item.fullPath)) return;
        if (!ShellUtils::CanHaveThumbnail(item.ext)) return;
        if (cache.HasThumb(item.fullPath, item.modifiedTime, item.size) &&
            (!isContentView || !cache.GetDim(item.fullPath).empty())) {
            return;
        }
        tasks.push_back({ item.fullPath, item.modifiedTime, item.size, false });
    };

    // Tier 1: visible rows first (instant first-screen thumbnails)
    for (int r = visFirst; r <= visLast; ++r) tryAddRow(r);
    // Tier 2: preload buffer below and above viewport
    for (int r = visLast + 1; r <= bufLast; ++r) tryAddRow(r);
    for (int r = visFirst - 1; r >= bufFirst; --r) tryAddRow(r);

    if (tasks.empty()) return;

    CancelThumbnailLoader();

    auto thumbGen = m_thumbNavGeneration;
    int curGen = thumbGen->load();
    HWND hwnd = m_hwnd;
    int targetSize = 256;

    m_thumbThread = std::thread([hwnd, curGen, thumbGen, tasks = std::move(tasks), targetSize, isContentView]() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        bool updatedAny = false;
        DWORD lastNotify = GetTickCount();
        auto& sharedCache = SharedThumbnailCache::Get();

        for (size_t i = 0; i < tasks.size(); ++i) {
            if (thumbGen->load() != curGen) {
                CoUninitialize();
                return;
            }

            if (!sharedCache.HasThumb(tasks[i].fullPath, tasks[i].modTime, tasks[i].fileSize)) {
                HBITMAP hbmp = ShellUtils::GetThumbnail(tasks[i].fullPath, targetSize);
                if (hbmp) {
                    bool hasAlpha = DetectBitmapHasAlpha(hbmp);
                    auto sharedBmp = std::make_shared<SharedThumbBitmap>();
                    sharedBmp->hbmp = hbmp;
                    sharedBmp->hasAlpha = hasAlpha;
                    sharedCache.PutThumb(tasks[i].fullPath, tasks[i].modTime, tasks[i].fileSize, std::move(sharedBmp));
                    updatedAny = true;
                }
            }

            if (isContentView && !tasks[i].isFolder && !ShellUtils::IsVirtualShellPath(tasks[i].fullPath) &&
                sharedCache.GetDim(tasks[i].fullPath).empty()) {
                IShellItem2* pItem2 = nullptr;
                if (SUCCEEDED(SHCreateItemFromParsingName(tasks[i].fullPath.c_str(), nullptr, IID_PPV_ARGS(&pItem2)))) {
                    LPWSTR pszDim = nullptr;
                    if (SUCCEEDED(pItem2->GetString(PKEY_Image_Dimensions, &pszDim)) && pszDim) {
                        std::wstring cleanDim;
                        for (int k = 0; pszDim[k]; ++k) {
                            if (pszDim[k] >= 0x20 && pszDim[k] < 0x2000) {
                                cleanDim += pszDim[k];
                            }
                        }
                        CoTaskMemFree(pszDim);
                        if (!cleanDim.empty()) {
                            sharedCache.PutDim(tasks[i].fullPath, cleanDim);
                            updatedAny = true;
                        }
                    }
                    pItem2->Release();
                }
            }

            DWORD now = GetTickCount();
            if (updatedAny && (now - lastNotify >= 80 || i == tasks.size() - 1)) {
                if (thumbGen->load() == curGen && IsWindow(hwnd)) {
                    PostMessageW(hwnd, WM_NOTIFY_THUMBNAIL_BATCH, (WPARAM)curGen, 0);
                }
                lastNotify = now;
                updatedAny = false;
            }
        }
        CoUninitialize();
    });
}

static bool IsEditImeComposingOrJustCommitted(HWND hwnd, bool imeComposing, ULONGLONG lastImeEndTick) {
    if (imeComposing) return true;
    if (lastImeEndTick != 0 && (GetTickCount64() - lastImeEndTick) < 50) return true;
    HIMC himc = ImmGetContext(hwnd);
    if (himc) {
        LONG compBytes = ImmGetCompositionStringW(himc, GCS_COMPSTR, nullptr, 0);
        ImmReleaseContext(hwnd, himc);
        if (compBytes > 0) return true;
    }
    return false;
}

static void SyncEditModifyFlag(HWND hwnd, const std::wstring& initialText) {
    wchar_t curBuf[MAX_PATH] = { 0 };
    GetWindowTextW(hwnd, curBuf, MAX_PATH);
    if (initialText != curBuf) {
        SendMessageW(hwnd, EM_SETMODIFY, TRUE, 0);
    }
}

LRESULT CALLBACK FileListView::EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    FileListView* pThis = (FileListView*)dwRefData;
    if (pThis) {
        switch (msg) {
        case WM_IME_STARTCOMPOSITION:
            pThis->m_imeComposing = true;
            break;
        case WM_IME_ENDCOMPOSITION: {
            pThis->m_imeComposing = false;
            pThis->m_lastImeEndTick = GetTickCount64();
            LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
            SyncEditModifyFlag(hwnd, pThis->m_editInitialText);
            return res;
        }
        case WM_IME_COMPOSITION:
        case WM_SETTEXT:
        case EM_REPLACESEL: {
            LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
            SyncEditModifyFlag(hwnd, pThis->m_editInitialText);
            return res;
        }
        case WM_KEYDOWN:
            if (wParam == VK_RETURN) {
                if (IsEditImeComposingOrJustCommitted(hwnd, pThis->m_imeComposing, pThis->m_lastImeEndTick)) {
                    return 0;
                }
                SyncEditModifyFlag(hwnd, pThis->m_editInitialText);
            }
            break;
        case WM_CHAR:
            if (wParam == L'\r') {
                if (IsEditImeComposingOrJustCommitted(hwnd, pThis->m_imeComposing, pThis->m_lastImeEndTick)) {
                    return 0;
                }
                SyncEditModifyFlag(hwnd, pThis->m_editInitialText);
            } else {
                LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
                SyncEditModifyFlag(hwnd, pThis->m_editInitialText);
                return res;
            }
            break;
        case WM_KILLFOCUS:
            SyncEditModifyFlag(hwnd, pThis->m_editInitialText);
            break;
        }
    }
    if (msg == WM_WINDOWPOSCHANGING && pThis) {
        if (pThis->m_viewMode == 1 || pThis->m_viewMode == 2 || pThis->m_viewMode == 3) {
            WINDOWPOS* pwp = (WINDOWPOS*)lParam;
            int sel = ListView_GetNextItem(pThis->m_hwnd, -1, LVNI_FOCUSED);
            if (sel >= 0) {
                RECT rcB = { 0 };
                if (ListView_GetItemRect(pThis->m_hwnd, sel, &rcB, LVIR_BOUNDS)) {
                    DWORD sp = (DWORD)SendMessageW(pThis->m_hwnd, LVM_GETITEMSPACING, FALSE, 0);
                    int spX = LOWORD(sp);
                    int cellW = (spX > 0) ? spX : (rcB.right - rcB.left);
                    int iconDim = (pThis->m_viewMode == 1) ? Theme::Get().Scale(256, pThis->m_hwnd)
                                : ((pThis->m_viewMode == 2) ? Theme::Get().Scale(96, pThis->m_hwnd)
                                : Theme::Get().Scale(48, pThis->m_hwnd));
                    int editY = rcB.top + Theme::Get().Scale(6, pThis->m_hwnd) + iconDim + Theme::Get().Scale(4, pThis->m_hwnd);
                    int editX = rcB.left + Theme::Get().Scale(4, pThis->m_hwnd);
                    int editW = cellW - Theme::Get().Scale(8, pThis->m_hwnd);

                    wchar_t text[MAX_PATH] = { 0 };
                    GetWindowTextW(hwnd, text, MAX_PATH);
                    int editH = Theme::Get().Scale(24, pThis->m_hwnd);
                    if (text[0]) {
                        HDC hdc = GetDC(hwnd);
                        HGDIOBJ oldFont = SelectObject(hdc, pThis->m_hFontText);
                        RECT rcCalc = { 0, 0, editW - Theme::Get().Scale(6, pThis->m_hwnd), 0 };
                        DrawTextW(hdc, text, -1, &rcCalc, DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_CALCRECT);
                        SelectObject(hdc, oldFont);
                        ReleaseDC(hwnd, hdc);
                        int neededH = (rcCalc.bottom - rcCalc.top) + Theme::Get().Scale(10, pThis->m_hwnd);
                        if (neededH > editH) editH = neededH;
                    }

                    pwp->x = editX;
                    pwp->y = editY;
                    pwp->cx = editW;
                    pwp->cy = editH;
                    pwp->flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
                }
            }
        }
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, FileListView::EditSubclassProc, uIdSubclass);
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

int FileListView::HitTestItem(int x, int y) {
    if (!m_hwnd) return -1;

    if (m_viewMode == 1 || m_viewMode == 2 || m_viewMode == 3) {
        DWORD sp = (DWORD)SendMessageW(m_hwnd, LVM_GETITEMSPACING, FALSE, 0);
        int spX = LOWORD(sp);
        int spY = HIWORD(sp);
        if (spX <= 0 || spY <= 0) return -1;

        RECT rcClient = { 0 };
        GetClientRect(m_hwnd, &rcClient);
        int total = (int)m_filteredIndices.size();
        // Binary search for the first item whose cell bottom >= rcClient.top
        int lo = 0, hi = total - 1, startIdx = 0;
        while (lo <= hi) {
            int mid = lo + (hi - lo) / 2;
            RECT rcMid = { 0 };
            if (ListView_GetItemRect(m_hwnd, mid, &rcMid, LVIR_BOUNDS)) {
                if (rcMid.top + spY < rcClient.top) {
                    startIdx = mid + 1;
                    lo = mid + 1;
                } else {
                    hi = mid - 1;
                }
            } else {
                break;
            }
        }
        for (int i = startIdx; i < total; ++i) {
            RECT rcB = { 0 };
            if (!ListView_GetItemRect(m_hwnd, i, &rcB, LVIR_BOUNDS)) continue;
            if (rcB.top + spY < rcClient.top) continue;
            if (rcB.top > rcClient.bottom) break;
            if (y >= rcB.top && y < rcB.top + spY &&
                x >= rcB.left && x < rcB.left + spX) {
                if (Config::Get().showItemCheckBoxes) {
                    RECT rcCell = { rcB.left, rcB.top, rcB.left + spX, rcB.top + spY };
                    RECT rcChk = GetIconViewCheckBoxRect(rcCell, m_hwnd);
                    int hitPad = Theme::Get().Scale(4, m_hwnd);
                    InflateRect(&rcChk, hitPad, hitPad);
                    POINT pt = { x, y };
                    if (PtInRect(&rcChk, pt)) {
                        return i;
                    }
                }
                // (x, y) is inside cell i's tile. Check if it hit the actual icon or label card.
                int iconDim = (m_viewMode == 1) ? Theme::Get().Scale(256, m_hwnd)
                            : ((m_viewMode == 2) ? Theme::Get().Scale(96, m_hwnd)
                            : Theme::Get().Scale(48, m_hwnd));
                int iconX = rcB.left + (spX - iconDim) / 2;
                int iconY = rcB.top + Theme::Get().Scale(6, m_hwnd);
                int margin = Theme::Get().Scale(8, m_hwnd);
                int labelTop = iconY + iconDim + Theme::Get().Scale(4, m_hwnd);

                // 1. Icon area hit test
                if (x >= iconX - margin && x <= iconX + iconDim + margin &&
                    y >= rcB.top + 2 && y <= labelTop) {
                    return i;
                }

                // 2. Label area hit test
                int maxTextHeight = Theme::Get().Scale(50, m_hwnd);
                int textBottom = labelTop + maxTextHeight;
                if (textBottom > rcB.top + spY - 2) textBottom = rcB.top + spY - 2;

                if (y >= labelTop && y <= textBottom) {
                    if (x >= rcB.left + Theme::Get().Scale(2, m_hwnd) &&
                        x <= rcB.left + spX - Theme::Get().Scale(2, m_hwnd)) {
                        return i;
                    }
                }

                // Clicked within cell grid boundaries, but in the blank gap between icons or below label!
                return -1;
            }
        }
        return -1;
    }

    LVHITTESTINFO lvhti = { 0 };
    lvhti.pt = { x, y };
    return ListView_HitTest(m_hwnd, &lvhti);
}

void FileListView::InvalidateItemCell(int itemIndex) {
    if (itemIndex < 0 || !m_hwnd) return;
    RECT rcB = { 0 };
    if (ListView_GetItemRect(m_hwnd, itemIndex, &rcB, LVIR_BOUNDS)) {
        DWORD sp = (DWORD)SendMessageW(m_hwnd, LVM_GETITEMSPACING, FALSE, 0);
        int spX = LOWORD(sp);
        int spY = HIWORD(sp);
        if (spX > 0 && spY > 0) {
            RECT rcCell = { rcB.left - 2, rcB.top - 2, rcB.left + spX + 2, rcB.top + spY + 2 };
            InvalidateRect(m_hwnd, &rcCell, TRUE);
        } else {
            InvalidateRect(m_hwnd, &rcB, TRUE);
        }
    }
}

void FileListView::KillRenameTimer() {
    if (m_hwnd && m_renameTargetItem >= 0) {
        KillTimer(m_hwnd, 705);
        m_renameTargetItem = -1;
    }
}

struct DetailsScrollbarGeom {
    RECT rcWin = { 0 };
    RECT rcCorner = { 0 };   // Top-right extension of header bar above the scrollbar
    RECT rcTrack = { 0 };    // Full scrollbar strip starting strictly below header bottom line
    int arrowH = 0;
    int thumbAreaTop = 0;
    int thumbAreaBottom = 0;
    int thumbTop = 0;
    int thumbBottom = 0;
    int nMin = 0;
    int nPos = 0;
    int maxScroll = 0;
    bool hasThumb = false;
};

static bool ComputeDetailsScrollbarGeom(HWND hwnd, bool windowRelative, DetailsScrollbarGeom& out) {
    if (!hwnd) return false;
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    if (!(style & WS_VSCROLL)) return false;

    HWND hHeader = ListView_GetHeader(hwnd);
    if (!hHeader || !IsWindowVisible(hHeader)) return false;

    RECT rcWin = { 0 }, rcHdr = { 0 }, rcClient = { 0 };
    if (!GetWindowRect(hwnd, &rcWin) || !GetWindowRect(hHeader, &rcHdr) || !GetClientRect(hwnd, &rcClient)) {
        return false;
    }
    MapWindowPoints(hwnd, nullptr, (LPPOINT)&rcClient, 2);
    if (rcWin.right <= rcClient.right || rcHdr.bottom <= rcHdr.top) return false;

    LONG cornerLeft = (std::min)(rcHdr.right, rcClient.right);
    LONG right = rcWin.right;
    if (right <= cornerLeft) return false;

    LONG ox = windowRelative ? rcWin.left : 0;
    LONG oy = windowRelative ? rcWin.top : 0;

    out.rcWin = rcWin;
    out.rcCorner = { cornerLeft - ox, rcHdr.top - oy, right - ox, rcHdr.bottom - oy };
    out.rcTrack = { cornerLeft - ox, rcHdr.bottom - oy, right - ox, rcClient.bottom - oy };

    int trackH = out.rcTrack.bottom - out.rcTrack.top;
    if (trackH <= 0) return false;

    int arrowH = (std::max)(Theme::Get().Scale(16, hwnd), GetSystemMetrics(SM_CYVSCROLL));
    if (arrowH > trackH / 3) arrowH = trackH / 3;
    out.arrowH = arrowH;
    out.thumbAreaTop = out.rcTrack.top + arrowH;
    out.thumbAreaBottom = out.rcTrack.bottom - arrowH;

    SCROLLINFO si = { sizeof(si), SIF_ALL };
    if (GetScrollInfo(hwnd, SB_VERT, &si) && si.nMax >= si.nMin && si.nPage > 0) {
        int totalRange = si.nMax - si.nMin + 1;
        int maxScroll = totalRange - (int)si.nPage;
        int availH = out.thumbAreaBottom - out.thumbAreaTop;
        out.nMin = si.nMin;
        out.nPos = si.nPos;
        out.maxScroll = (std::max)(0, maxScroll);
        if (maxScroll > 0 && availH > 0) {
            int minThumb = (std::min)(Theme::Get().Scale(24, hwnd), availH);
            int thumbH = (int)((int64_t)availH * (int64_t)si.nPage / totalRange);
            thumbH = std::clamp(thumbH, minThumb, availH);
            int clampedPos = std::clamp(si.nPos - si.nMin, 0, maxScroll);
            out.thumbTop = out.thumbAreaTop + (int)((int64_t)(availH - thumbH) * clampedPos / maxScroll);
            out.thumbBottom = out.thumbTop + thumbH;
            out.hasThumb = true;
        }
    }
    return true;
}

static void PaintDetailsHeaderAndScrollbar(HWND hwnd, bool isHover, bool isDragging, int dragThumbTopWin = -1) {
    DetailsScrollbarGeom g;
    if (!ComputeDetailsScrollbarGeom(hwnd, true, g)) return;

    HDC hdcWin = GetWindowDC(hwnd);
    if (!hdcWin) return;

    bool isDark = Theme::Get().IsDarkMode();
    COLORREF hdrBg = isDark ? Theme::Get().ClrSurface() : RGB(246, 246, 248);
    COLORREF hdrBorder = isDark ? Theme::Get().ClrBorder() : RGB(218, 220, 224);
    COLORREF trackBg = isDark ? RGB(23, 23, 23) : RGB(240, 240, 240);

    // 1. Seamless header extension + continuous 1px bottom line across scrollbar top corner
    {
        HBRUSH hbrHdr = CreateSolidBrush(hdrBg);
        if (hbrHdr) {
            FillRect(hdcWin, &g.rcCorner, hbrHdr);
            DeleteObject(hbrHdr);
        }
        HPEN hPen = CreatePen(PS_SOLID, 1, hdrBorder);
        if (hPen) {
            HGDIOBJ oldPen = SelectObject(hdcWin, hPen);
            MoveToEx(hdcWin, g.rcCorner.left, g.rcCorner.bottom - 1, nullptr);
            LineTo(hdcWin, g.rcCorner.right, g.rcCorner.bottom - 1);
            SelectObject(hdcWin, oldPen);
            DeleteObject(hPen);
        }
    }

    // 2. Double-buffered Win11-style vertical scrollbar strictly below the header bottom border
    int tw = g.rcTrack.right - g.rcTrack.left;
    int th = g.rcTrack.bottom - g.rcTrack.top;
    if (tw > 0 && th > 0) {
        HDC memDC = CreateCompatibleDC(hdcWin);
        HBITMAP memBM = CreateCompatibleBitmap(hdcWin, tw, th);
        if (memDC && memBM) {
            HGDIOBJ oldBM = SelectObject(memDC, memBM);
            RECT rcLocal = { 0, 0, tw, th };
            HBRUSH hbrTrack = CreateSolidBrush(trackBg);
            if (hbrTrack) {
                FillRect(memDC, &rcLocal, hbrTrack);
                DeleteObject(hbrTrack);
            }

            {
                Gdiplus::Graphics gfx(memDC);
                gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                gfx.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

                // Subtle up/down chevrons when hovered or dragging
                if (g.hasThumb && (isHover || isDragging) && g.arrowH >= 10) {
                    COLORREF arrClr = isDark ? RGB(155, 155, 155) : RGB(120, 120, 120);
                    Gdiplus::SolidBrush arrBrush(Gdiplus::Color(255, GetRValue(arrClr), GetGValue(arrClr), GetBValue(arrClr)));
                    float cx = tw * 0.5f;
                    float halfW = (float)Theme::Get().Scale(3, hwnd);
                    float triH = (float)Theme::Get().Scale(3, hwnd);
                    float upCy = g.arrowH * 0.5f;
                    Gdiplus::PointF upPts[3] = {
                        { cx, upCy - triH * 0.6f },
                        { cx - halfW, upCy + triH * 0.6f },
                        { cx + halfW, upCy + triH * 0.6f }
                    };
                    gfx.FillPolygon(&arrBrush, upPts, 3);

                    float dnCy = th - g.arrowH * 0.5f;
                    Gdiplus::PointF dnPts[3] = {
                        { cx, dnCy + triH * 0.6f },
                        { cx - halfW, dnCy - triH * 0.6f },
                        { cx + halfW, dnCy - triH * 0.6f }
                    };
                    gfx.FillPolygon(&arrBrush, dnPts, 3);
                }

                // Rounded thumb pill (thin when idle, expands smoothly on hover/drag)
                if (g.hasThumb) {
                    bool active = (isHover || isDragging);
                    float pillW = (float)(active ? Theme::Get().Scale(6, hwnd) : Theme::Get().Scale(3, hwnd));
                    if (pillW > tw - 4.0f) pillW = (float)(std::max)(2, tw - 4);
                    float pillX = (tw - pillW) * 0.5f;
                    int thumbH = g.thumbBottom - g.thumbTop;
                    int drawThumbTop = g.thumbTop;
                    if (isDragging && dragThumbTopWin >= 0) {
                        drawThumbTop = std::clamp(dragThumbTopWin, g.thumbAreaTop, g.thumbAreaBottom - thumbH);
                    }
                    float pillY = (float)(drawThumbTop - g.rcTrack.top);
                    float pillH = (float)thumbH;
                    float rad = pillW * 0.5f;
                    if (rad > pillH * 0.5f) rad = pillH * 0.5f;

                    COLORREF thumbClr = active
                        ? (isDark ? RGB(170, 170, 170) : RGB(115, 115, 115))
                        : (isDark ? RGB(130, 130, 130) : RGB(150, 150, 150));
                    Gdiplus::SolidBrush tb(Gdiplus::Color(255, GetRValue(thumbClr), GetGValue(thumbClr), GetBValue(thumbClr)));

                    Gdiplus::GraphicsPath path;
                    float d = rad * 2.0f;
                    path.AddArc(pillX, pillY, d, d, 180.0f, 90.0f);
                    path.AddArc(pillX + pillW - d, pillY, d, d, 270.0f, 90.0f);
                    path.AddArc(pillX + pillW - d, pillY + pillH - d, d, d, 0.0f, 90.0f);
                    path.AddArc(pillX, pillY + pillH - d, d, d, 90.0f, 90.0f);
                    path.CloseFigure();
                    gfx.FillPath(&tb, &path);
                }
            }

            BitBlt(hdcWin, g.rcTrack.left, g.rcTrack.top, tw, th, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, oldBM);
        }
        if (memBM) DeleteObject(memBM);
        if (memDC) DeleteDC(memDC);
    }

    ReleaseDC(hwnd, hdcWin);
}

LRESULT CALLBACK FileListView::ListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    FileListView* pThis = (FileListView*)dwRefData;

    switch (msg) {
    case WM_NCPAINT: {
        LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (pThis && pThis->m_viewMode == 0) {
            PaintDetailsHeaderAndScrollbar(hwnd, pThis->m_sbHover, pThis->m_sbDragging,
                                           pThis->m_sbDragging ? pThis->m_sbDragThumbTopWin : -1);
        }
        return res;
    }
    case WM_NCMOUSEMOVE: {
        if (pThis && pThis->m_viewMode == 0) {
            DetailsScrollbarGeom g;
            if (ComputeDetailsScrollbarGeom(hwnd, false, g)) {
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                bool overTrack = PtInRect(&g.rcTrack, pt) != FALSE;
                if (overTrack && !pThis->m_sbTrackingLeave) {
                    TRACKMOUSEEVENT tme = { sizeof(tme), TME_NONCLIENT | TME_LEAVE, hwnd, 0 };
                    TrackMouseEvent(&tme);
                    pThis->m_sbTrackingLeave = true;
                }
                if (overTrack != pThis->m_sbHover) {
                    pThis->m_sbHover = overTrack;
                    PaintDetailsHeaderAndScrollbar(hwnd, pThis->m_sbHover, pThis->m_sbDragging,
                                                   pThis->m_sbDragging ? pThis->m_sbDragThumbTopWin : -1);
                }
                if (overTrack || PtInRect(&g.rcCorner, pt)) {
                    return 0;
                }
            }
        }
        break;
    }
    case WM_NCMOUSELEAVE: {
        if (pThis && pThis->m_viewMode == 0) {
            pThis->m_sbTrackingLeave = false;
            if (pThis->m_sbHover) {
                pThis->m_sbHover = false;
                PaintDetailsHeaderAndScrollbar(hwnd, false, pThis->m_sbDragging,
                                               pThis->m_sbDragging ? pThis->m_sbDragThumbTopWin : -1);
            }
        }
        break;
    }
    case WM_NCLBUTTONDOWN: {
        if (pThis && pThis->m_viewMode == 0 && wParam == HTBORDER) {
            DetailsScrollbarGeom g;
            if (ComputeDetailsScrollbarGeom(hwnd, false, g)) {
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                if (PtInRect(&g.rcCorner, pt)) {
                    return 0;
                }
                if (PtInRect(&g.rcTrack, pt) && g.hasThumb) {
                    if (pt.y < g.thumbAreaTop) {
                        SendMessageW(hwnd, WM_VSCROLL, SB_LINEUP, 0);
                    } else if (pt.y >= g.thumbAreaBottom) {
                        SendMessageW(hwnd, WM_VSCROLL, SB_LINEDOWN, 0);
                    } else if (pt.y >= g.thumbTop && pt.y < g.thumbBottom) {
                        pThis->m_sbDragging = true;
                        pThis->m_sbHover = true;
                        pThis->m_sbDragStartY = pt.y;
                        pThis->m_sbDragStartThumbY = g.thumbTop;
                        pThis->m_sbDragThumbTopWin = g.thumbTop - g.rcWin.top;
                        SetCapture(hwnd);
                        PaintDetailsHeaderAndScrollbar(hwnd, true, true, pThis->m_sbDragThumbTopWin);
                    } else if (pt.y < g.thumbTop) {
                        SendMessageW(hwnd, WM_VSCROLL, SB_PAGEUP, 0);
                    } else {
                        SendMessageW(hwnd, WM_VSCROLL, SB_PAGEDOWN, 0);
                    }
                    return 0;
                }
            }
        }
        break;
    }
    case WM_NCHITTEST: {
        if (pThis && pThis->m_viewMode == 0) {
            DetailsScrollbarGeom g;
            if (ComputeDetailsScrollbarGeom(hwnd, false, g)) {
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                if (PtInRect(&g.rcCorner, pt) || PtInRect(&g.rcTrack, pt)) {
                    return HTBORDER;
                }
            }
        }
        break;
    }
    case WM_SIZE: {
        LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (pThis && pThis->m_viewMode == 7) {
            RECT rcClient = { 0 };
            GetClientRect(hwnd, &rcClient);
            int clientW = rcClient.right - rcClient.left;
            int tileW = clientW - GetSystemMetrics(SM_CXVSCROLL) - Theme::Get().Scale(16, hwnd);
            if (tileW < Theme::Get().Scale(300, hwnd)) tileW = Theme::Get().Scale(300, hwnd);
            int tileH = Theme::Get().Scale(52, hwnd);
            LVTILEVIEWINFO tvi = { 0 };
            tvi.cbSize = sizeof(LVTILEVIEWINFO);
            tvi.dwMask = LVTVIM_TILESIZE;
            tvi.dwFlags = LVTVIF_FIXEDSIZE;
            tvi.sizeTile.cx = tileW;
            tvi.sizeTile.cy = tileH;
            SendMessageW(hwnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&tvi);
        }
        return res;
    }
    case WM_PAINT: {
        LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (pThis && pThis->m_isNavLoading && pThis->m_showNavLoadingCard) {
            HDC hdc = GetDC(hwnd);
            if (hdc) {
                RECT rcClient;
                GetClientRect(hwnd, &rcClient);
                HWND hHeader = ListView_GetHeader(hwnd);
                if (hHeader && IsWindowVisible(hHeader)) {
                    RECT rcHdr;
                    GetWindowRect(hHeader, &rcHdr);
                    rcClient.top += (rcHdr.bottom - rcHdr.top);
                }

                SetBkMode(hdc, TRANSPARENT);

                int cardW = Theme::Get().Scale(320, hwnd);
                int cardH = Theme::Get().Scale(80, hwnd);
                int cardX = rcClient.left + (rcClient.right - rcClient.left - cardW) / 2;
                int cardY = rcClient.top + (rcClient.bottom - rcClient.top - cardH) / 2;
                RECT rcCard = { cardX, cardY, cardX + cardW, cardY + cardH };

                // Draw soft rounded card background
                int rad = Theme::Get().Scale(10, hwnd);
                HBRUSH hbrCard = Theme::Get().BrushSurface();
                HPEN hPenBorder = Theme::Get().PenBorder();
                HGDIOBJ oldBrush = SelectObject(hdc, hbrCard);
                HGDIOBJ oldPen = SelectObject(hdc, hPenBorder);
                RoundRect(hdc, rcCard.left, rcCard.top, rcCard.right, rcCard.bottom, rad, rad);
                SelectObject(hdc, oldPen);
                SelectObject(hdc, oldBrush);

                // Draw network sync icon
                RECT rcIcon = rcCard;
                rcIcon.top += Theme::Get().Scale(12, hwnd);
                rcIcon.bottom = rcIcon.top + Theme::Get().Scale(24, hwnd);
                HFONT hIconFont = Theme::Get().GetIconFont(18, hwnd);
                HGDIOBJ oldIconFont = SelectObject(hdc, hIconFont);
                SetTextColor(hdc, Theme::Get().ClrAccent());
                wchar_t iconGlyph[2] = { (wchar_t)0xE898, 0 }; // Fluent Cloud/Network sync glyph
                DrawTextW(hdc, iconGlyph, 1, &rcIcon, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                SelectObject(hdc, oldIconFont);
                DeleteObject(hIconFont);

                // Draw loading prompt text
                RECT rcText = rcCard;
                rcText.top = rcIcon.bottom + Theme::Get().Scale(4, hwnd);
                rcText.bottom = rcCard.bottom - Theme::Get().Scale(8, hwnd);
                HFONT hFont = Theme::Get().GetUIFont(hwnd);
                HGDIOBJ oldFont = SelectObject(hdc, hFont);
                SetTextColor(hdc, Theme::Get().ClrTextPrimary());
                bool isVirt = ShellUtils::IsVirtualShellPath(pThis->m_currentPath);
                std::wstring prompt = isVirt
                    ? I18n::Get().Pick(
                        L"正在读取便携设备，请稍候...",
                        L"正在讀取可攜式裝置，請稍候...",
                        L"Reading portable device, please wait...",
                        L"ポータブル デバイスを読み取っています...")
                    : I18n::Get().Pick(
                        L"正在连接网络共享目录，请稍候...",
                        L"正在連線網路共用目錄，請稍候...",
                        L"Connecting to network share, please wait...",
                        L"ネットワーク共有に接続しています...");
                DrawTextW(hdc, prompt.c_str(), -1, &rcText, DT_CENTER | DT_TOP | DT_SINGLELINE);
                SelectObject(hdc, oldFont);

                ReleaseDC(hwnd, hdc);
            }
        }
        if (pThis && pThis->m_viewMode == 0) {
            PaintDetailsHeaderAndScrollbar(hwnd, pThis->m_sbHover, pThis->m_sbDragging,
                                           pThis->m_sbDragging ? pThis->m_sbDragThumbTopWin : -1);
        }
        return res;
    }

    case WM_NOTIFY: {
        NMHDR* pnm = (NMHDR*)lParam;
        LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (pnm && (pnm->code == HDN_ENDTRACKW || pnm->code == HDN_ENDTRACKA)) {
            if (pThis) {
                pThis->m_columnsAutoScaled = false;
                pThis->SaveColumnWidths();
            }
        } else if (pnm && (pnm->code == HDN_ITEMCHANGEDW || pnm->code == HDN_ITEMCHANGEDA)) {
            if (pThis && !pThis->m_isAutoFittingColumns && !pThis->m_columnsAutoScaled) {
                pThis->SaveColumnWidths();
            }
        }
        return res;
    }

    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;

    case WM_SETFOCUS: {
        int topIdx = ListView_GetTopIndex(hwnd);
        LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
        int newTopIdx = ListView_GetTopIndex(hwnd);
        if (pThis && pThis->m_viewMode == 0 && newTopIdx != topIdx && topIdx > 0) {
            RECT rcItem = { 0 };
            int itemH = 0;
            if (ListView_GetItemRect(hwnd, 0, &rcItem, LVIR_BOUNDS)) {
                itemH = rcItem.bottom - rcItem.top;
            }
            if (itemH <= 0) {
                itemH = Theme::Get().Scale(22, hwnd);
            }
            int dy = (topIdx - newTopIdx) * itemH;
            ListView_Scroll(hwnd, 0, dy);
        }
        return res;
    }

    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        if (pThis && pThis->m_gesture.IsTracking()) {
            pThis->m_gesture.Cancel(hwnd, true);
        }

        if (pThis && (pThis->m_viewMode == 1 || pThis->m_viewMode == 2 || pThis->m_viewMode == 3)) {
            pThis->KillRenameTimer();

            int hit = pThis->HitTestItem(x, y);
            if (hit < 0) {
                bool ctrl = (GetKeyState(VK_CONTROL) < 0);
                bool shift = (GetKeyState(VK_SHIFT) < 0);
                if (!ctrl && !shift) {
                    ListView_SetItemState(hwnd, -1, 0, LVIS_SELECTED);
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
                SetFocus(hwnd);
                return 0;
            }

            SetFocus(hwnd);
            if (Config::Get().showItemCheckBoxes) {
                RECT rcB = { 0 };
                DWORD sp = (DWORD)SendMessageW(hwnd, LVM_GETITEMSPACING, FALSE, 0);
                int spX = LOWORD(sp), spY = HIWORD(sp);
                if (spX > 0 && spY > 0 && ListView_GetItemRect(hwnd, hit, &rcB, LVIR_BOUNDS)) {
                    RECT rcCell = { rcB.left, rcB.top, rcB.left + spX, rcB.top + spY };
                    RECT rcChk = GetIconViewCheckBoxRect(rcCell, hwnd);
                    int hitPad = Theme::Get().Scale(4, hwnd);
                    InflateRect(&rcChk, hitPad, hitPad);
                    POINT pt = { x, y };
                    if (PtInRect(&rcChk, pt)) {
                        bool isSel = (ListView_GetItemState(hwnd, hit, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                        ListView_SetItemState(hwnd, hit, isSel ? 0 : LVIS_SELECTED, LVIS_SELECTED);
                        ListView_SetItemState(hwnd, hit, LVIS_FOCUSED, LVIS_FOCUSED);
                        pThis->InvalidateItemCell(hit);
                        pThis->NotifyStatus();
                        pThis->UpdateHeaderCheckBox();
                        if (pThis->onSelectionChanged && hit < (int)pThis->m_filteredIndices.size()) {
                            int idx = pThis->m_filteredIndices[hit];
                            pThis->onSelectionChanged(pThis->m_allItems[idx].fullPath);
                        }
                        return 0;
                    }
                }
            }
            bool ctrl = (GetKeyState(VK_CONTROL) < 0);
            bool shift = (GetKeyState(VK_SHIFT) < 0);

            if (!ctrl && !shift) {
                bool isAlreadySel = (ListView_GetItemState(hwnd, hit, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                bool isAlreadyFoc = (ListView_GetItemState(hwnd, hit, LVIS_FOCUSED) & LVIS_FOCUSED) != 0;
                int selCount = ListView_GetSelectedCount(hwnd);

                if (isAlreadySel && isAlreadyFoc && selCount == 1) {
                    pThis->m_renameTargetItem = hit;
                    SetTimer(hwnd, 705, GetDoubleClickTime() + 60, nullptr);
                    pThis->m_iconDragPending = true;
                    pThis->m_iconDragItem = hit;
                    pThis->m_iconDragStartPt = { x, y };
                    pThis->m_iconDragDeselectOthersOnUp = false;
                    SetCapture(hwnd);
                    return 0;
                }

                if (isAlreadySel && selCount > 1) {
                    // Keep multi-selection intact so user can drag all selected items;
                    // if they release without dragging, WM_LBUTTONUP collapses selection to 'hit'.
                    ListView_SetItemState(hwnd, hit, LVIS_FOCUSED, LVIS_FOCUSED);
                    pThis->InvalidateItemCell(hit);
                    pThis->m_iconDragPending = true;
                    pThis->m_iconDragItem = hit;
                    pThis->m_iconDragStartPt = { x, y };
                    pThis->m_iconDragDeselectOthersOnUp = true;
                    SetCapture(hwnd);
                    return 0;
                }

                int curSel = -1;
                while ((curSel = ListView_GetNextItem(hwnd, curSel, LVNI_SELECTED)) != -1) {
                    if (curSel != hit) {
                        ListView_SetItemState(hwnd, curSel, 0, LVIS_SELECTED | LVIS_FOCUSED);
                        pThis->InvalidateItemCell(curSel);
                    }
                }
                ListView_SetItemState(hwnd, hit, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                pThis->InvalidateItemCell(hit);

                if (pThis->onSelectionChanged && hit < (int)pThis->m_filteredIndices.size()) {
                    int idx = pThis->m_filteredIndices[hit];
                    pThis->onSelectionChanged(pThis->m_allItems[idx].fullPath);
                }
                pThis->NotifyStatus();

                pThis->m_iconDragPending = true;
                pThis->m_iconDragItem = hit;
                pThis->m_iconDragStartPt = { x, y };
                pThis->m_iconDragDeselectOthersOnUp = false;
                SetCapture(hwnd);
                return 0;
            } else if (ctrl) {
                bool isSel = (ListView_GetItemState(hwnd, hit, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                ListView_SetItemState(hwnd, hit, isSel ? 0 : LVIS_SELECTED, LVIS_SELECTED);
                ListView_SetItemState(hwnd, hit, LVIS_FOCUSED, LVIS_FOCUSED);
                pThis->InvalidateItemCell(hit);
                pThis->NotifyStatus();
                return 0;
            } else if (shift) {
                int curFoc = ListView_GetNextItem(hwnd, -1, LVNI_FOCUSED);
                if (curFoc < 0) curFoc = 0;
                int start = (std::min)(curFoc, hit);
                int end = (std::max)(curFoc, hit);
                ListView_SetItemState(hwnd, -1, 0, LVIS_SELECTED);
                for (int k = start; k <= end; ++k) {
                    ListView_SetItemState(hwnd, k, LVIS_SELECTED, LVIS_SELECTED);
                    pThis->InvalidateItemCell(k);
                }
                ListView_SetItemState(hwnd, hit, LVIS_FOCUSED, LVIS_FOCUSED);
                pThis->NotifyStatus();
                return 0;
            }
        }

        LVHITTESTINFO lvhti = { 0 };
        lvhti.pt = { x, y };
        int hit = ListView_HitTest(hwnd, &lvhti);

        auto isPointInBlankArea = [&](int px, int itemHit) -> bool {
            if (itemHit < 0 || !pThis) return true;
            if (pThis->m_viewMode == 7) { // Content view (内容)
                RECT rcItem = { 0 };
                ListView_GetItemRect(hwnd, itemHit, &rcItem, LVIR_BOUNDS);
                if (itemHit >= 0 && itemHit < (int)pThis->m_filteredIndices.size()) {
                    int idx = pThis->m_filteredIndices[itemHit];
                    if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                        const auto& item = pThis->m_allItems[idx];
                        ContentViewLayout cvl = ComputeContentViewLayout(hwnd, rcItem, pThis->m_contentHasCol2);
                        if (cvl.showChk && px >= rcItem.left && px <= cvl.rcChk.right + Theme::Get().Scale(6, hwnd)) {
                            return false;
                        }
                        int col1Left = cvl.col1Left;
                        int col2Left = cvl.col2Left;
                        int dateLeft = cvl.dateLeft;

                        HDC hdc = GetDC(hwnd);
                        HGDIOBJ oldFont = SelectObject(hdc, pThis->m_hFontText);
                        SIZE szName = { 0 }, szCol2 = { 0 }, szCol3 = { 0 };
                        GetTextExtentPoint32W(hdc, item.name.c_str(), (int)item.name.length(), &szName);
                        std::wstring dateStr = Util::FormatFileTime(item.modifiedTime);
                        std::wstring sizeStr = item.isFolder ? L"" : Util::FormatBytes(item.size);
                        std::wstring dimStr = item.isFolder ? L"" : pThis->GetDimensions(item.fullPath);
                        std::wstring typeStr = item.typeName.empty() ? (item.ext.empty() ? L"文件" : item.ext + L" 文件") : item.typeName;
                        std::wstring col2Text = item.isFolder ? L"" : (L"类型: " + typeStr);
                        GetTextExtentPoint32W(hdc, col2Text.c_str(), (int)col2Text.length(), &szCol2);
                        if (!dimStr.empty()) {
                            SIZE szDim = { 0 };
                            std::wstring dimText = L"分辨率: " + dimStr;
                            GetTextExtentPoint32W(hdc, dimText.c_str(), (int)dimText.length(), &szDim);
                            if (szDim.cx > szCol2.cx) szCol2.cx = szDim.cx;
                        }
                        std::wstring col3Line1 = (item.isFolder || dimStr.empty()) ? (dateStr.empty() ? L"" : (L"修改日期: " + dateStr)) : L"";
                        std::wstring col3Line2 = sizeStr.empty() ? L"" : (L"大小: " + sizeStr);
                        GetTextExtentPoint32W(hdc, col3Line1.c_str(), (int)col3Line1.length(), &szCol3);
                        SIZE szCol3L2 = { 0 };
                        GetTextExtentPoint32W(hdc, col3Line2.c_str(), (int)col3Line2.length(), &szCol3L2);
                        if (szCol3L2.cx > szCol3.cx) szCol3.cx = szCol3L2.cx;
                        SelectObject(hdc, oldFont);
                        ReleaseDC(hwnd, hdc);

                        int col1TextRight = (std::min)(col1Left + (int)szName.cx, cvl.col1Right);
                        int col2TextRight = (std::min)(col2Left + (int)szCol2.cx, cvl.col2Right);
                        int col3TextRight = dateLeft + szCol3.cx;

                        if (px > col3TextRight + Theme::Get().Scale(16, hwnd)) return true;
                        if (item.isFolder) {
                            if (px > col1TextRight + Theme::Get().Scale(16, hwnd) && px < dateLeft) return true;
                        } else {
                            if (px > col1TextRight + Theme::Get().Scale(16, hwnd) && px < col2Left) return true;
                            if (px > col2TextRight + Theme::Get().Scale(16, hwnd) && px < dateLeft) return true;
                        }
                        return false;
                    }
                }
                return true;
            } else if (pThis->m_viewMode == 0) { // Details view (详细信息)
                HWND hHeader = ListView_GetHeader(hwnd);
                if (hHeader) {
                    int totalW = 0;
                    int colCnt = Header_GetItemCount(hHeader);
                    for (int i = 0; i < colCnt; ++i) {
                        RECT rcCol = { 0 };
                        Header_GetItemRect(hHeader, i, &rcCol);
                        if (rcCol.right > totalW) totalW = rcCol.right;
                    }
                    if (px > totalW) {
                        return true;
                    }
                }
            }
            return false;
        };

        bool isBlank = (hit < 0) || isPointInBlankArea(x, hit);
        if (isBlank) {
            bool ctrl = (GetKeyState(VK_CONTROL) < 0);
            bool shift = (GetKeyState(VK_SHIFT) < 0);
            if (!ctrl && !shift) {
                ListView_SetItemState(hwnd, -1, 0, LVIS_SELECTED);
            }
            SetFocus(hwnd);
            return 0;
        }

        if (Config::Get().showItemCheckBoxes && pThis && pThis->m_viewMode == 7 && hit >= 0) {
            RECT rcItem = { 0 };
            if (ListView_GetItemRect(hwnd, hit, &rcItem, LVIR_BOUNDS)) {
                ContentViewLayout cvl = ComputeContentViewLayout(hwnd, rcItem, pThis->m_contentHasCol2);
                if (x >= rcItem.left && x <= cvl.rcChk.right + Theme::Get().Scale(6, hwnd)) {
                    SetFocus(hwnd);
                    bool isSel = (ListView_GetItemState(hwnd, hit, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                    ListView_SetItemState(hwnd, hit, isSel ? 0 : LVIS_SELECTED, LVIS_SELECTED);
                    ListView_SetItemState(hwnd, hit, LVIS_FOCUSED, LVIS_FOCUSED);
                    ListView_RedrawItems(hwnd, hit, hit);
                    pThis->NotifyStatus();
                    pThis->UpdateHeaderCheckBox();
                    if (pThis->onSelectionChanged && hit < (int)pThis->m_filteredIndices.size()) {
                        int idx = pThis->m_filteredIndices[hit];
                        pThis->onSelectionChanged(pThis->m_allItems[idx].fullPath);
                    }
                    return 0;
                }
            }
        }

        if (Config::Get().showItemCheckBoxes && (lvhti.flags & LVHT_ONITEMSTATEICON) && hit >= 0) {
            SetFocus(hwnd);
            bool isSel = (ListView_GetItemState(hwnd, hit, LVIS_SELECTED) & LVIS_SELECTED) != 0;
            ListView_SetItemState(hwnd, hit, isSel ? 0 : (LVIS_SELECTED | LVIS_FOCUSED), LVIS_SELECTED | LVIS_FOCUSED);
            ListView_RedrawItems(hwnd, hit, hit);
            if (pThis) {
                pThis->NotifyStatus();
                pThis->UpdateHeaderCheckBox();
                if (pThis->onSelectionChanged && hit < (int)pThis->m_filteredIndices.size()) {
                    int idx = pThis->m_filteredIndices[hit];
                    pThis->onSelectionChanged(pThis->m_allItems[idx].fullPath);
                }
            }
            return 0;
        }

        bool wasFocused = (GetFocus() == hwnd);
        if (!wasFocused) {
            SetFocus(hwnd);
            pThis->m_preventRenameOnActivate = true;

            bool ctrl = (GetKeyState(VK_CONTROL) < 0);
            bool shift = (GetKeyState(VK_SHIFT) < 0);

            if (hit >= 0) {
                if (!ctrl && !shift) {
                    int curFocus = ListView_GetNextItem(hwnd, -1, LVNI_FOCUSED);
                    if (curFocus >= 0 && curFocus != hit) {
                        ListView_SetItemState(hwnd, curFocus, 0, LVIS_FOCUSED);
                    }
                    ListView_SetItemState(hwnd, -1, 0, LVIS_SELECTED);
                    ListView_SetItemState(hwnd, hit, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                }
                if (pThis->onSelectionChanged && hit < (int)pThis->m_filteredIndices.size()) {
                    int idx = pThis->m_filteredIndices[hit];
                    pThis->onSelectionChanged(pThis->m_allItems[idx].fullPath);
                }
            } else {
                if (!ctrl && !shift) {
                    ListView_SetItemState(hwnd, -1, 0, LVIS_SELECTED);
                }
            }
        }
        break; // Let native SysListView32 handle selection/drag/F2
    }
    case WM_LBUTTONDBLCLK: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        if (pThis) {
            pThis->KillRenameTimer();
            int hit = pThis->HitTestItem(x, y);
            if (hit >= 0) {
                pThis->OnItemDoubleClicked(hit);
                return 0;
            } else {
                pThis->GoUp();
                return 0;
            }
        }
        break;
    }
    case WM_RBUTTONDOWN: {
        if (pThis) pThis->KillRenameTimer();
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);

        // Select item under cursor if not selected
        LVHITTESTINFO lvhti = { 0 };
        lvhti.pt = { x, y };
        int hit = pThis ? pThis->HitTestItem(x, y) : ListView_HitTest(hwnd, &lvhti);

        auto isPointInBlankArea = [&](int px, int itemHit) -> bool {
            if (itemHit < 0 || !pThis) return true;
            if (pThis->m_viewMode == 7) { // Content view (内容)
                RECT rcItem = { 0 };
                ListView_GetItemRect(hwnd, itemHit, &rcItem, LVIR_BOUNDS);
                if (itemHit >= 0 && itemHit < (int)pThis->m_filteredIndices.size()) {
                    int idx = pThis->m_filteredIndices[itemHit];
                    if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                        const auto& item = pThis->m_allItems[idx];
                        ContentViewLayout cvl = ComputeContentViewLayout(hwnd, rcItem, pThis->m_contentHasCol2);
                        if (cvl.showChk && px >= rcItem.left && px <= cvl.rcChk.right + Theme::Get().Scale(6, hwnd)) {
                            return false;
                        }
                        int col1Left = cvl.col1Left;
                        int col2Left = cvl.col2Left;
                        int dateLeft = cvl.dateLeft;

                        HDC hdc = GetDC(hwnd);
                        HGDIOBJ oldFont = SelectObject(hdc, pThis->m_hFontText);
                        SIZE szName = { 0 }, szCol2 = { 0 }, szCol3 = { 0 };
                        GetTextExtentPoint32W(hdc, item.name.c_str(), (int)item.name.length(), &szName);
                        std::wstring dateStr = Util::FormatFileTime(item.modifiedTime);
                        std::wstring sizeStr = item.isFolder ? L"" : Util::FormatBytes(item.size);
                        std::wstring dimStr = item.isFolder ? L"" : pThis->GetDimensions(item.fullPath);
                        std::wstring typeStr = item.typeName.empty() ? (item.ext.empty() ? L"文件" : item.ext + L" 文件") : item.typeName;
                        std::wstring col2Text = item.isFolder ? L"" : (L"类型: " + typeStr);
                        GetTextExtentPoint32W(hdc, col2Text.c_str(), (int)col2Text.length(), &szCol2);
                        if (!dimStr.empty()) {
                            SIZE szDim = { 0 };
                            std::wstring dimText = L"分辨率: " + dimStr;
                            GetTextExtentPoint32W(hdc, dimText.c_str(), (int)dimText.length(), &szDim);
                            if (szDim.cx > szCol2.cx) szCol2.cx = szDim.cx;
                        }
                        std::wstring col3Line1 = (item.isFolder || dimStr.empty()) ? (dateStr.empty() ? L"" : (L"修改日期: " + dateStr)) : L"";
                        std::wstring col3Line2 = sizeStr.empty() ? L"" : (L"大小: " + sizeStr);
                        GetTextExtentPoint32W(hdc, col3Line1.c_str(), (int)col3Line1.length(), &szCol3);
                        SIZE szCol3L2 = { 0 };
                        GetTextExtentPoint32W(hdc, col3Line2.c_str(), (int)col3Line2.length(), &szCol3L2);
                        if (szCol3L2.cx > szCol3.cx) szCol3.cx = szCol3L2.cx;
                        SelectObject(hdc, oldFont);
                        ReleaseDC(hwnd, hdc);

                        int col1TextRight = (std::min)(col1Left + (int)szName.cx, cvl.col1Right);
                        int col2TextRight = (std::min)(col2Left + (int)szCol2.cx, cvl.col2Right);
                        int col3TextRight = dateLeft + szCol3.cx;

                        if (px > col3TextRight + Theme::Get().Scale(16, hwnd)) return true;
                        if (item.isFolder) {
                            if (px > col1TextRight + Theme::Get().Scale(16, hwnd) && px < dateLeft) return true;
                        } else {
                            if (px > col1TextRight + Theme::Get().Scale(16, hwnd) && px < col2Left) return true;
                            if (px > col2TextRight + Theme::Get().Scale(16, hwnd) && px < dateLeft) return true;
                        }
                        return false;
                    }
                }
                return true;
            } else if (pThis->m_viewMode == 0) { // Details view (详细信息)
                HWND hHeader = ListView_GetHeader(hwnd);
                if (hHeader) {
                    int totalW = 0;
                    int colCnt = Header_GetItemCount(hHeader);
                    for (int i = 0; i < colCnt; ++i) {
                        RECT rcCol = { 0 };
                        Header_GetItemRect(hHeader, i, &rcCol);
                        if (rcCol.right > totalW) totalW = rcCol.right;
                    }
                    if (px > totalW) {
                        return true;
                    }
                }
            }
            return false;
        };

        bool isBlank = (hit < 0) || isPointInBlankArea(x, hit);

        if (hit >= 0 && !isBlank) {
            UINT state = ListView_GetItemState(hwnd, hit, LVIS_SELECTED);
            if (!(state & LVIS_SELECTED)) {
                int curFocus = ListView_GetNextItem(hwnd, -1, LVNI_FOCUSED);
                if (curFocus >= 0 && curFocus != hit) {
                    ListView_SetItemState(hwnd, curFocus, 0, LVIS_FOCUSED);
                }
                ListView_SetItemState(hwnd, -1, 0, LVIS_SELECTED);
                ListView_SetItemState(hwnd, hit, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            }
        } else {
            ListView_SetItemState(hwnd, -1, 0, LVIS_SELECTED);
        }

        if (GetFocus() != hwnd) {
            SetFocus(hwnd);
        }

        pThis->m_gesture.OnRButtonDown(hwnd, x, y);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (pThis && pThis->m_sbDragging) {
            pThis->m_sbDragging = false;
            pThis->m_sbDragThumbTopWin = -1;
            if (GetCapture() == hwnd) {
                ReleaseCapture();
            }
            PaintDetailsHeaderAndScrollbar(hwnd, pThis->m_sbHover, false, -1);
            return 0;
        }
        if (pThis && pThis->m_iconDragPending) {
            int clickedItem = pThis->m_iconDragItem;
            bool collapseSelection = pThis->m_iconDragDeselectOthersOnUp;
            pThis->m_iconDragPending = false;
            pThis->m_iconDragDeselectOthersOnUp = false;
            pThis->m_iconDragItem = -1;
            if (GetCapture() == hwnd) {
                ReleaseCapture();
            }
            if (collapseSelection && clickedItem >= 0) {
                int curSel = -1;
                while ((curSel = ListView_GetNextItem(hwnd, curSel, LVNI_SELECTED)) != -1) {
                    if (curSel != clickedItem) {
                        ListView_SetItemState(hwnd, curSel, 0, LVIS_SELECTED | LVIS_FOCUSED);
                        pThis->InvalidateItemCell(curSel);
                    }
                }
                ListView_SetItemState(hwnd, clickedItem, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                pThis->InvalidateItemCell(clickedItem);
                if (pThis->onSelectionChanged && clickedItem < (int)pThis->m_filteredIndices.size()) {
                    int idx = pThis->m_filteredIndices[clickedItem];
                    pThis->onSelectionChanged(pThis->m_allItems[idx].fullPath);
                }
                pThis->NotifyStatus();
            }
            return 0;
        }
        break;
    }
    case WM_CANCELMODE: {
        if (pThis && pThis->m_gesture.IsTracking()) {
            pThis->m_gesture.Cancel(hwnd, true);
        }
        break;
    }
    case WM_CAPTURECHANGED: {
        if (pThis && pThis->m_sbDragging) {
            pThis->m_sbDragging = false;
            pThis->m_sbDragThumbTopWin = -1;
            PaintDetailsHeaderAndScrollbar(hwnd, pThis->m_sbHover, false, -1);
        }
        if (pThis && pThis->m_gesture.IsTracking()) {
            pThis->m_gesture.Cancel(hwnd, false);
        }
        if (pThis && pThis->m_iconDragPending) {
            pThis->m_iconDragPending = false;
            pThis->m_iconDragDeselectOthersOnUp = false;
            pThis->m_iconDragItem = -1;
        }
        break;
    }
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);

        if (pThis && pThis->m_sbDragging) {
            DetailsScrollbarGeom g;
            if (ComputeDetailsScrollbarGeom(hwnd, false, g) && g.hasThumb) {
                int availH = g.thumbAreaBottom - g.thumbAreaTop;
                int thumbH = g.thumbBottom - g.thumbTop;
                int travel = availH - thumbH;
                if (travel > 0 && g.maxScroll > 0) {
                    POINT ptScreen = { x, y };
                    ClientToScreen(hwnd, &ptScreen);
                    int dy = ptScreen.y - pThis->m_sbDragStartY;
                    int newThumbTopScreen = std::clamp(pThis->m_sbDragStartThumbY + dy, g.thumbAreaTop, g.thumbAreaBottom - thumbH);
                    pThis->m_sbDragThumbTopWin = newThumbTopScreen - g.rcWin.top;

                    // Round to nearest row for responsive scroll tracking without truncation bias
                    int relY = newThumbTopScreen - g.thumbAreaTop;
                    int targetPos = g.nMin + (int)(((int64_t)relY * g.maxScroll + travel / 2) / travel);
                    targetPos = std::clamp(targetPos, g.nMin, g.nMin + g.maxScroll);

                    int deltaRows = targetPos - g.nPos;
                    if (deltaRows != 0) {
                        if (targetPos == g.nMin) {
                            ListView_EnsureVisible(hwnd, 0, FALSE);
                        } else if (targetPos == g.nMin + g.maxScroll) {
                            int totalCount = (int)pThis->m_filteredIndices.size();
                            if (totalCount > 0) {
                                ListView_EnsureVisible(hwnd, totalCount - 1, FALSE);
                            }
                        } else {
                            RECT rcItem = { 0 };
                            int rowH = (ListView_GetItemRect(hwnd, 0, &rcItem, LVIR_BOUNDS) && rcItem.bottom > rcItem.top)
                                ? (rcItem.bottom - rcItem.top)
                                : pThis->GetDesiredRowHeight();
                            if (rowH > 0) {
                                ListView_Scroll(hwnd, 0, deltaRows * rowH);
                            }
                        }
                        pThis->ScheduleViewportRefresh();
                    }
                }
                PaintDetailsHeaderAndScrollbar(hwnd, true, true, pThis->m_sbDragThumbTopWin);
            }
            return 0;
        }

        if (pThis && pThis->m_iconDragPending && (wParam & MK_LBUTTON)) {
            int dx = abs(x - pThis->m_iconDragStartPt.x);
            int dy = abs(y - pThis->m_iconDragStartPt.y);
            int dragCx = (std::max)(4, GetSystemMetrics(SM_CXDRAG));
            int dragCy = (std::max)(4, GetSystemMetrics(SM_CYDRAG));
            if (dx >= dragCx || dy >= dragCy) {
                int dragItem = pThis->m_iconDragItem;
                pThis->m_iconDragPending = false;
                pThis->m_iconDragDeselectOthersOnUp = false;
                pThis->m_iconDragItem = -1;
                pThis->KillRenameTimer();
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                if (dragItem >= 0) {
                    pThis->StartDragDrop(dragItem);
                }
                return 0;
            }
        }

        if (pThis && pThis->m_renameTargetItem >= 0 && (wParam & MK_LBUTTON)) {
            pThis->KillRenameTimer();
        }

        bool rDown = (wParam & MK_RBUTTON) != 0;
        if (pThis && pThis->m_gesture.OnMouseMove(hwnd, x, y, rDown)) {
            return 0;
        }

        TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);

        if (pThis && (pThis->m_viewMode == 1 || pThis->m_viewMode == 2 || pThis->m_viewMode == 3)) {
            LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
            int hit = pThis->HitTestItem(x, y);
            if (hit != pThis->m_hoverItem) {
                int oldHover = pThis->m_hoverItem;
                pThis->m_hoverItem = hit;
                if (oldHover >= 0) pThis->InvalidateItemCell(oldHover);
                if (hit >= 0) pThis->InvalidateItemCell(hit);
            }
            return res;
        }
        break;
    }
    case WM_MOUSELEAVE: {
        if (pThis && (pThis->m_viewMode == 1 || pThis->m_viewMode == 2 || pThis->m_viewMode == 3)) {
            if (pThis->m_hoverItem >= 0) {
                int oldHover = pThis->m_hoverItem;
                pThis->m_hoverItem = -1;
                pThis->InvalidateItemCell(oldHover);
            }
        }
        break;
    }
    case WM_MBUTTONUP: {
        if (pThis) pThis->KillRenameTimer();
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        int hitIndex = pThis ? pThis->HitTestItem(x, y) : -1;
        if (hitIndex >= 0) {
            if (hitIndex < (int)pThis->m_filteredIndices.size()) {
                int idx = pThis->m_filteredIndices[hitIndex];
                const auto& item = pThis->m_allItems[idx];
                if (item.isFolder) {
                    bool ctrl = (GetKeyState(VK_CONTROL) < 0);
                    bool shift = (GetKeyState(VK_SHIFT) < 0);
                    if (shift || ctrl) {
                        if (pThis->onCustomCommand) pThis->onCustomCommand(CMD_NEOMDIE_OPEN_NEW_TAB, item.fullPath);
                    } else {
                        if (pThis->onCustomCommand) pThis->onCustomCommand(CMD_NEOMDIE_OPEN_BG_TAB, item.fullPath);
                    }
                    return 0;
                }
            }
        }
        break;
    }
    case WM_RBUTTONUP: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        GestureAction action = GestureAction::None;
        if (pThis->m_gesture.OnRButtonUp(hwnd, x, y, action)) {
            if (action != GestureAction::None) {
                if (pThis->onGestureAction) {
                    pThis->onGestureAction(action);
                } else {
                    switch (action) {
                    case GestureAction::NavBack:      pThis->GoBack(); break;
                    case GestureAction::NavForward:   pThis->GoForward(); break;
                    case GestureAction::NavUp:        pThis->GoUp(); break;
                    case GestureAction::Refresh:      pThis->Refresh(); break;
                    case GestureAction::ScrollTop:    pThis->ScrollToTop(); break;
                    case GestureAction::ScrollBottom: pThis->ScrollToBottom(); break;
                    case GestureAction::PageUp:       pThis->ScrollPageUp(); break;
                    case GestureAction::PageDown:     pThis->ScrollPageDown(); break;
                    default: break;
                    }
                }
            }
            return 0; // Handled gesture movement, suppress context menu
        }

        POINT ptScreen = { x, y };
        ClientToScreen(hwnd, &ptScreen);
        pThis->OnItemRightClicked(ptScreen);
        return 0;
    }
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN: {
        // Ignore bare Ctrl/Shift keydown (and key auto-repeat) so SysListView32 does not
        // repeatedly dismiss the InfoTip tooltip while holding Ctrl/Shift to multi-select.
        if (msg == WM_KEYDOWN && (wParam == VK_CONTROL || wParam == VK_SHIFT)) {
            return 0;
        }
        bool ctrl = (GetKeyState(VK_CONTROL) < 0);
        bool shift = (GetKeyState(VK_SHIFT) < 0);
        bool alt = (GetKeyState(VK_MENU) < 0);

        if (wParam == VK_RETURN && alt) { // Alt + Enter
            auto sel = pThis->GetSelectedPaths();
            if (!sel.empty()) {
                ShellUtils::ShowItemProperties(hwnd, sel[0]);
            } else {
                ShellUtils::ShowItemProperties(hwnd, pThis->GetCurrentPath());
            }
            return 0;
        }

        if (wParam == VK_SPACE && Config::Get().showItemCheckBoxes && !ctrl && !shift && !alt) {
            int focus = ListView_GetNextItem(hwnd, -1, LVNI_FOCUSED);
            if (focus >= 0) {
                bool isSel = (ListView_GetItemState(hwnd, focus, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                ListView_SetItemState(hwnd, focus, isSel ? 0 : LVIS_SELECTED, LVIS_SELECTED);
                ListView_RedrawItems(hwnd, focus, focus);
                if (pThis) {
                    pThis->NotifyStatus();
                    pThis->UpdateHeaderCheckBox();
                }
                return 0;
            }
        }

        if (wParam == VK_F5) {
            HWND hTop = GetAncestor(hwnd, GA_ROOT);
            SendMessageW(hTop, WM_COMMAND, ID_VIEW_REFRESH, 0);
            return 0;
        }

        if (wParam == VK_F11) {
            HWND hTop = GetAncestor(hwnd, GA_ROOT);
            SendMessageW(hTop, WM_COMMAND, ID_WINDOW_MAXIMIZE, 0);
            return 0;
        }

        if (wParam == VK_F7 && !ctrl && !shift && !alt) {
            HWND hTop = GetAncestor(hwnd, GA_ROOT);
            SendMessageW(hTop, msg, wParam, lParam);
            return 0;
        }

        if ((wParam == 'E' || wParam == 'e') && ctrl && alt && !shift) {
            HWND hTop = GetAncestor(hwnd, GA_ROOT);
            SendMessageW(hTop, msg, wParam, lParam);
            return 0;
        }

        if (ctrl && (wParam == 'A' || wParam == 'a')) {
            pThis->SelectAll();
            return 0;
        } else if (ctrl && (wParam == 'I' || wParam == 'i')) {
            pThis->InvertSelection();
            return 0;
        } else if (ctrl && (wParam == 'Z' || wParam == 'z')) {
            HWND hTop = GetAncestor(hwnd, GA_ROOT);
            SendMessageW(hTop, WM_COMMAND, ID_EDIT_UNDO, 0);
            return 0;
        }

        if (ctrl && wParam == 'C') {
            pThis->CopySelected(false);
            return 0;
        } else if (ctrl && wParam == 'X') {
            pThis->CopySelected(true);
            return 0;
        } else if (ctrl && wParam == 'V') {
            pThis->PasteToCurrent();
            return 0;
        } else if (wParam == VK_ESCAPE) {
            if (ShellUtils::HasCutFiles()) {
                if (OpenClipboard(hwnd)) {
                    EmptyClipboard();
                    CloseClipboard();
                }
                return 0;
            }
        } else if (wParam == VK_DELETE) {
            pThis->DeleteSelected(shift);
            return 0;
        } else if (wParam == VK_F2) {
            pThis->StartRename();
            return 0;
        } else if (wParam == VK_RETURN) {
            int selected = ListView_GetNextItem(hwnd, -1, LVNI_SELECTED);
            if (selected != -1) {
                pThis->OnItemDoubleClicked(selected);
            }
            return 0;
        } else if (wParam == VK_BACK) {
            pThis->GoUp();
            return 0;
        }
        if (pThis && (wParam == VK_UP || wParam == VK_DOWN || wParam == VK_LEFT || wParam == VK_RIGHT ||
            wParam == VK_HOME || wParam == VK_END || wParam == VK_PRIOR || wParam == VK_NEXT)) {
            pThis->ScheduleViewportRefresh();
            if (pThis->m_viewMode == 1 || pThis->m_viewMode == 2 || pThis->m_viewMode == 3) {
                int oldFocus = ListView_GetNextItem(hwnd, -1, LVNI_FOCUSED);
                LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
                int newFocus = ListView_GetNextItem(hwnd, -1, LVNI_FOCUSED);
                if (oldFocus >= 0 && oldFocus != newFocus) pThis->InvalidateItemCell(oldFocus);
                if (newFocus >= 0) pThis->InvalidateItemCell(newFocus);
                return res;
            }
        }
        break;
    }
    case WM_IME_COMPOSITION: {
        if (pThis && ListView_GetEditControl(hwnd) == nullptr && (lParam & GCS_RESULTSTR)) {
            HIMC himc = ImmGetContext(hwnd);
            if (himc) {
                LONG bytes = ImmGetCompositionStringW(himc, GCS_RESULTSTR, nullptr, 0);
                if (bytes > 0) {
                    std::wstring result(bytes / sizeof(wchar_t), L'\0');
                    ImmGetCompositionStringW(himc, GCS_RESULTSTR, &result[0], bytes);
                    while (!result.empty() && result.back() == L'\0') result.pop_back();
                    if (!result.empty()) {
                        pThis->HandleTypeSearchString(result);
                    }
                }
                ImmReleaseContext(hwnd, himc);
                return 0;
            }
        }
        break;
    }
    case WM_CHAR: {
        if (pThis && ListView_GetEditControl(hwnd) == nullptr) {
            bool ctrl = (GetKeyState(VK_CONTROL) < 0);
            bool alt = (GetKeyState(VK_MENU) < 0);
            wchar_t ch = (wchar_t)wParam;
            if (!ctrl && !alt && ch >= 0x20 && ch != 0x7F) {
                if (ch == L' ' && pThis->m_typeSearchBuf.empty()) {
                    break;
                }
                pThis->HandleTypeSearchString(std::wstring(1, ch));
                return 0;
            }
        }
        break;
    }
    case WM_VSCROLL:
    case WM_HSCROLL:
    case WM_MOUSEWHEEL: {
        if (pThis) {
            pThis->ScheduleViewportRefresh();
        }
        LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (pThis && pThis->m_viewMode == 0 && msg != WM_HSCROLL) {
            PaintDetailsHeaderAndScrollbar(hwnd, pThis->m_sbHover, pThis->m_sbDragging,
                                           pThis->m_sbDragging ? pThis->m_sbDragThumbTopWin : -1);
        }
        return res;
    }
    case WM_TIMER: {
        if (wParam == 708) {
            KillTimer(hwnd, 708);
            if (pThis) {
                pThis->StartThumbnailLoader();
                pThis->StartCustomIconLoader();
            }
            return 0;
        }
        if (wParam == 706) {
            KillTimer(hwnd, 706);
            if (pThis && pThis->m_isNavLoading) {
                pThis->m_showNavLoadingCard = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == 705) {
            KillTimer(hwnd, 705);
            if (pThis && pThis->m_renameTargetItem >= 0) {
                int itemToRename = pThis->m_renameTargetItem;
                pThis->m_renameTargetItem = -1;
                ListView_EditLabel(pThis->m_hwnd, itemToRename);
            }
            return 0;
        }
        if (wParam == 709) {
            KillTimer(hwnd, 709);
            if (pThis) {
                pThis->m_statusFlushPending = false;
                InvalidateRect(pThis->m_hwnd, nullptr, FALSE);
                pThis->NotifyStatus();
            }
            return 0;
        }
        if (wParam == 707) {
            KillTimer(hwnd, 707);
            if (pThis) {
                pThis->m_searchFlushPending = false;
                ListView_SetItemCountEx(pThis->m_hwnd, (int)pThis->m_filteredIndices.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
                InvalidateRect(pThis->m_hwnd, nullptr, FALSE);
                pThis->NotifyStatus();
            }
            return 0;
        }
        if (wParam == 701 || wParam == 702 || wParam == 703) {
            KillTimer(hwnd, wParam);
            if (pThis && ListView_GetEditControl(hwnd) != nullptr) {
                pThis->m_pendingRefreshAfterRename = true;
                return 0;
            }
            if (wParam == 703 && pThis) {
                pThis->m_lastDirChangeRefreshTick = GetTickCount64();
            }
            pThis->Refresh();
            return 0;
        }
        break;
    }
    case FileListView::WM_NOTIFY_DIR_CHANGED: {
        // Debounce + rate-limit directory change notifications (min 1000ms cooldown)
        // so sustained downloads, extracts, or copies do not thrash the UI thread.
        DWORD delay = 350;
        if (pThis && pThis->m_lastDirChangeRefreshTick != 0) {
            ULONGLONG elapsed = GetTickCount64() - pThis->m_lastDirChangeRefreshTick;
            if (elapsed < 1000) {
                delay = (std::max)(delay, (DWORD)(1000 - elapsed));
            }
        }
        KillTimer(hwnd, 703);
        SetTimer(hwnd, 703, delay, nullptr);
        return 0;
    }
    case FileListView::WM_NOTIFY_FOLDER_SIZE:
        pThis->OnFolderSizeReady((FolderSizeResult*)lParam);
        return 0;
    case FileListView::WM_SEARCH_BATCH: {
        auto* pBatch = (std::vector<NeoShellItem>*)lParam;
        int searchGen = (int)wParam;
        if (pBatch) {
            if (pThis && searchGen == pThis->m_searchGeneration) {
                size_t startIdx = pThis->m_allItems.size();
                pThis->m_allItems.reserve(startIdx + pBatch->size());
                pThis->m_filteredIndices.reserve(pThis->m_filteredIndices.size() + pBatch->size());
                for (auto& item : *pBatch) {
                    if (!item.isFolder || item.isDrive) pThis->m_contentHasCol2 = true;
                    pThis->m_allItems.push_back(std::move(item));
                    pThis->m_filteredIndices.push_back((int)startIdx++);
                }
                pThis->m_pathIndexDirty = true;
                if (!pThis->m_searchFlushPending) {
                    pThis->m_searchFlushPending = true;
                    SetTimer(hwnd, 707, 80, nullptr);
                }
            }
            delete pBatch;
        }
        return 0;
    }
    case FileListView::WM_SEARCH_COMPLETE: {
        int searchGen = (int)wParam;
        int totalFound = (int)lParam;
        if (pThis && searchGen == pThis->m_searchGeneration) {
            KillTimer(hwnd, 707);
            pThis->m_searchFlushPending = false;
            std::vector<std::wstring> savedSelected;
            std::wstring savedFocused;
            pThis->CaptureSelectionPaths(savedSelected, savedFocused);
            pThis->SortItems();
            pThis->ApplyFilter();
            pThis->RestoreSelectionPaths(savedSelected, savedFocused);
            pThis->NotifyStatus();
            if (totalFound >= 2000 && pThis->onStatusText) {
                pThis->onStatusText(I18n::Get().Pick(
                    L"已达到 2000 条搜索结果上限，请缩小关键词范围",
                    L"已達到 2000 筆搜尋結果上限，請縮小關鍵字範圍",
                    L"Showing first 2000 search results. Narrow your query for more.",
                    L"検索結果が上限の 2000 件に達しました。条件を絞ってください。"));
            }
        }
        return 0;
    }
    case FileListView::WM_ASYNC_NAV_COMPLETE: {
        auto* pResult = (FileListView::AsyncNavResult*)lParam;
        if (pResult) {
            pThis->ReapLocalRefreshJobs(false);
            if (pResult->generation == pThis->m_navGeneration && pResult->path == pThis->m_currentPath) {
                KillTimer(pThis->m_hwnd, 706);
                bool wasShowingCard = pThis->m_showNavLoadingCard;
                pThis->m_isNavLoading = false;
                pThis->m_showNavLoadingCard = false;
                if (wasShowingCard) {
                    InvalidateRect(pThis->m_hwnd, nullptr, TRUE);
                }
                if (pResult->success) {
                    bool doRename = false;
                    {
                        struct RedrawGuard {
                            HWND h = nullptr;
                            bool active = false;
                            ~RedrawGuard() {
                                if (active && h) {
                                    SendMessageW(h, WM_SETREDRAW, TRUE, 0);
                                }
                            }
                        };
                        RedrawGuard guard{ pThis->m_hwnd, pResult->isRefresh && !pResult->isSlowPath };
                        if (guard.active) {
                            SendMessageW(pThis->m_hwnd, WM_SETREDRAW, FALSE, 0);
                        }

                        pThis->m_allItems = std::move(pResult->items);
                        pThis->SortItems();
                        pThis->UpdateHeaderSortArrow();
                        ListView_SetItemCountEx(pThis->m_hwnd, 0, 0);
                        ListView_SetItemState(pThis->m_hwnd, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
                        pThis->ApplyFilter();
                        if (pThis->m_hasPendingRestore) {
                            pThis->RestoreViewState(pThis->m_pendingRestoreState);
                            pThis->m_hasPendingRestore = false;
                        } else if (pResult->isRefresh && !pResult->isSlowPath) {
                            pThis->RestoreViewState(pResult->savedState);
                        }
                        if (!pThis->m_pendingSelectPath.empty()) {
                            std::wstring target = pThis->m_pendingSelectPath;
                            pThis->m_pendingSelectPath.clear();
                            doRename = pThis->m_pendingRenameAfterSelect;
                            pThis->m_pendingRenameAfterSelect = false;
                            pThis->SelectItemByPath(target);
                        } else if (pResult->isRefresh && !pResult->isSlowPath &&
                                   (!pResult->savedSelectedPaths.empty() || !pResult->savedFocusedPath.empty())) {
                            for (int row = 0; row < (int)pThis->m_filteredIndices.size(); ++row) {
                                int idx = pThis->m_filteredIndices[row];
                                if (idx < 0 || idx >= (int)pThis->m_allItems.size()) continue;
                                const std::wstring& fp = pThis->m_allItems[idx].fullPath;
                                UINT state = 0;
                                for (const auto& sp : pResult->savedSelectedPaths) {
                                    if (_wcsicmp(fp.c_str(), sp.c_str()) == 0) {
                                        state |= LVIS_SELECTED;
                                        break;
                                    }
                                }
                                if (!pResult->savedFocusedPath.empty() && _wcsicmp(fp.c_str(), pResult->savedFocusedPath.c_str()) == 0) {
                                    state |= LVIS_FOCUSED;
                                }
                                if (state != 0) {
                                    ListView_SetItemState(pThis->m_hwnd, row, state, LVIS_SELECTED | LVIS_FOCUSED);
                                }
                            }
                        }
                    }
                    if (pResult->isRefresh && !pResult->isSlowPath) {
                        InvalidateRect(pThis->m_hwnd, nullptr, FALSE);
                    }
                    if (doRename) pThis->StartRename();
                    pThis->NotifyStatus();
                    if (!(pResult->isRefresh && !pResult->isSlowPath)) {
                        pThis->m_watcher.Watch(pThis->m_currentPath, pThis->m_hwnd, WM_NOTIFY_DIR_CHANGED);
                    }
                    if (pThis->m_calcFolderSize && pThis->m_currentPath != L"此电脑" && pThis->m_currentPath != L"This PC" && pThis->m_currentPath != L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") {
                        bool anyCached = false;
                        for (auto& item : pThis->m_allItems) {
                            if (item.isFolder && !item.isDrive) {
                                uint64_t cachedSz = 0;
                                if (FolderSizeCalculator::TryGetCachedSize(item.fullPath, item.modifiedTime, cachedSz)) {
                                    item.size = cachedSz;
                                    item.isSizeCalculated = true;
                                    item.cachedSizeValid = false;
                                    anyCached = true;
                                } else {
                                    pThis->m_calcSize.RequestFolderSize(item.fullPath, pThis->m_hwnd, WM_NOTIFY_FOLDER_SIZE, item.modifiedTime);
                                }
                            }
                        }
                        if (anyCached) pThis->NotifyStatus();
                    }
                    pThis->StartCustomIconLoader();
                    pThis->StartThumbnailLoader();
                } else {
                    if (pResult->isRefresh && !pResult->isSlowPath) {
                        if (pThis->m_currentPath != L"This PC" && pThis->m_currentPath != L"此电脑" && pThis->m_currentPath != L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") {
                            std::wstring parent = ShellUtils::GetParentPath(pThis->m_currentPath);
                            if (parent.empty() || !ShellUtils::IsValidDirectory(parent)) {
                                pThis->NavigateTo(L"This PC", true);
                            } else {
                                pThis->NavigateTo(parent, true);
                            }
                        }
                    } else {
                        pThis->m_allItems.clear();
                        pThis->ApplyFilter();
                        if (pThis->onStatusText) {
                            bool isVirt = ShellUtils::IsVirtualShellPath(pThis->m_currentPath);
                            pThis->onStatusText(isVirt
                                ? I18n::Get().Pick(L"无法访问便携设备（可能已断开连接）", L"無法存取可攜式裝置（可能已中斷連線）", L"Cannot access portable device (may be disconnected)", L"ポータブル デバイスにアクセスできません（切断された可能性があります）")
                                : I18n::Get().Pick(L"无法访问路径（设备或网络可能已断开）", L"無法存取路徑（裝置或網路可能已中斷）", L"Cannot access path (device or network may be disconnected)", L"パスにアクセスできません（デバイスまたはネットワークが切断された可能性があります）"));
                        }
                    }
                }
            }
            delete pResult;
        }
        return 0;
    }
    case FileListView::WM_REFRESH_ICONS: {
        int gen = (int)wParam;
        if (pThis && pThis->m_iconNavGeneration && gen == pThis->m_iconNavGeneration->load()) {
            InvalidateRect(pThis->m_hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case FileListView::WM_NOTIFY_THUMBNAIL_BATCH: {
        int gen = (int)wParam;
        if (pThis && pThis->m_thumbNavGeneration && gen == pThis->m_thumbNavGeneration->load()) {
            InvalidateRect(pThis->m_hwnd, nullptr, FALSE);
        }
        return 0;
    }
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK FileListView::ParentSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    FileListView* pThis = (FileListView*)dwRefData;

    switch (msg) {
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* pmis = (MEASUREITEMSTRUCT*)lParam;
        if (pmis && pmis->CtlType == ODT_LISTVIEW && pmis->CtlID == (UINT)pThis->m_controlId) {
            pmis->itemHeight = pThis->GetDesiredRowHeight();
            return TRUE;
        }
        break;
    }
    case WM_NOTIFY: {
        NMHDR* pnm = (NMHDR*)lParam;
        if (pnm->hwndFrom == pThis->m_hwnd) {
            switch (pnm->code) {
            case LVN_BEGINDRAG: {
                pThis->m_preventRenameOnActivate = false;
                NMLISTVIEW* pnmv = (NMLISTVIEW*)lParam;
                pThis->StartDragDrop(pnmv->iItem);
                return 0;
            }
            case LVN_GETDISPINFOW: {
                NMLVDISPINFOW* pDisp = (NMLVDISPINFOW*)lParam;
                int row = pDisp->item.iItem;
                if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                    int idx = pThis->m_filteredIndices[row];
                    const auto& item = pThis->m_allItems[idx];

                    if (pDisp->item.mask & LVIF_TEXT) {
                        static wchar_t s_buf[8][MAX_PATH * 2];
                        static size_t s_bufIdx = 0;
                        wchar_t* buf = s_buf[(s_bufIdx++) & 7];
                        buf[0] = L'\0';

                        if (pThis->m_viewMode == 7) { // Content view (内容)
                            if (pDisp->item.iSubItem == 0) {
                                StringCchCopyW(buf, MAX_PATH * 2, item.name.c_str());
                            } else {
                                buf[0] = L'\0';
                            }
                        } else if (pThis->m_viewMode == 6) { // Tiles view (平铺)
                            if (pDisp->item.iSubItem == 0) {
                                StringCchCopyW(buf, MAX_PATH * 2, item.name.c_str());
                            } else if (pDisp->item.iSubItem == 1) {
                                // Line 2: Type
                                StringCchCopyW(buf, MAX_PATH * 2, item.typeName.c_str());
                            } else if (pDisp->item.iSubItem == 2) {
                                // Line 3: Size
                                if (item.isDrive) {
                                    uint64_t freeBytes = 0, totalBytes = 0;
                                    if (ShellUtils::GetDriveSpace(item.fullPath, freeBytes, totalBytes) && totalBytes > 0) {
                                        StringCchPrintfW(buf, MAX_PATH * 2, L"%s 可用 / 共 %s",
                                                         Util::FormatBytes(freeBytes).c_str(),
                                                         Util::FormatBytes(totalBytes).c_str());
                                    }
                                } else if (item.isFolder && !item.isSizeCalculated) {
                                    buf[0] = L'\0';
                                } else {
                                    if (!item.cachedSizeValid) {
                                        item.cachedSizeText = Util::FormatBytes(item.size);
                                        item.cachedSizeValid = true;
                                    }
                                    StringCchCopyW(buf, MAX_PATH * 2, item.cachedSizeText.c_str());
                                }
                            } else {
                                StringCchCopyW(buf, MAX_PATH * 2, item.name.c_str());
                            }
                        } else {
                            int colIdx = pDisp->item.iSubItem;
                            if (colIdx >= 0 && colIdx < (int)pThis->m_activeColumns.size()) {
                                ColumnId colId = pThis->m_activeColumns[colIdx];
                                switch (colId) {
                                case ColumnId::Name:
                                    StringCchCopyW(buf, MAX_PATH * 2, item.name.c_str());
                                    break;
                                case ColumnId::DateModified:
                                    if (!item.cachedDateModValid) {
                                        item.cachedDateModText = Util::FormatFileTime(item.modifiedTime);
                                        item.cachedDateModValid = true;
                                    }
                                    StringCchCopyW(buf, MAX_PATH * 2, item.cachedDateModText.c_str());
                                    break;
                                case ColumnId::Type:
                                    StringCchCopyW(buf, MAX_PATH * 2, item.typeName.c_str());
                                    break;
                                case ColumnId::Size:
                                    if (item.isDrive) {
                                        uint64_t freeBytes = 0, totalBytes = 0;
                                        if (ShellUtils::GetDriveSpace(item.fullPath, freeBytes, totalBytes) && totalBytes > 0) {
                                            StringCchPrintfW(buf, MAX_PATH * 2, L"%s 可用 / 共 %s",
                                                             Util::FormatBytes(freeBytes).c_str(),
                                                             Util::FormatBytes(totalBytes).c_str());
                                        }
                                    } else if (item.isFolder && !item.isSizeCalculated) {
                                        buf[0] = L'\0';
                                    } else {
                                        if (!item.cachedSizeValid) {
                                            item.cachedSizeText = Util::FormatBytes(item.size);
                                            item.cachedSizeValid = true;
                                        }
                                        StringCchCopyW(buf, MAX_PATH * 2, item.cachedSizeText.c_str());
                                    }
                                    break;
                                case ColumnId::DateCreated:
                                    if (!item.cachedDateCreValid) {
                                        item.cachedDateCreText = Util::FormatFileTime(item.createdTime);
                                        item.cachedDateCreValid = true;
                                    }
                                    StringCchCopyW(buf, MAX_PATH * 2, item.cachedDateCreText.c_str());
                                    break;
                                case ColumnId::Attributes:
                                    if (!item.cachedAttrValid) {
                                        item.cachedAttrText = Util::FormatAttributes(item.attributes);
                                        item.cachedAttrValid = true;
                                    }
                                    StringCchCopyW(buf, MAX_PATH * 2, item.cachedAttrText.c_str());
                                    break;
                                case ColumnId::Authors:
                                    StringCchCopyW(buf, MAX_PATH * 2, item.authors.c_str());
                                    break;
                                case ColumnId::Title:
                                    StringCchCopyW(buf, MAX_PATH * 2, item.title.c_str());
                                    break;
                                case ColumnId::Tags:
                                    StringCchCopyW(buf, MAX_PATH * 2, item.tags.c_str());
                                    break;
                                case ColumnId::Path:
                                    StringCchCopyW(buf, MAX_PATH * 2, item.fullPath.c_str());
                                    break;
                                }
                            }
                        }
                        pDisp->item.pszText = buf;
                    }

                    if (pDisp->item.mask & LVIF_IMAGE) {
                        int icon = -1;
                        if (pDisp->item.iSubItem == 0) {
                            icon = ShellUtils::GetCustomPathIcon(item.fullPath);
                            if (icon < 0) {
                                icon = item.iconIndex;
                            }
                        }
                        pDisp->item.iImage = icon;
                    }
                    if (pDisp->item.mask & LVIF_COLUMNS) {
                        if (pDisp->item.puColumns) {
                            if (pThis->m_viewMode == 7) {
                                pDisp->item.cColumns = 0;
                            } else if (pThis->m_viewMode == 6) {
                                if (pDisp->item.cColumns >= 2) {
                                    pDisp->item.puColumns[0] = 1;
                                    pDisp->item.puColumns[1] = 2;
                                    pDisp->item.cColumns = 2;
                                } else if (pDisp->item.cColumns >= 1) {
                                    pDisp->item.puColumns[0] = 1;
                                    pDisp->item.cColumns = 1;
                                }
                            } else if (pThis->m_viewMode == 4) {
                                pDisp->item.cColumns = 0;
                            }
                        }
                    }
                    if (pDisp->item.mask & LVIF_INDENT) {
                        pDisp->item.iIndent = (pThis->m_viewMode == 0 && pDisp->item.iSubItem == 0 && !Config::Get().showItemCheckBoxes) ? 1 : 0;
                    }
                    if (Config::Get().showItemCheckBoxes && (pDisp->item.mask & LVIF_STATE)) {
                        pDisp->item.stateMask |= LVIS_STATEIMAGEMASK;
                        bool isSel = (ListView_GetItemState(pThis->m_hwnd, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                        pDisp->item.state = INDEXTOSTATEIMAGEMASK(isSel ? 2 : 1);
                    }
                }
                return 0;
            }

            case LVN_ODFINDITEMW: {
                NMLVFINDITEMW* pFind = (NMLVFINDITEMW*)lParam;
                if (!pFind || !pFind->lvfi.psz || pFind->lvfi.psz[0] == L'\0') {
                    return -1;
                }
                int count = (int)pThis->m_filteredIndices.size();
                if (count <= 0) return -1;

                bool isPartial = (pFind->lvfi.flags & LVFI_PARTIAL) != 0;
                bool isWrap = (pFind->lvfi.flags & LVFI_WRAP) != 0;
                const wchar_t* query = pFind->lvfi.psz;
                size_t qLen = wcslen(query);

                int start = pFind->iStart;
                if (start < 0) start = 0;
                if (start >= count) {
                    if (!isWrap) return -1;
                    start = 0;
                }

                auto matchRow = [&](int row) -> bool {
                    int idx = pThis->m_filteredIndices[row];
                    if (idx < 0 || idx >= (int)pThis->m_allItems.size()) return false;
                    const std::wstring& name = pThis->m_allItems[idx].name;
                    if (isPartial) {
                        return _wcsnicmp(name.c_str(), query, qLen) == 0;
                    }
                    return _wcsicmp(name.c_str(), query) == 0;
                };

                for (int i = start; i < count; ++i) {
                    if (matchRow(i)) return i;
                }
                if (isWrap) {
                    for (int i = 0; i < start; ++i) {
                        if (matchRow(i)) return i;
                    }
                }
                return -1;
            }

            case LVN_BEGINLABELEDITW: {
                if (pThis->m_preventRenameOnActivate) {
                    pThis->m_preventRenameOnActivate = false;
                    return TRUE; // Cancel label edit
                }
                // Suppress SysListView32's internal slow-click rename timer firing right after
                // a double-click (we handle WM_LBUTTONDBLCLK directly without passing it to SysListView32).
                if (pThis->m_lastDoubleClickTick != 0) {
                    ULONGLONG elapsed = GetTickCount64() - pThis->m_lastDoubleClickTick;
                    if (elapsed < (ULONGLONG)(GetDoubleClickTime() + 1000)) {
                        return TRUE;
                    }
                    pThis->m_lastDoubleClickTick = 0;
                }
                HWND hEdit = ListView_GetEditControl(pThis->m_hwnd);
                if (hEdit) {
                    pThis->m_imeComposing = false;
                    pThis->m_lastImeEndTick = 0;
                    wchar_t initBuf[MAX_PATH] = { 0 };
                    GetWindowTextW(hEdit, initBuf, MAX_PATH);
                    pThis->m_editInitialText = initBuf;
                    SetWindowSubclass(hEdit, FileListView::EditSubclassProc, 1, (DWORD_PTR)pThis);
                    SendMessageW(hEdit, WM_SETFONT, (WPARAM)pThis->m_hFontText, TRUE);

                    if (pThis->m_viewMode == 1 || pThis->m_viewMode == 2 || pThis->m_viewMode == 3) {
                        int sel = ListView_GetNextItem(pThis->m_hwnd, -1, LVNI_FOCUSED);
                        if (sel >= 0) {
                            RECT rcB = { 0 };
                            if (ListView_GetItemRect(pThis->m_hwnd, sel, &rcB, LVIR_BOUNDS)) {
                                DWORD sp = (DWORD)SendMessageW(pThis->m_hwnd, LVM_GETITEMSPACING, FALSE, 0);
                                int spX = LOWORD(sp);
                                int cellW = (spX > 0) ? spX : (rcB.right - rcB.left);
                                int iconDim = (pThis->m_viewMode == 1) ? Theme::Get().Scale(256, pThis->m_hwnd)
                                            : ((pThis->m_viewMode == 2) ? Theme::Get().Scale(96, pThis->m_hwnd)
                                            : Theme::Get().Scale(48, pThis->m_hwnd));
                                int editY = rcB.top + Theme::Get().Scale(6, pThis->m_hwnd) + iconDim + Theme::Get().Scale(4, pThis->m_hwnd);
                                int editX = rcB.left + Theme::Get().Scale(4, pThis->m_hwnd);
                                int editW = cellW - Theme::Get().Scale(8, pThis->m_hwnd);
                                int editH = Theme::Get().Scale(24, pThis->m_hwnd);
                                SetWindowPos(hEdit, nullptr, editX, editY, editW, editH, SWP_NOZORDER | SWP_SHOWWINDOW);
                            }
                        }
                    }

                    int selRow = ListView_GetNextItem(pThis->m_hwnd, -1, LVNI_FOCUSED);
                    bool isFolder = false;
                    if (selRow >= 0 && selRow < (int)pThis->m_filteredIndices.size()) {
                        int idx = pThis->m_filteredIndices[selRow];
                        if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                            isFolder = pThis->m_allItems[idx].isFolder;
                        }
                    }
                    if (isFolder) {
                        SendMessageW(hEdit, EM_SETSEL, 0, -1);
                    } else {
                        wchar_t text[MAX_PATH];
                        GetWindowTextW(hEdit, text, MAX_PATH);
                        const wchar_t* pExt = PathFindExtensionW(text);
                        int extPos = pExt ? (int)(pExt - text) : (int)wcslen(text);
                        // Select filename only, without extension
                        SendMessageW(hEdit, EM_SETSEL, 0, extPos);
                    }
                }
                return FALSE; // Allow edit
            }

            case LVN_ENDLABELEDITW: {
                NMLVDISPINFOW* pDisp = (NMLVDISPINFOW*)lParam;
                bool didRefresh = false;
                if (pDisp->item.pszText && wcslen(pDisp->item.pszText) > 0) {
                    int row = pDisp->item.iItem;
                    if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                        int idx = pThis->m_filteredIndices[row];
                        std::wstring oldPath = pThis->m_allItems[idx].fullPath;
                        std::wstring newName = pDisp->item.pszText;
                        bool isVirt = ShellUtils::IsVirtualShellPath(oldPath);
                        if (ShellUtils::RenameItem(pThis->m_hwnd, oldPath, newName)) {
                            pThis->m_pendingRefreshAfterRename = false;
                            KillTimer(pThis->m_hwnd, 703);
                            pThis->m_pendingSelectPath = isVirt
                                ? newName
                                : Util::CombinePath(ShellUtils::GetParentPath(oldPath), newName);
                            pThis->m_pendingRenameAfterSelect = false;
                            pThis->Refresh();
                            if (!isVirt && IsWindow(pThis->m_hwnd)) {
                                SetFocus(pThis->m_hwnd);
                            }
                            didRefresh = true;
                        }
                    }
                }
                if (!didRefresh && pThis->m_pendingRefreshAfterRename) {
                    pThis->m_pendingRefreshAfterRename = false;
                    SetTimer(pThis->m_hwnd, 703, 50, nullptr);
                }
                return FALSE;
            }

            case LVN_GETINFOTIPW: {
                NMLVGETINFOTIPW* pGit = (NMLVGETINFOTIPW*)lParam;
                // Suppress InfoTip while holding Ctrl/Shift for multi-selection so tooltips
                // neither flash (dismissed by Windows' tooltip key-repeat hook) nor obscure adjacent items.
                if (GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_SHIFT) < 0) {
                    if (pGit && pGit->pszText && pGit->cchTextMax > 0) {
                        pGit->pszText[0] = L'\0';
                    }
                    return 0;
                }
                if (pGit && pGit->iItem >= 0 && pGit->iItem < (int)pThis->m_filteredIndices.size()) {
                    int idx = pThis->m_filteredIndices[pGit->iItem];
                    if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                        const auto& item = pThis->m_allItems[idx];
                        std::wstring tip = ShellUtils::GetItemInfoTip(item.fullPath, item.isFolder, item.size, item.modifiedTime, item.typeName, item.isSizeCalculated);
                        if (!tip.empty()) {
                            wcsncpy_s(pGit->pszText, pGit->cchTextMax, tip.c_str(), _TRUNCATE);
                        }
                    }
                }
                return 0;
            }

            case NM_CUSTOMDRAW: {
                NMLVCUSTOMDRAW* pcd = (NMLVCUSTOMDRAW*)lParam;
                switch (pcd->nmcd.dwDrawStage) {
                case CDDS_PREPAINT:
                    return CDRF_NOTIFYITEMDRAW;
                case CDDS_ITEMPREPAINT: {
                    if (pThis->m_viewMode == 7) { // Content view (内容) - complete custom drawing matching Explorer
                        int row = (int)pcd->nmcd.dwItemSpec;
                        if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                            int idx = pThis->m_filteredIndices[row];
                            if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                                const auto& item = pThis->m_allItems[idx];
                                HDC hdc = pcd->nmcd.hdc;
                                RECT rcItem = { 0 };
                                ListView_GetItemRect(pThis->m_hwnd, row, &rcItem, LVIR_BOUNDS);
                                bool isSelected = (ListView_GetItemState(pThis->m_hwnd, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                                bool isHot = (row == pThis->m_hoverItem) || (pcd->nmcd.uItemState & CDIS_HOT) != 0 || (ListView_GetItemState(pThis->m_hwnd, row, LVIS_DROPHILITED) & LVIS_DROPHILITED) != 0;

                                // 1. Item background (hover, selected, or default background)
                                HBRUSH hbrBg = isSelected ? Theme::Get().BrushSelected() : (isHot ? Theme::Get().BrushHover() : Theme::Get().BrushBackground());
                                FillRect(hdc, &rcItem, hbrBg);

                                // 2. Subtle horizontal divider line across the entire row
                                COLORREF gridClr = Theme::Get().IsDarkMode() ? RGB(45, 47, 52) : RGB(235, 238, 242);
                                HPEN hPen = CreatePen(PS_SOLID, 1, gridClr);
                                HPEN hOldPen = (HPEN)SelectObject(hdc, hPen);
                                MoveToEx(hdc, rcItem.left, rcItem.bottom - 1, nullptr);
                                LineTo(hdc, rcItem.right, rcItem.bottom - 1);
                                SelectObject(hdc, hOldPen);
                                DeleteObject(hPen);

                                // 3. Shared compact layout (checkbox + icon + balanced columns)
                                ContentViewLayout cvl = ComputeContentViewLayout(pThis->m_hwnd, rcItem, pThis->m_contentHasCol2);
                                if (cvl.showChk) {
                                    DrawItemCheckBox(hdc, cvl.rcChk, isSelected, pThis->m_hwnd);
                                }

                                // 4. Icon / Thumbnail (32x32)
                                int iconSize = cvl.iconSize;
                                int iconX = cvl.iconX;
                                int iconY = rcItem.top + (rcItem.bottom - rcItem.top - iconSize) / 2;
                                RECT rcIcon = { iconX, iconY, iconX + iconSize, iconY + iconSize };

                                auto sharedThumb = pThis->GetThumbnail(item.fullPath, item.modifiedTime, item.size);
                                if (sharedThumb && sharedThumb->hbmp) {
                                    DrawThumbnail(hdc, rcIcon, sharedThumb->hbmp, sharedThumb->hasAlpha, isSelected, isHot, pThis->m_hwnd);
                                } else {
                                    int customIcon = ShellUtils::GetCustomPathIcon(item.fullPath);
                                    int iconIdx = (customIcon >= 0) ? customIcon : item.iconIndex;
                                    HIMAGELIST himl = ShellUtils::GetSystemImageList(SHIL_LARGE);
                                    ImageList_DrawEx(himl, iconIdx, hdc, iconX, iconY, iconSize, iconSize, CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
                                }

                                // Ghosting if cut or hidden
                                bool isCut = ShellUtils::IsPathCut(item.fullPath);
                                bool isHidden = (item.attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
                                if (isCut || isHidden) {
                                    COLORREF bgClr = isSelected ? Theme::Get().ClrSelected() : Theme::Get().ClrBackground();
                                    BYTE alpha = isCut ? 140 : 120;
                                    ShellUtils::BlendRectWithColor(hdc, rcIcon, bgClr, alpha);
                                }

                                // 5. Column positions (compact, capped so filename & date stay close together)
                                int col1Left = cvl.col1Left;
                                int col1Right = cvl.col1Right;
                                int col2Left = cvl.col2Left;
                                int col2Right = cvl.col2Right;
                                int col3Left = cvl.col3Left;
                                int col3Right = cvl.col3Right;
                                int dateLeft = cvl.dateLeft;
                                int dateRight = cvl.dateRight;

                                // Two-line text grid: Line 1 (top) and Line 2 (bottom)
                                int lineH = Theme::Get().Scale(16, pThis->m_hwnd);
                                int gap = Theme::Get().Scale(2, pThis->m_hwnd);
                                int totalTextH = lineH * 2 + gap;
                                int textTop = rcItem.top + (rcItem.bottom - rcItem.top - totalTextH) / 2;
                                int line1Top = textTop;
                                int line1Bottom = textTop + lineH;
                                int line2Top = textTop + lineH + gap;
                                int line2Bottom = textTop + totalTextH;

                                SetBkMode(hdc, TRANSPARENT);
                                HGDIOBJ oldFont = SelectObject(hdc, pThis->m_hFontText);

                                // Column 1: Folder name or File name (strictly on Line 1, aligned with Col 2 & Col 3)
                                RECT rcName = { col1Left, line1Top, col1Right, line1Bottom };
                                SetTextColor(hdc, Theme::Get().ClrTextPrimary());
                                DrawTextW(hdc, item.name.c_str(), -1, &rcName, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                                // Column 2 & Column 3 data strings
                                std::wstring dateStr = Util::FormatFileTime(item.modifiedTime);
                                std::wstring sizeStr = item.isFolder ? L"" : Util::FormatBytes(item.size);
                                std::wstring dimStr = item.isFolder ? L"" : pThis->GetDimensions(item.fullPath);

                                SetTextColor(hdc, Theme::Get().ClrTextSecondary());
                                if (item.isDrive) {
                                    // Drive in Content view:
                                    // Col 2 Line 1: 类型
                                    std::wstring col2Line1 = item.typeName;
                                    if (!col2Line1.empty()) {
                                        RECT rcCol2L1 = { col2Left, line1Top, col2Right, line1Bottom };
                                        DrawTextW(hdc, col2Line1.c_str(), -1, &rcCol2L1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                                    }
                                    // Col 3: capacity text + progress bar
                                    uint64_t freeBytes = 0, totalBytes = 0;
                                    if (ShellUtils::GetDriveSpace(item.fullPath, freeBytes, totalBytes) && totalBytes > 0) {
                                        wchar_t spaceText[128];
                                        StringCchPrintfW(spaceText, 128, L"%s 可用 / 共 %s",
                                                         Util::FormatBytes(freeBytes).c_str(),
                                                         Util::FormatBytes(totalBytes).c_str());
                                        int drvBarRight = (std::min)(col3Right, col3Left + Theme::Get().Scale(260, pThis->m_hwnd));
                                        RECT rcCol3L1 = { col3Left, line1Top, drvBarRight, line1Bottom };
                                        DrawTextW(hdc, spaceText, -1, &rcCol3L1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                                        int barH = Theme::Get().Scale(6, pThis->m_hwnd);
                                        int barY = line2Top + (lineH - barH) / 2;
                                        RECT barRc = { col3Left, barY, drvBarRight, barY + barH };
                                        DrawDriveCapacityBar(hdc, barRc, freeBytes, totalBytes);
                                    }
                                } else if (item.isFolder) {
                                    // Folder: align date with Col 3 if mixed with files, or right next to name if folders-only
                                    if (!dateStr.empty()) {
                                        std::wstring col3Line1 = L"修改日期: " + dateStr;
                                        RECT rcCol3L1 = { dateLeft, line1Top, dateRight, line1Bottom };
                                        DrawTextW(hdc, col3Line1.c_str(), -1, &rcCol3L1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                                    }
                                } else {
                                    // File:
                                    // Col 2 Line 1: 类型: ...
                                    std::wstring typeStr = item.typeName.empty() ? (item.ext.empty() ? L"文件" : item.ext + L" 文件") : item.typeName;
                                    std::wstring col2Line1 = L"类型: " + typeStr;
                                    RECT rcCol2L1 = { col2Left, line1Top, col2Right, line1Bottom };
                                    DrawTextW(hdc, col2Line1.c_str(), -1, &rcCol2L1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                                    // Col 2 Line 2: 分辨率: ... (if image with dimensions)
                                    if (!dimStr.empty()) {
                                        std::wstring col2Line2 = L"分辨率: " + dimStr;
                                        RECT rcCol2L2 = { col2Left, line2Top, col2Right, line2Bottom };
                                        DrawTextW(hdc, col2Line2.c_str(), -1, &rcCol2L2, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                                    }

                                    // Col 3:
                                    // Line 1: 修改日期: ... (for regular files without image dimensions)
                                    std::wstring col3Line1 = dimStr.empty() ? (dateStr.empty() ? L"" : (L"修改日期: " + dateStr)) : L"";
                                    if (!col3Line1.empty()) {
                                        RECT rcCol3L1 = { col3Left, line1Top, col3Right, line1Bottom };
                                        DrawTextW(hdc, col3Line1.c_str(), -1, &rcCol3L1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                                    }

                                    // Line 2: 大小: ... (strictly on Line 2, aligned with Col 2 Line 2)
                                    if (!sizeStr.empty()) {
                                        std::wstring col3Line2 = L"大小: " + sizeStr;
                                        RECT rcCol3L2 = { col3Left, line2Top, col3Right, line2Bottom };
                                        DrawTextW(hdc, col3Line2.c_str(), -1, &rcCol3L2, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                                    }
                                }

                                SelectObject(hdc, oldFont);
                                return CDRF_SKIPDEFAULT;
                            }
                        }
                    }

                    if (pThis->m_viewMode == 1 || pThis->m_viewMode == 2 || pThis->m_viewMode == 3) {
                        // Extra Large, Large, Medium icon views: custom draw item with multi-line wrapped text
                        int row = (int)pcd->nmcd.dwItemSpec;
                        if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                            int idx = pThis->m_filteredIndices[row];
                            if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                                const auto& item = pThis->m_allItems[idx];
                                HDC hdc = pcd->nmcd.hdc;
                                RECT rcBounds = { 0 };
                                ListView_GetItemRect(pThis->m_hwnd, row, &rcBounds, LVIR_BOUNDS);
                                bool isSelected = (ListView_GetItemState(pThis->m_hwnd, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                                bool isHot = (row == pThis->m_hoverItem) || (ListView_GetItemState(pThis->m_hwnd, row, LVIS_DROPHILITED) & LVIS_DROPHILITED) != 0;

                                // Full grid cell rect from icon spacing (LVIR_BOUNDS in SysListView32 has hardcoded height)
                                DWORD sp = (DWORD)SendMessageW(pThis->m_hwnd, LVM_GETITEMSPACING, FALSE, 0);
                                int spX = LOWORD(sp);
                                int spY = HIWORD(sp);
                                int cellW = (spX > 0) ? spX : (rcBounds.right - rcBounds.left);
                                int cellH = (spY > 0) ? spY : (rcBounds.bottom - rcBounds.top);
                                RECT rcCell = { rcBounds.left, rcBounds.top, rcBounds.left + cellW, rcBounds.top + cellH };

                                // Always paint clean background across entire cell to prevent hover/selection residue
                                FillRect(hdc, &rcCell, Theme::Get().BrushBackground());

                                // 1. Icon layout
                                int iconDim = (pThis->m_viewMode == 1) ? Theme::Get().Scale(256, pThis->m_hwnd)
                                            : ((pThis->m_viewMode == 2) ? Theme::Get().Scale(96, pThis->m_hwnd)
                                            : Theme::Get().Scale(48, pThis->m_hwnd));
                                int iconX = rcCell.left + (cellW - iconDim) / 2;
                                int iconY = rcCell.top + Theme::Get().Scale(6, pThis->m_hwnd);
                                RECT rcIcon = { iconX, iconY, iconX + iconDim, iconY + iconDim };

                                // 2. Label rect spanning below icon down to bottom of cell
                                RECT rcLabel;
                                rcLabel.left = rcCell.left + Theme::Get().Scale(4, pThis->m_hwnd);
                                rcLabel.right = rcCell.right - Theme::Get().Scale(4, pThis->m_hwnd);
                                rcLabel.top = rcIcon.bottom + Theme::Get().Scale(4, pThis->m_hwnd);
                                rcLabel.bottom = rcCell.bottom - Theme::Get().Scale(4, pThis->m_hwnd);

                                uint64_t driveFree = 0, driveTotal = 0;
                                bool hasDriveSpace = item.isDrive && ShellUtils::GetDriveSpace(item.fullPath, driveFree, driveTotal) && driveTotal > 0;
                                RECT rcCalc = rcLabel;
                                HGDIOBJ tmpFont = SelectObject(hdc, pThis->m_hFontText);
                                DrawTextW(hdc, item.name.c_str(), -1, &rcCalc, DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_CALCRECT);
                                SelectObject(hdc, tmpFont);
                                int maxNameH = hasDriveSpace ? Theme::Get().Scale(34, pThis->m_hwnd) : (rcLabel.bottom - rcLabel.top);
                                int nameH = std::min<int>(rcCalc.bottom - rcCalc.top, maxNameH);

                                // 3. Selection / hover background snugly enclosing icon and text
                                if (isSelected || isHot) {
                                    int textBottom = rcLabel.top + nameH + Theme::Get().Scale(4, pThis->m_hwnd);
                                    if (hasDriveSpace) {
                                        textBottom += Theme::Get().Scale(22, pThis->m_hwnd);
                                    }
                                    if (textBottom > rcCell.bottom) textBottom = rcCell.bottom;
                                    RECT rcHl = { rcCell.left + 2, rcCell.top + 2, rcCell.right - 2, textBottom };
                                    HBRUSH hbr = isSelected ? Theme::Get().BrushSelected() : Theme::Get().BrushHover();
                                    FillRect(hdc, &rcHl, hbr);
                                }

                                // 4. Draw thumbnail or system icon
                                auto sharedThumb = pThis->GetThumbnail(item.fullPath, item.modifiedTime, item.size);
                                if (sharedThumb && sharedThumb->hbmp) {
                                    DrawThumbnail(hdc, rcIcon, sharedThumb->hbmp, sharedThumb->hasAlpha, isSelected, isHot, pThis->m_hwnd);
                                } else {
                                    int customIcon = ShellUtils::GetCustomPathIcon(item.fullPath);
                                    int iconIdx = (customIcon >= 0) ? customIcon : item.iconIndex;
                                    HIMAGELIST himl = (pThis->m_viewMode == 1 || pThis->m_viewMode == 2)
                                                    ? ShellUtils::GetSystemImageList(SHIL_JUMBO)
                                                    : ShellUtils::GetSystemImageList(SHIL_EXTRALARGE);
                                    int drawDim = (pThis->m_viewMode == 1 || pThis->m_viewMode == 2)
                                                ? iconDim : Theme::Get().Scale(48, pThis->m_hwnd);
                                    int drawX = rcIcon.left + (iconDim - drawDim) / 2;
                                    int drawY = rcIcon.top + (iconDim - drawDim) / 2;
                                    int imgW = 0, imgH = 0;
                                    if (himl && ImageList_GetIconSize(himl, &imgW, &imgH)) {
                                        if (imgW == 256 && imgH == 256 && iconIdx >= 0) {
                                            static std::unordered_map<int, bool> s_jumboSmallCache;
                                            auto itCache = s_jumboSmallCache.find(iconIdx);
                                            bool isSmallCorner = false;
                                            if (itCache != s_jumboSmallCache.end()) {
                                                isSmallCorner = itCache->second;
                                            } else {
                                                HICON hTest = ImageList_GetIcon(himl, iconIdx, ILD_TRANSPARENT);
                                                if (hTest) {
                                                    ICONINFO ii = { 0 };
                                                    if (GetIconInfo(hTest, &ii) && ii.hbmColor) {
                                                        BITMAPINFO bmi = { 0 };
                                                        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                                                        bmi.bmiHeader.biWidth = 256;
                                                        bmi.bmiHeader.biHeight = -256;
                                                        bmi.bmiHeader.biPlanes = 1;
                                                        bmi.bmiHeader.biBitCount = 32;
                                                        bmi.bmiHeader.biCompression = BI_RGB;
                                                        std::vector<DWORD> px(256 * 256, 0);
                                                        HDC hTmpDC = GetDC(nullptr);
                                                        if (GetDIBits(hTmpDC, ii.hbmColor, 0, 256, px.data(), &bmi, DIB_RGB_COLORS)) {
                                                            bool hasOuter = false;
                                                            for (int y = 0; y < 256 && !hasOuter; y += 4) {
                                                                for (int x = 0; x < 256; x += 4) {
                                                                    if (x >= 72 || y >= 72) {
                                                                        if (px[y * 256 + x] != 0) {
                                                                            hasOuter = true;
                                                                            break;
                                                                        }
                                                                    }
                                                                }
                                                            }
                                                            isSmallCorner = !hasOuter;
                                                        }
                                                        ReleaseDC(nullptr, hTmpDC);
                                                    }
                                                    if (ii.hbmColor) DeleteObject(ii.hbmColor);
                                                    if (ii.hbmMask) DeleteObject(ii.hbmMask);
                                                    DestroyIcon(hTest);
                                                }
                                                s_jumboSmallCache[iconIdx] = isSmallCorner;
                                            }

                                            if (isSmallCorner) {
                                                HIMAGELIST himlXL = ShellUtils::GetSystemImageList(SHIL_EXTRALARGE);
                                                if (himlXL) {
                                                    int targetDim = (drawDim > Theme::Get().Scale(112, pThis->m_hwnd))
                                                                    ? Theme::Get().Scale(96, pThis->m_hwnd) : drawDim;
                                                    int tx = drawX + (drawDim - targetDim) / 2;
                                                    int ty = drawY + (drawDim - targetDim) / 2;
                                                    HICON hIconXL = ImageList_GetIcon(himlXL, iconIdx, ILD_TRANSPARENT);
                                                    if (hIconXL) {
                                                        DrawIconEx(hdc, tx, ty, hIconXL, targetDim, targetDim, 0, nullptr, DI_NORMAL);
                                                        DestroyIcon(hIconXL);
                                                    }
                                                    himl = nullptr; // Already drawn
                                                }
                                            }
                                        }

                                        if (himl) {
                                            if (imgW != drawDim || imgH != drawDim) {
                                                HICON hIcon = ImageList_GetIcon(himl, iconIdx, ILD_TRANSPARENT);
                                                if (hIcon) {
                                                    DrawIconEx(hdc, drawX, drawY, hIcon, drawDim, drawDim, 0, nullptr, DI_NORMAL);
                                                    DestroyIcon(hIcon);
                                                }
                                            } else {
                                                ImageList_DrawEx(himl, iconIdx, hdc, drawX, drawY, drawDim, drawDim, CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
                                            }
                                        }
                                    }
                                }

                                // Ghosting if cut or hidden
                                bool isCut = ShellUtils::IsPathCut(item.fullPath);
                                bool isHidden = (item.attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
                                if (isCut || isHidden) {
                                    COLORREF bgClr = isSelected ? Theme::Get().ClrSelected() : Theme::Get().ClrBackground();
                                    BYTE alpha = isCut ? 140 : 120;
                                    ShellUtils::BlendRectWithColor(hdc, rcIcon, bgClr, alpha);
                                }

                                // 5. Multi-line auto-wrapped filename + drive space info
                                SetBkMode(hdc, TRANSPARENT);
                                SetTextColor(hdc, Theme::Get().ClrTextPrimary());
                                HGDIOBJ oldFont = SelectObject(hdc, pThis->m_hFontText);
                                RECT rcNameDraw = rcLabel;
                                if (hasDriveSpace) {
                                    rcNameDraw.bottom = rcNameDraw.top + nameH;
                                }
                                DrawTextW(hdc, item.name.c_str(), -1, &rcNameDraw,
                                          DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_END_ELLIPSIS);

                                if (hasDriveSpace) {
                                    int barW = std::min<int>(cellW - Theme::Get().Scale(18, pThis->m_hwnd), Theme::Get().Scale(104, pThis->m_hwnd));
                                    int barX = rcCell.left + (cellW - barW) / 2;
                                    int barY = rcNameDraw.bottom + Theme::Get().Scale(3, pThis->m_hwnd);
                                    int barH = Theme::Get().Scale(5, pThis->m_hwnd);
                                    if (barY + barH < rcCell.bottom - Theme::Get().Scale(14, pThis->m_hwnd)) {
                                        RECT barRc = { barX, barY, barX + barW, barY + barH };
                                        DrawDriveCapacityBar(hdc, barRc, driveFree, driveTotal);

                                        wchar_t spaceText[64];
                                        StringCchPrintfW(spaceText, 64, L"%s 可用", Util::FormatBytes(driveFree).c_str());
                                        RECT rcSpace = { rcLabel.left, barRc.bottom + Theme::Get().Scale(2, pThis->m_hwnd), rcLabel.right, rcCell.bottom - Theme::Get().Scale(2, pThis->m_hwnd) };
                                        SetTextColor(hdc, Theme::Get().ClrTextSecondary());
                                        DrawTextW(hdc, spaceText, -1, &rcSpace, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                                    }
                                }
                                if (Config::Get().showItemCheckBoxes) {
                                    RECT rcChk = GetIconViewCheckBoxRect(rcCell, pThis->m_hwnd);
                                    DrawItemCheckBox(hdc, rcChk, isSelected, pThis->m_hwnd);
                                }
                                SelectObject(hdc, oldFont);

                                return CDRF_SKIPDEFAULT;
                            }
                        }
                    }

                    if (pThis->m_viewMode == 6) { // Tiles view (平铺) - Explorer-style drive tile with capacity bar
                        int row = (int)pcd->nmcd.dwItemSpec;
                        if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                            int idx = pThis->m_filteredIndices[row];
                            if (idx >= 0 && idx < (int)pThis->m_allItems.size() && pThis->m_allItems[idx].isDrive) {
                                const auto& item = pThis->m_allItems[idx];
                                HDC hdc = pcd->nmcd.hdc;
                                RECT rcItem = { 0 };
                                ListView_GetItemRect(pThis->m_hwnd, row, &rcItem, LVIR_BOUNDS);
                                bool isSelected = (ListView_GetItemState(pThis->m_hwnd, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                                bool isHot = (row == pThis->m_hoverItem) || (pcd->nmcd.uItemState & CDIS_HOT) != 0 || (ListView_GetItemState(pThis->m_hwnd, row, LVIS_DROPHILITED) & LVIS_DROPHILITED) != 0;

                                HBRUSH hbrBg = isSelected ? Theme::Get().BrushSelected() : (isHot ? Theme::Get().BrushHover() : Theme::Get().BrushBackground());
                                FillRect(hdc, &rcItem, hbrBg);

                                int iconDim = Theme::Get().Scale(40, pThis->m_hwnd);
                                int iconX = rcItem.left + Theme::Get().Scale(8, pThis->m_hwnd);
                                int iconY = rcItem.top + (rcItem.bottom - rcItem.top - iconDim) / 2;
                                HIMAGELIST himl = ShellUtils::GetSystemImageList(SHIL_EXTRALARGE);
                                if (himl) {
                                    HICON hIcon = ImageList_GetIcon(himl, item.iconIndex, ILD_TRANSPARENT);
                                    if (hIcon) {
                                        DrawIconEx(hdc, iconX, iconY, hIcon, iconDim, iconDim, 0, nullptr, DI_NORMAL);
                                        DestroyIcon(hIcon);
                                    }
                                }

                                int textLeft = iconX + iconDim + Theme::Get().Scale(10, pThis->m_hwnd);
                                int textRight = rcItem.right - Theme::Get().Scale(8, pThis->m_hwnd);
                                SetBkMode(hdc, TRANSPARENT);
                                HGDIOBJ oldFont = SelectObject(hdc, pThis->m_hFontText);

                                uint64_t freeBytes = 0, totalBytes = 0;
                                bool hasSpace = ShellUtils::GetDriveSpace(item.fullPath, freeBytes, totalBytes) && totalBytes > 0;

                                int tileH = rcItem.bottom - rcItem.top;
                                int lineH = Theme::Get().Scale(16, pThis->m_hwnd);
                                if (hasSpace) {
                                    int barH = Theme::Get().Scale(7, pThis->m_hwnd);
                                    int totalH = lineH * 2 + barH + Theme::Get().Scale(6, pThis->m_hwnd);
                                    int y0 = rcItem.top + std::max<int>(2, (tileH - totalH) / 2);

                                    RECT rcName = { textLeft, y0, textRight, y0 + lineH };
                                    SetTextColor(hdc, Theme::Get().ClrTextPrimary());
                                    DrawTextW(hdc, item.name.c_str(), -1, &rcName, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                                    int barY = rcName.bottom + Theme::Get().Scale(3, pThis->m_hwnd);
                                    RECT barRc = { textLeft, barY, textRight, barY + barH };
                                    DrawDriveCapacityBar(hdc, barRc, freeBytes, totalBytes);

                                    wchar_t spaceText[128];
                                    StringCchPrintfW(spaceText, 128, L"%s 可用，共 %s",
                                                     Util::FormatBytes(freeBytes).c_str(),
                                                     Util::FormatBytes(totalBytes).c_str());
                                    RECT rcSpace = { textLeft, barRc.bottom + Theme::Get().Scale(3, pThis->m_hwnd), textRight, rcItem.bottom - 2 };
                                    SetTextColor(hdc, Theme::Get().ClrTextSecondary());
                                    DrawTextW(hdc, spaceText, -1, &rcSpace, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                                } else {
                                    int totalH = lineH * 2 + Theme::Get().Scale(2, pThis->m_hwnd);
                                    int y0 = rcItem.top + std::max<int>(2, (tileH - totalH) / 2);
                                    RECT rcName = { textLeft, y0, textRight, y0 + lineH };
                                    SetTextColor(hdc, Theme::Get().ClrTextPrimary());
                                    DrawTextW(hdc, item.name.c_str(), -1, &rcName, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                                    RECT rcType = { textLeft, rcName.bottom + Theme::Get().Scale(2, pThis->m_hwnd), textRight, rcItem.bottom - 2 };
                                    SetTextColor(hdc, Theme::Get().ClrTextSecondary());
                                    DrawTextW(hdc, item.typeName.c_str(), -1, &rcType, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                                }

                                SelectObject(hdc, oldFont);
                                return CDRF_SKIPDEFAULT;
                            }
                        }
                    }

                    if (pThis->m_viewMode != 0) {
                        pcd->clrTextBk = CLR_NONE;
                        pcd->clrText = Theme::Get().ClrTextPrimary();
                        return CDRF_NOTIFYPOSTPAINT;
                    }
                    return CDRF_NOTIFYSUBITEMDRAW | CDRF_NOTIFYPOSTPAINT;
                }
                case CDDS_ITEMPOSTPAINT: {
                    int row = (int)pcd->nmcd.dwItemSpec;
                    bool isSelected = (row >= 0 && (ListView_GetItemState(pThis->m_hwnd, row, LVIS_SELECTED) & LVIS_SELECTED) != 0);
                    bool isHot = (pcd->nmcd.uItemState & CDIS_HOT) != 0 || (row >= 0 && (ListView_GetItemState(pThis->m_hwnd, row, LVIS_DROPHILITED) & LVIS_DROPHILITED) != 0);

                    // Thumbnail custom rendering in tiles view
                    if (pThis->m_viewMode == 6) {
                        if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                            int idx = pThis->m_filteredIndices[row];
                            if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                                const auto& item = pThis->m_allItems[idx];
                                auto sharedThumb = pThis->GetThumbnail(item.fullPath, item.modifiedTime, item.size);
                                if (sharedThumb && sharedThumb->hbmp) {
                                    RECT rcIcon = { 0 };
                                    if (ListView_GetItemRect(pThis->m_hwnd, row, &rcIcon, LVIR_ICON)) {
                                        DrawThumbnail(pcd->nmcd.hdc, rcIcon, sharedThumb->hbmp, sharedThumb->hasAlpha, isSelected, isHot, pThis->m_hwnd);
                                    }
                                }
                            }
                        }
                    }

                    // 1. Cut items and Hidden items ghosting effect (icon虚化淡化)
                    // Windows Explorer standard: only items with FILE_ATTRIBUTE_HIDDEN are dimmed; dotfiles without hidden attr remain normal
                    if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                        int idx = pThis->m_filteredIndices[row];
                        if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                            bool isCut = ShellUtils::IsPathCut(pThis->m_allItems[idx].fullPath);
                            bool isHidden = (pThis->m_allItems[idx].attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
                            if (isCut || isHidden) {
                                RECT rcIcon;
                                if (ListView_GetItemRect(pThis->m_hwnd, row, &rcIcon, LVIR_ICON)) {
                                    COLORREF bgClr = isSelected ? Theme::Get().ClrSelected() : Theme::Get().ClrBackground();
                                    BYTE alpha = isCut ? 140 : 120;
                                    ShellUtils::BlendRectWithColor(pcd->nmcd.hdc, rcIcon, bgClr, alpha);
                                }
                            }
                        }
                    }

                    // 2. Grid lines - subtle horizontal dividers only (Details view only;
                    // skip on selected/hot rows so we never overwrite the selection box bottom border!)
                    if (Config::Get().showGridLines && pThis->m_viewMode == 0 && row >= 0 && !isSelected && !isHot) {
                        RECT rcItem;
                        ListView_GetItemRect(pThis->m_hwnd, row, &rcItem, LVIR_BOUNDS);
                        COLORREF gridClr = Theme::Get().IsDarkMode() ? RGB(45, 47, 52) : RGB(235, 238, 242);
                        HPEN hPen = CreatePen(PS_SOLID, 1, gridClr);
                        HPEN hOldPen = (HPEN)SelectObject(pcd->nmcd.hdc, hPen);
                        MoveToEx(pcd->nmcd.hdc, rcItem.left, rcItem.bottom - 1, nullptr);
                        LineTo(pcd->nmcd.hdc, rcItem.right, rcItem.bottom - 1);
                        SelectObject(pcd->nmcd.hdc, hOldPen);
                        DeleteObject(hPen);
                    }

                    // 3. Item checkbox custom rendering (Details view)
                    if (Config::Get().showItemCheckBoxes && pThis->m_viewMode == 0 && row >= 0) {
                        RECT rcIcon = { 0 };
                        RECT rcItem = { 0 };
                        if (ListView_GetItemRect(pThis->m_hwnd, row, &rcIcon, LVIR_ICON) &&
                            ListView_GetItemRect(pThis->m_hwnd, row, &rcItem, LVIR_BOUNDS)) {
                            int slotW = rcIcon.left - rcItem.left;
                            if (slotW > 0) {
                                HDC hdc = pcd->nmcd.hdc;
                                HBRUSH hbrRowBg = isSelected ? Theme::Get().BrushSelected() : Theme::Get().BrushBackground();
                                RECT rcSlot = isSelected
                                    ? RECT{ rcItem.left + 1, rcItem.top + 1, rcIcon.left, rcItem.bottom - 1 }
                                    : RECT{ rcItem.left, rcItem.top, rcIcon.left, rcItem.bottom };
                                FillRect(hdc, &rcSlot, hbrRowBg);

                                int boxSize = Theme::Get().Scale(14, pThis->m_hwnd);
                                int boxX = rcItem.left + (slotW - boxSize) / 2;
                                int boxY = rcItem.top + (rcItem.bottom - rcItem.top - boxSize) / 2;
                                RECT rcBox = { boxX, boxY, boxX + boxSize, boxY + boxSize };

                                bool isChecked = (ListView_GetItemState(pThis->m_hwnd, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                                DrawItemCheckBox(hdc, rcBox, isChecked, pThis->m_hwnd);
                            }
                        }
                    }
                    return CDRF_DODEFAULT;
                }
                case CDDS_SUBITEM | CDDS_ITEMPREPAINT: {
                    int row = (int)pcd->nmcd.dwItemSpec;
                    bool isSelected = (pcd->nmcd.uItemState & CDIS_SELECTED) != 0;

                    pcd->clrTextBk = CLR_NONE;

                    bool isCut = false;
                    bool isHidden = false;
                    if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                        int idx = pThis->m_filteredIndices[row];
                        if (idx >= 0 && idx < (int)pThis->m_allItems.size()) {
                            isCut = ShellUtils::IsPathCut(pThis->m_allItems[idx].fullPath);
                            isHidden = (pThis->m_allItems[idx].attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
                        }
                    }

                    if (!isSelected) {
                        if (isCut) {
                            pcd->clrText = Theme::Get().IsDarkMode() ? RGB(140, 140, 140) : RGB(155, 155, 155);
                        } else if (isHidden) {
                            pcd->clrText = Theme::Get().IsDarkMode() ? RGB(150, 150, 150) : RGB(140, 140, 140);
                        } else if (pcd->iSubItem == 0) {
                            pcd->clrText = Theme::Get().ClrTextPrimary();
                        } else {
                            pcd->clrText = Theme::Get().ClrTextSecondary();
                        }
                    }

                    if (pcd->iSubItem == 3 && row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                        int idx = pThis->m_filteredIndices[row];
                        const auto& item = pThis->m_allItems[idx];
                        if (item.isDrive) {
                            uint64_t freeBytes = 0, totalBytes = 0;
                            if (ShellUtils::GetDriveSpace(item.fullPath, freeBytes, totalBytes) && totalBytes > 0) {
                                HDC hdc = pcd->nmcd.hdc;
                                RECT rcSub;
                                ListView_GetSubItemRect(pThis->m_hwnd, row, 3, LVIR_BOUNDS, &rcSub);

                                // Draw drive space text
                                wchar_t spaceText[128];
                                StringCchPrintfW(spaceText, 128, L"%s 可用 / 共 %s",
                                                 Util::FormatBytes(freeBytes).c_str(),
                                                 Util::FormatBytes(totalBytes).c_str());
                                SetBkMode(hdc, TRANSPARENT);
                                SetTextColor(hdc, Theme::Get().ClrTextSecondary());
                                HFONT hFont = Theme::Get().GetUIFont(pThis->m_hwnd);
                                HGDIOBJ oldFont = SelectObject(hdc, hFont);

                                RECT textRc = rcSub;
                                textRc.bottom -= Theme::Get().Scale(7, pThis->m_hwnd);
                                DrawTextW(hdc, spaceText, -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                                // Draw mini capacity progress bar
                                RECT barRc = rcSub;
                                barRc.top = rcSub.bottom - Theme::Get().Scale(6, pThis->m_hwnd);
                                barRc.bottom = rcSub.bottom - Theme::Get().Scale(2, pThis->m_hwnd);
                                barRc.right -= Theme::Get().Scale(16, pThis->m_hwnd);
                                DrawDriveCapacityBar(hdc, barRc, freeBytes, totalBytes);

                                SelectObject(hdc, oldFont);
                                return CDRF_SKIPDEFAULT;
                            }
                        }
                    }
                    if (pThis->m_hFontText) {
                        SelectObject(pcd->nmcd.hdc, pThis->m_hFontText);
                    }
                    return CDRF_NEWFONT;
                }
                }
                return CDRF_DODEFAULT;
            }

            case NM_DBLCLK: {
                NMITEMACTIVATE* pia = (NMITEMACTIVATE*)lParam;
                if (pia->iItem < 0) {
                    pThis->GoUp();
                } else {
                    pThis->OnItemDoubleClicked(pia->iItem);
                }
                return 0;
            }

            case LVN_ITEMCHANGED: {
                NMLISTVIEW* pnlv = (NMLISTVIEW*)lParam;
                if (pnlv->uChanged & LVIF_STATE) {
                    if ((pnlv->uNewState ^ pnlv->uOldState) & LVIS_SELECTED) {
                        pThis->NotifyStatus();
                    }
                    if (pThis->m_viewMode == 1 || pThis->m_viewMode == 2 || pThis->m_viewMode == 3) {
                        if ((pnlv->uNewState ^ pnlv->uOldState) & (LVIS_SELECTED | LVIS_FOCUSED)) {
                            pThis->InvalidateItemCell(pnlv->iItem);
                        }
                    }
                    if (pnlv->uNewState & LVIS_SELECTED) {
                        if (pThis->onSelectionChanged) {
                            int row = pnlv->iItem;
                            if (row >= 0 && row < (int)pThis->m_filteredIndices.size()) {
                                int idx = pThis->m_filteredIndices[row];
                                pThis->onSelectionChanged(pThis->m_allItems[idx].fullPath);
                            }
                        }
                    }
                }
                break;
            }

            case LVN_COLUMNCLICK: {
                NMLISTVIEW* pnlv = (NMLISTVIEW*)lParam;
                if (pnlv->iSubItem >= 0 && pnlv->iSubItem < (int)pThis->m_activeColumns.size()) {
                    ColumnId colId = pThis->m_activeColumns[pnlv->iSubItem];
                    SortColumn clickedCol = SortColumn::Name;
                    switch (colId) {
                    case ColumnId::Name:         clickedCol = SortColumn::Name; break;
                    case ColumnId::DateModified: clickedCol = SortColumn::DateModified; break;
                    case ColumnId::Type:         clickedCol = SortColumn::Type; break;
                    case ColumnId::Size:         clickedCol = SortColumn::Size; break;
                    case ColumnId::DateCreated:  clickedCol = SortColumn::DateCreated; break;
                    case ColumnId::Attributes:   clickedCol = SortColumn::Attributes; break;
                    case ColumnId::Authors:      clickedCol = SortColumn::Authors; break;
                    case ColumnId::Title:        clickedCol = SortColumn::Title; break;
                    default:                     clickedCol = SortColumn::Name; break;
                    }

                    if (pThis->m_sortCol == clickedCol) {
                        pThis->SetSort(clickedCol, !pThis->m_sortAsc);
                    } else {
                        pThis->SetSort(clickedCol, true);
                    }
                }
                return 0;
            }
            }
        }
        break;
    }
    // All async list messages are posted directly to m_hwnd (ListSubclassProc).
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void FileListView::StartDragDrop(int itemIndex) {
    if (m_currentPath.empty() || m_currentPath == L"This PC" || m_currentPath == L"此电脑") {
        return;
    }

    ReleaseCapture();

    if (itemIndex >= 0 && itemIndex < (int)m_filteredIndices.size()) {
        UINT state = ListView_GetItemState(m_hwnd, itemIndex, LVIS_SELECTED);
        if (!(state & LVIS_SELECTED)) {
            ListView_SetItemState(m_hwnd, -1, 0, LVIS_SELECTED);
            ListView_SetItemState(m_hwnd, itemIndex, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        }
    }

    std::vector<std::wstring> sel = GetSelectedPaths();
    if (sel.empty() && itemIndex >= 0 && itemIndex < (int)m_filteredIndices.size()) {
        int idx = m_filteredIndices[itemIndex];
        sel.push_back(m_allItems[idx].fullPath);
    }

    std::vector<std::wstring> validPaths;
    for (const auto& p : sel) {
        if (PathFileExistsW(p.c_str()) || ShellUtils::IsVirtualShellPath(p)) {
            validPaths.push_back(p);
        }
    }
    if (validPaths.empty()) return;

    DWORD dwEffect = 0;
    HRESULT hr = ShellUtils::DoFileDragDrop(m_hwnd, m_currentPath, validPaths, &dwEffect);
    if (SUCCEEDED(hr) && dwEffect == DROPEFFECT_MOVE) {
        Refresh();
        SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, m_currentPath.c_str(), nullptr);
    }
    if (hr == DRAGDROP_S_DROP) {
        POINT ptCursor = { 0 };
        GetCursorPos(&ptCursor);
        HWND hDropWnd = WindowFromPoint(ptCursor);
        HWND hRoot = GetAncestor(m_hwnd, GA_ROOT);
        if (hRoot && (!hDropWnd || GetAncestor(hDropWnd, GA_ROOT) != hRoot)) {
            PostMessageW(hRoot, WM_APP + 210, 0, 0); // WM_QUICK_POPUP_AFTER_DROP
        }
    }
}
