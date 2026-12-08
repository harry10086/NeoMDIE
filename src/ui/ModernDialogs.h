#pragma once
#include "..\Common.h"

namespace ModernDialogs {
    struct AutoUpdateNotification {
        std::wstring tagName;
        std::wstring htmlUrl;
    };

    void ShowAbout(HWND hwndParent);
    void ShowCheckUpdates(HWND hwndParent);
    void StartAutoUpdateCheck(HWND hwndNotify, UINT msgNotify);
    void ShowAutoUpdatePrompt(HWND hwndParent, const std::wstring& tagName, const std::wstring& htmlUrl);
}
