#include "FileSystemWatcher.h"

namespace {

class UniqueHandle {
public:
    explicit UniqueHandle(HANDLE h = nullptr) : m_handle(h) {}
    ~UniqueHandle() { Reset(); }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept : m_handle(other.Release()) {}
    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) Reset(other.Release());
        return *this;
    }

    HANDLE Get() const { return m_handle; }
    bool IsValid() const { return m_handle != nullptr && m_handle != INVALID_HANDLE_VALUE; }

    HANDLE Release() {
        HANDLE h = m_handle;
        m_handle = nullptr;
        return h;
    }

    void Reset(HANDLE h = nullptr) {
        if (m_handle != nullptr && m_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(m_handle);
        }
        m_handle = h;
    }

private:
    HANDLE m_handle = nullptr;
};

} // namespace

FileSystemWatcher::FileSystemWatcher() {
}

FileSystemWatcher::~FileSystemWatcher() {
    Stop();
}

void FileSystemWatcher::Watch(const std::wstring& directory, HWND notifyWnd, UINT notifyMsg) {
    WatcherState curState = m_shared ? m_shared->state.load() : WatcherState::Stopped;
    bool activeSame = (curState == WatcherState::Starting || curState == WatcherState::Running) &&
                      m_currentDir == directory && m_notifyWnd == notifyWnd;
    if (activeSame) {
        return;
    }
    Stop();

    if (directory.empty() || directory == L"此电脑" || directory == L"This PC" ||
        _wcsicmp(directory.c_str(), L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") == 0 ||
        (directory.length() >= 2 && directory[0] == L'\\' && directory[1] == L'\\')) {
        return;
    }

    HANDLE hStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!hStop) {
        m_state.store(WatcherState::Failed);
        return;
    }

    m_hStopEvent = hStop;
    m_currentDir = directory;
    m_notifyWnd = notifyWnd;
    m_shared = std::make_shared<SharedState>();
    m_shared->state.store(WatcherState::Starting);
    m_state.store(WatcherState::Starting);

    auto shared = m_shared;
    try {
        m_thread = std::thread([directory, notifyWnd, notifyMsg, hStop, shared]() {
            WatchWorker(directory, notifyWnd, notifyMsg, hStop, shared);
        });
    } catch (...) {
        CloseHandle(m_hStopEvent);
        m_hStopEvent = nullptr;
        m_shared.reset();
        m_currentDir.clear();
        m_notifyWnd = nullptr;
        m_state.store(WatcherState::Failed);
    }
}

void FileSystemWatcher::Stop() {
    if (m_shared) {
        m_shared->state.store(WatcherState::Stopping);
        m_shared->stopRequested.store(true);
    }
    m_state.store(WatcherState::Stopping);

    if (m_hStopEvent) {
        SetEvent(m_hStopEvent);
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    if (m_hStopEvent) {
        CloseHandle(m_hStopEvent);
        m_hStopEvent = nullptr;
    }

    m_shared.reset();
    m_currentDir.clear();
    m_notifyWnd = nullptr;
    m_state.store(WatcherState::Stopped);
}

void FileSystemWatcher::WatchWorker(std::wstring currentDir, HWND notifyWnd, UINT notifyMsg,
                                    HANDLE hStopEvent, std::shared_ptr<SharedState> shared) {
    if (!hStopEvent || !shared || shared->stopRequested.load()) {
        if (shared) shared->state.store(WatcherState::Stopped);
        return;
    }

    UniqueHandle hDir(CreateFileW(
        currentDir.c_str(), FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr));

    if (!hDir.IsValid()) {
        shared->state.store(WatcherState::Failed);
        return;
    }

    UniqueHandle hIoEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!hIoEvent.IsValid()) {
        shared->state.store(WatcherState::Failed);
        return;
    }

    shared->state.store(WatcherState::Running);

    OVERLAPPED overlapped = { 0 };
    overlapped.hEvent = hIoEvent.Get();

    alignas(DWORD) BYTE buffer[4096];
    DWORD bytesReturned = 0;

    bool failed = false;
    while (!shared->stopRequested.load()) {
        ResetEvent(overlapped.hEvent);
        bytesReturned = 0;

        BOOL success = ReadDirectoryChangesW(
            hDir.Get(), buffer, sizeof(buffer), FALSE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
            FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
            &bytesReturned, &overlapped, nullptr
        );

        DWORD err = success ? ERROR_SUCCESS : GetLastError();
        if (!success && err != ERROR_IO_PENDING) {
            failed = true;
            break;
        }

        // On overlapped handles, ReadDirectoryChangesW returns TRUE when successfully queued
        // (with hIoEvent UNSIGNALED until a change actually occurs) OR FALSE with ERROR_IO_PENDING.
        // ALWAYS wait on handles[0] (stop) and handles[1] (hIoEvent) — never treat unsignaled TRUE as completed!
        bool ioCompleted = false;
        HANDLE handles[2] = { hStopEvent, overlapped.hEvent };
        DWORD waitResult = WaitForMultipleObjects(2, handles, FALSE, INFINITE);

        if (waitResult == WAIT_OBJECT_0 || shared->stopRequested.load()) {
            // Cancel the pending overlapped request and WAIT until kernel finishes touching
            // overlapped/buffer before unwinding stack variables and closing handles!
            CancelIoEx(hDir.Get(), &overlapped);
            DWORD dummyBytes = 0;
            GetOverlappedResult(hDir.Get(), &overlapped, &dummyBytes, TRUE);
            break;
        } else if (waitResult == WAIT_OBJECT_0 + 1) {
            DWORD transferred = 0;
            if (!GetOverlappedResult(hDir.Get(), &overlapped, &transferred, FALSE)) {
                DWORD resErr = GetLastError();
                if (resErr != ERROR_OPERATION_ABORTED) {
                    failed = true;
                }
                break;
            }
            ioCompleted = true;
        } else {
            failed = true;
            break;
        }

        if (ioCompleted) {
            if (!shared->stopRequested.load() && notifyWnd && IsWindow(notifyWnd)) {
                PostMessageW(notifyWnd, notifyMsg, 0, 0);
            }
            // Brief debounce to coalesce burst writes; wake immediately on stop.
            if (WaitForSingleObject(hStopEvent, 250) == WAIT_OBJECT_0 || shared->stopRequested.load()) {
                break;
            }
        }
    }

    shared->state.store(failed ? WatcherState::Failed : WatcherState::Stopped);
}
