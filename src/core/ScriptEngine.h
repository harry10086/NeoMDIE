#pragma once
#include "..\Common.h"
#include <atomic>
#include <memory>
#include <thread>

struct ScriptInfo {
    std::wstring filePath;
    std::wstring name;
    std::wstring description;
    std::wstring hotkey;
    bool showInMenu = true;
    bool showInToolbar = false;
    UINT commandId = 0;
};

class ScriptEngine {
public:
    static const UINT WM_SCRIPT_RESULT = WM_APP + 230;

    static ScriptEngine& Get();

    void Initialize(HWND hwndMain);
    void Shutdown();
    void ReloadScripts();
    const std::vector<ScriptInfo>& GetScripts() const { return m_scripts; }
    std::wstring GetScriptsDir() const { return Util::GetExecutableDir() + L"\\scripts"; }

    bool ExecuteScript(const std::wstring& filePath, const std::wstring& activePath, const std::vector<std::wstring>& selectedFiles, const std::vector<std::wstring>& panePaths = {});
    bool ExecuteCommand(UINT cmdId, const std::wstring& activePath, const std::vector<std::wstring>& selectedFiles, const std::vector<std::wstring>& panePaths = {});
    bool OnResult(LPARAM lParam);

    void ShowConsole();
    void Log(const std::wstring& msg);

private:
    ScriptEngine();
    ~ScriptEngine();

    struct ScriptJob {
        uint64_t id = 0;
        std::atomic<bool> cancel{ false };
        std::atomic<bool> done{ false };
        std::thread worker;
    };

    struct ScriptResult {
        uint64_t id = 0;
        std::wstring filePath;
        std::wstring output;
        bool cancelled = false;
        bool truncated = false;
        bool launchFailed = false;
        DWORD launchError = 0;
    };

    void ParseScriptHeader(const std::wstring& filePath, ScriptInfo& info);
    void ReapFinishedJobs();

    HWND m_hwndMain = nullptr;
    HWND m_hwndConsole = nullptr;
    std::vector<ScriptInfo> m_scripts;
    std::vector<std::wstring> m_logs;
    std::vector<std::unique_ptr<ScriptJob>> m_activeJobs;
    uint64_t m_nextJobId = 1;
};
