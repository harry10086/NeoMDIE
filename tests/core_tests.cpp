#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <fstream>
#include <atomic>
#include <filesystem>

#include "Common.h"
#include "core/Config.h"
#include "core/ShellItem.h"
#include "core/FileSystemWatcher.h"
#include "core/FolderSizeCalculator.h"

namespace fs = std::filesystem;

static int g_passed = 0;
static int g_failed = 0;

static void Check(bool cond, const char* name, const char* detail = "") {
    if (cond) {
        std::printf("[PASS] %s\n", name);
        ++g_passed;
    } else {
        std::printf("[FAIL] %s %s\n", name, detail);
        ++g_failed;
    }
}

static constexpr UINT WM_TEST_DIR_CHANGED = WM_APP + 101;
static constexpr UINT WM_TEST_FOLDER_SIZE = WM_APP + 102;

struct MsgState {
    int dirChangedCount = 0;
    std::vector<std::pair<std::wstring, uint64_t>> sizeResults;
};

static LRESULT CALLBACK TestWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = (MsgState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lParam;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    if (st) {
        if (msg == WM_TEST_DIR_CHANGED) {
            ++st->dirChangedCount;
            return 0;
        }
        if (msg == WM_TEST_FOLDER_SIZE) {
            auto* pRes = (FolderSizeResult*)lParam;
            if (pRes) {
                st->sizeResults.emplace_back(pRes->folderPath, pRes->totalSize);
                delete pRes;
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void PumpMessagesFor(DWORD ms) {
    DWORD start = GetTickCount();
    while (GetTickCount() - start < ms) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(15);
    }
}

static bool WriteBytesFile(const fs::path& p, size_t n) {
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    std::string buf(n, 'A');
    ofs.write(buf.data(), (std::streamsize)buf.size());
    return ofs.good();
}

static FILETIME MakeFileTime(uint64_t ticks) {
    FILETIME ft;
    ft.dwLowDateTime = (DWORD)(ticks & 0xFFFFFFFFULL);
    ft.dwHighDateTime = (DWORD)(ticks >> 32);
    return ft;
}

int wmain() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"NeoMDIE_CoreTestMsgWnd";
    RegisterClassExW(&wc);

    MsgState st;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Test", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hInst, &st);
    Check(hwnd != nullptr, "Create message-only test window");

    // -------------------------------------------------------------------------
    // 1. Util (Common.h) tests
    // -------------------------------------------------------------------------
    {
        Check(Util::Utf8ToWide(Util::WideToUtf8(L"")).empty(), "Util UTF-8 round-trip empty string");
        const std::wstring sample = L"NeoMDIE 中文测试 path/file_123.txt";
        Check(Util::Utf8ToWide(Util::WideToUtf8(sample)) == sample, "Util UTF-8 round-trip ASCII + CJK");

        Check(Util::FormatBytes(0) == L"0 B", "Util FormatBytes(0) == '0 B'");
        Check(Util::FormatBytes(512) == L"512 B", "Util FormatBytes(512) == '512 B'");
        Check(Util::FormatBytes(1024) == L"1.0 KB", "Util FormatBytes(1024) == '1.0 KB'");
        Check(Util::FormatBytes(1536 * 1024) == L"1.5 MB", "Util FormatBytes(1.5 MB)");
        Check(Util::FormatBytes(2ULL * 1024 * 1024 * 1024) == L"2.0 GB", "Util FormatBytes(2.0 GB)");

        FILETIME zeroFt = { 0, 0 };
        Check(Util::FormatFileTime(zeroFt).empty(), "Util FormatFileTime(0) is empty");
        Check(!Util::FormatFileTime(MakeFileTime(133500000000000000ULL)).empty(), "Util FormatFileTime(valid) non-empty");

        Check(Util::FormatAttributes(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_ARCHIVE) == L"RHA",
              "Util FormatAttributes(R|H|A) == 'RHA'");

        Check(Util::NormalizePath(L"C:/Users/Test/") == L"C:\\Users\\Test", "Util NormalizePath slashes & trailing slash");
        Check(Util::NormalizePath(L"C:\\") == L"C:\\", "Util NormalizePath preserves drive root backslash");
        Check(Util::NormalizePath(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") == L"This PC", "Util NormalizePath This PC CLSID");
        Check(Util::NormalizePath(L"wsl$\\Ubuntu") == L"\\\\wsl.localhost\\Ubuntu", "Util NormalizePath wsl$ prefix");
        Check(Util::NormalizePath(L"shell:pidl:ABCD") == L"shell:pidl:ABCD", "Util NormalizePath preserves shell:pidl:");

        wchar_t winDir[MAX_PATH] = { 0 };
        GetWindowsDirectoryW(winDir, MAX_PATH);
        std::wstring expanded = Util::NormalizePath(L"\"%WINDIR%\\System32\"");
        std::wstring expected = std::wstring(winDir) + L"\\System32";
        Check(_wcsicmp(expanded.c_str(), expected.c_str()) == 0, "Util NormalizePath expands %WINDIR% and strips quotes");

        Check(Util::CombinePath(L"C:\\Dir", L"a.txt") == L"C:\\Dir\\a.txt", "Util CombinePath without trailing slash");
        Check(Util::CombinePath(L"C:\\Dir\\", L"a.txt") == L"C:\\Dir\\a.txt", "Util CombinePath with trailing slash");
        Check(Util::CombinePath(L"", L"a.txt") == L"a.txt", "Util CombinePath empty dir");
    }

    // -------------------------------------------------------------------------
    // 2. Config helpers (Config.h) tests
    // -------------------------------------------------------------------------
    {
        Check(Config::NormalizeFolderKey(L"C:") == L"c:\\", "Config NormalizeFolderKey drive letter");
        Check(Config::NormalizeFolderKey(L"D:\\Work\\Project\\") == L"d:\\work\\project", "Config NormalizeFolderKey lowercase & trim");
        Check(Config::NormalizeFolderKey(L"此电脑") == L"this pc", "Config NormalizeFolderKey Chinese This PC");
        Check(Config::NormalizeFolderKey(L"This PC") == L"this pc", "Config NormalizeFolderKey English This PC");
        Check(Config::NormalizeFolderKey(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") == L"this pc", "Config NormalizeFolderKey This PC CLSID");

        TargetActionConfig tac;
        Check(tac.ResolveAction(ActionTrigger::None) == WindowAction::None, "TargetActionConfig None -> None");
        Check(tac.ResolveAction(ActionTrigger::LeftClick) == WindowAction::CurrentPane, "TargetActionConfig LeftClick -> CurrentPane");
        Check(tac.ResolveAction(ActionTrigger::CtrlClick) == WindowAction::NewTab, "TargetActionConfig CtrlClick -> NewTab");
        Check(tac.ResolveAction(ActionTrigger::ShiftCtrlClick) == WindowAction::BgTab, "TargetActionConfig ShiftCtrlClick -> BgTab");
        Check(tac.ResolveAction(ActionTrigger::ShiftClick) == WindowAction::OtherPane, "TargetActionConfig ShiftClick -> OtherPane");
    }

    // -------------------------------------------------------------------------
    // 3. ShellItem filter & sorting (ShellItem.cpp) tests
    // -------------------------------------------------------------------------
    {
        NeoShellItem doc;
        doc.name = L"设计方案_v2.PDF";
        doc.ext = L".pdf";
        doc.typeName = L"PDF 文档";
        doc.size = 4096;
        doc.modifiedTime = MakeFileTime(200);
        doc.isFolder = false;

        Check(doc.MatchesFilter(L""), "ShellItem MatchesFilter empty query");
        Check(doc.MatchesFilter(L"设计"), "ShellItem MatchesFilter CJK substring");
        Check(doc.MatchesFilter(L"v2.pdf"), "ShellItem MatchesFilter case-insensitive substring");
        Check(doc.MatchesFilter(L"*.pdf"), "ShellItem MatchesFilter wildcard extension");
        Check(!doc.MatchesFilter(L"*.png"), "ShellItem MatchesFilter rejects non-matching extension");
        Check(!doc.MatchesFilter(L"不存在"), "ShellItem MatchesFilter rejects non-matching text");

        NeoShellItem folder;
        folder.name = L"Z_Folder";
        folder.isFolder = true;

        NeoShellItem f2, f10;
        f2.name = L"file2.txt";  f2.size = 200; f2.modifiedTime = MakeFileTime(100);
        f10.name = L"file10.txt"; f10.size = 50;  f10.modifiedTime = MakeFileTime(300);

        Check(CompareShellItems(folder, f2, SortColumn::Name, true, true), "CompareShellItems folders-first puts folder before file");
        Check(CompareShellItems(f2, folder, SortColumn::Name, true, false), "CompareShellItems files-first puts file before folder");
        Check(CompareShellItems(f2, f10, SortColumn::Name, true, true), "CompareShellItems natural numeric sort (file2 < file10)");
        Check(CompareShellItems(f10, f2, SortColumn::Name, false, true), "CompareShellItems natural numeric sort descending");
        Check(CompareShellItems(f10, f2, SortColumn::Size, true, true), "CompareShellItems size ascending (50 < 200)");
        Check(CompareShellItems(f2, f10, SortColumn::DateModified, true, true), "CompareShellItems DateModified ascending");

        // Tie-breaker: equal size / modifiedTime / attributes must fall back to natural name order
        NeoShellItem tA, tB;
        tA.name = L"item2.txt";  tA.size = 100; tA.modifiedTime = MakeFileTime(500); tA.attributes = 32;
        tB.name = L"item10.txt"; tB.size = 100; tB.modifiedTime = MakeFileTime(500); tB.attributes = 32;
        Check(CompareShellItems(tA, tB, SortColumn::Size, true, true), "CompareShellItems Size tie-breaker sorts by name");
        Check(CompareShellItems(tA, tB, SortColumn::DateModified, true, true), "CompareShellItems DateModified tie-breaker sorts by name");
        Check(CompareShellItems(tA, tB, SortColumn::Attributes, true, true), "CompareShellItems Attributes tie-breaker sorts by name");
    }

    fs::path tempRoot = fs::temp_directory_path() / (L"neomdie_core_tests_" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    fs::create_directories(tempRoot, ec);

    // -------------------------------------------------------------------------
    // 4. FileSystemWatcher tests
    // -------------------------------------------------------------------------
    {
        fs::path watchDir = tempRoot / L"watch_dir 中文 空格";
        fs::create_directories(watchDir, ec);

        FileSystemWatcher watcher;
        watcher.Watch(watchDir.wstring(), hwnd, WM_TEST_DIR_CHANGED);
        PumpMessagesFor(150);
        Check(watcher.IsWatching(), "Watcher enters active state on CJK+space dir");

        // Regression test: idle directory must produce ZERO spurious notifications!
        st.dirChangedCount = 0;
        PumpMessagesFor(1200);
        Check(st.dirChangedCount == 0, "Watcher produces 0 spurious notifications on idle dir");

        // Create file
        st.dirChangedCount = 0;
        WriteBytesFile(watchDir / L"test1.txt", 128);
        PumpMessagesFor(700);
        Check(st.dirChangedCount >= 1, "Watcher detects file creation");

        // Rename file
        st.dirChangedCount = 0;
        fs::rename(watchDir / L"test1.txt", watchDir / L"test2.txt", ec);
        PumpMessagesFor(700);
        Check(st.dirChangedCount >= 1, "Watcher detects file rename");

        // Delete file
        st.dirChangedCount = 0;
        fs::remove(watchDir / L"test2.txt", ec);
        PumpMessagesFor(700);
        Check(st.dirChangedCount >= 1, "Watcher detects file deletion");

        // Non-existent dir sets Failed and retrying after creation recovers cleanly
        fs::path missingDir = tempRoot / L"missing_then_created";
        watcher.Watch(missingDir.wstring(), hwnd, WM_TEST_DIR_CHANGED);
        PumpMessagesFor(150);
        Check(watcher.GetState() == WatcherState::Failed, "Watcher reports Failed on missing dir");

        fs::create_directories(missingDir, ec);
        watcher.Watch(missingDir.wstring(), hwnd, WM_TEST_DIR_CHANGED);
        PumpMessagesFor(150);
        Check(watcher.GetState() == WatcherState::Running, "Watcher recovers and runs after retry");

        st.dirChangedCount = 0;
        WriteBytesFile(missingDir / L"hello.txt", 64);
        PumpMessagesFor(700);
        Check(st.dirChangedCount >= 1, "Watcher detects changes after retry");

        // Stress start/stop cycle 50 times (must join deterministically without hang)
        DWORD t0 = GetTickCount();
        for (int i = 0; i < 50; ++i) {
            watcher.Watch((i % 2 == 0) ? watchDir.wstring() : missingDir.wstring(), hwnd, WM_TEST_DIR_CHANGED);
            watcher.Stop();
        }
        DWORD elapsed = GetTickCount() - t0;
        Check(watcher.GetState() == WatcherState::Stopped && elapsed < 10000, "Watcher 50x rapid Watch/Stop completes cleanly");
    }

    // -------------------------------------------------------------------------
    // 5. FolderSizeCalculator tests
    // -------------------------------------------------------------------------
    {
        fs::path sizeDir = tempRoot / L"size_dir";
        fs::path subDir = sizeDir / L"sub";
        fs::path emptyDir = tempRoot / L"empty_dir";
        fs::create_directories(subDir, ec);
        fs::create_directories(emptyDir, ec);
        WriteBytesFile(sizeDir / L"a.bin", 1000);
        WriteBytesFile(subDir / L"b.bin", 2345);

        st.sizeResults.clear();
        {
            FolderSizeCalculator::ClearCache();
            FolderSizeCalculator calc;
            FILETIME ft1 = MakeFileTime(133500000000000000ULL);
            FILETIME ft2 = MakeFileTime(133500000000000099ULL);
            calc.RequestFolderSize(sizeDir.wstring(), hwnd, WM_TEST_FOLDER_SIZE, ft1);
            // Duplicate request should be deduplicated
            calc.RequestFolderSize(sizeDir.wstring(), hwnd, WM_TEST_FOLDER_SIZE, ft1);
            PumpMessagesFor(500);
            int matchCount = 0;
            uint64_t gotSize = 0;
            for (const auto& r : st.sizeResults) {
                if (r.first == sizeDir.wstring()) { ++matchCount; gotSize = r.second; }
            }
            Check(matchCount == 1 && gotSize == 3345, "FolderSizeCalculator exact nested size (3345) with dedup");

            // Cache hit with matching modTime, miss with changed modTime
            uint64_t cachedSz = 0;
            Check(FolderSizeCalculator::TryGetCachedSize(sizeDir.wstring(), ft1, cachedSz) && cachedSz == 3345,
                  "FolderSizeCalculator cache hit returns 3345");
            Check(!FolderSizeCalculator::TryGetCachedSize(sizeDir.wstring(), ft2, cachedSz),
                  "FolderSizeCalculator cache invalidates on modTime change");

            // Empty existing folder MUST report real 0 bytes
            st.sizeResults.clear();
            calc.RequestFolderSize(emptyDir.wstring(), hwnd, WM_TEST_FOLDER_SIZE);
            PumpMessagesFor(400);
            Check(st.sizeResults.size() == 1 && st.sizeResults[0].second == 0,
                  "FolderSizeCalculator reports real 0 for valid empty folder");

            // Missing root folder must NOT report fake 0 bytes
            st.sizeResults.clear();
            fs::path noSuchDir = tempRoot / L"no_such_dir_xyz";
            calc.RequestFolderSize(noSuchDir.wstring(), hwnd, WM_TEST_FOLDER_SIZE);
            PumpMessagesFor(300);
            Check(st.sizeResults.empty(), "FolderSizeCalculator does not report fake 0 for missing root dir");

            // CancelAll must prevent stale results from previous queue
            st.sizeResults.clear();
            calc.RequestFolderSize(sizeDir.wstring(), hwnd, WM_TEST_FOLDER_SIZE);
            calc.CancelAll();
            PumpMessagesFor(300);
            Check(st.sizeResults.empty(), "FolderSizeCalculator CancelAll suppresses cancelled task result");
        }
        // Destructor joined deterministically before returning here
        Check(true, "FolderSizeCalculator destructor joins cleanly");
    }

    // Cleanup temp files
    fs::remove_all(tempRoot, ec);
    DestroyWindow(hwnd);

    std::printf("\nSummary: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
