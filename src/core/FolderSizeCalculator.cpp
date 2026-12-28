#include "FolderSizeCalculator.h"
#include <algorithm>
#include <list>
#include <unordered_map>

namespace {

struct SizeCacheEntry {
    uint64_t size = 0;
    FILETIME modTime{ 0, 0 };
    ULONGLONG cachedTick = 0;
    std::list<std::wstring>::iterator lruIt;
};

static constexpr size_t kMaxSizeCacheEntries = 256;
static constexpr ULONGLONG kSizeCacheTtlMs = 60000;

static std::mutex s_cacheMutex;
static std::list<std::wstring> s_cacheLru;
static std::unordered_map<std::wstring, SizeCacheEntry> s_cacheMap;

static std::wstring NormalizeCacheKey(const std::wstring& path) {
    std::wstring key = Util::NormalizePath(path);
    for (auto& ch : key) ch = (wchar_t)towlower(ch);
    return key;
}

static void PutCachedSize(const std::wstring& folderPath, FILETIME modTime, uint64_t totalSize) {
    if (modTime.dwLowDateTime == 0 && modTime.dwHighDateTime == 0) return;
    std::wstring key = NormalizeCacheKey(folderPath);
    ULONGLONG now = GetTickCount64();

    std::lock_guard<std::mutex> lock(s_cacheMutex);
    auto it = s_cacheMap.find(key);
    if (it != s_cacheMap.end()) {
        it->second.size = totalSize;
        it->second.modTime = modTime;
        it->second.cachedTick = now;
        s_cacheLru.splice(s_cacheLru.begin(), s_cacheLru, it->second.lruIt);
        return;
    }
    s_cacheLru.push_front(key);
    s_cacheMap[key] = { totalSize, modTime, now, s_cacheLru.begin() };
    while (s_cacheMap.size() > kMaxSizeCacheEntries && !s_cacheLru.empty()) {
        const std::wstring& oldest = s_cacheLru.back();
        s_cacheMap.erase(oldest);
        s_cacheLru.pop_back();
    }
}

} // namespace

bool FolderSizeCalculator::TryGetCachedSize(const std::wstring& folderPath, FILETIME modTime, uint64_t& outSize) {
    if (folderPath.empty() || (modTime.dwLowDateTime == 0 && modTime.dwHighDateTime == 0)) return false;
    std::wstring key = NormalizeCacheKey(folderPath);
    ULONGLONG now = GetTickCount64();

    std::lock_guard<std::mutex> lock(s_cacheMutex);
    auto it = s_cacheMap.find(key);
    if (it == s_cacheMap.end()) return false;
    if (it->second.modTime.dwLowDateTime != modTime.dwLowDateTime ||
        it->second.modTime.dwHighDateTime != modTime.dwHighDateTime ||
        (now - it->second.cachedTick) > kSizeCacheTtlMs) {
        s_cacheLru.erase(it->second.lruIt);
        s_cacheMap.erase(it);
        return false;
    }
    s_cacheLru.splice(s_cacheLru.begin(), s_cacheLru, it->second.lruIt);
    outSize = it->second.size;
    return true;
}

void FolderSizeCalculator::ClearCache() {
    std::lock_guard<std::mutex> lock(s_cacheMutex);
    s_cacheMap.clear();
    s_cacheLru.clear();
}

FolderSizeCalculator::FolderSizeCalculator() {
    m_state = std::make_shared<State>();
    m_workerThread = std::thread(&FolderSizeCalculator::WorkerLoop, m_state);
}

FolderSizeCalculator::~FolderSizeCalculator() {
    if (m_state) {
        m_state->cancelGen.fetch_add(1);
        m_state->running.store(false);
        m_state->notifyWnd.store(nullptr);
        {
            std::lock_guard<std::mutex> lock(m_state->queueLock);
            m_state->queue.clear();
        }
        m_state->cv.notify_all();
    }
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
}

void FolderSizeCalculator::CancelAll() {
    if (!m_state) return;
    m_state->cancelGen.fetch_add(1);
    std::lock_guard<std::mutex> lock(m_state->queueLock);
    m_state->queue.clear();
}

void FolderSizeCalculator::RequestFolderSize(const std::wstring& folderPath, HWND notifyWnd, UINT notifyMsg, FILETIME modTime) {
    if (!m_state || folderPath.empty()) return;
    m_state->notifyWnd.store(notifyWnd);
    m_state->notifyMsg.store(notifyMsg);

    std::lock_guard<std::mutex> lock(m_state->queueLock);
    auto it = std::find_if(m_state->queue.begin(), m_state->queue.end(),
        [&folderPath](const QueueItem& q) { return _wcsicmp(q.path.c_str(), folderPath.c_str()) == 0; });
    if (it == m_state->queue.end()) {
        m_state->queue.push_back({ folderPath, modTime });
        m_state->cv.notify_one();
    }
}

bool FolderSizeCalculator::CalculateRecursive(const std::wstring& path, const std::shared_ptr<State>& state,
                                              uint64_t taskGen, int depth, uint64_t& outSize) {
    static constexpr int kMaxRecursionDepth = 64;
    outSize = 0;
    if (!state || !state->running.load() || state->cancelGen.load() != taskGen) {
        return false;
    }
    if (depth > kMaxRecursionDepth) {
        return true; // Stop descending without failing the parent folder's subtotal
    }

    uint64_t total = 0;
    std::wstring normBase = Util::NormalizePath(path);
    std::wstring searchPath = normBase + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileExW(searchPath.c_str(), FindExInfoBasic, &fd,
                                    FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);

    if (hFind == INVALID_HANDLE_VALUE) {
        // Return false only for the root folder so unreadable targets are never misreported as 0 bytes.
        return depth > 0;
    }

    std::vector<std::wstring> subdirs;

    do {
        if (!state->running.load() || state->cancelGen.load() != taskGen) {
            FindClose(hFind);
            return false;
        }
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                subdirs.push_back(normBase + L"\\" + fd.cFileName);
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
        if (!state->running.load() || state->cancelGen.load() != taskGen) {
            return false;
        }
        uint64_t subSize = 0;
        if (!CalculateRecursive(sub, state, taskGen, depth + 1, subSize)) {
            return false;
        }
        total += subSize;
    }

    outSize = total;
    return true;
}

void FolderSizeCalculator::WorkerLoop(std::shared_ptr<State> state) {
    while (state->running.load()) {
        QueueItem target;
        uint64_t taskGen = 0;
        {
            std::unique_lock<std::mutex> lock(state->queueLock);
            state->cv.wait(lock, [&state]() { return !state->running.load() || !state->queue.empty(); });
            if (!state->running.load()) break;

            target = std::move(state->queue.front());
            state->queue.erase(state->queue.begin());
            taskGen = state->cancelGen.load();
        }

        uint64_t size = 0;
        bool ok = CalculateRecursive(target.path, state, taskGen, 0, size);
        HWND hwnd = state->notifyWnd.load();
        UINT msg = state->notifyMsg.load();
        if (ok && state->running.load() && state->cancelGen.load() == taskGen) {
            PutCachedSize(target.path, target.modTime, size);
            if (hwnd && IsWindow(hwnd)) {
                FolderSizeResult* pRes = new FolderSizeResult{ target.path, size };
                if (!PostMessageW(hwnd, msg, 0, (LPARAM)pRes)) {
                    delete pRes;
                }
            }
        }
    }
}
