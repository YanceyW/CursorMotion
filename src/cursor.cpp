#include "cursor.h"
#include <atomic>
#include <mutex>
#include <vector>

namespace cursor {

namespace {

constexpr int kBlankSize = 32;
constexpr int kTagX = 2;
constexpr int kTagY = 2;
constexpr uint8_t kTagB = 0x5A;
constexpr uint8_t kTagG = 0xC3;
constexpr uint8_t kTagA = 1;

std::atomic<uint32_t> g_epoch{1};
std::mutex g_mutex;

// SPI_SETCURSORS restores the cursor scheme from the registry, which does not include every
// extra slot (e.g. IDC_PERSON). Keep copies of the originals for the extra slots so restoring
// really puts the Windows cursors back.
HCURSOR g_savedExtra[kCursorSlotCount] = {};

// Transparent 32bpp cursor whose single (2,2) pixel carries an alpha=1 tag (invisible at 0.4%
// opacity) encoding the slot index, so per-app copies of the blank cursor can still be told
// apart (WinForms and others copy the shared cursor handle).
HCURSOR CreateBlankCursor(int tagIndex) {
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = kBlankSize;
    bi.bV5Height = -kBlankSize;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    HDC dc = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP hColor = CreateDIBSection(dc, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    if (!hColor) return nullptr;
    if (bits) {
        uint8_t* px = (uint8_t*)bits + ((size_t)kTagY * kBlankSize + kTagX) * 4;
        px[0] = kTagB;
        px[1] = kTagG;
        px[2] = (uint8_t)tagIndex;
        px[3] = kTagA;
    }

    // AND mask all ones -> transparent regardless of how the alpha channel is interpreted.
    uint32_t maskBits[32] = {};
    for (auto& m : maskBits) m = 0xFFFFFFFFu;
    HBITMAP hMask = CreateBitmap(kBlankSize, kBlankSize, 1, 1, maskBits);
    if (!hMask) {
        DeleteObject(hColor);
        return nullptr;
    }

    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HCURSOR cur = (HCURSOR)CreateIconIndirect(&ii);
    DeleteObject(hColor);
    DeleteObject(hMask);
    return cur;
}

bool ReadCursorBgra(HCURSOR cur, std::vector<uint8_t>& out, int& w, int& h) {
    if (!cur) return false;
    ICONINFO ii{};
    if (!GetIconInfo(cur, &ii)) return false;
    bool ok = false;
    if (ii.hbmColor) {
        BITMAP bm{};
        if (GetObjectW(ii.hbmColor, sizeof(bm), &bm) && bm.bmBitsPixel == 32 && bm.bmWidth > 0 && bm.bmHeight > 0) {
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = bm.bmWidth;
            bi.bmiHeader.biHeight = -bm.bmHeight;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            out.assign((size_t)bm.bmWidth * (size_t)bm.bmHeight * 4, 0);
            HDC dc = GetDC(nullptr);
            int lines = GetDIBits(dc, ii.hbmColor, 0, (UINT)bm.bmHeight, out.data(), &bi, DIB_RGB_COLORS);
            ReleaseDC(nullptr, dc);
            if (lines > 0) {
                w = bm.bmWidth;
                h = bm.bmHeight;
                ok = true;
            }
        }
    }
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    return ok;
}

// Fallback files (shipped with Windows) for slots that SPI_SETCURSORS fails to reload, e.g.
// when the registry cursor value is empty (Win11 default scheme for IBeam / Person) or after a
// crashed run lost the saved originals.
const wchar_t* DefaultCursorFileForSlot(int slot) {
    switch (kCursorSlots[slot].kind) {
        case CursorKind::Arrow: return L"aero_arrow.cur";
        case CursorKind::IBeam: return L"beam_r.cur";
        case CursorKind::Hand: return L"aero_link.cur";
        case CursorKind::Wait: return L"aero_busy.ani";
        case CursorKind::AppStarting: return L"aero_working.ani";
        case CursorKind::Cross: return L"cross_r.cur";
        case CursorKind::Up: return L"aero_up.cur";
        case CursorKind::SizeNS: return L"aero_ns.cur";
        case CursorKind::SizeWE: return L"aero_ew.cur";
        case CursorKind::SizeNWSE: return L"aero_nwse.cur";
        case CursorKind::SizeNESW: return L"aero_nesw.cur";
        case CursorKind::SizeAll: return L"aero_move.cur";
        case CursorKind::No: return L"aero_unavail.cur";
        case CursorKind::Help: return L"aero_helpsel.cur";
        case CursorKind::Pin: return L"aero_pin.cur";
        case CursorKind::Person: return L"aero_person.cur";
        default: return nullptr;
    }
}

// Slot index when buf is one of our blank cursors (all pixels transparent except the tag), else -1.
int DecodeBlankTag(const std::vector<uint8_t>& buf, int w, int h) {
    if (w <= kTagX || h <= kTagY || (size_t)w * (size_t)h * 4 != buf.size()) return -1;
    const size_t tagOff = ((size_t)kTagY * (size_t)w + (size_t)kTagX) * 4;
    if (buf[tagOff + 0] != kTagB || buf[tagOff + 1] != kTagG || buf[tagOff + 3] != kTagA) return -1;
    const int idx = buf[tagOff + 2];
    if (idx < 0 || idx >= kCursorSlotCount) return -1;
    for (size_t i = 0; i < buf.size(); i += 4) {
        if (i == tagOff) continue;
        if (buf[i + 3] != 0) return -1;
    }
    return idx;
}

}  // namespace

uint32_t Epoch() {
    return g_epoch.load();
}

int IdentifyCursor(HCURSOR cur) {
    std::vector<uint8_t> buf;
    int w = 0, h = 0;
    if (!ReadCursorBgra(cur, buf, w, h)) return -1;
    return DecodeBlankTag(buf, w, h);
}

bool IsCursorBlank(HCURSOR cur) {
    std::vector<uint8_t> buf;
    int w = 0, h = 0;
    if (!ReadCursorBgra(cur, buf, w, h)) return false;
    if (DecodeBlankTag(buf, w, h) >= 0) return true;
    for (size_t i = 3; i < buf.size(); i += 4) {
        if (buf[i] != 0) return false;
    }
    return true;
}

bool IsSystemCursorBlank(int idcConst) {
    HCURSOR c = LoadCursorW(nullptr, (LPCWSTR)(INT_PTR)idcConst);
    return c && IsCursorBlank(c);
}

bool IsSystemArrowBlank() {
    return IsSystemCursorBlank(32512);
}

bool HideSystemCursors() {
    std::lock_guard<std::mutex> lk(g_mutex);
    int ok = 0;
    int changed = 0;
    for (int i = 0; i < kCursorSlotCount; ++i) {
        HCURSOR cur = LoadCursorW(nullptr, (LPCWSTR)(INT_PTR)kCursorSlots[i].idc);
        if (cur && IdentifyCursor(cur) == i) {
            ++ok;
            continue;
        }
        // Keep a private copy of the original cursor so RestoreSystemCursors can put back even
        // the slots SPI_SETCURSORS skips (IBeam with an empty scheme value, Person, ...).
        if (!g_savedExtra[i] && cur) {
            g_savedExtra[i] = CopyIcon(cur);
        }
        HCURSOR blank = CreateBlankCursor(i);
        if (!blank) continue;
        // SetSystemCursor takes ownership and destroys the cursor handle on success.
        if (SetSystemCursor(blank, (DWORD)kCursorSlots[i].ocr)) {
            ++ok;
            ++changed;
        } else {
            DestroyCursor(blank);
        }
    }
    if (changed > 0) g_epoch.fetch_add(1);
    return ok > 0;
}

void RestoreLocked(bool broadcast) {
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, broadcast ? SPIF_SENDCHANGE : 0);
    wchar_t winDir[MAX_PATH] = {};
    UINT winLen = GetWindowsDirectoryW(winDir, MAX_PATH);
    for (int i = 0; i < kCursorSlotCount; ++i) {
        HCURSOR cur = LoadCursorW(nullptr, (LPCWSTR)(INT_PTR)kCursorSlots[i].idc);
        // SPI_SETCURSORS already restored this slot unless it is still blank/transparent
        // (e.g. IBeam when the scheme value is empty, or Person/Pin without a scheme entry).
        if (!cur || !IsCursorBlank(cur)) continue;
        HCURSOR src = nullptr;
        if (g_savedExtra[i]) {
            src = CopyIcon(g_savedExtra[i]);
        } else if (winLen > 0) {
            if (const wchar_t* fname = DefaultCursorFileForSlot(i)) {
                std::wstring path(winDir);
                path += L"\\Cursors\\";
                path += fname;
                if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
                    src = LoadCursorFromFileW(path.c_str());
            }
        }
        if (src && !SetSystemCursor(src, (DWORD)kCursorSlots[i].ocr)) DestroyCursor(src);
    }
    g_epoch.fetch_add(1);
}

void RestoreSystemCursors(bool broadcast) {
    std::lock_guard<std::mutex> lk(g_mutex);
    RestoreLocked(broadcast);
}

bool ShowThemedArrowCursor(HCURSOR themedArrow) {
    std::lock_guard<std::mutex> lk(g_mutex);
    RestoreLocked(false);
    if (!themedArrow) return true;
    for (int i = 0; i < kCursorSlotCount; ++i) {
        if (kCursorSlots[i].kind != CursorKind::Arrow) continue;
        if (!g_savedExtra[i]) {
            HCURSOR cur = LoadCursorW(nullptr, (LPCWSTR)(INT_PTR)kCursorSlots[i].idc);
            if (cur) g_savedExtra[i] = CopyIcon(cur);
        }
        HCURSOR copy = CopyIcon(themedArrow);
        if (!copy) return false;
        if (!SetSystemCursor(copy, (DWORD)kCursorSlots[i].ocr)) {
            DestroyCursor(copy);
            return false;
        }
        g_epoch.fetch_add(1);
        return true;
    }
    return false;
}

}  // namespace cursor
