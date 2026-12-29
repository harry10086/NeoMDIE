#pragma once
#include "..\Common.h"
#include "..\core\DropTarget.h"
#include "..\core\FileSystemWatcher.h"
#include "..\core\FolderSizeCalculator.h"
#include "..\core\GestureEngine.h"
#include "..\core\ShellItem.h"


class FileListView {
public:
  struct SharedThumbBitmap {
    HBITMAP hbmp = nullptr;
    bool hasAlpha = false;
    ~SharedThumbBitmap() {
      if (hbmp) DeleteObject(hbmp);
    }
  };

  FileListView();
  ~FileListView();

  HWND Create(HWND hwndParent, int id);
  HWND GetHwnd() const { return m_hwnd; }

  bool NavigateTo(const std::wstring &path, bool recordHistory = true,
                  const PaneViewState *pRestoreState = nullptr);
  std::wstring GetCurrentPath() const { return m_currentPath; }

  void Refresh();
  void GoBack();
  void GoForward();
  void GoUp();

  bool CanGoBack() const { return m_historyIndex > 0; }
  bool CanGoForward() const {
    return m_historyIndex + 1 < (int)m_history.size();
  }
  const std::vector<std::wstring> &GetHistory() const { return m_history; }
  int GetHistoryIndex() const { return m_historyIndex; }
  void SetHistory(const std::vector<std::wstring> &history, int historyIndex) {
    m_history = history;
    m_historyIndex = historyIndex;
    m_historyStates.resize(m_history.size());
  }
  void ClearHistory(const std::wstring &initialPath) {
    m_history.clear();
    m_historyStates.clear();
    if (!initialPath.empty()) {
      m_history.push_back(initialPath);
      m_historyStates.push_back(PaneViewState{});
      m_historyIndex = 0;
    } else {
      m_historyIndex = -1;
    }
  }
  void SelectItemByPath(const std::wstring &path);

  void SetFilter(const std::wstring &query, bool subfolders = false,
                 bool matchCase = false);
  const std::wstring &GetFilterQuery() const { return m_filterQuery; }
  void SearchRecursive(const std::wstring &rootDir, const std::wstring &query,
                       bool matchCase);
  void SetViewMode(int mode, bool deferLoad = false); // 0: Details, 1: Extra Large, 2: Large, 3: Medium, 4: Small, 5: List, 6: Tiles, 7: Content
  int GetViewMode() const { return m_viewMode; }
  void SetShowHidden(bool show);
  void SetHideDotFiles(bool hide);
  void ApplyDensity(int density);
  void ApplyScale(int scale);
  void ApplyViewMetrics();
  int GetDesiredRowHeight() const;
  void SetCalcFolderSize(bool calc);
  void UpdateColumnsLanguage();
  void UpdateHeaderSortArrow();
  void UpdateHeaderCheckBox();
  void ApplyItemCheckBoxes();
  void ShowColumnHeaderMenu(POINT ptScreen);
  void RebuildColumns();
  void SaveColumnWidths();
  void ToggleColumn(ColumnId id);
  void ShowChooseColumnsDialog();
  const std::vector<ColumnId> &GetActiveColumns() const {
    return m_activeColumns;
  }
  void ApplyTheme();

  // Clipboard and file actions
  void CopySelected(bool isCut);
  void PasteToCurrent();
  void PasteShortcut();
  void DeleteSelected(bool permanent);
  void StartRename();
  void QueueSelectAndRename(const std::wstring& path);

  void SetSort(SortColumn col, bool ascending);
  void SetFoldersFirst(bool foldersFirst);
  bool IsFoldersFirst() const { return m_foldersFirst; }
  void ReSort();
  SortColumn GetSortColumn() const { return m_sortCol; }
  bool IsSortAscending() const { return m_sortAsc; }

  std::vector<std::wstring> GetSelectedPaths() const;
  void SelectAll();
  void InvertSelection();
  void ClearSelection();
  void SetSelectedPaths(const std::vector<std::wstring> &paths);
  PaneViewState GetViewState() const;
  void RestoreViewState(const PaneViewState &state);
  void NotifyStatus();

  void ScrollToTop();
  void ScrollToBottom();
  void ScrollPageUp();
  void ScrollPageDown();

  void UpdateLayout(int x, int y, int width, int height);

  // Callbacks
  std::function<void(const std::wstring &newPath)> onPathChanged;
  std::function<void(const std::wstring &selectedFile)> onSelectionChanged;
  std::function<void(int count, uint64_t totalSize)> onStatusUpdated;
  std::function<void(const std::wstring &statusText)> onStatusText;
  std::function<void(GestureAction action)> onGestureAction;
  std::function<void(int neoCmd, const std::wstring &path)> onCustomCommand;
  std::function<void()> onBeforeDelete;

private:
  static LRESULT CALLBACK ParentSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                             LPARAM lParam,
                                             UINT_PTR uIdSubclass,
                                             DWORD_PTR dwRefData);
  static LRESULT CALLBACK ListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                           LPARAM lParam, UINT_PTR uIdSubclass,
                                           DWORD_PTR dwRefData);
  static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                           LPARAM lParam, UINT_PTR uIdSubclass,
                                           DWORD_PTR dwRefData);
  static LRESULT CALLBACK HeaderSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                             LPARAM lParam,
                                             UINT_PTR uIdSubclass,
                                             DWORD_PTR dwRefData);

  void InitColumns();
  void ApplyFilter();
  void SortItems();
  void OnItemDoubleClicked(int itemIndex);
  void OnItemRightClicked(POINT ptScreen);
  void OnFolderSizeReady(FolderSizeResult *pRes);

  int HitTestItem(int x, int y);
  void InvalidateItemCell(int itemIndex);
  void KillRenameTimer();
  void FitColumnsToWidth(int paneWidth);
  bool m_columnsAutoScaled = false;
  bool m_isAutoFittingColumns = false;
  int m_renameTargetItem = -1;
  int m_hoverItem = -1;
  int m_layoutX = 0;
  int m_layoutY = 0;
  int m_layoutW = 0;
  int m_layoutH = 0;

  HWND m_hwndParent = nullptr;
  HWND m_hwnd = nullptr;
  int m_controlId = 0;

  std::wstring m_currentPath;
  std::vector<NeoShellItem> m_allItems;
  std::vector<int> m_filteredIndices;
  std::unordered_map<std::wstring, size_t> m_pathToItemIndex;
  bool m_pathIndexDirty = true;
  bool m_statusFlushPending = false;

  std::vector<std::wstring> m_history;
  std::vector<PaneViewState> m_historyStates;
  int m_historyIndex = -1;
  bool m_hasPendingRestore = false;
  PaneViewState m_pendingRestoreState;
  std::wstring m_pendingSelectPath;
  bool m_pendingRenameAfterSelect = false;

  std::wstring m_filterQuery;
  std::vector<ColumnId> m_activeColumns;
  SortColumn m_sortCol = SortColumn::Name;
  bool m_sortAsc = true;
  bool m_foldersFirst = true;
  bool m_showHidden = false;
  bool m_hideDotFiles = true;
  HFONT m_hFontText = nullptr;
  HFONT m_hFontRowMetric = nullptr;
  bool m_calcFolderSize = false;

  int m_dropHighlightItem = -1;
  bool m_iconDragPending = false;
  int m_iconDragItem = -1;
  POINT m_iconDragStartPt = { 0, 0 };
  bool m_iconDragDeselectOthersOnUp = false;
  bool m_preventRenameOnActivate = false;
  bool m_pendingRefreshAfterRename = false;
  bool m_imeComposing = false;
  ULONGLONG m_lastImeEndTick = 0;
  ULONGLONG m_lastDoubleClickTick = 0;
  ULONGLONG m_lastDirChangeRefreshTick = 0;
  void CaptureSelectionPaths(std::vector<std::wstring>& outSelected, std::wstring& outFocused) const;
  void RestoreSelectionPaths(const std::vector<std::wstring>& savedSelected, const std::wstring& savedFocused);
  std::wstring m_editInitialText;
  std::wstring m_typeSearchBuf;
  ULONGLONG m_typeSearchLastTick = 0;
  void HandleTypeSearchString(const std::wstring& input);
  DropTarget *m_pDropTarget = nullptr;
  void StartDragDrop(int itemIndex);

  FileSystemWatcher m_watcher;
  FolderSizeCalculator m_calcSize;
  GestureEngine m_gesture;

  int m_viewMode = 0;
  bool m_contentHasCol2 = false;
  std::shared_ptr<std::atomic<bool>> m_searchCancelToken;
  int m_searchGeneration = 0;
  bool m_searchFlushPending = false;
  std::thread m_searchThread;
  void CancelSearch();

  struct AsyncNavResult {
    int generation = 0;
    std::wstring path;
    bool success = false;
    std::vector<NeoShellItem> items;
    bool isRefresh = false;
    bool isSlowPath = false;
    PaneViewState savedState;
    std::vector<std::wstring> savedSelectedPaths;
    std::wstring savedFocusedPath;
  };

  struct LocalRefreshJob {
    std::atomic<bool> done{ false };
    std::thread worker;
  };
  std::vector<std::unique_ptr<LocalRefreshJob>> m_localRefreshJobs;
  void ReapLocalRefreshJobs(bool joinAll);

  std::atomic<int> m_navGeneration{0};
  bool m_isNavLoading = false;
  bool m_showNavLoadingCard = false;

  std::shared_ptr<std::atomic<int>> m_iconNavGeneration = std::make_shared<std::atomic<int>>(0);
  std::thread m_iconThread;
  void StartCustomIconLoader();
  void CancelCustomIconLoader();

  std::shared_ptr<std::atomic<int>> m_thumbNavGeneration = std::make_shared<std::atomic<int>>(0);
  std::thread m_thumbThread;
  void GetVisibleRowRange(int& outFirst, int& outLast) const;
  void ScheduleViewportRefresh();
  void StartThumbnailLoader();
  void CancelThumbnailLoader();
  void ClearThumbnails();
  std::shared_ptr<SharedThumbBitmap> GetThumbnail(const std::wstring& path, FILETIME modTime, uint64_t fileSize = 0);
  std::wstring GetDimensions(const std::wstring& path);

  // Custom Details-view scrollbar overlay state (keeps scrollbar cleanly below header bar)
  bool m_sbHover = false;
  bool m_sbTrackingLeave = false;
  bool m_sbDragging = false;
  int m_sbDragStartY = 0;
  int m_sbDragStartThumbY = 0;   // Screen-space thumbTop when drag began
  int m_sbDragThumbTopWin = -1;  // Window-relative thumbTop during drag (1:1 smooth tracking)

  static const UINT WM_NOTIFY_DIR_CHANGED = WM_APP + 101;
  static const UINT WM_NOTIFY_FOLDER_SIZE = WM_APP + 102;
  static const UINT WM_SEARCH_BATCH = WM_APP + 103;
  static const UINT WM_SEARCH_COMPLETE = WM_APP + 104;
  static const UINT WM_ASYNC_NAV_COMPLETE = WM_APP + 105;
  static const UINT WM_REFRESH_ICONS = WM_APP + 106;
  static const UINT WM_NOTIFY_THUMBNAIL_BATCH = WM_APP + 107;
};
