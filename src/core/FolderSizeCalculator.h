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

    void RequestFolderSize(const std::wstring& folderPath, HWND notifyWnd, UINT notifyMsg);
    void CancelAll();

private:
    struct State {
        std::vector<std::wstring> queue;
        std::mutex queueLock;
        std::condition_variable cv;
        std::atomic<HWND> notifyWnd{ nullptr };
        std::atomic<UINT> notifyMsg{ 0 };
        std::atomic<bool> running{ true };
        std::atomic<bool> cancelCurrent{ false };
    };

    static void WorkerLoop(std::shared_ptr<State> state);
    static uint64_t CalculateRecursive(const std::wstring& path, const std::shared_ptr<State>& state);

    std::shared_ptr<State> m_state;
    std::thread m_workerThread;
};
