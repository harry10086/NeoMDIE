#include "FolderSizeCalculator.h"
#include <algorithm>

FolderSizeCalculator::FolderSizeCalculator() {
    m_state = std::make_shared<State>();
    m_workerThread = std::thread(&FolderSizeCalculator::WorkerLoop, m_state);
}

FolderSizeCalculator::~FolderSizeCalculator() {
    if (m_state) {
        m_state->cancelCurrent = true;
        m_state->running = false;
        m_state->notifyWnd = nullptr;
        {
            std::lock_guard<std::mutex> lock(m_state->queueLock);
            m_state->queue.clear();
        }
        m_state->cv.notify_all();
    }
    if (m_workerThread.joinable()) {
        m_workerThread.detach();
    }
}

void FolderSizeCalculator::CancelAll() {
    if (!m_state) return;
    m_state->cancelCurrent = true;
    std::lock_guard<std::mutex> lock(m_state->queueLock);
    m_state->queue.clear();
}

void FolderSizeCalculator::RequestFolderSize(const std::wstring& folderPath, HWND notifyWnd, UINT notifyMsg) {
    if (!m_state || folderPath.empty()) return;
    m_state->notifyWnd = notifyWnd;
    m_state->notifyMsg = notifyMsg;

    std::lock_guard<std::mutex> lock(m_state->queueLock);
    if (std::find(m_state->queue.begin(), m_state->queue.end(), folderPath) == m_state->queue.end()) {
        m_state->queue.push_back(folderPath);
        m_state->cv.notify_one();
    }
}

uint64_t FolderSizeCalculator::CalculateRecursive(const std::wstring& path, const std::shared_ptr<State>& state) {
    if (!state || state->cancelCurrent || !state->running) return 0;

    uint64_t total = 0;
    std::wstring searchPath = Util::NormalizePath(path) + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileExW(searchPath.c_str(), FindExInfoBasic, &fd,
                                    FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);

    if (hFind == INVALID_HANDLE_VALUE) return 0;

    std::vector<std::wstring> subdirs;

    do {
        if (state->cancelCurrent || !state->running) {
            FindClose(hFind);
            return 0;
        }
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                subdirs.push_back(Util::NormalizePath(path) + L"\\" + fd.cFileName);
            }
        } else {
            ULARGE_INTEGER uli;
            uli.LowPart = fd.nFileSizeLow;
            uli.HighPart = fd.nFileSizeHigh;
            total += uli.QuadPart;
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);

    for (const auto& sub : subdirs) {
        if (state->cancelCurrent || !state->running) {
            return 0;
        }
        total += CalculateRecursive(sub, state);
    }

    return total;
}

void FolderSizeCalculator::WorkerLoop(std::shared_ptr<State> state) {
    while (state->running) {
        std::wstring targetPath;
        {
            std::unique_lock<std::mutex> lock(state->queueLock);
            state->cv.wait(lock, [&state]() { return !state->running || !state->queue.empty(); });
            if (!state->running) break;

            targetPath = std::move(state->queue.front());
            state->queue.erase(state->queue.begin());
            state->cancelCurrent = false;
        }

        uint64_t size = CalculateRecursive(targetPath, state);
        HWND hwnd = state->notifyWnd.load();
        UINT msg = state->notifyMsg.load();
        if (!state->cancelCurrent && state->running && hwnd && IsWindow(hwnd)) {
            FolderSizeResult* pRes = new FolderSizeResult{ targetPath, size };
            if (!PostMessageW(hwnd, msg, 0, (LPARAM)pRes)) {
                delete pRes;
            }
        }
    }
}
