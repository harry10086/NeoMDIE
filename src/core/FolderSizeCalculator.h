#pragma once
#include "..\Common.h"

struct FolderSizeResult {
    std::wstring folderPath;
    uint64_t totalSize;
};

class FolderSizeCalculator {
public:
    FolderSizeCalculator();
    ~FolderSizeCalculator();

    void RequestFolderSize(const std::wstring& folderPath, HWND notifyWnd, UINT notifyMsg, FILETIME modTime = { 0, 0 });
    void CancelAll();

    static bool TryGetCachedSize(const std::wstring& folderPath, FILETIME modTime, uint64_t& outSize);
    static void ClearCache();

private:
    struct QueueItem {
        std::wstring path;
        FILETIME modTime{ 0, 0 };
    };
    struct State {
        std::vector<QueueItem> queue;
        std::mutex queueLock;
        std::condition_variable cv;
        std::atomic<HWND> notifyWnd{ nullptr };
        std::atomic<UINT> notifyMsg{ 0 };
        std::atomic<bool> running{ true };
        std::atomic<uint64_t> cancelGen{ 0 };
    };

    static void WorkerLoop(std::shared_ptr<State> state);
    static bool CalculateRecursive(const std::wstring& path, const std::shared_ptr<State>& state,
                                   uint64_t taskGen, int depth, uint64_t& outSize);

    std::shared_ptr<State> m_state;
    std::thread m_workerThread;
};
