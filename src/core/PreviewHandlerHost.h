#pragma once
#include "..\Common.h"

class PreviewHandlerHost {
public:
    static constexpr UINT WM_PREVIEW_IMAGE_READY = WM_APP + 220;

    PreviewHandlerHost();
    ~PreviewHandlerHost();

    bool Attach(HWND hwndContainer);
    void Detach();

    bool LoadFile(const std::wstring& filePath);
    void Unload();
    void Resize(const RECT& rc);
    void DrawFallback(HDC hdc, const RECT& rc);
    bool OnAsyncImageReady(WPARAM wParam, LPARAM lParam);

    bool HasActiveHandler() const { return m_pPreviewHandler != nullptr; }
    std::wstring GetCurrentFile() const { return m_currentFile; }

private:
    struct AsyncImageResult {
        std::wstring filePath;
        HBITMAP hBitmap = nullptr;
        int bmpWidth = 0;
        int bmpHeight = 0;
        std::wstring infoText;
        bool success = false;
    };

    bool QueryPreviewHandlerClsid(const std::wstring& ext, CLSID& outClsid);
    bool StartAsyncImagePreview(const std::wstring& filePath);
    void CancelAsyncImagePreview();

    HWND m_hwndContainer = nullptr;
    IPreviewHandler* m_pPreviewHandler = nullptr;
    std::wstring m_currentFile;
    std::wstring m_fallbackText;
    HBITMAP m_hFallbackBitmap = nullptr;
    int m_imgWidth = 0;
    int m_imgHeight = 0;
    std::wstring m_imgInfoText;
    bool m_isPdf = false;
    bool m_isImageLoading = false;

    uint64_t m_imageGen = 0;
    std::shared_ptr<std::atomic<bool>> m_imageCancelToken;
};
