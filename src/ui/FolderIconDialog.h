#pragma once
#include "..\Common.h"
#include <vector>
#include <string>

namespace FolderIconCustomizer {

enum class FolderStyle : int {
    // Material & surface styles (0..7)
    SystemNative = 0, // Authentic Windows system folder (keep original or HSL-recolor native gradient) + badge
    Fluent       = 1, // Classic Win11 2-layer gradient + paper slip
    Glass        = 2, // Frosted acrylic glass with diagonal sheen
    Matte        = 3, // Soft ceramic matte finish with subtle satin highlight
    Tactile      = 4, // 3D beveled embossed tactile folder
    Aurora       = 5, // Vibrant multi-hue aurora gradient with soft sheen arc
    NeonDark     = 6, // Dark carbon body with vibrant neon glow border & badge
    Metallic     = 7, // Brushed metallic sheen with specular highlight band

    // Cromaleta-inspired thematic vector illustrations (8..19)
    Terminal = 8,  // Code/Dev: Dark brushed metal with dots & ">_" prompt
    Commits  = 9,  // Git/Code: Contribution heatmap pixel grid
    Notebook = 10, // Notes/Docs: Spiral ring binding + ruled lines
    Cinema   = 11, // Video/Movies: Clapperboard top stripes + slate lines
    Vinyl    = 12, // Music/Audio: Peeking vinyl record disc
    Polaroid = 13, // Photos: White Polaroid body + rainbow stripe
    Zipper   = 14, // Archive/ZIP: Metallic zipper teeth & slider pull
    Package  = 15, // Downloads: Parcel tape + shipping barcode label
    Circuit  = 16, // Hardware/PCB: Central gold IC chip + glowing traces
    Cube3D   = 17, // 3D/Design: Isometric 3D cube + subtle blueprint grid
    Calendar = 18, // Schedule/Finance: Top rings + date grid + highlighted day
    Vault    = 19, // Private/Backup: Armored plate + dial lock + corner rivets
    Count    = 20
};

struct QuickColorDef {
    COLORREF color;
    const wchar_t* nameZh;
    const wchar_t* nameTw;
    const wchar_t* nameEn;
    const wchar_t* nameJa;
};

// Returns the 8 quick-access colors for the folder context menu
const std::vector<QuickColorDef>& GetQuickColors();

// Creates a small 32bpp DIB bitmap showing a miniature colored folder for menu items
HBITMAP CreateColorFolderMenuBitmap(COLORREF color, int sizePx = 16);

// Check if a folder path is eligible for custom icon modification (skips drives, virtual paths, system dirs)
bool CanCustomizeFolder(const std::wstring& folderPath);

// Apply a custom styled/colored folder (with optional Fluent icon glyph or cover image/ico) to one or more folders.
// Returns count of successfully customized folders.
int ApplyCustomIconToFolders(const std::vector<std::wstring>& folderPaths,
                             COLORREF baseColor,
                             wchar_t badgeGlyph = 0,
                             const std::wstring& coverImagePath = L"",
                             FolderStyle style = FolderStyle::SystemNative);

// Restore default Windows folder icon for one or more folders.
// Returns count of successfully restored folders.
int RestoreDefaultIconForFolders(const std::vector<std::wstring>& folderPaths);

// Show the modal Fluent Folder Icon Customizer dialog.
// Returns true if user applied or restored icons (caller should refresh views).
bool ShowCustomizeDialog(HWND hwndParent, const std::vector<std::wstring>& folderPaths);

} // namespace FolderIconCustomizer
