#pragma once
#include "ShellItem.h"

enum NeoMDIECommand {
    CMD_NEOMDIE_OPEN_NEW_TAB = 0x7101,
    CMD_NEOMDIE_OPEN_SPLIT   = 0x7102,
    CMD_NEOMDIE_COPY_PATH    = 0x7103,
    CMD_NEOMDIE_TERMINAL     = 0x7104,
    CMD_NEOMDIE_POWERSHELL   = 0x7105,
    CMD_NEOMDIE_CMD          = 0x7106,
    CMD_NEOMDIE_ADD_LINKS    = 0x7107,
    CMD_NEOMDIE_SETTINGS     = 0x7108,
    CMD_NEOMDIE_OPEN_BG_TAB  = 0x7109,
    CMD_NEOMDIE_OPEN_EXPLORER= 0x710A,
    CMD_NEOMDIE_PIN_QUICKACCESS   = 0x710B,
    CMD_NEOMDIE_UNPIN_QUICKACCESS = 0x710C,
    CMD_NEOMDIE_RESET_QUICKACCESS = 0x710D,

    // Background view modes (contiguous 0x7110 - 0x7117)
    CMD_BG_VIEW_DETAILS      = 0x7110,
    CMD_BG_VIEW_XLARGE       = 0x7111,
    CMD_BG_VIEW_LARGE        = 0x7112,
    CMD_BG_VIEW_MEDIUM       = 0x7113,
    CMD_BG_VIEW_SMALL        = 0x7114,
    CMD_BG_VIEW_LIST         = 0x7115,
    CMD_BG_VIEW_TILES        = 0x7116,
    CMD_BG_VIEW_CONTENT      = 0x7117,
    CMD_BG_VIEW_ITEM_CHECKBOXES = 0x7118,

    // Background sort by
    CMD_BG_SORT_NAME         = 0x7120,
    CMD_BG_SORT_DATE         = 0x7121,
    CMD_BG_SORT_TYPE         = 0x7122,
    CMD_BG_SORT_SIZE         = 0x7123,
    CMD_BG_SORT_ASCENDING    = 0x7124,
    CMD_BG_SORT_DESCENDING   = 0x7125,
    CMD_BG_SORT_FOLDERS_FIRST= 0x7126,
    CMD_BG_SORT_FILES_FIRST  = 0x7127,

    // Background actions
    CMD_BG_REFRESH           = 0x7130,
    CMD_BG_PASTE             = 0x7131,
    CMD_BG_PASTE_SHORTCUT    = 0x7132,
    CMD_BG_UNDO              = 0x7133,
    CMD_BG_PROPERTIES        = 0x7134,
    CMD_BG_NEW_FOLDER        = 0x7135,
    CMD_BG_NEW_FILE          = 0x7136,
    CMD_BG_NEW_MD            = 0x7137,
    CMD_BG_NEW_CSV           = 0x7138,
    CMD_BG_NEW_RTF           = 0x7139,
    CMD_BG_NEW_SHORTCUT      = 0x713A,

    // Folder icon customization (0x7140 - 0x7149)
    CMD_FOLDER_ICON_DIALOG     = 0x7140,
    CMD_FOLDER_ICON_RESTORE    = 0x7141,
    CMD_FOLDER_ICON_COLOR_BASE = 0x7142,
    CMD_FOLDER_ICON_COLOR_MAX  = 0x7149,

    // This PC network & media server commands (0x7150 - 0x7153)
    CMD_THISPC_MAP_DRIVE        = 0x7150,
    CMD_THISPC_DISCONNECT_DRIVE = 0x7151,
    CMD_THISPC_ADD_NET_LOC      = 0x7152,
    CMD_THISPC_MEDIA_SERVER     = 0x7153,

    // Dynamic ShellNew commands
    CMD_BG_NEW_DYNAMIC_BASE  = 0x7200,
    CMD_BG_NEW_DYNAMIC_MAX   = 0x72FF
};

enum class ShellNewAction {
    NullFile,
    FileName,
    Data,
    Command
};

struct ShellNewItem {
    std::wstring ext;
    std::wstring menuText;
    std::wstring defaultName;
    ShellNewAction action = ShellNewAction::NullFile;
    std::wstring templatePath;
    std::vector<BYTE> data;
    std::wstring command;
    HBITMAP hBitmap = nullptr;
};

namespace ShellUtils {
    void Initialize();
    HIMAGELIST GetSystemImageList(int shilType);
    HIMAGELIST GetSystemImageList(bool large = false);

    // ShellNew template management
    const std::vector<ShellNewItem>& GetShellNewItems();
    void ReloadShellNewItems();
    bool CreateShellNewFile(const ShellNewItem& item, const std::wstring& targetDir, std::wstring& outCreatedPath);
    HBITMAP GetShellNewFolderBitmap();
    HBITMAP GetShellNewShortcutBitmap();
    HBITMAP GetShellNewMdBitmap();
    HBITMAP GetShellNewTextBitmap();

    int GetItemIconIndex(const std::wstring& path, DWORD attr, bool isFolder, bool fastOnly = false);
    int GetCustomPathIcon(const std::wstring& path);
    std::wstring GetItemTypeName(const std::wstring& path, DWORD attr);
    std::wstring GetItemInfoTip(const std::wstring& path, bool isFolder, uint64_t size, FILETIME modifiedTime, const std::wstring& typeName, bool isSizeCalculated);

    // Shell Thumbnail extraction (supports images, videos, media folders with album art, PDFs, etc.)
    HBITMAP GetThumbnail(const std::wstring& path, int size = 256);
    bool CanHaveThumbnail(const std::wstring& ext);

    bool IsWslPath(const std::wstring& path);
    bool IsVirtualShellPath(const std::wstring& path);
    bool IsValidDirectory(const std::wstring& path);
    int GetLinuxIconIndex();
    std::vector<NeoShellItem> EnumerateWslDistros();

    std::wstring PidlToHex(PCIDLIST_ABSOLUTE pidl);
    PIDLIST_ABSOLUTE HexToPidl(const std::wstring& hex);
    IShellItem* CreateShellItemFromPathOrPidl(const std::wstring& path);
    bool EnumerateShellNamespace(const std::wstring& path, bool showHidden, std::vector<NeoShellItem>& outItems, bool hideDotFiles = false);
    bool GetCachedShellNamespace(const std::wstring& path, bool showHidden, std::vector<NeoShellItem>& outItems, bool hideDotFiles = false);
    void InvalidateVirtualShellCache(const std::wstring& path = L"");
    std::wstring GetVirtualItemDisplayName(const std::wstring& path, bool fullPath = false);
    bool IsSystemSettingsOrControlPanel(const std::wstring& arg);

    bool EnumerateDirectory(const std::wstring& path, bool showHidden, std::vector<NeoShellItem>& outItems, bool hideDotFiles = false);
    void EnumerateDrives(std::vector<NeoShellItem>& outDrives, bool includeVirtualDevices = true);
    void EnumerateVirtualDevices(std::vector<NeoShellItem>& outDevices);
    void ClearDriveIconCache();
    void ClearFileIconCache();

    bool OpenItem(HWND hwnd, const std::wstring& path);
    bool ShowItemProperties(HWND hwnd, const std::wstring& path);
    struct ShellContextMenuHandlerInfo {
        std::wstring clsid;   // Uppercase GUID with braces "{...}" or "SHELL:<verb>"
        std::wstring name;    // Display/registry name (e.g. "7-Zip", "WinRAR", "Bandizip")
        std::wstring dllPath; // Resolved InprocServer32 DLL path or command line
        std::wstring scope;   // Localized scope summary (Files / Folders)
        bool forFiles = false;
        bool forFolders = false;
    };
    std::vector<ShellContextMenuHandlerInfo> EnumerateInstalledContextMenuHandlers();
    void InvalidateContextMenuHandlerCache();
    bool SyncSystemShellExtensionsBlocked(const std::vector<std::wstring>& blacklistIds, bool enable);

    bool ShowContextMenu(HWND hwnd, const std::vector<std::wstring>& paths, POINT ptScreen, std::function<void(int neoCmd, const std::wstring& path)> onCustomCommand = nullptr);
    bool ShowBackgroundContextMenu(HWND hwnd, const std::wstring& currentDir, POINT ptScreen, int currentViewMode = 0, int currentSortCol = 0, bool sortAsc = true, bool foldersFirst = true, std::function<void(int neoCmd, const std::wstring& currentDir)> onCustomCommand = nullptr);

    // Clipboard & File Operations
    bool CopyFilesToClipboard(HWND hwnd, const std::vector<std::wstring>& paths, bool isCut);
    bool PasteFilesFromClipboard(HWND hwnd, const std::wstring& destDir);
    bool PasteShortcut(HWND hwnd, const std::wstring& destDir);
    bool DeleteFiles(HWND hwnd, const std::vector<std::wstring>& paths, bool permanent);
    bool RenameItem(HWND hwnd, const std::wstring& oldPath, const std::wstring& newName);
    bool CreateNewFolder(HWND hwnd, const std::wstring& parentDir, const std::wstring& baseName, std::wstring& outNewPath);
    bool CanPasteFromClipboard();
    bool GetDriveSpace(const std::wstring& drivePath, uint64_t& outFreeBytes, uint64_t& outTotalBytes);
    bool IsPathCut(const std::wstring& path);
    bool HasCutFiles();
    void BlendRectWithColor(HDC hdc, const RECT& rc, COLORREF clr, BYTE alpha);
    bool CopyOrMoveFiles(HWND hwndOwner, const std::wstring& destDir, const std::vector<std::wstring>& srcFiles, bool isMove);
    bool HasActiveFileOperations();
    void CancelAllFileOperations();
    bool WaitForActiveFileOperations(DWORD timeoutMs);

    // Undo Operations
    bool ExecuteUndo(HWND hwnd);
    void RecordRename(const std::wstring& oldPath, const std::wstring& newPath);
    void RecordCreate(const std::wstring& createdPath);
    void RecordCopy(const std::vector<std::wstring>& createdPaths);
    void RecordMove(const std::vector<std::pair<std::wstring, std::wstring>>& movedPairs);
    bool CanUndo();

    void LaunchTerminal(const std::wstring& dir);
    void LaunchPowerShell(const std::wstring& dir);
    void LaunchCmd(const std::wstring& dir);
    void LaunchVSCode(const std::wstring& dir);
    void OpenInExplorer(const std::wstring& path);

    void CopyToClipboard(const std::wstring& text);
    std::wstring GetParentPath(const std::wstring& path);
    std::wstring GetDisplayName(const std::wstring& path);
    bool CreateShortcut(const std::wstring& shortcutPath, const std::wstring& targetPath, const std::wstring& args = L"", const std::wstring& desc = L"");

    // Drag & Drop
    IDataObject* CreateFileDataObject(HWND hwnd, const std::wstring& currentDir, const std::vector<std::wstring>& paths);
    HRESULT DoFileDragDrop(HWND hwnd, const std::wstring& currentDir, const std::vector<std::wstring>& paths, DWORD* pdwEffectOut);

    // Replace Windows Explorer
    bool IsExplorerReplaced();
    bool SetExplorerReplaced(bool enable);
    void CheckForUpdates(HWND hwndParent);

    // Network Drive & Media Server native Windows dialogs
    bool MapNetworkDriveDialog(HWND hwnd);
    bool DisconnectNetworkDriveDialog(HWND hwnd);
    void AddNetworkLocationWizard(HWND hwnd);
    void ConnectMediaServerDialog(HWND hwnd);
}
