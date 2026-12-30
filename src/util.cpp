#include "util.h"
#include <shellscalingapi.h>
#include <cstdio>
#include <cstring>
#include <vector>

bool GetMonitorCtxAtPoint(POINT pt, MonitorCtx& out) {
    HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hm, &mi)) return false;
    out.monitor = mi.rcMonitor;
    out.work = mi.rcWork;
    UINT dx = 96, dy = 96;
    if (FAILED(GetDpiForMonitor(hm, MDT_EFFECTIVE_DPI, &dx, &dy)) || dx == 0) dx = 96;
    out.dpi = dx;
    out.scale = (float)dx / 96.0f;
    int hz = 60;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) {
        hz = (int)dm.dmDisplayFrequency;
    }
    if (hz < 30) hz = 30;
    if (hz > 240) hz = 240;
    out.refreshHz = hz;
    return true;
}

bool IsSessionLocked() {
    HDESK h = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!h) return true;
    wchar_t name[64] = {};
    DWORD needed = 0;
    GetUserObjectInformationW(h, UOI_NAME, name, sizeof(name), &needed);
    CloseDesktop(h);
    return _wcsicmp(name, L"Default") != 0;
}

std::wstring GetModulePath() {
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
        if (n == 0) return L"";
        if (n < buf.size()) return std::wstring(buf.data(), n);
        buf.resize(buf.size() * 2);
    }
}

std::wstring GetExeDirPath() {
    std::wstring p = GetModulePath();
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : p.substr(0, pos);
}

std::wstring GetAppDataDir() {
    wchar_t buf[MAX_PATH + 64] = {};
    if (!GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH)) {
        wcscpy(buf, L".");
    }
    std::wstring dir = buf;
    dir += L"\\CursorMotion";
    return dir;
}

bool EnsureDir(const std::wstring& dir) {
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

bool FileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool WriteAllBytes(const std::wstring& path, const void* data, size_t size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const uint8_t* p = (const uint8_t*)data;
    size_t left = size;
    bool ok = true;
    while (left > 0) {
        DWORD chunk = (DWORD)(left > 0x40000000 ? 0x40000000 : left);
        DWORD written = 0;
        if (!WriteFile(h, p, chunk, &written, nullptr) || written == 0) {
            ok = false;
            break;
        }
        p += written;
        left -= written;
    }
    CloseHandle(h);
    return ok;
}

void WriteTextStdout(const char* utf8) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, utf8, (DWORD)strlen(utf8), &written, nullptr);
}

const wchar_t* CursorKindName(CursorKind k) {
    switch (k) {
        case CursorKind::Arrow: return L"arrow";
        case CursorKind::IBeam: return L"ibeam";
        case CursorKind::Hand: return L"hand";
        case CursorKind::Wait: return L"wait";
        case CursorKind::AppStarting: return L"appstarting";
        case CursorKind::Cross: return L"cross";
        case CursorKind::Up: return L"up";
        case CursorKind::SizeNS: return L"sizens";
        case CursorKind::SizeWE: return L"sizewe";
        case CursorKind::SizeNWSE: return L"sizenwse";
        case CursorKind::SizeNESW: return L"sizenesw";
        case CursorKind::SizeAll: return L"sizeall";
        case CursorKind::No: return L"no";
        case CursorKind::Help: return L"help";
        case CursorKind::Pin: return L"pin";
        case CursorKind::Person: return L"person";
        default: return L"none";
    }
}
