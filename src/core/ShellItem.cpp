#include "ShellItem.h"
#include "Config.h"

bool NeoShellItem::MatchesFilter(const std::wstring& query) const {
    if (query.empty()) return true;

    // Wildcard or case-insensitive substring
    std::wstring lowerQuery = query;
    std::transform(lowerQuery.begin(), lowerQuery.end(), lowerQuery.begin(), ::towlower);

    std::wstring lowerName = name;
    std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::towlower);

    // If query starts with *., match extension
    if (lowerQuery.length() > 2 && lowerQuery[0] == L'*' && lowerQuery[1] == L'.') {
        std::wstring targetExt = lowerQuery.substr(1);
        std::wstring lowerExt = ext;
        std::transform(lowerExt.begin(), lowerExt.end(), lowerExt.begin(), ::towlower);
        return lowerExt == targetExt;
    }

    // Direct substring match
    return lowerName.find(lowerQuery) != std::wstring::npos;
}

bool CompareShellItems(const NeoShellItem& a, const NeoShellItem& b, SortColumn col, bool ascending, bool foldersFirst) {
    if (a.isFolder != b.isFolder) {
        return foldersFirst ? a.isFolder : b.isFolder;
    }

    int result = 0;
    switch (col) {
    case SortColumn::Name:
        if (a.isDrive && b.isDrive) {
            auto driveRank = [](const NeoShellItem& item) -> int {
                if (item.fullPath.length() >= 2 && item.fullPath[1] == L':') {
                    wchar_t root[4] = { (wchar_t)towupper(item.fullPath[0]), L':', L'\\', L'\0' };
                    return (GetDriveTypeW(root) == DRIVE_REMOTE) ? 1 : 0;
                }
                return 2; // Portable / MTP devices after drive letters
            };
            int ra = driveRank(a);
            int rb = driveRank(b);
            if (ra != rb) {
                result = (ra < rb) ? -1 : 1;
            } else if (ra < 2) {
                wchar_t la = (wchar_t)towupper(a.fullPath[0]);
                wchar_t lb = (wchar_t)towupper(b.fullPath[0]);
                result = (la < lb) ? -1 : ((la > lb) ? 1 : 0);
            } else {
                result = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
            }
        } else {
            result = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
        }
        break;
    case SortColumn::DateModified: {
        ULARGE_INTEGER ta, tb;
        ta.LowPart = a.modifiedTime.dwLowDateTime;
        ta.HighPart = a.modifiedTime.dwHighDateTime;
        tb.LowPart = b.modifiedTime.dwLowDateTime;
        tb.HighPart = b.modifiedTime.dwHighDateTime;
        if (ta.QuadPart < tb.QuadPart) result = -1;
        else if (ta.QuadPart > tb.QuadPart) result = 1;
        else result = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
        break;
    }
    case SortColumn::Type:
        result = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE,
                                 a.typeName.c_str(), -1, b.typeName.c_str(), -1, nullptr, nullptr, 0) - CSTR_EQUAL;
        if (result == 0) {
            result = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE,
                                     a.name.c_str(), -1, b.name.c_str(), -1, nullptr, nullptr, 0) - CSTR_EQUAL;
        }
        break;
    case SortColumn::Size:
        if (a.size < b.size) result = -1;
        else if (a.size > b.size) result = 1;
        else result = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
        break;
    case SortColumn::DateCreated: {
        ULARGE_INTEGER ta, tb;
        ta.LowPart = a.createdTime.dwLowDateTime;
        ta.HighPart = a.createdTime.dwHighDateTime;
        tb.LowPart = b.createdTime.dwLowDateTime;
        tb.HighPart = b.createdTime.dwHighDateTime;
        if (ta.QuadPart < tb.QuadPart) result = -1;
        else if (ta.QuadPart > tb.QuadPart) result = 1;
        else result = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
        break;
    }
    case SortColumn::Attributes:
        if (a.attributes < b.attributes) result = -1;
        else if (a.attributes > b.attributes) result = 1;
        else result = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
        break;
    case SortColumn::Authors:
        result = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE,
                                 a.authors.c_str(), -1, b.authors.c_str(), -1, nullptr, nullptr, 0) - CSTR_EQUAL;
        break;
    case SortColumn::Title:
        result = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE,
                                 a.title.c_str(), -1, b.title.c_str(), -1, nullptr, nullptr, 0) - CSTR_EQUAL;
        break;
    }

    return ascending ? (result < 0) : (result > 0);
}
