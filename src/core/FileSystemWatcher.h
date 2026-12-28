#pragma once
#include "..\Common.h"

enum class WatcherState {
    Stopped,
    Starting,
    Running,
    Failed,
    Stopping
};

class FileSystemWatcher {
public:
    FileSystemWatcher();
    ~FileSystemWatcher();

    void Watch(const std::wstring& directory, HWND notifyWnd, UINT notifyMsg);
    void Stop();
    bool IsWatching() const {
        WatcherState s = GetState();
        return s == WatcherState::Starting || s == WatcherState::Running;
    }
    WatcherState GetState() const {
        return m_shared ? m_shared->state.load() : m_state.load();
    }

private:
    struct SharedState {
        std::atomic<WatcherState> state{ WatcherState::Stopped };
        std::atomic<bool> stopRequested{ false };
    };

    static void WatchWorker(std::wstring currentDir, HWND notifyWnd, UINT notifyMsg,
                            HANDLE hStopEvent, std::shared_ptr<SharedState> shared);

    std::wstring m_currentDir;
    HWND m_notifyWnd = nullptr;
    std::atomic<WatcherState> m_state{ WatcherState::Stopped };
    std::shared_ptr<SharedState> m_shared;
    std::thread m_thread;
    HANDLE m_hStopEvent = nullptr;
};
