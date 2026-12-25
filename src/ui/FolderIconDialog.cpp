#include "FolderIconDialog.h"
#include "Theme.h"
#include "..\core\I18n.h"
#include "..\core\ShellUtils.h"
#include <commdlg.h>
#include <gdiplus.h>
#include <windowsx.h>
#include <shlobj.h>
#include <commoncontrols.h>
#include <objidl.h>
#include <algorithm>
#include <cmath>
#include <cstring>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "comdlg32.lib")

namespace FolderIconCustomizer {

static const wchar_t* FOLDER_ICON_DLG_CLASS = L"NeoMDIE_FolderIconDialog";

// 8 quick-access colors for right-click submenu
const std::vector<QuickColorDef>& GetQuickColors() {
    static const std::vector<QuickColorDef> kQuick = {
        { RGB(229,  72,  77), L"红色", L"紅色", L"Red",    L"赤" },
        { RGB(247, 107,  21), L"橙色", L"橙色", L"Orange", L"オレンジ" },
        { RGB(234, 179,   8), L"黄色", L"黃色", L"Yellow", L"黄" },
        { RGB( 34, 160, 107), L"绿色", L"綠色", L"Green",  L"緑" },
        { RGB( 14, 165, 233), L"青色", L"青色", L"Cyan",   L"シアン" },
        { RGB(  0, 120, 212), L"蓝色", L"藍色", L"Blue",   L"青" },
        { RGB(139,  92, 246), L"紫色", L"紫色", L"Purple", L"紫" },
        { RGB(100, 116, 139), L"灰色", L"灰色", L"Gray",   L"グレー" },
    };
    return kQuick;
}

static const wchar_t* GetStyleName(FolderStyle st) {
    auto& i18n = I18n::Get();
    switch (st) {
    case FolderStyle::SystemNative: return i18n.Pick(L"系统原版",    L"系統原版",    L"Native",   L"標準");
    case FolderStyle::Fluent:       return i18n.Pick(L"现代 Fluent", L"現代 Fluent", L"Fluent",   L"Fluent");
    case FolderStyle::Glass:        return i18n.Pick(L"毛玻璃",      L"毛玻璃",      L"Glass",    L"ガラス");
    case FolderStyle::Matte:        return i18n.Pick(L"哑光磨砂",    L"啞光磨砂",    L"Matte",    L"マット");
    case FolderStyle::Tactile:      return i18n.Pick(L"立体浮雕",    L"立體浮雕",    L"Tactile",  L"立体");
    case FolderStyle::Aurora:       return i18n.Pick(L"极光渐变",    L"極光漸層",    L"Aurora",   L"オーロラ");
    case FolderStyle::NeonDark:     return i18n.Pick(L"暗夜霓虹",    L"暗夜霓虹",    L"Neon",     L"ネオン");
    case FolderStyle::Metallic:     return i18n.Pick(L"金属光泽",    L"金屬光澤",    L"Metallic", L"メタル");
    case FolderStyle::Terminal: return i18n.Pick(L"终端代码",    L"終端代碼",    L"Terminal", L"ターミナル");
    case FolderStyle::Commits:  return i18n.Pick(L"提交热力",    L"提交熱力",    L"Commits",  L"コミット");
    case FolderStyle::Notebook: return i18n.Pick(L"螺旋笔记",    L"螺旋筆記",    L"Notebook", L"ノート");
    case FolderStyle::Cinema:   return i18n.Pick(L"电影场记",    L"電影場記",    L"Cinema",   L"シネマ");
    case FolderStyle::Vinyl:    return i18n.Pick(L"黑胶音乐",    L"黑膠音樂",    L"Vinyl",    L"レコード");
    case FolderStyle::Polaroid: return i18n.Pick(L"拍立得",      L"拍立得",      L"Polaroid", L"ポラロイド");
    case FolderStyle::Zipper:   return i18n.Pick(L"拉链压缩",    L"拉鍊壓縮",    L"Archive",  L"ZIP圧縮");
    case FolderStyle::Package:  return i18n.Pick(L"快递下载",    L"快遞下載",    L"Package",  L"ダウンロード");
    case FolderStyle::Circuit:  return i18n.Pick(L"芯片电路",    L"晶片電路",    L"Circuit",  L"回路チップ");
    case FolderStyle::Cube3D:   return i18n.Pick(L"3D 模型",     L"3D 模型",     L"3D Model", L"3Dモデル");
    case FolderStyle::Calendar: return i18n.Pick(L"日历计划",    L"日曆計畫",    L"Calendar", L"カレンダー");
    case FolderStyle::Vault:    return i18n.Pick(L"私密保险",    L"私密保險",    L"Vault",    L"金庫");
    default: return L"Fluent";
    }
}

// 16 curated Fluent / Morandi colors for the dialog palette
static const COLORREF kPaletteColors[16] = {
    RGB(244, 180,   0), // Classic Gold
    RGB(229,  72,  77), // Coral Red
    RGB(247, 107,  21), // Tangerine
    RGB(234, 179,   8), // Amber
    RGB( 34, 160, 107), // Emerald
    RGB( 13, 148, 136), // Teal
    RGB( 14, 165, 233), // Sky
    RGB(  0, 120, 212), // Fluent Blue
    RGB( 79,  70, 229), // Indigo
    RGB(139,  92, 246), // Violet
    RGB(236,  72, 153), // Rose Pink
    RGB(161,  98,   7), // Warm Brown
    RGB(100, 116, 139), // Slate Gray
    RGB( 51,  65,  85), // Graphite
    RGB(167, 139, 250), // Lavender
    RGB(101, 163,  13), // Olive
};

// 24 semantic Fluent / MDL2 glyphs (0 = no badge)
static const wchar_t kBadgeGlyphs[24] = {
    0x0000, 0xE734, 0xEB51, 0xE943, 0xE8A5, 0xEB9F, 0xE714, 0xE8D6,
    0xE896, 0xE753, 0xE72E, 0xE821, 0xE80F, 0xE774, 0xE713, 0xE7B8,
    0xE8A4, 0xE7C1, 0xEA80, 0xE7FC, 0xE722, 0xE8EA, 0xE82D, 0xE718
};

static Gdiplus::Color ShiftColor(COLORREF c, float factor, BYTE alpha = 255) {
    int r = (int)GetRValue(c);
    int g = (int)GetGValue(c);
    int b = (int)GetBValue(c);
    if (factor >= 0.0f) {
        r = r + (int)((255 - r) * factor);
        g = g + (int)((255 - g) * factor);
        b = b + (int)((255 - b) * factor);
    } else {
        float keep = 1.0f + factor;
        r = (int)(r * keep);
        g = (int)(g * keep);
        b = (int)(b * keep);
    }
    r = (std::max)(0, (std::min)(255, r));
    g = (std::max)(0, (std::min)(255, g));
    b = (std::max)(0, (std::min)(255, b));
    return Gdiplus::Color(alpha, (BYTE)r, (BYTE)g, (BYTE)b);
}

static void AddRoundedRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    if (r < 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    float maxR = (std::min)(w, h) * 0.5f;
    if (r > maxR) r = maxR;
    float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

static void AddFolderBackPath(Gdiplus::GraphicsPath& backPath, float x, float y, float w, float bodyH, float tabW, float tabH, float slant, float r) {
    backPath.AddArc(x, y, r * 2.0f, r * 2.0f, 180.0f, 90.0f);
    backPath.AddLine(x + r, y, x + tabW - slant * 0.5f, y);
    backPath.AddLine(x + tabW + slant, y + tabH, x + w - r, y + tabH);
    backPath.AddArc(x + w - r * 2.0f, y + tabH, r * 2.0f, r * 2.0f, 270.0f, 90.0f);
    backPath.AddArc(x + w - r * 2.0f, y + bodyH - r * 2.0f, r * 2.0f, r * 2.0f, 0.0f, 90.0f);
    backPath.AddArc(x, y + bodyH - r * 2.0f, r * 2.0f, r * 2.0f, 90.0f, 90.0f);
    backPath.CloseFigure();
}

static bool IsIcoFile(const std::wstring& path) {
    const wchar_t* ext = PathFindExtensionW(path.c_str());
    return ext && _wcsicmp(ext, L".ico") == 0;
}

static void RgbToHsl(float r, float g, float b, float& h, float& s, float& l) {
    float maxC = (std::max)(r, (std::max)(g, b));
    float minC = (std::min)(r, (std::min)(g, b));
    l = (maxC + minC) * 0.5f;
    float d = maxC - minC;
    if (d < 1e-5f) {
        h = 0.0f;
        s = 0.0f;
    } else {
        s = (l > 0.5f) ? (d / (2.0f - maxC - minC)) : (d / (maxC + minC));
        if (maxC == r)      h = (g - b) / d + (g < b ? 6.0f : 0.0f);
        else if (maxC == g) h = (b - r) / d + 2.0f;
        else                h = (r - g) / d + 4.0f;
        h /= 6.0f;
    }
}

static float HueToRgb(float p, float q, float t) {
    if (t < 0.0f) t += 1.0f;
    if (t > 1.0f) t -= 1.0f;
    if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
    if (t < 0.5f)        return q;
    if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
}

static void HslToRgb(float h, float s, float l, float& r, float& g, float& b) {
    if (s < 1e-5f) {
        r = g = b = l;
    } else {
        float q = (l < 0.5f) ? (l * (1.0f + s)) : (l + s - l * s);
        float p = 2.0f * l - q;
        r = HueToRgb(p, q, h + 1.0f / 3.0f);
        g = HueToRgb(p, q, h);
        b = HueToRgb(p, q, h - 1.0f / 3.0f);
    }
}

// Convert an HICON into a 32bpp ARGB Gdiplus::Bitmap preserving full alpha channel
static std::unique_ptr<Gdiplus::Bitmap> HIconToGdiplusBitmap(HICON hIcon) {
    if (!hIcon) return nullptr;
    ICONINFO ii = { 0 };
    std::unique_ptr<Gdiplus::Bitmap> result;
    if (GetIconInfo(hIcon, &ii) && ii.hbmColor) {
        BITMAP bm = { 0 };
        if (GetObject(ii.hbmColor, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
            int w = bm.bmWidth;
            int h = bm.bmHeight;
            BITMAPINFO bmi = { 0 };
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w;
            bmi.bmiHeader.biHeight = -h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            std::vector<uint32_t> pixels((size_t)w * h, 0);
            HDC hdc = GetDC(nullptr);
            if (GetDIBits(hdc, ii.hbmColor, 0, h, pixels.data(), &bmi, DIB_RGB_COLORS)) {
                bool hasAlpha = false;
                for (uint32_t px : pixels) {
                    if ((px >> 24) != 0) { hasAlpha = true; break; }
                }
                if (!hasAlpha && ii.hbmMask) {
                    std::vector<uint32_t> maskPx((size_t)w * h, 0);
                    if (GetDIBits(hdc, ii.hbmMask, 0, h, maskPx.data(), &bmi, DIB_RGB_COLORS)) {
                        for (size_t i = 0; i < pixels.size(); ++i) {
                            pixels[i] = ((maskPx[i] & 0xFFFFFF) == 0) ? (pixels[i] | 0xFF000000u) : 0;
                        }
                    }
                }

                result = std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat32bppARGB);
                Gdiplus::Rect lockRc(0, 0, w, h);
                Gdiplus::BitmapData bd = {};
                if (result->LockBits(&lockRc, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
                    for (int row = 0; row < h; ++row) {
                        memcpy((BYTE*)bd.Scan0 + row * bd.Stride, pixels.data() + (size_t)row * w, (size_t)w * 4);
                    }
                    result->UnlockBits(&bd);
                }
            }
            ReleaseDC(nullptr, hdc);
        }
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        if (ii.hbmMask) DeleteObject(ii.hbmMask);
    }
    return result;
}

static bool IsNeoMdieIconSpec(const std::wstring& s) {
    std::wstring lower = s;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    return lower.find(L".neomdie_icon_") != std::wstring::npos;
}

static void ParseIconSpec(const std::wstring& folder, const std::wstring& rawSpec,
                          std::wstring& outPath, int& outIndex) {
    outPath.clear();
    outIndex = 0;
    if (rawSpec.empty()) return;
    std::wstring spec = rawSpec;
    size_t comma = spec.rfind(L',');
    if (comma != std::wstring::npos) {
        outIndex = _wtoi(spec.substr(comma + 1).c_str());
        spec = spec.substr(0, comma);
    }
    while (!spec.empty() && (spec.front() == L' ' || spec.front() == L'"')) spec.erase(spec.begin());
    while (!spec.empty() && (spec.back() == L' ' || spec.back() == L'"')) spec.pop_back();
    if (spec.empty()) return;

    wchar_t expanded[MAX_PATH * 2] = { 0 };
    if (ExpandEnvironmentStringsW(spec.c_str(), expanded, MAX_PATH * 2) > 0) {
        spec = expanded;
    }
    if (PathIsRelativeW(spec.c_str())) {
        outPath = Util::CombinePath(folder, spec);
    } else {
        outPath = spec;
    }
}

// Read the folder's original non-NeoMDIE icon specification (from [NeoMDIE.Backup] first, else [.ShellClassInfo])
static bool ReadOriginalFolderIconSpec(const std::wstring& folderPath, std::wstring& outIconFile, int& outIconIndex) {
    outIconFile.clear();
    outIconIndex = 0;
    if (folderPath.empty()) return false;
    std::wstring folder = Util::NormalizePath(folderPath);
    std::wstring iniPath = Util::CombinePath(folder, L"desktop.ini");
    if (GetFileAttributesW(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    auto tryReadSection = [&](const wchar_t* sec, const wchar_t* kRes, const wchar_t* kFile, const wchar_t* kIdx) -> bool {
        wchar_t buf[MAX_PATH * 2] = { 0 };
        GetPrivateProfileStringW(sec, kRes, L"", buf, MAX_PATH * 2, iniPath.c_str());
        if (buf[0] != L'\0' && !IsNeoMdieIconSpec(buf)) {
            ParseIconSpec(folder, buf, outIconFile, outIconIndex);
            return !outIconFile.empty();
        }
        buf[0] = L'\0';
        GetPrivateProfileStringW(sec, kFile, L"", buf, MAX_PATH * 2, iniPath.c_str());
        if (buf[0] != L'\0' && !IsNeoMdieIconSpec(buf)) {
            int idx = (int)GetPrivateProfileIntW(sec, kIdx, 0, iniPath.c_str());
            ParseIconSpec(folder, buf, outIconFile, outIconIndex);
            if (outIconIndex == 0) outIconIndex = idx;
            return !outIconFile.empty();
        }
        return false;
    };

    if (GetPrivateProfileIntW(L"NeoMDIE.Backup", L"HasBackup", 0, iniPath.c_str()) != 0) {
        if (tryReadSection(L"NeoMDIE.Backup", L"OrigIconResource", L"OrigIconFile", L"OrigIconIndex")) {
            return true;
        }
    }
    return tryReadSection(L".ShellClassInfo", L"IconResource", L"IconFile", L"IconIndex");
}

static std::unique_ptr<Gdiplus::Bitmap> CreateFolderIconBitmapFromSpec(const std::wstring& iconFile, int iconIndex, int desiredSize) {
    if (iconFile.empty() || GetFileAttributesW(iconFile.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
    int reqSz = (desiredSize <= 16) ? 16 : ((desiredSize <= 32) ? 32 : ((desiredSize <= 48) ? 48 : 256));

    HICON hIcon = nullptr;
    if (IsIcoFile(iconFile) && iconIndex == 0) {
        hIcon = (HICON)LoadImageW(nullptr, iconFile.c_str(), IMAGE_ICON, reqSz, reqSz, LR_LOADFROMFILE);
    }
    if (!hIcon) {
        using fnPrivateExtractIconsW = UINT(WINAPI*)(LPCWSTR, int, int, int, HICON*, UINT*, UINT, UINT);
        static auto pfnExtract = (fnPrivateExtractIconsW)GetProcAddress(GetModuleHandleW(L"user32.dll"), "PrivateExtractIconsW");
        if (pfnExtract) {
            UINT iconId = 0;
            pfnExtract(iconFile.c_str(), iconIndex, reqSz, reqSz, &hIcon, &iconId, 1, 0);
        }
    }
    if (!hIcon) {
        ExtractIconExW(iconFile.c_str(), iconIndex, &hIcon, nullptr, 1);
    }
    if (!hIcon) return nullptr;

    auto bmp = HIconToGdiplusBitmap(hIcon);
    DestroyIcon(hIcon);
    return bmp;
}

// Extract the authentic live Windows system folder icon as a 32bpp ARGB Gdiplus::Bitmap
static std::unique_ptr<Gdiplus::Bitmap> CreateSystemFolderBitmap(int desiredSize) {
    SHFILEINFOW sfi = { 0 };
    if (!SHGetFileInfoW(L"dummy_folder", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi),
                        SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES)) {
        return nullptr;
    }

    int shil = SHIL_JUMBO;
    if (desiredSize <= 16) shil = SHIL_SMALL;
    else if (desiredSize <= 32) shil = SHIL_LARGE;
    else if (desiredSize <= 48) shil = SHIL_EXTRALARGE;

    IImageList* pImgList = nullptr;
    if (FAILED(SHGetImageList(shil, IID_PPV_ARGS(&pImgList))) || !pImgList) {
        if (FAILED(SHGetImageList(SHIL_LARGE, IID_PPV_ARGS(&pImgList))) || !pImgList) {
            return nullptr;
        }
    }

    HICON hIcon = nullptr;
    HRESULT hr = pImgList->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &hIcon);
    pImgList->Release();
    if (FAILED(hr) || !hIcon) return nullptr;

    auto result = HIconToGdiplusBitmap(hIcon);
    DestroyIcon(hIcon);
    return result;
}

// HSL-recolor the authentic Windows folder icon while preserving its native gradient, specular highlights & shadows.
// When onlyRecolorYellowFolder is true (third-party app folders with colored logos), only warm yellow/amber folder
// pixels are recolored so the third-party app logo keeps its authentic original colors!
static void RecolorSystemFolderBitmap(Gdiplus::Bitmap& bmp, COLORREF targetColor, bool onlyRecolorYellowFolder = false) {
    // Swatch 0 (Classic Gold) keeps the 100% untouched original folder!
    if (targetColor == kPaletteColors[0]) return;

    float tr = GetRValue(targetColor) / 255.0f;
    float tg = GetGValue(targetColor) / 255.0f;
    float tb = GetBValue(targetColor) / 255.0f;
    float tH = 0.0f, tS = 0.0f, tL = 0.0f;
    RgbToHsl(tr, tg, tb, tH, tS, tL);

    float lShift = (tL - 0.56f) * 0.55f;

    int w = (int)bmp.GetWidth();
    int h = (int)bmp.GetHeight();
    Gdiplus::Rect rc(0, 0, w, h);
    Gdiplus::BitmapData bd = {};
    if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
        return;
    }

    for (int y = 0; y < h; ++y) {
        uint32_t* row = (uint32_t*)((BYTE*)bd.Scan0 + y * bd.Stride);
        for (int x = 0; x < w; ++x) {
            uint32_t px = row[x];
            BYTE a = (BYTE)((px >> 24) & 0xFF);
            if (a == 0) continue;
            float r = ((px >> 16) & 0xFF) / 255.0f;
            float g = ((px >> 8) & 0xFF) / 255.0f;
            float b = (px & 0xFF) / 255.0f;

            float oH = 0.0f, oS = 0.0f, oL = 0.0f;
            RgbToHsl(r, g, b, oH, oS, oL);

            bool shouldRecolor = (oS > 0.08f);
            if (shouldRecolor && onlyRecolorYellowFolder) {
                // Warm yellow/amber folder body is in Hue ~20°..65° (0.055 .. 0.185)
                shouldRecolor = (oH >= 0.055f && oH <= 0.185f);
            }
            if (shouldRecolor) {
                float newS = (std::min)(1.0f, oS * (tS / 0.85f));
                if (tS < 0.15f) newS = oS * tS;
                float newL = (std::max)(0.05f, (std::min)(0.96f, oL + lShift));
                float nr = 0.0f, ng = 0.0f, nb = 0.0f;
                HslToRgb(tH, newS, newL, nr, ng, nb);
                BYTE br = (BYTE)(nr * 255.0f + 0.5f);
                BYTE bg = (BYTE)(ng * 255.0f + 0.5f);
                BYTE bb = (BYTE)(nb * 255.0f + 0.5f);
                row[x] = ((uint32_t)a << 24) | ((uint32_t)br << 16) | ((uint32_t)bg << 8) | bb;
            }
        }
    }
    bmp.UnlockBits(&bd);
}

// Render any of the 20 rich procedural folder styles onto a GDI+ Graphics canvas.
// When style == SystemNative and origIconFile is provided, uses the folder's own original custom icon as base!
static void DrawStyledFolder(Gdiplus::Graphics& g, float ox, float oy, float sz,
                             COLORREF baseColor, wchar_t badgeGlyph,
                             const std::wstring& coverImagePath, FolderStyle style,
                             const std::wstring& origIconFile = L"", int origIconIndex = 0) {
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    // If user imported a .ico file directly, render it cleanly
    if (!coverImagePath.empty() && IsIcoFile(coverImagePath)) {
        HICON hIco = (HICON)LoadImageW(nullptr, coverImagePath.c_str(), IMAGE_ICON,
                                       (int)sz, (int)sz, LR_LOADFROMFILE);
        if (hIco) {
            Gdiplus::Bitmap icoBmp(hIco);
            g.DrawImage(&icoBmp, ox, oy, sz, sz);
            DestroyIcon(hIco);
            return;
        }
    }

    // Match authentic Windows 11 native folder icon proportions (~95% width, ~82% height)
    float padX = (sz <= 24.0f) ? 0.5f : (sz * 0.025f);
    float w = sz - padX * 2.0f;
    float x = ox + padX;
    float y = oy + sz * 0.09f;
    float bodyH = sz * 0.82f;
    float r = (std::max)(1.5f, sz * 0.075f);
    float tabW = w * 0.42f;
    float tabH = bodyH * 0.16f;
    float slant = w * 0.06f;
    float frontY = y + tabH + bodyH * 0.095f;
    float frontH = (y + bodyH) - frontY;

    // 1. Drop shadow (skip on SystemNative)
    if (sz >= 24.0f && style != FolderStyle::SystemNative) {
        Gdiplus::GraphicsPath shPath;
        float shOff = (style == FolderStyle::Tactile) ? sz * 0.048f : sz * 0.032f;
        AddRoundedRectPath(shPath, x + sz * 0.01f, y + bodyH * 0.20f + shOff,
                           w - sz * 0.02f, bodyH * 0.80f, r);
        Gdiplus::SolidBrush shBr(Gdiplus::Color(style == FolderStyle::Tactile ? 70 : 42, 0, 0, 0));
        g.FillPath(&shBr, &shPath);
    }

    Gdiplus::GraphicsPath backPath;
    AddFolderBackPath(backPath, x, y, w, bodyH, tabW, tabH, slant, r);
    Gdiplus::GraphicsPath frontPath;
    AddRoundedRectPath(frontPath, x, frontY, w, frontH, r);

    // Default crisp pure white badge ink (overridden by Minimal / Duotone / Polaroid / NeonDark / Terminal)
    Gdiplus::Color badgeInk(248, 255, 255, 255);
    Gdiplus::Color badgeShadow(75, 0, 0, 0);

    switch (style) {
    case FolderStyle::SystemNative: {
        std::unique_ptr<Gdiplus::Bitmap> baseBmp;
        bool isThirdPartyBase = false;
        if (!origIconFile.empty()) {
            baseBmp = CreateFolderIconBitmapFromSpec(origIconFile, origIconIndex, (int)sz);
            if (baseBmp) isThirdPartyBase = true;
        }
        if (!baseBmp) {
            baseBmp = CreateSystemFolderBitmap((int)sz);
        }
        if (baseBmp) {
            RecolorSystemFolderBitmap(*baseBmp, baseColor, isThirdPartyBase);
            g.DrawImage(baseBmp.get(), ox, oy, sz, sz);
            break;
        }
        // Fallback to Fluent if system icon extraction ever fails
    }
    case FolderStyle::Fluent: {
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.14f), ShiftColor(baseColor, -0.26f));
        g.FillPath(&backBr, &backPath);

        if (sz >= 32.0f) {
            Gdiplus::GraphicsPath slip;
            AddRoundedRectPath(slip, x + w * 0.06f, y + tabH + bodyH * 0.045f, w * 0.88f, bodyH * 0.16f, r * 0.45f);
            Gdiplus::SolidBrush slipBr(Gdiplus::Color(215, 255, 255, 255));
            g.FillPath(&slipBr, &slip);
        }

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.16f), ShiftColor(baseColor, -0.06f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 24.0f) {
            Gdiplus::Pen hiPen(Gdiplus::Color(95, 255, 255, 255), (std::max)(1.0f, sz * 0.012f));
            g.DrawLine(&hiPen, x + r, frontY + sz * 0.008f, x + w - r, frontY + sz * 0.008f);
            Gdiplus::Pen rimPen(Gdiplus::Color(48, 0, 0, 0), (std::max)(1.0f, sz * 0.01f));
            g.DrawPath(&rimPen, &frontPath);
        }
        break;
    }

    case FolderStyle::Glass: {
        // Rich translucent back plate
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x + w, y + bodyH),
                                            ShiftColor(baseColor, 0.05f, 225), ShiftColor(baseColor, -0.22f, 235));
        g.FillPath(&backBr, &backPath);

        // Soft glowing inner sheet
        if (sz >= 24.0f) {
            Gdiplus::GraphicsPath slip;
            AddRoundedRectPath(slip, x + w * 0.08f, y + tabH + bodyH * 0.04f, w * 0.84f, bodyH * 0.18f, r * 0.5f);
            Gdiplus::SolidBrush slipBr(Gdiplus::Color(165, 255, 255, 255));
            g.FillPath(&slipBr, &slip);
        }

        // Frosted acrylic front flap (semi-transparent lighter tint)
        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x + w, frontY + frontH),
                                             ShiftColor(baseColor, 0.42f, 205), ShiftColor(baseColor, 0.12f, 215));
        g.FillPath(&frontBr, &frontPath);

        // Diagonal glass reflection sheen clipped to front flap
        if (sz >= 24.0f) {
            Gdiplus::GraphicsState st = g.Save();
            g.SetClip(&frontPath);
            Gdiplus::PointF pts[4] = {
                Gdiplus::PointF(x - w * 0.1f, frontY + frontH * 0.85f),
                Gdiplus::PointF(x + w * 0.48f, frontY - frontH * 0.1f),
                Gdiplus::PointF(x + w * 0.72f, frontY - frontH * 0.1f),
                Gdiplus::PointF(x + w * 0.14f, frontY + frontH * 0.85f)
            };
            Gdiplus::LinearGradientBrush sheenBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x + w * 0.6f, frontY + frontH),
                                                 Gdiplus::Color(90, 255, 255, 255), Gdiplus::Color(10, 255, 255, 255));
            g.FillPolygon(&sheenBr, pts, 4);
            g.Restore(st);

            // Crisp frosted glass border
            Gdiplus::Pen glassRim(Gdiplus::Color(185, 255, 255, 255), (std::max)(1.1f, sz * 0.018f));
            g.DrawPath(&glassRim, &frontPath);
        }
        break;
    }

    case FolderStyle::Matte: {
        // Soft ceramic matte pastel finish: velvety diffused surface, subtle inner crease & crisp satin edge
        float tr = GetRValue(baseColor) / 255.0f;
        float tg = GetGValue(baseColor) / 255.0f;
        float tb = GetBValue(baseColor) / 255.0f;
        float h0 = 0.0f, s0 = 0.0f, l0 = 0.0f;
        RgbToHsl(tr, tg, tb, h0, s0, l0);
        float mr = 0.0f, mg = 0.0f, mb = 0.0f;
        HslToRgb(h0, s0 * 0.62f, (std::min)(0.68f, (std::max)(0.42f, l0 * 0.95f + 0.06f)), mr, mg, mb);
        COLORREF matteBase = RGB((BYTE)(mr * 255), (BYTE)(mg * 255), (BYTE)(mb * 255));

        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(matteBase, -0.14f), ShiftColor(matteBase, -0.24f));
        g.FillPath(&backBr, &backPath);

        if (sz >= 24.0f) {
            Gdiplus::GraphicsPath slip;
            AddRoundedRectPath(slip, x + w * 0.07f, y + tabH + bodyH * 0.045f, w * 0.86f, bodyH * 0.14f, r * 0.4f);
            Gdiplus::SolidBrush slipBr(Gdiplus::Color(200, 250, 248, 245));
            g.FillPath(&slipBr, &slip);
        }

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(matteBase, 0.14f), ShiftColor(matteBase, -0.04f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 24.0f) {
            Gdiplus::Pen softTop(Gdiplus::Color(115, 255, 255, 255), (std::max)(1.0f, sz * 0.014f));
            g.DrawLine(&softTop, x + r, frontY + sz * 0.008f, x + w - r, frontY + sz * 0.008f);
            Gdiplus::Pen softRim(ShiftColor(matteBase, -0.26f, 130), (std::max)(1.0f, sz * 0.012f));
            g.DrawPath(&softRim, &frontPath);
        }
        break;
    }

    case FolderStyle::Tactile: {
        // Deep sculpted 3D bevel folder with recessed horizontal groove
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.18f), ShiftColor(baseColor, -0.36f));
        g.FillPath(&backBr, &backPath);

        // Thick 3D bottom lip
        if (sz >= 24.0f) {
            Gdiplus::GraphicsPath lipPath;
            AddRoundedRectPath(lipPath, x, frontY + sz * 0.025f, w, frontH, r);
            Gdiplus::SolidBrush lipBr(ShiftColor(baseColor, -0.34f));
            g.FillPath(&lipBr, &lipPath);
        }

        // Raised sculpted front flap
        Gdiplus::GraphicsPath raisedFront;
        AddRoundedRectPath(raisedFront, x, frontY - sz * 0.01f, w, frontH - sz * 0.015f, r);
        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.24f), ShiftColor(baseColor, -0.14f));
        g.FillPath(&frontBr, &raisedFront);

        if (sz >= 28.0f) {
            // Top glossy bevel highlight
            Gdiplus::Pen topBevel(Gdiplus::Color(150, 255, 255, 255), (std::max)(1.2f, sz * 0.022f));
            g.DrawLine(&topBevel, x + r, frontY + sz * 0.005f, x + w - r, frontY + sz * 0.005f);
            // Tactile embossed grip groove near bottom
            float grooveY = frontY + frontH * 0.80f;
            Gdiplus::Pen grooveDark(Gdiplus::Color(70, 0, 0, 0), (std::max)(1.0f, sz * 0.016f));
            Gdiplus::Pen grooveLight(Gdiplus::Color(80, 255, 255, 255), (std::max)(1.0f, sz * 0.014f));
            g.DrawLine(&grooveDark, x + w * 0.28f, grooveY, x + w * 0.72f, grooveY);
            g.DrawLine(&grooveLight, x + w * 0.28f, grooveY + sz * 0.016f, x + w * 0.72f, grooveY + sz * 0.016f);
        }
        break;
    }

    case FolderStyle::Aurora: {
        // Vibrant multi-hue Aurora gradient: smoothly shifts hue by +48° across the folder with luminous arc sheen
        float tr = GetRValue(baseColor) / 255.0f;
        float tg = GetGValue(baseColor) / 255.0f;
        float tb = GetBValue(baseColor) / 255.0f;
        float h0 = 0.0f, s0 = 0.0f, l0 = 0.0f;
        RgbToHsl(tr, tg, tb, h0, s0, l0);
        float h2 = h0 + 0.14f;
        if (h2 > 1.0f) h2 -= 1.0f;
        float r2 = 0.0f, g2 = 0.0f, b2 = 0.0f;
        HslToRgb(h2, (std::min)(1.0f, (std::max)(0.68f, s0)), (std::min)(0.66f, (std::max)(0.44f, l0)), r2, g2, b2);
        COLORREF secondColor = RGB((BYTE)(r2 * 255), (BYTE)(g2 * 255), (BYTE)(b2 * 255));

        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x + w, y + bodyH),
                                            ShiftColor(baseColor, -0.16f), ShiftColor(secondColor, -0.24f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x + w, frontY + frontH),
                                             ShiftColor(baseColor, 0.14f), ShiftColor(secondColor, -0.04f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 24.0f) {
            // Soft luminous aurora glow orb clipped inside upper-right of front flap
            Gdiplus::GraphicsState st = g.Save();
            g.SetClip(&frontPath);
            Gdiplus::SolidBrush orbBr(Gdiplus::Color(52, 255, 255, 255));
            g.FillEllipse(&orbBr, x + w * 0.45f, frontY - frontH * 0.38f, w * 0.78f, frontH * 0.92f);
            g.Restore(st);

            Gdiplus::Pen rimPen(Gdiplus::Color(115, 255, 255, 255), (std::max)(1.0f, sz * 0.014f));
            g.DrawPath(&rimPen, &frontPath);
        }
        break;
    }

    case FolderStyle::NeonDark: {
        // Dark gunmetal obsidian body with vibrant neon accent glow on BOTH back tab and front flap
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            Gdiplus::Color(255, 52, 58, 70), Gdiplus::Color(255, 34, 38, 48));
        g.FillPath(&backBr, &backPath);

        if (sz >= 16.0f) {
            Gdiplus::Pen backNeon(ShiftColor(baseColor, 0.22f, 195), (std::max)(1.0f, sz * 0.018f));
            g.DrawPath(&backNeon, &backPath);
        }

        // Neon accent tab strip along top of back plate
        if (sz >= 20.0f) {
            Gdiplus::GraphicsPath glowBar;
            AddRoundedRectPath(glowBar, x + w * 0.08f, y + tabH + bodyH * 0.035f, w * 0.84f, bodyH * 0.10f, r * 0.4f);
            Gdiplus::SolidBrush glowBr(ShiftColor(baseColor, 0.20f));
            g.FillPath(&glowBr, &glowBar);
        }

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             Gdiplus::Color(255, 60, 66, 80), Gdiplus::Color(255, 36, 40, 50));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 16.0f) {
            // Soft outer neon halo + sharp neon rim
            if (sz >= 24.0f) {
                Gdiplus::Pen haloPen(ShiftColor(baseColor, 0.18f, 95), (std::max)(2.2f, sz * 0.042f));
                g.DrawPath(&haloPen, &frontPath);
            }
            Gdiplus::Pen neonPen(ShiftColor(baseColor, 0.30f), (std::max)(1.1f, sz * 0.022f));
            g.DrawPath(&neonPen, &frontPath);
        }

        badgeInk = ShiftColor(baseColor, 0.32f);
        badgeShadow = ShiftColor(baseColor, 0.10f, 110);
        break;
    }

    case FolderStyle::Metallic: {
        // Multi-stop brushed metallic sheen
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x + w, y + bodyH),
                                            ShiftColor(baseColor, -0.20f), ShiftColor(baseColor, -0.35f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush metalBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x + w, frontY + frontH),
                                             ShiftColor(baseColor, -0.10f), ShiftColor(baseColor, -0.15f));
        Gdiplus::Color cols[4] = {
            ShiftColor(baseColor, -0.12f),
            ShiftColor(baseColor,  0.45f),
            ShiftColor(baseColor, -0.08f),
            ShiftColor(baseColor,  0.22f)
        };
        Gdiplus::REAL pos[4] = { 0.0f, 0.36f, 0.68f, 1.0f };
        metalBr.SetInterpolationColors(cols, pos, 4);
        g.FillPath(&metalBr, &frontPath);

        if (sz >= 24.0f) {
            Gdiplus::Pen brightRim(Gdiplus::Color(175, 255, 255, 255), (std::max)(1.0f, sz * 0.015f));
            g.DrawPath(&brightRim, &frontPath);
        }
        break;
    }

    case FolderStyle::Terminal: {
        // Gunmetal brushed terminal folder with luminous metallic outline so it pops on dark backgrounds
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            Gdiplus::Color(255, 58, 64, 76), Gdiplus::Color(255, 36, 40, 50));
        g.FillPath(&backBr, &backPath);

        if (sz >= 16.0f) {
            Gdiplus::Pen backRim(Gdiplus::Color(145, 195, 208, 226), (std::max)(1.0f, sz * 0.016f));
            g.DrawPath(&backRim, &backPath);
        }

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x + w, frontY + frontH),
                                             Gdiplus::Color(255, 76, 83, 98), Gdiplus::Color(255, 42, 46, 56));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 16.0f) {
            Gdiplus::Pen rim(Gdiplus::Color(165, 210, 222, 240), (std::max)(1.0f, sz * 0.018f));
            g.DrawPath(&rim, &frontPath);
        }

        if (sz >= 24.0f) {
            // Window dots (red/yellow/green)
            float dotD = (std::max)(2.2f, sz * 0.055f);
            float dotY = frontY + frontH * 0.14f;
            float dotX = x + w * 0.10f;
            Gdiplus::SolidBrush bRed(Gdiplus::Color(255, 255, 95, 86));
            Gdiplus::SolidBrush bYel(Gdiplus::Color(255, 255, 189, 46));
            Gdiplus::SolidBrush bGrn(Gdiplus::Color(255, 39, 201, 63));
            g.FillEllipse(&bRed, dotX, dotY, dotD, dotD);
            g.FillEllipse(&bYel, dotX + dotD * 1.45f, dotY, dotD, dotD);
            g.FillEllipse(&bGrn, dotX + dotD * 2.90f, dotY, dotD, dotD);

            // Crisp ">_" vector prompt
            float pStroke = (std::max)(1.6f, sz * 0.042f);
            Gdiplus::Pen pPen(ShiftColor(baseColor, 0.35f), pStroke);
            pPen.SetStartCap(Gdiplus::LineCapRound);
            pPen.SetEndCap(Gdiplus::LineCapRound);
            pPen.SetLineJoin(Gdiplus::LineJoinRound);
            float px = x + w * 0.16f;
            float py = frontY + frontH * 0.44f;
            float ph = frontH * 0.28f;
            g.DrawLine(&pPen, px, py, px + ph * 0.65f, py + ph * 0.5f);
            g.DrawLine(&pPen, px + ph * 0.65f, py + ph * 0.5f, px, py + ph);
            Gdiplus::Pen uPen(Gdiplus::Color(235, 240, 244, 252), pStroke);
            uPen.SetStartCap(Gdiplus::LineCapRound);
            uPen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLine(&uPen, px + ph * 0.95f, py + ph, px + ph * 1.85f, py + ph);
        }
        badgeInk = ShiftColor(baseColor, 0.35f);
        badgeShadow = Gdiplus::Color(110, 0, 0, 0);
        break;
    }

    case FolderStyle::Vinyl: {
        // Back plate + peeking black vinyl disc on top-right + textured colored sleeve front
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.18f), ShiftColor(baseColor, -0.32f));
        g.FillPath(&backBr, &backPath);

        // Peeking vinyl record disc
        if (sz >= 20.0f) {
            float discD = w * 0.54f;
            float discX = x + w * 0.40f;
            float discY = y + bodyH * 0.01f;
            Gdiplus::SolidBrush discBr(Gdiplus::Color(255, 24, 26, 30));
            g.FillEllipse(&discBr, discX, discY, discD, discD);
            Gdiplus::Pen groovePen(Gdiplus::Color(70, 255, 255, 255), (std::max)(0.8f, sz * 0.01f));
            g.DrawEllipse(&groovePen, discX + discD * 0.14f, discY + discD * 0.14f, discD * 0.72f, discD * 0.72f);
            float lblD = discD * 0.34f;
            Gdiplus::SolidBrush lblBr(ShiftColor(baseColor, 0.22f));
            g.FillEllipse(&lblBr, discX + (discD - lblD) * 0.5f, discY + (discD - lblD) * 0.5f, lblD, lblD);
        }

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.18f), ShiftColor(baseColor, -0.06f));
        g.FillPath(&frontBr, &frontPath);
        if (sz >= 24.0f) {
            Gdiplus::Pen hiPen(Gdiplus::Color(110, 255, 255, 255), (std::max)(1.0f, sz * 0.014f));
            g.DrawLine(&hiPen, x + r, frontY + sz * 0.01f, x + w - r, frontY + sz * 0.01f);
        }
        break;
    }

    case FolderStyle::Cinema: {
        // Movie clapperboard folder: diagonal black & white clapper header + slate body
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.16f), ShiftColor(baseColor, -0.30f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.12f), ShiftColor(baseColor, -0.10f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 22.0f) {
            Gdiplus::GraphicsState st = g.Save();
            g.SetClip(&frontPath);
            float barH = frontH * 0.25f;
            Gdiplus::SolidBrush darkBar(Gdiplus::Color(255, 32, 34, 40));
            g.FillRectangle(&darkBar, x, frontY, w, barH);

            // Diagonal white clapper stripes
            Gdiplus::SolidBrush whiteBr(Gdiplus::Color(245, 255, 255, 255));
            float step = w / 5.0f;
            for (int k = 0; k < 5; ++k) {
                float sx = x + k * step + step * 0.12f;
                Gdiplus::PointF pts[4] = {
                    Gdiplus::PointF(sx + step * 0.18f, frontY),
                    Gdiplus::PointF(sx + step * 0.56f, frontY),
                    Gdiplus::PointF(sx + step * 0.36f, frontY + barH),
                    Gdiplus::PointF(sx - step * 0.02f, frontY + barH)
                };
                g.FillPolygon(&whiteBr, pts, 4);
            }

            // Slate divider lines
            Gdiplus::Pen linePen(Gdiplus::Color(90, 255, 255, 255), (std::max)(1.0f, sz * 0.012f));
            g.DrawLine(&linePen, x + w * 0.08f, frontY + frontH * 0.54f, x + w * 0.92f, frontY + frontH * 0.54f);
            g.DrawLine(&linePen, x + w * 0.50f, frontY + barH + frontH * 0.05f, x + w * 0.50f, frontY + frontH * 0.54f);
            g.Restore(st);
        }
        break;
    }

    case FolderStyle::Polaroid: {
        // Clean white Polaroid camera folder with peeking photo & rainbow stripe
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            Gdiplus::Color(255, 196, 202, 212), Gdiplus::Color(255, 156, 164, 178));
        g.FillPath(&backBr, &backPath);

        if (sz >= 24.0f) {
            Gdiplus::GraphicsPath photoSlip;
            AddRoundedRectPath(photoSlip, x + w * 0.14f, y + tabH * 0.35f, w * 0.52f, bodyH * 0.28f, r * 0.35f);
            Gdiplus::SolidBrush pBr(Gdiplus::Color(255, 255, 255, 255));
            g.FillPath(&pBr, &photoSlip);
        }

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             Gdiplus::Color(255, 252, 253, 255), Gdiplus::Color(255, 234, 238, 244));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 20.0f) {
            Gdiplus::GraphicsState st = g.Save();
            g.SetClip(&frontPath);
            float sw = (std::max)(1.6f, w * 0.042f);
            float sx = x + w * 0.11f;
            Gdiplus::SolidBrush s1(Gdiplus::Color(255, 239, 68, 68));
            Gdiplus::SolidBrush s2(Gdiplus::Color(255, 245, 158, 11));
            Gdiplus::SolidBrush s3(Gdiplus::Color(255, 34, 197, 94));
            Gdiplus::SolidBrush s4(Gdiplus::Color(255, 14, 165, 233));
            g.FillRectangle(&s1, sx, frontY, sw, frontH);
            g.FillRectangle(&s2, sx + sw, frontY, sw, frontH);
            g.FillRectangle(&s3, sx + sw * 2.0f, frontY, sw, frontH);
            g.FillRectangle(&s4, sx + sw * 3.0f, frontY, sw, frontH);
            g.Restore(st);

            Gdiplus::Pen rim(Gdiplus::Color(70, 0, 0, 0), (std::max)(1.0f, sz * 0.012f));
            g.DrawPath(&rim, &frontPath);
        }
        badgeInk = ShiftColor(baseColor, -0.10f);
        badgeShadow = Gdiplus::Color(35, 0, 0, 0);
        break;
    }

    case FolderStyle::Commits: {
        // GitHub-style contribution heatmap grid on vibrant folder
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.16f), ShiftColor(baseColor, -0.30f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.20f), ShiftColor(baseColor, -0.06f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 22.0f) {
            int cols = 7, rows = 4;
            float gx0 = x + w * 0.11f;
            float gy0 = frontY + frontH * 0.16f;
            float gw = w * 0.78f;
            float gh = frontH * 0.68f;
            float gap = (std::max)(1.0f, sz * 0.016f);
            float cw = (gw - gap * (cols - 1)) / cols;
            float ch = (gh - gap * (rows - 1)) / rows;
            static const BYTE kLevels[28] = {
                1,2,0,3,2,1,2,
                2,3,2,1,3,2,0,
                0,1,3,2,2,3,1,
                1,2,1,0,2,1,2
            };
            for (int rIdx = 0; rIdx < rows; ++rIdx) {
                for (int cIdx = 0; cIdx < cols; ++cIdx) {
                    BYTE lv = kLevels[rIdx * cols + cIdx];
                    BYTE a = (lv == 0) ? 45 : ((lv == 1) ? 95 : ((lv == 2) ? 165 : 235));
                    Gdiplus::SolidBrush cellBr(Gdiplus::Color(a, 255, 255, 255));
                    Gdiplus::GraphicsPath cp;
                    AddRoundedRectPath(cp, gx0 + cIdx * (cw + gap), gy0 + rIdx * (ch + gap), cw, ch, (std::max)(0.8f, cw * 0.22f));
                    g.FillPath(&cellBr, &cp);
                }
            }
            // Center dark pill accent
            Gdiplus::GraphicsPath pill;
            AddRoundedRectPath(pill, x + w * 0.34f, frontY + frontH * 0.42f, w * 0.32f, frontH * 0.16f, frontH * 0.08f);
            Gdiplus::SolidBrush pillBr(Gdiplus::Color(175, 24, 30, 36));
            g.FillPath(&pillBr, &pill);
        }
        break;
    }

    case FolderStyle::Notebook: {
        // Spiral ring notebook folder with ruled note lines
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.15f), ShiftColor(baseColor, -0.28f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.26f), ShiftColor(baseColor, 0.02f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 22.0f) {
            // Ruled horizontal notebook lines
            Gdiplus::Pen rulePen(Gdiplus::Color(55, 40, 40, 40), (std::max)(0.8f, sz * 0.01f));
            for (int k = 1; k <= 4; ++k) {
                float ly = frontY + frontH * (0.22f + k * 0.16f);
                g.DrawLine(&rulePen, x + w * 0.08f, ly, x + w * 0.92f, ly);
            }
            // Two short written-note strokes on right
            Gdiplus::Pen inkPen(ShiftColor(baseColor, -0.45f, 180), (std::max)(1.2f, sz * 0.02f));
            inkPen.SetStartCap(Gdiplus::LineCapRound);
            inkPen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLine(&inkPen, x + w * 0.56f, frontY + frontH * 0.44f, x + w * 0.82f, frontY + frontH * 0.44f);
            g.DrawLine(&inkPen, x + w * 0.62f, frontY + frontH * 0.60f, x + w * 0.78f, frontY + frontH * 0.60f);

            // Top spiral wire rings
            int ringCnt = 7;
            float ringW = (std::max)(1.6f, w * 0.042f);
            float ringH = frontH * 0.20f;
            Gdiplus::SolidBrush ringBr(Gdiplus::Color(240, 245, 247, 250));
            Gdiplus::SolidBrush holeBr(Gdiplus::Color(110, 0, 0, 0));
            for (int k = 0; k < ringCnt; ++k) {
                float rx = x + w * (0.11f + k * 0.125f);
                g.FillEllipse(&holeBr, rx - ringW * 0.2f, frontY + ringH * 0.52f, ringW * 1.4f, ringW * 1.4f);
                Gdiplus::GraphicsPath rp;
                AddRoundedRectPath(rp, rx, frontY - ringH * 0.42f, ringW, ringH, ringW * 0.5f);
                g.FillPath(&ringBr, &rp);
            }
        }
        break;
    }

    case FolderStyle::Zipper: {
        // Archive/ZIP folder with metallic zipper teeth, slider pull & small tag
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.16f), ShiftColor(baseColor, -0.28f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.20f), ShiftColor(baseColor, -0.06f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 22.0f) {
            // Zipper track across upper front flap
            float zy = frontY + frontH * 0.12f;
            float th = (std::max)(2.0f, frontH * 0.10f);
            Gdiplus::SolidBrush trackBr(Gdiplus::Color(85, 25, 30, 38));
            g.FillRectangle(&trackBr, x + w * 0.04f, zy, w * 0.92f, th);

            // Alternating metallic zipper teeth
            Gdiplus::SolidBrush toothBr(Gdiplus::Color(235, 240, 245, 252));
            float tw = (std::max)(1.6f, w * 0.042f);
            for (float tx = x + w * 0.06f; tx < x + w * 0.90f; tx += tw * 1.65f) {
                g.FillRectangle(&toothBr, tx, zy - th * 0.12f, tw, th * 0.52f);
                g.FillRectangle(&toothBr, tx + tw * 0.75f, zy + th * 0.55f, tw, th * 0.52f);
            }

            // Metallic zipper slider pull on right
            float pullX = x + w * 0.75f;
            float pullW = w * 0.11f;
            float pullH = frontH * 0.28f;
            Gdiplus::GraphicsPath pullPath;
            AddRoundedRectPath(pullPath, pullX, zy - th * 0.2f, pullW, pullH, pullW * 0.35f);
            Gdiplus::LinearGradientBrush metalPull(Gdiplus::PointF(pullX, zy), Gdiplus::PointF(pullX, zy + pullH),
                                                   Gdiplus::Color(255, 242, 246, 252), Gdiplus::Color(255, 168, 178, 192));
            g.FillPath(&metalPull, &pullPath);

            // Small white badge tag on upper-left
            Gdiplus::GraphicsPath tagP;
            AddRoundedRectPath(tagP, x + w * 0.10f, frontY + frontH * 0.36f, w * 0.18f, frontH * 0.14f, frontH * 0.05f);
            Gdiplus::SolidBrush tagBr(Gdiplus::Color(225, 255, 255, 255));
            g.FillPath(&tagBr, &tagP);
        }
        break;
    }

    case FolderStyle::Package: {
        // Parcel / Downloads cardboard box folder with packing tape & barcode shipping label
        COLORREF kraft = RGB(
            (GetRValue(baseColor) * 2 + 218) / 3,
            (GetGValue(baseColor) * 2 + 162) / 3,
            (GetBValue(baseColor) * 2 + 104) / 3);
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(kraft, -0.18f), ShiftColor(kraft, -0.32f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(kraft, 0.14f), ShiftColor(kraft, -0.12f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 22.0f) {
            // Translucent packing tape at top center
            Gdiplus::SolidBrush tapeBr(Gdiplus::Color(115, 255, 244, 224));
            g.FillRectangle(&tapeBr, x + w * 0.42f, frontY, w * 0.16f, frontH * 0.36f);

            // White shipping barcode sticker on right
            float lx = x + w * 0.56f;
            float ly = frontY + frontH * 0.28f;
            float lw = w * 0.34f;
            float lh = frontH * 0.46f;
            Gdiplus::GraphicsPath lbl;
            AddRoundedRectPath(lbl, lx, ly, lw, lh, (std::max)(1.5f, sz * 0.025f));
            Gdiplus::SolidBrush whiteBr(Gdiplus::Color(245, 255, 255, 255));
            g.FillPath(&whiteBr, &lbl);

            // Barcode stripes
            Gdiplus::SolidBrush darkInk(Gdiplus::Color(220, 32, 34, 40));
            g.FillRectangle(&darkInk, lx + lw * 0.14f, ly + lh * 0.14f, lw * 0.24f, lh * 0.24f);
            float bx = lx + lw * 0.14f;
            float by = ly + lh * 0.54f;
            float bh = lh * 0.30f;
            float bw = (std::max)(1.0f, lw * 0.08f);
            for (int k = 0; k < 6; ++k) {
                float wBar = (k % 2 == 0) ? bw : bw * 0.55f;
                g.FillRectangle(&darkInk, bx + k * bw * 1.45f, by, wBar, bh);
            }
        }
        break;
    }

    case FolderStyle::Circuit: {
        // Hardware / PCB folder: dark green/tinted circuit board with glowing gold IC chip & traces
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.35f), ShiftColor(baseColor, -0.52f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, -0.18f), ShiftColor(baseColor, -0.44f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 22.0f) {
            float cx = x + w * 0.5f;
            float cy = frontY + frontH * 0.52f;
            float chipSz = frontH * 0.44f;

            // Glowing PCB trace lines radiating left & right
            Gdiplus::Pen tracePen(ShiftColor(baseColor, 0.55f, 210), (std::max)(1.1f, sz * 0.018f));
            float offY[3] = { -chipSz * 0.30f, 0.0f, chipSz * 0.30f };
            for (int k = 0; k < 3; ++k) {
                float ty = cy + offY[k];
                g.DrawLine(&tracePen, x + w * 0.08f, ty, cx - chipSz * 0.5f, ty);
                g.DrawLine(&tracePen, cx + chipSz * 0.5f, ty, x + w * 0.92f, ty);
            }
            // Solder pad dots
            Gdiplus::SolidBrush padBr(ShiftColor(baseColor, 0.70f, 235));
            float pd = (std::max)(2.0f, sz * 0.036f);
            for (int k = 0; k < 3; ++k) {
                g.FillEllipse(&padBr, x + w * 0.08f - pd * 0.5f, cy + offY[k] - pd * 0.5f, pd, pd);
                g.FillEllipse(&padBr, x + w * 0.92f - pd * 0.5f, cy + offY[k] - pd * 0.5f, pd, pd);
            }

            // Central dark IC chip package + gold silicon die
            Gdiplus::GraphicsPath chipP;
            AddRoundedRectPath(chipP, cx - chipSz * 0.5f, cy - chipSz * 0.5f, chipSz, chipSz, chipSz * 0.16f);
            Gdiplus::SolidBrush chipBr(Gdiplus::Color(255, 28, 32, 38));
            g.FillPath(&chipBr, &chipP);

            float dieSz = chipSz * 0.48f;
            Gdiplus::GraphicsPath dieP;
            AddRoundedRectPath(dieP, cx - dieSz * 0.5f, cy - dieSz * 0.5f, dieSz, dieSz, dieSz * 0.18f);
            Gdiplus::LinearGradientBrush goldBr(Gdiplus::PointF(cx, cy - dieSz * 0.5f), Gdiplus::PointF(cx, cy + dieSz * 0.5f),
                                                Gdiplus::Color(255, 255, 224, 110), Gdiplus::Color(255, 218, 160, 32));
            g.FillPath(&goldBr, &dieP);
        }
        break;
    }

    case FolderStyle::Cube3D: {
        // 3D Model / Blueprint folder: subtle grid lines + crisp isometric 3D cube
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.18f), ShiftColor(baseColor, -0.32f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.10f), ShiftColor(baseColor, -0.14f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 22.0f) {
            // Subtle blueprint grid clipped to front flap
            Gdiplus::GraphicsState st = g.Save();
            g.SetClip(&frontPath);
            Gdiplus::Pen gridPen(Gdiplus::Color(34, 255, 255, 255), (std::max)(0.7f, sz * 0.008f));
            float step = w / 6.0f;
            for (int k = 1; k < 6; ++k) g.DrawLine(&gridPen, x + k * step, frontY, x + k * step, frontY + frontH);
            for (int k = 1; k < 4; ++k) g.DrawLine(&gridPen, x, frontY + k * (frontH / 4.0f), x + w, frontY + k * (frontH / 4.0f));
            g.Restore(st);

            // Crisp isometric 3D cube in center
            float cx = x + w * 0.5f;
            float cy = frontY + frontH * 0.52f;
            float cr = frontH * 0.34f;
            float dx = cr * 0.866f;
            float dy = cr * 0.50f;
            Gdiplus::PointF pTop(cx, cy - cr);
            Gdiplus::PointF pRight(cx + dx, cy - dy);
            Gdiplus::PointF pBotRight(cx + dx, cy + dy);
            Gdiplus::PointF pBot(cx, cy + cr);
            Gdiplus::PointF pBotLeft(cx - dx, cy + dy);
            Gdiplus::PointF pLeft(cx - dx, cy - dy);
            Gdiplus::PointF pCenter(cx, cy);

            Gdiplus::PointF faceTop[4]   = { pTop, pRight, pCenter, pLeft };
            Gdiplus::PointF faceLeft[4]  = { pLeft, pCenter, pBot, pBotLeft };
            Gdiplus::PointF faceRight[4] = { pCenter, pRight, pBotRight, pBot };

            Gdiplus::SolidBrush brTop(Gdiplus::Color(245, 255, 255, 255));
            Gdiplus::SolidBrush brLeft(Gdiplus::Color(185, 255, 255, 255));
            Gdiplus::SolidBrush brRight(Gdiplus::Color(125, 255, 255, 255));
            g.FillPolygon(&brTop, faceTop, 4);
            g.FillPolygon(&brLeft, faceLeft, 4);
            g.FillPolygon(&brRight, faceRight, 4);

            Gdiplus::Pen edgePen(Gdiplus::Color(220, 255, 255, 255), (std::max)(1.0f, sz * 0.014f));
            g.DrawPolygon(&edgePen, faceTop, 4);
            g.DrawPolygon(&edgePen, faceLeft, 4);
            g.DrawPolygon(&edgePen, faceRight, 4);
        }
        break;
    }

    case FolderStyle::Calendar: {
        // Calendar / Schedule folder: dual top binder clips + rounded date grid + highlighted day
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            ShiftColor(baseColor, -0.18f), ShiftColor(baseColor, -0.32f));
        g.FillPath(&backBr, &backPath);

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             ShiftColor(baseColor, 0.22f), ShiftColor(baseColor, -0.05f));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 22.0f) {
            // Dual metallic binder clips on top edge
            float clipW = w * 0.07f;
            float clipH = frontH * 0.22f;
            Gdiplus::SolidBrush clipBr(Gdiplus::Color(240, 248, 250, 254));
            Gdiplus::GraphicsPath c1, c2;
            AddRoundedRectPath(c1, x + w * 0.25f, frontY - clipH * 0.45f, clipW, clipH, clipW * 0.5f);
            AddRoundedRectPath(c2, x + w * 0.68f, frontY - clipH * 0.45f, clipW, clipH, clipW * 0.5f);
            g.FillPath(&clipBr, &c1);
            g.FillPath(&clipBr, &c2);

            // 5x3 date grid cells
            int cols = 5, rows = 3;
            float gx0 = x + w * 0.12f;
            float gy0 = frontY + frontH * 0.24f;
            float gw = w * 0.76f;
            float gh = frontH * 0.60f;
            float gap = (std::max)(1.2f, sz * 0.022f);
            float cw = (gw - gap * (cols - 1)) / cols;
            float ch = (gh - gap * (rows - 1)) / rows;
            for (int rIdx = 0; rIdx < rows; ++rIdx) {
                for (int cIdx = 0; cIdx < cols; ++cIdx) {
                    bool isToday = (rIdx == 1 && cIdx == 2);
                    Gdiplus::SolidBrush cellBr(Gdiplus::Color(isToday ? 250 : 95, 255, 255, 255));
                    Gdiplus::GraphicsPath cp;
                    AddRoundedRectPath(cp, gx0 + cIdx * (cw + gap), gy0 + rIdx * (ch + gap), cw, ch, (std::max)(1.0f, cw * 0.25f));
                    g.FillPath(&cellBr, &cp);
                }
            }
        }
        break;
    }

    case FolderStyle::Vault: {
        // Private / Secure vault folder: gunmetal armored plate + bright metallic outline so it pops on dark mode
        Gdiplus::LinearGradientBrush backBr(Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + bodyH),
                                            Gdiplus::Color(255, 62, 68, 82), Gdiplus::Color(255, 38, 42, 52));
        g.FillPath(&backBr, &backPath);

        if (sz >= 16.0f) {
            Gdiplus::Pen backRim(Gdiplus::Color(150, 198, 210, 228), (std::max)(1.0f, sz * 0.016f));
            g.DrawPath(&backRim, &backPath);
        }

        Gdiplus::LinearGradientBrush frontBr(Gdiplus::PointF(x, frontY), Gdiplus::PointF(x, frontY + frontH),
                                             Gdiplus::Color(255, 80, 88, 104), Gdiplus::Color(255, 44, 50, 62));
        g.FillPath(&frontBr, &frontPath);

        if (sz >= 16.0f) {
            Gdiplus::Pen frontRim(Gdiplus::Color(170, 212, 224, 242), (std::max)(1.0f, sz * 0.018f));
            g.DrawPath(&frontRim, &frontPath);
        }

        if (sz >= 22.0f) {
            // Corner rivets
            float rv = (std::max)(1.8f, sz * 0.032f);
            float inX = w * 0.10f;
            float inY = frontH * 0.14f;
            Gdiplus::SolidBrush rivBr(Gdiplus::Color(150, 210, 220, 232));
            g.FillEllipse(&rivBr, x + inX, frontY + inY, rv, rv);
            g.FillEllipse(&rivBr, x + w - inX - rv, frontY + inY, rv, rv);
            g.FillEllipse(&rivBr, x + inX, frontY + frontH - inY - rv, rv, rv);
            g.FillEllipse(&rivBr, x + w - inX - rv, frontY + frontH - inY - rv, rv, rv);

            // Central vault dial wheel
            float cx = x + w * 0.5f;
            float cy = frontY + frontH * 0.52f;
            float dialD = frontH * 0.56f;
            Gdiplus::Pen dialRing(ShiftColor(baseColor, 0.28f), (std::max)(1.8f, sz * 0.036f));
            g.DrawEllipse(&dialRing, cx - dialD * 0.5f, cy - dialD * 0.5f, dialD, dialD);

            // 4 spokes + center hub
            Gdiplus::Pen spokePen(Gdiplus::Color(220, 225, 232, 240), (std::max)(1.2f, sz * 0.022f));
            float sp = dialD * 0.44f;
            g.DrawLine(&spokePen, cx - sp, cy, cx + sp, cy);
            g.DrawLine(&spokePen, cx, cy - sp, cx, cy + sp);
            float hubD = dialD * 0.30f;
            Gdiplus::SolidBrush hubBr(ShiftColor(baseColor, 0.22f));
            g.FillEllipse(&hubBr, cx - hubD * 0.5f, cy - hubD * 0.5f, hubD, hubD);
        }
        badgeInk = ShiftColor(baseColor, 0.35f);
        badgeShadow = Gdiplus::Color(110, 0, 0, 0);
        break;
    }
    default: break;
    }

    // Optional cover image (PNG/JPG/BMP) clipped cleanly onto center of front flap
    if (!coverImagePath.empty() && !IsIcoFile(coverImagePath)) {
        Gdiplus::Image img(coverImagePath.c_str());
        if (img.GetLastStatus() == Gdiplus::Ok && img.GetWidth() > 0 && img.GetHeight() > 0) {
            float covH = frontH * 0.72f;
            float covW = covH;
            float cx = x + (w - covW) * 0.5f;
            float cy = frontY + (frontH - covH) * 0.5f;
            Gdiplus::GraphicsPath clipPath;
            AddRoundedRectPath(clipPath, cx, cy, covW, covH, (std::max)(2.0f, covH * 0.16f));

            float iw = (float)img.GetWidth();
            float ih = (float)img.GetHeight();
            float side = (std::min)(iw, ih);
            float sx = (iw - side) * 0.5f;
            float sy = (ih - side) * 0.5f;

            Gdiplus::GraphicsState st = g.Save();
            g.SetClip(&clipPath);
            g.DrawImage(&img, Gdiplus::RectF(cx, cy, covW, covH), sx, sy, side, side, Gdiplus::UnitPixel);
            g.Restore(st);

            if (sz >= 32.0f) {
                Gdiplus::Pen framePen(Gdiplus::Color(150, 255, 255, 255), (std::max)(1.0f, sz * 0.014f));
                g.DrawPath(&framePen, &clipPath);
            }
            return;
        }
    }

    // Optional centered semantic glyph badge (dead-centered optically with crisp white ink & soft dark medallion)
    if (badgeGlyph != 0 && sz >= 16.0f) {
        float badgeOffsetX = (style == FolderStyle::Polaroid) ? (w * 0.07f) : 0.0f;
        float bx = x + badgeOffsetX + (w - badgeOffsetX) * 0.5f;
        // Authentic Windows 11 native folder front flap sits slightly higher (~0.24..0.85 of icon height)
        float by = (style == FolderStyle::SystemNative) ? (oy + sz * 0.545f) : (frontY + frontH * 0.48f);
        float refH = (style == FolderStyle::SystemNative) ? (sz * 0.58f) : frontH;

        // Subtle contrasting circular medallion behind the badge so white icon strokes pop clearly on every color (including Gold/Yellow)
        if (sz >= 24.0f) {
            float discD = refH * 0.66f;
            Gdiplus::Color discBg(82, 0, 0, 0);
            if (style == FolderStyle::NeonDark || style == FolderStyle::Terminal) {
                discBg = ShiftColor(baseColor, 0.0f, 56);
            } else if (style == FolderStyle::Polaroid) {
                discBg = ShiftColor(baseColor, 0.80f, 190);
            }
            Gdiplus::SolidBrush discBr(discBg);
            g.FillEllipse(&discBr, bx - discD * 0.5f, by - discD * 0.5f, discD, discD);
        }

        const wchar_t* face = Theme::Get().GetIconFontFace();
        Gdiplus::FontFamily fam(face);
        float fontPx = refH * 0.54f;
        Gdiplus::Font font(&fam, fontPx, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        wchar_t str[2] = { badgeGlyph, 0 };
        float opticalY = by - fontPx * 0.03f;
        Gdiplus::RectF rcGlyph(bx - refH * 0.5f, opticalY - refH * 0.5f, refH, refH);
        Gdiplus::RectF rcShadow(rcGlyph.X, rcGlyph.Y + (std::max)(1.0f, sz * 0.014f), rcGlyph.Width, rcGlyph.Height);

        Gdiplus::SolidBrush shBrush(badgeShadow);
        Gdiplus::SolidBrush fgBrush(badgeInk);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        if (badgeShadow.GetAlpha() > 0) {
            g.DrawString(str, 1, &font, rcShadow, &sf, &shBrush);
        }
        g.DrawString(str, 1, &font, rcGlyph, &sf, &fgBrush);
        if (sz >= 32.0f) {
            Gdiplus::RectF rcBold(rcGlyph.X + (std::max)(0.4f, sz * 0.004f), rcGlyph.Y, rcGlyph.Width, rcGlyph.Height);
            g.DrawString(str, 1, &font, rcBold, &sf, &fgBrush);
        }
    }
}

HBITMAP CreateColorFolderMenuBitmap(COLORREF color, int sizePx) {
    if (sizePx < 12) sizePx = 16;
    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = sizePx;
    bmi.bmiHeader.biHeight = -sizePx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* pBits = nullptr;
    HBITMAP hBmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &pBits, nullptr, 0);
    if (!hBmp || !pBits) return nullptr;
    memset(pBits, 0, (size_t)sizePx * sizePx * 4);

    Gdiplus::Bitmap gpBmp(sizePx, sizePx, sizePx * 4, PixelFormat32bppPARGB, (BYTE*)pBits);
    Gdiplus::Graphics g(&gpBmp);
    g.Clear(Gdiplus::Color(0, 0, 0, 0));
    DrawStyledFolder(g, 0.0f, 0.0f, (float)sizePx, color, 0, L"", FolderStyle::SystemNative);
    return hBmp;
}

static bool GetPngEncoderClsid(CLSID& outClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<BYTE> buf(size);
    auto* pInfo = (Gdiplus::ImageCodecInfo*)buf.data();
    Gdiplus::GetImageEncoders(num, size, pInfo);
    for (UINT i = 0; i < num; ++i) {
        if (pInfo[i].MimeType && wcscmp(pInfo[i].MimeType, L"image/png") == 0) {
            outClsid = pInfo[i].Clsid;
            return true;
        }
    }
    return false;
}

// Encode multi-resolution (16, 32, 48, 256) PNG-compressed Windows .ico file
static bool GenerateFolderIcoFile(const std::wstring& outIcoPath, COLORREF baseColor,
                                  wchar_t badgeGlyph, const std::wstring& coverImagePath,
                                  FolderStyle style,
                                  const std::wstring& origIconFile = L"", int origIconIndex = 0) {
    if (!coverImagePath.empty() && IsIcoFile(coverImagePath)) {
        return CopyFileW(coverImagePath.c_str(), outIcoPath.c_str(), FALSE) != FALSE;
    }

    CLSID pngClsid;
    if (!GetPngEncoderClsid(pngClsid)) return false;

    const int sizes[4] = { 16, 32, 48, 256 };
    std::vector<std::vector<BYTE>> pngFrames(4);

    // For procedural styles, render 256x256 master once and supersample-downsample to 16/32/48
    // so fine vector details stay crisp. For SystemNative, render each size directly from Windows'
    // pixel-hinted native icon frame (SHIL_SMALL/LARGE/EXTRALARGE/JUMBO) so 16/32/48 match Explorer's exact size!
    bool useNativePerSize = (style == FolderStyle::SystemNative && coverImagePath.empty());
    std::unique_ptr<Gdiplus::Bitmap> masterBmp;
    if (!useNativePerSize) {
        masterBmp = std::make_unique<Gdiplus::Bitmap>(256, 256, PixelFormat32bppARGB);
        Gdiplus::Graphics gMaster(masterBmp.get());
        gMaster.Clear(Gdiplus::Color(0, 0, 0, 0));
        DrawStyledFolder(gMaster, 0.0f, 0.0f, 256.0f, baseColor, badgeGlyph, coverImagePath, style, origIconFile, origIconIndex);
    }

    for (int i = 0; i < 4; ++i) {
        int s = sizes[i];
        Gdiplus::Bitmap bmp(s, s, PixelFormat32bppARGB);
        {
            Gdiplus::Graphics g(&bmp);
            g.Clear(Gdiplus::Color(0, 0, 0, 0));
            if (useNativePerSize) {
                DrawStyledFolder(g, 0.0f, 0.0f, (float)s, baseColor, badgeGlyph, coverImagePath, style, origIconFile, origIconIndex);
            } else {
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
                g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
                g.DrawImage(masterBmp.get(), 0, 0, s, s);
            }
        }

        IStream* pStream = nullptr;
        if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &pStream)) || !pStream) return false;
        if (bmp.Save(pStream, &pngClsid, nullptr) != Gdiplus::Ok) {
            pStream->Release();
            return false;
        }

        HGLOBAL hMem = nullptr;
        if (FAILED(GetHGlobalFromStream(pStream, &hMem)) || !hMem) {
            pStream->Release();
            return false;
        }
        SIZE_T len = GlobalSize(hMem);
        void* pData = GlobalLock(hMem);
        if (pData && len > 0) {
            pngFrames[i].resize(len);
            memcpy(pngFrames[i].data(), pData, len);
        }
        GlobalUnlock(hMem);
        pStream->Release();
        if (pngFrames[i].empty()) return false;
    }

#pragma pack(push, 1)
    struct IcoHeader {
        uint16_t reserved;
        uint16_t type;
        uint16_t count;
    };
    struct IcoEntry {
        uint8_t  width;
        uint8_t  height;
        uint8_t  colorCount;
        uint8_t  reserved;
        uint16_t planes;
        uint16_t bitCount;
        uint32_t bytesInRes;
        uint32_t imageOffset;
    };
#pragma pack(pop)

    IcoHeader hdr = { 0, 1, 4 };
    IcoEntry entries[4] = {};
    uint32_t offset = sizeof(IcoHeader) + sizeof(entries);
    for (int i = 0; i < 4; ++i) {
        entries[i].width = (sizes[i] >= 256) ? 0 : (uint8_t)sizes[i];
        entries[i].height = (sizes[i] >= 256) ? 0 : (uint8_t)sizes[i];
        entries[i].colorCount = 0;
        entries[i].reserved = 0;
        entries[i].planes = 1;
        entries[i].bitCount = 32;
        entries[i].bytesInRes = (uint32_t)pngFrames[i].size();
        entries[i].imageOffset = offset;
        offset += entries[i].bytesInRes;
    }

    HANDLE hFile = CreateFileW(outIcoPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    DWORD written = 0;
    bool ok = WriteFile(hFile, &hdr, sizeof(hdr), &written, nullptr) &&
              WriteFile(hFile, entries, sizeof(entries), &written, nullptr);
    for (int i = 0; ok && i < 4; ++i) {
        ok = WriteFile(hFile, pngFrames[i].data(), (DWORD)pngFrames[i].size(), &written, nullptr) != FALSE;
    }
    CloseHandle(hFile);
    if (!ok) {
        DeleteFileW(outIcoPath.c_str());
    }
    return ok;
}

bool CanCustomizeFolder(const std::wstring& folderPath) {
    if (folderPath.empty()) return false;
    if (ShellUtils::IsVirtualShellPath(folderPath)) return false;
    std::wstring norm = Util::NormalizePath(folderPath);
    if (norm.length() <= 3 && norm.length() >= 2 && norm[1] == L':') return false;
    if (norm == L"此电脑" || norm == L"This PC" || norm == L"\\\\wsl.localhost") return false;
    DWORD attr = GetFileAttributesW(norm.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return false;

    wchar_t winDir[MAX_PATH] = { 0 };
    if (GetWindowsDirectoryW(winDir, MAX_PATH) > 0) {
        if (_wcsicmp(norm.c_str(), winDir) == 0) return false;
    }
    return true;
}

static void DeleteOldNeoMdieIcons(const std::wstring& folderPath) {
    std::wstring pattern = Util::CombinePath(folderPath, L".neomdie_icon_*.ico");
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            std::wstring f = Util::CombinePath(folderPath, fd.cFileName);
            SetFileAttributesW(f.c_str(), FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(f.c_str());
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
}

struct OriginalIconBackup {
    bool valid = false;
    std::wstring iconRes;
    std::wstring iconFile;
    std::wstring iconIdx;
    DWORD origFolderAttrs = 0;
};

static OriginalIconBackup CaptureOriginalDesktopIniIcon(const std::wstring& folder) {
    OriginalIconBackup bk;
    bk.origFolderAttrs = GetFileAttributesW(folder.c_str());
    std::wstring iniPath = Util::CombinePath(folder, L"desktop.ini");
    if (GetFileAttributesW(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) return bk;

    // 1. Prefer an existing [NeoMDIE.Backup] if this folder was already customized by NeoMDIE
    if (GetPrivateProfileIntW(L"NeoMDIE.Backup", L"HasBackup", 0, iniPath.c_str()) != 0) {
        wchar_t res[MAX_PATH * 2] = { 0 };
        wchar_t file[MAX_PATH * 2] = { 0 };
        wchar_t idx[32] = { 0 };
        GetPrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconResource", L"", res, MAX_PATH * 2, iniPath.c_str());
        GetPrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconFile", L"", file, MAX_PATH * 2, iniPath.c_str());
        GetPrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconIndex", L"", idx, 32, iniPath.c_str());
        if (res[0] != L'\0' || file[0] != L'\0') {
            bk.valid = true;
            bk.iconRes = res;
            bk.iconFile = file;
            bk.iconIdx = idx;
            return bk;
        }
    }

    // 2. Otherwise snapshot current third-party icon from [.ShellClassInfo]
    wchar_t iconRes[MAX_PATH * 2] = { 0 };
    wchar_t iconFile[MAX_PATH * 2] = { 0 };
    wchar_t iconIdx[32] = { 0 };
    GetPrivateProfileStringW(L".ShellClassInfo", L"IconResource", L"", iconRes, MAX_PATH * 2, iniPath.c_str());
    GetPrivateProfileStringW(L".ShellClassInfo", L"IconFile", L"", iconFile, MAX_PATH * 2, iniPath.c_str());
    GetPrivateProfileStringW(L".ShellClassInfo", L"IconIndex", L"", iconIdx, 32, iniPath.c_str());

    bool hasOrigRes = (iconRes[0] != L'\0' && !IsNeoMdieIconSpec(iconRes));
    bool hasOrigFile = (iconFile[0] != L'\0' && !IsNeoMdieIconSpec(iconFile));
    if (!hasOrigRes && !hasOrigFile) return bk;

    bk.valid = true;
    if (hasOrigRes) bk.iconRes = iconRes;
    if (hasOrigFile) bk.iconFile = iconFile;
    if (iconIdx[0] != L'\0') bk.iconIdx = iconIdx;
    return bk;
}

static void PersistOriginalDesktopIniBackup(const std::wstring& folder, const OriginalIconBackup& bk) {
    if (!bk.valid) return;
    std::wstring iniPath = Util::CombinePath(folder, L"desktop.ini");
    if (GetFileAttributesW(iniPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_NORMAL);
    }
    WritePrivateProfileStringW(L"NeoMDIE.Backup", L"HasBackup", L"1", iniPath.c_str());
    WritePrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconResource", bk.iconRes.empty() ? nullptr : bk.iconRes.c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconFile", bk.iconFile.empty() ? nullptr : bk.iconFile.c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconIndex", bk.iconIdx.empty() ? nullptr : bk.iconIdx.c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"NeoMDIE.Backup", L"OrigFolderSystem",
                               (bk.origFolderAttrs != INVALID_FILE_ATTRIBUTES && (bk.origFolderAttrs & FILE_ATTRIBUTE_SYSTEM)) ? L"1" : L"0",
                               iniPath.c_str());
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, iniPath.c_str());
    SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
}

int ApplyCustomIconToFolders(const std::vector<std::wstring>& folderPaths,
                             COLORREF baseColor,
                             wchar_t badgeGlyph,
                             const std::wstring& coverImagePath,
                             FolderStyle style) {
    int applied = 0;
    ULONGLONG ts = GetTickCount64();

    for (const auto& rawPath : folderPaths) {
        if (!CanCustomizeFolder(rawPath)) continue;
        std::wstring folder = Util::NormalizePath(rawPath);

        // Capture any pre-existing third-party icon (Synology Drive, Dropbox, etc.) in memory BEFORE overwriting
        OriginalIconBackup origBackup = CaptureOriginalDesktopIniIcon(folder);

        std::wstring origIconFile;
        int origIconIndex = 0;
        if (style == FolderStyle::SystemNative) {
            ReadOriginalFolderIconSpec(folder, origIconFile, origIconIndex);
        }

        DeleteOldNeoMdieIcons(folder);
        std::wstring icoName = L".neomdie_icon_" + std::to_wstring(ts++) + L".ico";
        std::wstring icoPath = Util::CombinePath(folder, icoName);

        if (!GenerateFolderIcoFile(icoPath, baseColor, badgeGlyph, coverImagePath, style, origIconFile, origIconIndex)) {
            continue;
        }
        SetFileAttributesW(icoPath.c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);

        // Use official Windows Shell API so Explorer + Shell icon cache update immediately
        std::vector<wchar_t> icoRelBuf(icoName.begin(), icoName.end());
        icoRelBuf.push_back(L'\0');
        SHFOLDERCUSTOMSETTINGS fcs = { sizeof(fcs) };
        fcs.dwMask = FCSM_ICONFILE;
        fcs.pszIconFile = icoRelBuf.data();
        fcs.cchIconFile = 0;
        fcs.iIconIndex = 0;
        HRESULT hrFcs = SHGetSetFolderCustomSettings(&fcs, folder.c_str(), FCS_FORCEWRITE);

        if (FAILED(hrFcs)) {
            // Fallback manual desktop.ini write
            std::wstring iniPath = Util::CombinePath(folder, L"desktop.ini");
            if (GetFileAttributesW(iniPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
                SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_NORMAL);
            }
            std::wstring iconRes = icoName + L",0";
            WritePrivateProfileStringW(L".ShellClassInfo", L"IconResource", iconRes.c_str(), iniPath.c_str());
            WritePrivateProfileStringW(nullptr, nullptr, nullptr, iniPath.c_str());
            SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
            DWORD folderAttr = GetFileAttributesW(folder.c_str());
            if (folderAttr != INVALID_FILE_ATTRIBUTES) {
                SetFileAttributesW(folder.c_str(), folderAttr | FILE_ATTRIBUTE_READONLY);
            }
        }

        // Re-persist [NeoMDIE.Backup] AFTER SHGetSetFolderCustomSettings so the Shell API can never strip it!
        PersistOriginalDesktopIniBackup(folder, origBackup);

        // Pre-warm both large & small system image lists for this new .ico
        SHFILEINFOW sfiWarm = { 0 };
        SHGetFileInfoW(icoPath.c_str(), 0, &sfiWarm, sizeof(sfiWarm), SHGFI_SYSICONINDEX | SHGFI_LARGEICON);
        SHGetFileInfoW(icoPath.c_str(), 0, &sfiWarm, sizeof(sfiWarm), SHGFI_SYSICONINDEX | SHGFI_SMALLICON);

        SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSH, folder.c_str(), nullptr);
        std::wstring parent = ShellUtils::GetParentPath(folder);
        if (!parent.empty()) {
            SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, parent.c_str(), nullptr);
        }
        applied++;
    }

    if (applied > 0) {
        ShellUtils::ClearFileIconCache();
    }
    return applied;
}

int RestoreDefaultIconForFolders(const std::vector<std::wstring>& folderPaths) {
    int restored = 0;
    for (const auto& rawPath : folderPaths) {
        if (!CanCustomizeFolder(rawPath)) continue;
        std::wstring folder = Util::NormalizePath(rawPath);

        DeleteOldNeoMdieIcons(folder);

        std::wstring iniPath = Util::CombinePath(folder, L"desktop.ini");
        bool hasBackup = (GetFileAttributesW(iniPath.c_str()) != INVALID_FILE_ATTRIBUTES) &&
                         (GetPrivateProfileIntW(L"NeoMDIE.Backup", L"HasBackup", 0, iniPath.c_str()) != 0);

        if (hasBackup) {
            // Restore the exact original third-party / special folder icon that existed before NeoMDIE customized it
            wchar_t origRes[MAX_PATH * 2] = { 0 };
            wchar_t origFile[MAX_PATH * 2] = { 0 };
            wchar_t origIdx[32] = { 0 };
            GetPrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconResource", L"", origRes, MAX_PATH * 2, iniPath.c_str());
            GetPrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconFile", L"", origFile, MAX_PATH * 2, iniPath.c_str());
            GetPrivateProfileStringW(L"NeoMDIE.Backup", L"OrigIconIndex", L"", origIdx, 32, iniPath.c_str());
            bool origWasSystem = (GetPrivateProfileIntW(L"NeoMDIE.Backup", L"OrigFolderSystem", 0, iniPath.c_str()) != 0);

            std::wstring parsedFile;
            int parsedIdx = 0;
            if (origRes[0]) {
                ParseIconSpec(folder, origRes, parsedFile, parsedIdx);
            } else if (origFile[0]) {
                ParseIconSpec(folder, origFile, parsedFile, parsedIdx);
                if (origIdx[0]) parsedIdx = _wtoi(origIdx);
            }
            if (!parsedFile.empty()) {
                std::vector<wchar_t> fileBuf(parsedFile.begin(), parsedFile.end());
                fileBuf.push_back(L'\0');
                SHFOLDERCUSTOMSETTINGS fcs = { sizeof(fcs) };
                fcs.dwMask = FCSM_ICONFILE;
                fcs.pszIconFile = fileBuf.data();
                fcs.iIconIndex = parsedIdx;
                SHGetSetFolderCustomSettings(&fcs, folder.c_str(), FCS_FORCEWRITE);
            }

            // Re-apply the exact original desktop.ini fields verbatim and remove [NeoMDIE.Backup]
            SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_NORMAL);
            WritePrivateProfileStringW(L".ShellClassInfo", L"IconResource", origRes[0] ? origRes : nullptr, iniPath.c_str());
            WritePrivateProfileStringW(L".ShellClassInfo", L"IconFile", origFile[0] ? origFile : nullptr, iniPath.c_str());
            WritePrivateProfileStringW(L".ShellClassInfo", L"IconIndex", origIdx[0] ? origIdx : nullptr, iniPath.c_str());
            WritePrivateProfileStringW(L"NeoMDIE.Backup", nullptr, nullptr, iniPath.c_str()); // Delete backup section
            WritePrivateProfileStringW(nullptr, nullptr, nullptr, iniPath.c_str());
            SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);

            DWORD folderAttr = GetFileAttributesW(folder.c_str());
            if (folderAttr != INVALID_FILE_ATTRIBUTES) {
                DWORD newAttr = folderAttr | FILE_ATTRIBUTE_READONLY;
                if (origWasSystem) newAttr |= FILE_ATTRIBUTE_SYSTEM;
                SetFileAttributesW(folder.c_str(), newAttr);
            }
        } else {
            // Normal folder: clear custom icon via official Shell API and remove desktop.ini if empty
            SHFOLDERCUSTOMSETTINGS fcs = { sizeof(fcs) };
            fcs.dwMask = FCSM_ICONFILE;
            fcs.pszIconFile = nullptr;
            fcs.cchIconFile = 0;
            fcs.iIconIndex = 0;
            SHGetSetFolderCustomSettings(&fcs, folder.c_str(), FCS_FORCEWRITE);

            if (GetFileAttributesW(iniPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
                SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_NORMAL);
                WritePrivateProfileStringW(L".ShellClassInfo", L"IconResource", nullptr, iniPath.c_str());
                WritePrivateProfileStringW(L".ShellClassInfo", L"IconFile", nullptr, iniPath.c_str());
                WritePrivateProfileStringW(L".ShellClassInfo", L"IconIndex", nullptr, iniPath.c_str());
                WritePrivateProfileStringW(nullptr, nullptr, nullptr, iniPath.c_str());

                wchar_t secBuf[256] = { 0 };
                DWORD len = GetPrivateProfileSectionW(L".ShellClassInfo", secBuf, 256, iniPath.c_str());
                if (len == 0) {
                    DeleteFileW(iniPath.c_str());
                } else {
                    SetFileAttributesW(iniPath.c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
                }
            }

            DWORD folderAttr = GetFileAttributesW(folder.c_str());
            if (folderAttr != INVALID_FILE_ATTRIBUTES && (folderAttr & FILE_ATTRIBUTE_READONLY)) {
                SetFileAttributesW(folder.c_str(), folderAttr & ~FILE_ATTRIBUTE_READONLY);
            }
        }

        SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSH, folder.c_str(), nullptr);
        std::wstring parent = ShellUtils::GetParentPath(folder);
        if (!parent.empty()) {
            SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, parent.c_str(), nullptr);
        }
        restored++;
    }

    if (restored > 0) {
        ShellUtils::ClearFileIconCache();
    }
    return restored;
}

// ============================================================================
// Fluent Modal Dialog: Customize Folder Icon (8 Styles x 16+ Colors x 24 Badges)
// ============================================================================
struct FolderIconDlgState {
    HWND hwndParent = nullptr;
    std::vector<std::wstring> targetFolders;
    int styleTab = 1;                           // 0 = Thematic (12), 1 = Material (8, starts with SystemNative)
    FolderStyle selectedStyle = FolderStyle::SystemNative;
    COLORREF selectedColor = kPaletteColors[0]; // Default Swatch 0 = Authentic System Gold (untouched native folder!)
    int selectedColorIdx = 0;                   // -1 = custom color
    int selectedBadgeIdx = 0;                   // 0 = none
    std::wstring coverImagePath;
    std::wstring previewOrigIconFile;
    int previewOrigIconIndex = 0;
    bool appliedOrRestored = false;

    int hoverStyleTab = -1;
    int hoverStyleIdx = -1;
    int hoverColorIdx = -2;   // -2 none, 0..15 preset, 16 custom color btn
    int hoverBadgeIdx = -1;

    RECT rcStyleTabBtns[2] = {};
    RECT rcStyleTiles[12] = {};
    RECT rcColorSwatches[17] = {}; // 0..15 presets, 16 custom picker
    RECT rcBadgeTiles[24] = {};

    HWND hBtnImportImg = nullptr;
    HWND hBtnClearImg = nullptr;
    HWND hBtnRestore = nullptr;
    HWND hBtnCancel = nullptr;
    HWND hBtnApply = nullptr;
};

static void DrawDlgButton(LPDRAWITEMSTRUCT pdis, HWND hwndDlg, bool isPrimary) {
    if (!pdis) return;
    bool isDown = (pdis->itemState & ODS_SELECTED) != 0;
    bool isDark = Theme::Get().IsDarkMode();
    HDC hdc = pdis->hDC;
    RECT rc = pdis->rcItem;

    FillRect(hdc, &rc, Theme::Get().BrushBackground());
    COLORREF bg, border, fg;
    if (isPrimary) {
        COLORREF acc = Theme::Get().ClrAccent();
        bg = isDown ? RGB((int)(GetRValue(acc) * 0.82), (int)(GetGValue(acc) * 0.82), (int)(GetBValue(acc) * 0.82)) : acc;
        border = bg;
        fg = RGB(255, 255, 255);
    } else {
        bg = isDown ? Theme::Get().ClrHover() : (isDark ? RGB(45, 48, 54) : RGB(246, 247, 249));
        border = Theme::Get().ClrBorder();
        fg = Theme::Get().ClrTextPrimary();
    }

    Theme::DrawSmoothRoundRect(hdc, rc, Theme::Get().Scale(6, hwndDlg), bg, border, 1.0f);
    wchar_t text[128] = { 0 };
    GetWindowTextW(pdis->hwndItem, text, 128);
    HFONT hFont = Theme::Get().GetUIFont(hwndDlg);
    HGDIOBJ oldF = SelectObject(hdc, hFont);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, fg);
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldF);
}

static HWND CreateDlgButton(HWND parent, int id, const wchar_t* text, int x, int y, int w, int h) {
    return CreateWindowExW(0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        x, y, w, h, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
}

static void LayoutFolderIconDlg(HWND hwnd, FolderIconDlgState* st) {
    if (!st) return;
    RECT rc = { 0 };
    GetClientRect(hwnd, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    int pad = Theme::Get().Scale(20, hwnd);
    int leftW = Theme::Get().Scale(184, hwnd);
    int rightX = pad + leftW + Theme::Get().Scale(18, hwnd);
    int rightW = cw - pad - rightX;

    // 1. Style category tabs (top-right of style header) + Style tiles (up to 3 rows x 4 cols)
    int tabW = Theme::Get().Scale(88, hwnd);
    int tabH = Theme::Get().Scale(22, hwnd);
    int tabGap = Theme::Get().Scale(6, hwnd);
    st->rcStyleTabBtns[1] = { cw - pad - tabW, pad - Theme::Get().Scale(2, hwnd), cw - pad, pad - Theme::Get().Scale(2, hwnd) + tabH };
    st->rcStyleTabBtns[0] = { st->rcStyleTabBtns[1].left - tabGap - tabW, pad - Theme::Get().Scale(2, hwnd), st->rcStyleTabBtns[1].left - tabGap, pad - Theme::Get().Scale(2, hwnd) + tabH };

    int stGap = Theme::Get().Scale(6, hwnd);
    int stW = (rightW - stGap * 3) / 4;
    int stH = Theme::Get().Scale(34, hwnd);
    int stTop = pad + Theme::Get().Scale(24, hwnd);
    for (int i = 0; i < 12; ++i) {
        int r = i / 4;
        int c = i % 4;
        int sx = rightX + c * (stW + stGap);
        int sy = stTop + r * (stH + stGap);
        st->rcStyleTiles[i] = { sx, sy, sx + stW, sy + stH };
    }

    // 2. Color swatches: 2 rows x 8 cols
    int colorHdrY = stTop + 3 * (stH + stGap) + Theme::Get().Scale(10, hwnd);
    int custW = Theme::Get().Scale(82, hwnd);
    int custH = Theme::Get().Scale(22, hwnd);
    st->rcColorSwatches[16] = { cw - pad - custW, colorHdrY - Theme::Get().Scale(2, hwnd), cw - pad, colorHdrY - Theme::Get().Scale(2, hwnd) + custH };

    int swSz = Theme::Get().Scale(24, hwnd);
    int swGap = Theme::Get().Scale(8, hwnd);
    int swTop = colorHdrY + Theme::Get().Scale(24, hwnd);
    for (int i = 0; i < 16; ++i) {
        int r = i / 8;
        int c = i % 8;
        int sx = rightX + c * (swSz + swGap);
        int sy = swTop + r * (swSz + swGap);
        st->rcColorSwatches[i] = { sx, sy, sx + swSz, sy + swSz };
    }

    // 3. Badge grid: 3 rows x 8 cols
    int badgeTop = swTop + 2 * (swSz + swGap) + Theme::Get().Scale(26, hwnd);
    int bSz = Theme::Get().Scale(30, hwnd);
    int bGap = Theme::Get().Scale(6, hwnd);
    for (int i = 0; i < 24; ++i) {
        int r = i / 8;
        int c = i % 8;
        int bx = rightX + c * (bSz + bGap);
        int by = badgeTop + r * (bSz + bGap);
        st->rcBadgeTiles[i] = { bx, by, bx + bSz, by + bSz };
    }

    // Cover image buttons under left preview card
    int imgBtnY = pad + Theme::Get().Scale(254, hwnd);
    int imgBtnH = Theme::Get().Scale(30, hwnd);
    if (st->coverImagePath.empty()) {
        MoveWindow(st->hBtnImportImg, pad, imgBtnY, leftW, imgBtnH, TRUE);
        ShowWindow(st->hBtnClearImg, SW_HIDE);
    } else {
        int clearW = Theme::Get().Scale(62, hwnd);
        int gap = Theme::Get().Scale(6, hwnd);
        MoveWindow(st->hBtnImportImg, pad, imgBtnY, leftW - clearW - gap, imgBtnH, TRUE);
        MoveWindow(st->hBtnClearImg, pad + leftW - clearW, imgBtnY, clearW, imgBtnH, TRUE);
        ShowWindow(st->hBtnClearImg, SW_SHOW);
    }

    // Bottom action bar
    int btnH = Theme::Get().Scale(32, hwnd);
    int btnY = ch - pad - btnH;
    int btnGap = Theme::Get().Scale(10, hwnd);
    int restoreW = Theme::Get().Scale(116, hwnd);
    int cancelW = Theme::Get().Scale(86, hwnd);
    int applyW = Theme::Get().Scale(110, hwnd);

    MoveWindow(st->hBtnRestore, pad, btnY, restoreW, btnH, TRUE);
    MoveWindow(st->hBtnApply, cw - pad - applyW, btnY, applyW, btnH, TRUE);
    MoveWindow(st->hBtnCancel, cw - pad - applyW - btnGap - cancelW, btnY, cancelW, btnH, TRUE);
}

static LRESULT CALLBACK FolderIconDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = (FolderIconDlgState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_CREATE: {
        auto* pcs = (LPCREATESTRUCTW)lParam;
        st = (FolderIconDlgState*)pcs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
        Theme::Get().ApplyToWindow(hwnd);

        auto& i18n = I18n::Get();
        st->hBtnImportImg = CreateDlgButton(hwnd, 3001, i18n.Pick(L"导入图片 / ICO...", L"匯入圖片 / ICO...", L"Import Image / ICO...", L"画像 / ICO を選択..."), 0, 0, 0, 0);
        st->hBtnClearImg  = CreateDlgButton(hwnd, 3002, i18n.Pick(L"清除", L"清除", L"Clear", L"クリア"), 0, 0, 0, 0);
        st->hBtnRestore   = CreateDlgButton(hwnd, 3003, i18n.Pick(L"恢复默认图标", L"還原預設圖示", L"Restore Default", L"既定に戻す"), 0, 0, 0, 0);
        st->hBtnCancel    = CreateDlgButton(hwnd, IDCANCEL, i18n.Pick(L"取消", L"取消", L"Cancel", L"キャンセル"), 0, 0, 0, 0);
        st->hBtnApply     = CreateDlgButton(hwnd, IDOK, i18n.Pick(L"应用图标", L"套用圖示", L"Apply Icon", L"適用"), 0, 0, 0, 0);

        LayoutFolderIconDlg(hwnd, st);
        return 0;
    }
    case WM_SIZE:
        LayoutFolderIconDlg(hwnd, st);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DRAWITEM: {
        auto* pdis = (LPDRAWITEMSTRUCT)lParam;
        if (pdis) {
            DrawDlgButton(pdis, hwnd, pdis->CtlID == IDOK);
            return TRUE;
        }
        break;
    }
    case WM_MOUSEMOVE: {
        if (!st) break;
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int newHoverTab = -1;
        for (int i = 0; i < 2; ++i) {
            if (PtInRect(&st->rcStyleTabBtns[i], pt)) { newHoverTab = i; break; }
        }
        int visibleStyles = (st->styleTab == 0) ? 12 : 8;
        int newHoverS = -1;
        for (int i = 0; i < visibleStyles; ++i) {
            if (PtInRect(&st->rcStyleTiles[i], pt)) { newHoverS = i; break; }
        }
        int newHoverC = -2;
        for (int i = 0; i < 17; ++i) {
            if (PtInRect(&st->rcColorSwatches[i], pt)) { newHoverC = i; break; }
        }
        int newHoverB = -1;
        for (int i = 0; i < 24; ++i) {
            if (PtInRect(&st->rcBadgeTiles[i], pt)) { newHoverB = i; break; }
        }
        if (newHoverTab != st->hoverStyleTab || newHoverS != st->hoverStyleIdx || newHoverC != st->hoverColorIdx || newHoverB != st->hoverBadgeIdx) {
            st->hoverStyleTab = newHoverTab;
            st->hoverStyleIdx = newHoverS;
            st->hoverColorIdx = newHoverC;
            st->hoverBadgeIdx = newHoverB;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;
    }
    case WM_LBUTTONDOWN: {
        if (!st) break;
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        for (int i = 0; i < 2; ++i) {
            if (PtInRect(&st->rcStyleTabBtns[i], pt)) {
                if (st->styleTab != i) {
                    st->styleTab = i;
                    st->hoverStyleIdx = -1;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
        }
        int visibleStyles = (st->styleTab == 0) ? 12 : 8;
        int styleBase = (st->styleTab == 0) ? 8 : 0;
        for (int i = 0; i < visibleStyles; ++i) {
            if (PtInRect(&st->rcStyleTiles[i], pt)) {
                st->selectedStyle = (FolderStyle)(styleBase + i);
                if (IsIcoFile(st->coverImagePath)) st->coverImagePath.clear();
                LayoutFolderIconDlg(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        for (int i = 0; i < 16; ++i) {
            if (PtInRect(&st->rcColorSwatches[i], pt)) {
                st->selectedColor = kPaletteColors[i];
                st->selectedColorIdx = i;
                if (IsIcoFile(st->coverImagePath)) st->coverImagePath.clear();
                LayoutFolderIconDlg(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (PtInRect(&st->rcColorSwatches[16], pt)) {
            static COLORREF s_customColors[16] = { 0 };
            CHOOSECOLORW cc = { sizeof(cc) };
            cc.hwndOwner = hwnd;
            cc.rgbResult = st->selectedColor;
            cc.lpCustColors = s_customColors;
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColorW(&cc)) {
                st->selectedColor = cc.rgbResult;
                st->selectedColorIdx = -1;
                if (IsIcoFile(st->coverImagePath)) st->coverImagePath.clear();
                LayoutFolderIconDlg(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        for (int i = 0; i < 24; ++i) {
            if (PtInRect(&st->rcBadgeTiles[i], pt)) {
                st->selectedBadgeIdx = i;
                if (!st->coverImagePath.empty()) {
                    st->coverImagePath.clear();
                    LayoutFolderIconDlg(hwnd, st);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rcClient = { 0 };
        GetClientRect(hwnd, &rcClient);

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBM = CreateCompatibleBitmap(hdc, rcClient.right, rcClient.bottom);
        HGDIOBJ oldBM = SelectObject(memDC, memBM);

        FillRect(memDC, &rcClient, Theme::Get().BrushBackground());
        SetBkMode(memDC, TRANSPARENT);

        auto& i18n = I18n::Get();
        bool isDark = Theme::Get().IsDarkMode();
        int pad = Theme::Get().Scale(20, hwnd);
        int leftW = Theme::Get().Scale(184, hwnd);
        int rightX = pad + leftW + Theme::Get().Scale(18, hwnd);

        HFONT hUi = Theme::Get().GetUIFont(hwnd);
        HFONT hBold = Theme::Get().GetUIFontBold(hwnd);
        HGDIOBJ oldFont = SelectObject(memDC, hBold);

        if (st) {
            // 1. Left large live preview card
            RECT rcPrevCard = { pad, pad, pad + leftW, pad + Theme::Get().Scale(242, hwnd) };
            Theme::DrawSmoothRoundRect(memDC, rcPrevCard, Theme::Get().Scale(10, hwnd),
                                       Theme::Get().ClrSurface(), Theme::Get().ClrBorder(), 1.0f);

            int iconSz = Theme::Get().Scale(132, hwnd);
            float ix = (float)(rcPrevCard.left + (leftW - iconSz) / 2);
            float iy = (float)(rcPrevCard.top + Theme::Get().Scale(24, hwnd));
            {
                Gdiplus::Graphics g(memDC);
                wchar_t glyph = (st->selectedBadgeIdx >= 0 && st->selectedBadgeIdx < 24) ? kBadgeGlyphs[st->selectedBadgeIdx] : 0;
                DrawStyledFolder(g, ix, iy, (float)iconSz, st->selectedColor, glyph, st->coverImagePath, st->selectedStyle,
                                 st->previewOrigIconFile, st->previewOrigIconIndex);
            }

            std::wstring targetLabel;
            if (st->targetFolders.size() == 1) {
                targetLabel = PathFindFileNameW(st->targetFolders[0].c_str());
            } else {
                wchar_t cntBuf[64];
                StringCchPrintfW(cntBuf, 64,
                    i18n.Pick(L"已选择 %d 个文件夹", L"已選取 %d 個資料夾", L"%d folders selected", L"%d 個のフォルダーを選択"),
                    (int)st->targetFolders.size());
                targetLabel = cntBuf;
            }
            SelectObject(memDC, hBold);
            SetTextColor(memDC, Theme::Get().ClrTextPrimary());
            RECT rcTargetLbl = { rcPrevCard.left + Theme::Get().Scale(10, hwnd),
                                 rcPrevCard.bottom - Theme::Get().Scale(52, hwnd),
                                 rcPrevCard.right - Theme::Get().Scale(10, hwnd),
                                 rcPrevCard.bottom - Theme::Get().Scale(30, hwnd) };
            DrawTextW(memDC, targetLabel.c_str(), -1, &rcTargetLbl, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            SelectObject(memDC, hUi);
            SetTextColor(memDC, Theme::Get().ClrTextSecondary());
            RECT rcStyleSub = { rcPrevCard.left + Theme::Get().Scale(10, hwnd),
                                rcPrevCard.bottom - Theme::Get().Scale(28, hwnd),
                                rcPrevCard.right - Theme::Get().Scale(10, hwnd),
                                rcPrevCard.bottom - Theme::Get().Scale(10, hwnd) };
            DrawTextW(memDC, GetStyleName(st->selectedStyle), -1, &rcStyleSub, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            // 2. Right section 1: Style header + 2 category tabs + Style cards
            SelectObject(memDC, hBold);
            SetTextColor(memDC, Theme::Get().ClrTextPrimary());
            RECT rcStyleHdr = { rightX, pad, st->rcStyleTabBtns[0].left - Theme::Get().Scale(8, hwnd), pad + Theme::Get().Scale(18, hwnd) };
            DrawTextW(memDC, i18n.Pick(L"图标风格与主题", L"圖示風格與主題", L"Folder Style & Theme", L"スタイルとテーマ"), -1, &rcStyleHdr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            const wchar_t* tabLabels[2] = {
                i18n.Pick(L"主题插画 (12)", L"主題插畫 (12)", L"Themes (12)", L"テーマ (12)"),
                i18n.Pick(L"材质风格 (8)",  L"材質風格 (8)",  L"Materials (8)", L"質感 (8)")
            };
            for (int t = 0; t < 2; ++t) {
                RECT tr = st->rcStyleTabBtns[t];
                bool isAct = (st->styleTab == t);
                bool isHov = (st->hoverStyleTab == t);
                COLORREF bg = isAct
                    ? (isDark ? RGB(42, 64, 92) : RGB(224, 238, 252))
                    : (isHov ? Theme::Get().ClrHover() : Theme::Get().ClrSurface());
                COLORREF bd = isAct ? Theme::Get().ClrAccent() : Theme::Get().ClrBorder();
                Theme::DrawSmoothRoundRect(memDC, tr, Theme::Get().Scale(5, hwnd), bg, bd, isAct ? 1.5f : 1.0f);
                SelectObject(memDC, isAct ? hBold : hUi);
                SetTextColor(memDC, isAct ? Theme::Get().ClrAccent() : Theme::Get().ClrTextPrimary());
                DrawTextW(memDC, tabLabels[t], -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            {
                Gdiplus::Graphics g(memDC);
                int miniSz = Theme::Get().Scale(22, hwnd);
                int visibleStyles = (st->styleTab == 0) ? 12 : 8;
                int styleBase = (st->styleTab == 0) ? 8 : 0;
                for (int i = 0; i < visibleStyles; ++i) {
                    FolderStyle curSt = (FolderStyle)(styleBase + i);
                    RECT tr = st->rcStyleTiles[i];
                    bool isSel = (st->selectedStyle == curSt);
                    bool isHov = (st->hoverStyleIdx == i);
                    COLORREF tileBg = isSel
                        ? (isDark ? RGB(42, 64, 92) : RGB(224, 238, 252))
                        : (isHov ? Theme::Get().ClrHover() : Theme::Get().ClrSurface());
                    COLORREF tileBd = isSel ? Theme::Get().ClrAccent() : Theme::Get().ClrBorder();
                    Theme::DrawSmoothRoundRect(memDC, tr, Theme::Get().Scale(6, hwnd), tileBg, tileBd, isSel ? 1.5f : 1.0f);

                    float mx = (float)(tr.left + Theme::Get().Scale(6, hwnd));
                    float my = (float)(tr.top + ((tr.bottom - tr.top) - miniSz) / 2);
                    DrawStyledFolder(g, mx, my, (float)miniSz, st->selectedColor, 0, L"", curSt,
                                     (curSt == FolderStyle::SystemNative) ? st->previewOrigIconFile : L"",
                                     (curSt == FolderStyle::SystemNative) ? st->previewOrigIconIndex : 0);

                    SelectObject(memDC, hUi);
                    SetTextColor(memDC, isSel ? Theme::Get().ClrAccent() : Theme::Get().ClrTextPrimary());
                    RECT rcName = { tr.left + Theme::Get().Scale(31, hwnd), tr.top, tr.right - Theme::Get().Scale(4, hwnd), tr.bottom };
                    DrawTextW(memDC, GetStyleName(curSt), -1, &rcName, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                }
            }

            // 3. Right section 2: Folder Color header + Custom color pill + 16 swatches
            int colorHdrY = st->rcColorSwatches[0].top - Theme::Get().Scale(24, hwnd);
            SelectObject(memDC, hBold);
            SetTextColor(memDC, Theme::Get().ClrTextPrimary());
            RECT rcColorHdr = { rightX, colorHdrY, st->rcColorSwatches[16].left - Theme::Get().Scale(8, hwnd), colorHdrY + Theme::Get().Scale(20, hwnd) };
            DrawTextW(memDC, i18n.Pick(L"文件夹颜色", L"資料夾顏色", L"Folder Color", L"フォルダーの色"), -1, &rcColorHdr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            {
                RECT rcCust = st->rcColorSwatches[16];
                COLORREF custBg = (st->hoverColorIdx == 16) ? Theme::Get().ClrHover() : Theme::Get().ClrSurface();
                COLORREF custBd = (st->selectedColorIdx == -1) ? Theme::Get().ClrAccent() : Theme::Get().ClrBorder();
                Theme::DrawSmoothRoundRect(memDC, rcCust, Theme::Get().Scale(5, hwnd), custBg, custBd, (st->selectedColorIdx == -1) ? 1.5f : 1.0f);
                SelectObject(memDC, hUi);
                SetTextColor(memDC, Theme::Get().ClrTextPrimary());
                DrawTextW(memDC, i18n.Pick(L"自定义...", L"自訂...", L"Custom...", L"カスタム..."), -1, &rcCust, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            {
                Gdiplus::Graphics g(memDC);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                for (int i = 0; i < 16; ++i) {
                    RECT sr = st->rcColorSwatches[i];
                    COLORREF col = kPaletteColors[i];
                    bool isSel = (st->selectedColorIdx == i);
                    bool isHov = (st->hoverColorIdx == i);

                    if (isSel || isHov) {
                        COLORREF ringClr = isSel ? Theme::Get().ClrAccent() : Theme::Get().ClrBorder();
                        Gdiplus::Pen ringPen(Gdiplus::Color(255, GetRValue(ringClr), GetGValue(ringClr), GetBValue(ringClr)), isSel ? 2.0f : 1.2f);
                        g.DrawEllipse(&ringPen, (float)sr.left - 2.0f, (float)sr.top - 2.0f,
                                      (float)(sr.right - sr.left) + 4.0f, (float)(sr.bottom - sr.top) + 4.0f);
                    }
                    Gdiplus::SolidBrush swBr(Gdiplus::Color(255, GetRValue(col), GetGValue(col), GetBValue(col)));
                    g.FillEllipse(&swBr, (float)sr.left + 1.0f, (float)sr.top + 1.0f,
                                  (float)(sr.right - sr.left) - 2.0f, (float)(sr.bottom - sr.top) - 2.0f);
                }
            }

            // 4. Right section 3: Semantic Badge grid
            int badgeHdrY = st->rcBadgeTiles[0].top - Theme::Get().Scale(22, hwnd);
            SelectObject(memDC, hBold);
            SetTextColor(memDC, Theme::Get().ClrTextPrimary());
            RECT rcBadgeHdr = { rightX, badgeHdrY, rcClient.right - pad, badgeHdrY + Theme::Get().Scale(18, hwnd) };
            DrawTextW(memDC, i18n.Pick(L"中心角标（可选）", L"中心角標（可選）", L"Center Badge (Optional)", L"中央バッジ（任意）"), -1, &rcBadgeHdr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            HFONT hIconF = Theme::Get().GetIconFont(Theme::Get().Scale(14, hwnd), hwnd);
            for (int i = 0; i < 24; ++i) {
                RECT br = st->rcBadgeTiles[i];
                bool isSel = (st->selectedBadgeIdx == i && st->coverImagePath.empty());
                bool isHov = (st->hoverBadgeIdx == i);
                COLORREF tileBg = isSel
                    ? (isDark ? RGB(42, 64, 92) : RGB(224, 238, 252))
                    : (isHov ? Theme::Get().ClrHover() : Theme::Get().ClrSurface());
                COLORREF tileBd = isSel ? Theme::Get().ClrAccent() : Theme::Get().ClrBorder();
                Theme::DrawSmoothRoundRect(memDC, br, Theme::Get().Scale(6, hwnd), tileBg, tileBd, isSel ? 1.5f : 1.0f);

                if (kBadgeGlyphs[i] == 0) {
                    SelectObject(memDC, hUi);
                    SetTextColor(memDC, Theme::Get().ClrTextSecondary());
                    DrawTextW(memDC, i18n.Pick(L"无", L"無", L"None", L"無"), -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                } else {
                    SelectObject(memDC, hIconF);
                    SetTextColor(memDC, isSel ? Theme::Get().ClrAccent() : Theme::Get().ClrTextPrimary());
                    wchar_t gStr[2] = { kBadgeGlyphs[i], 0 };
                    DrawTextW(memDC, gStr, 1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
            }
            DeleteObject(hIconF);
        }

        SelectObject(memDC, oldFont);
        BitBlt(hdc, 0, 0, rcClient.right, rcClient.bottom, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBM);
        DeleteObject(memBM);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (!st) break;
        if (id == 3001) {
            wchar_t fileBuf[MAX_PATH] = { 0 };
            OPENFILENAMEW ofn = { sizeof(ofn) };
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"Images / Icons (*.png;*.jpg;*.jpeg;*.bmp;*.ico)\0*.png;*.jpg;*.jpeg;*.bmp;*.ico\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = fileBuf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                st->coverImagePath = fileBuf;
                LayoutFolderIconDlg(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (id == 3002) {
            st->coverImagePath.clear();
            LayoutFolderIconDlg(hwnd, st);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (id == 3003) {
            if (RestoreDefaultIconForFolders(st->targetFolders) > 0) {
                st->appliedOrRestored = true;
            }
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDOK) {
            wchar_t glyph = (st->selectedBadgeIdx >= 0 && st->selectedBadgeIdx < 24) ? kBadgeGlyphs[st->selectedBadgeIdx] : 0;
            if (ApplyCustomIconToFolders(st->targetFolders, st->selectedColor, glyph, st->coverImagePath, st->selectedStyle) > 0) {
                st->appliedOrRestored = true;
            }
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool ShowCustomizeDialog(HWND hwndParent, const std::vector<std::wstring>& folderPaths) {
    std::vector<std::wstring> validFolders;
    for (const auto& p : folderPaths) {
        if (CanCustomizeFolder(p)) validFolders.push_back(p);
    }
    if (validFolders.empty()) return false;

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = { sizeof(wc) };
    if (!GetClassInfoExW(hInst, FOLDER_ICON_DLG_CLASS, &wc)) {
        wc.lpfnWndProc = FolderIconDlgProc;
        wc.hInstance = hInst;
        wc.lpszClassName = FOLDER_ICON_DLG_CLASS;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = Theme::Get().BrushBackground();
        RegisterClassExW(&wc);
    }

    FolderIconDlgState st;
    st.hwndParent = hwndParent;
    st.targetFolders = std::move(validFolders);
    if (!st.targetFolders.empty()) {
        ReadOriginalFolderIconSpec(st.targetFolders[0], st.previewOrigIconFile, st.previewOrigIconIndex);
    }

    int clientW = Theme::Get().Scale(624, hwndParent);
    int clientH = Theme::Get().Scale(462, hwndParent);
    const wchar_t* title = I18n::Get().Pick(L"定制文件夹图标", L"自訂資料夾圖示", L"Customize Folder Icon", L"フォルダー アイコンのカスタマイズ");

    HWND hwndDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, FOLDER_ICON_DLG_CLASS, title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
        0, 0, 100, 100, hwndParent, nullptr, hInst, &st);
    if (!hwndDlg) return false;

    DWORD style = (DWORD)GetWindowLongPtrW(hwndDlg, GWL_STYLE);
    DWORD exStyle = (DWORD)GetWindowLongPtrW(hwndDlg, GWL_EXSTYLE);
    RECT rcAdj = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rcAdj, style, FALSE, exStyle);
    int winW = rcAdj.right - rcAdj.left;
    int winH = rcAdj.bottom - rcAdj.top;
    RECT rcParent = { 0 };
    if (hwndParent && IsWindow(hwndParent)) {
        GetWindowRect(hwndParent, &rcParent);
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcParent, 0);
    }
    int px = rcParent.left + ((rcParent.right - rcParent.left) - winW) / 2;
    int py = rcParent.top + ((rcParent.bottom - rcParent.top) - winH) / 2;
    SetWindowPos(hwndDlg, nullptr, px, py, winW, winH, SWP_NOZORDER);

    if (hwndParent) EnableWindow(hwndParent, FALSE);
    ShowWindow(hwndDlg, SW_SHOW);
    UpdateWindow(hwndDlg);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsWindow(hwndDlg)) break;
        if (!IsDialogMessageW(hwndDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (hwndParent) {
        EnableWindow(hwndParent, TRUE);
        SetForegroundWindow(hwndParent);
    }
    return st.appliedOrRestored;
}

} // namespace FolderIconCustomizer
