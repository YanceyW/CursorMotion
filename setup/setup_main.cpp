#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <string>
#include <vector>
#include <cmath>
#include <cstring>
#include "setup_res.h"

namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"CursorMotion";
constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CursorMotion";
constexpr wchar_t kTrayClass[] = L"CursorMotionTrayWnd";
constexpr wchar_t kSetupVersion[] = L"1.0.3";
constexpr UINT kMsgExit = WM_APP + 3;
constexpr UINT kMsgInstallDone = WM_APP + 51;

struct SetupArgs {
    bool silent = false;
    bool uninstall = false;
    bool update = false;
    bool noAutostart = false;
    bool noLaunch = false;
    bool uiaccess = true;
    bool uiaccessExplicit = false;
    std::wstring dir;
    std::wstring cleanupDir;
};

std::wstring TrimDir(std::wstring s) {
    while (!s.empty() && (s.back() == L' ' || s.back() == L'"')) s.pop_back();
    while (!s.empty() && s.front() == L' ') s.erase(s.begin());
    if (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}

std::wstring DefaultInstallDir() {
    wchar_t local[MAX_PATH] = {};
    GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    return std::wstring(local) + L"\\Programs\\CursorMotion";
}

std::wstring AppDataDir() {
    wchar_t buf[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH) > 0) return buf;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) return buf;
    return L"";
}

std::wstring FullPathOf(const std::wstring& path) {
    DWORD need = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!need) return path;
    std::wstring out(need, L'\0');
    DWORD got = GetFullPathNameW(path.c_str(), need, out.data(), nullptr);
    if (!got || got >= need) return path;
    out.resize(got);
    while (out.size() > 3 && (out.back() == L'\\' || out.back() == L'/')) out.pop_back();
    return out;
}

bool IsDriveRootPath(const std::wstring& path) {
    return (path.size() == 2 && path[1] == L':') ||
           (path.size() == 3 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/'));
}

bool EqualsOrUnder(const std::wstring& path, const std::wstring& root) {
    if (root.empty() || path.size() < root.size()) return false;
    if (_wcsnicmp(path.c_str(), root.c_str(), root.size()) != 0) return false;
    return path.size() == root.size() || path[root.size()] == L'\\' || path[root.size()] == L'/';
}

std::wstring EnvDir(const wchar_t* name) {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH);
    return n > 0 && n < MAX_PATH ? FullPathOf(buf) : L"";
}

bool IsDangerousDir(const std::wstring& dir) {
    std::wstring p = FullPathOf(dir);
    if (p.empty() || IsDriveRootPath(p)) return true;
    if (p.size() >= 2 && p[0] == L'\\' && p[1] == L'\\') {
        const size_t first = p.find(L'\\', 2);
        if (first == std::wstring::npos || p.find(L'\\', first + 1) == std::wstring::npos) return true;
    }
    const std::wstring win = EnvDir(L"SystemRoot");
    if (!win.empty() && EqualsOrUnder(p, win)) return true;
    const wchar_t* roots[] = {L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramW6432",
                              L"LOCALAPPDATA", L"APPDATA", L"USERPROFILE"};
    for (const wchar_t* name : roots) {
        const std::wstring root = EnvDir(name);
        if (!root.empty() && _wcsicmp(p.c_str(), root.c_str()) == 0) return true;
    }
    return false;
}

bool DirIsEmpty(const std::wstring& dir) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return true;
    bool empty = true;
    do {
        if (wcscmp(fd.cFileName, L".") != 0 && wcscmp(fd.cFileName, L"..") != 0) {
            empty = false;
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return empty;
}

bool IsSafeInstallDir(const std::wstring& dir) {
    return !dir.empty() && !IsDangerousDir(dir);
}

bool RemoveFileForced(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return true;
    if (attr & FILE_ATTRIBUTE_DIRECTORY) return false;
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    return DeleteFileW(path.c_str()) != FALSE;
}

void RemoveKnownInstallFiles(const std::wstring& dir, bool includeSetup) {
    static const wchar_t* const kAppFiles[] = {L"CursorMotion.exe", L"CursorMotion.exe.new"};
    for (const wchar_t* name : kAppFiles) RemoveFileForced(dir + L"\\" + name);
    if (includeSetup) {
        RemoveFileForced(dir + L"\\CursorMotionSetup.exe");
        RemoveFileForced(dir + L"\\CursorMotionSetup.exe.new");
    }
}

bool EnsureDir(const std::wstring& dir) {
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

bool WriteAllBytes(const std::wstring& path, const void* data, size_t size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(h, data, (DWORD)size, &written, nullptr) && written == size;
    CloseHandle(h);
    return ok;
}

bool RegSetStr(const wchar_t* sub, const wchar_t* name, const wchar_t* data) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, sub, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    LONG r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)data, (DWORD)((wcslen(data) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

bool RegSetDword(const wchar_t* sub, const wchar_t* name, DWORD v) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, sub, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    LONG r = RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof(v));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

bool RegQueryStr(const wchar_t* sub, const wchar_t* name, std::wstring& out) {
    wchar_t buf[1024] = {};
    DWORD cb = sizeof(buf);
    DWORD type = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, sub, name, RRF_RT_REG_SZ, &type, buf, &cb) != ERROR_SUCCESS) return false;
    out = buf;
    return true;
}

bool RegKeyExists(const wchar_t* sub) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, sub, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        RegCloseKey(k);
        return true;
    }
    return false;
}

void RegDeleteValueIfExists(const wchar_t* sub, const wchar_t* name) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, sub, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
        RegDeleteValueW(k, name);
        RegCloseKey(k);
    }
}

bool CreateShortcut(const std::wstring& lnkPath, const std::wstring& exePath, const std::wstring& args,
                    const std::wstring& desc) {
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl)))
        return false;
    sl->SetPath(exePath.c_str());
    sl->SetArguments(args.c_str());
    sl->SetDescription(desc.c_str());
    sl->SetIconLocation(exePath.c_str(), 0);
    IPersistFile* pf = nullptr;
    bool ok = false;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf))) {
        ok = SUCCEEDED(pf->Save(lnkPath.c_str(), TRUE));
        pf->Release();
    }
    sl->Release();
    return ok;
}

void StopRunningApp() {
    HWND h = FindWindowW(kTrayClass, nullptr);
    if (h) {
        PostMessageW(h, kMsgExit, 0, 0);
        for (int i = 0; i < 40; ++i) {
            Sleep(100);
            if (!IsWindow(h)) break;
        }
    }
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, SPIF_SENDCHANGE);
}

bool ExtractPayload(const std::wstring& dstExe) {
    HRSRC rs = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_APP_EXE), RT_RCDATA);
    if (!rs) return false;
    DWORD size = SizeofResource(nullptr, rs);
    HGLOBAL g = LoadResource(nullptr, rs);
    if (!g || size == 0) return false;
    void* data = LockResource(g);
    if (!data) return false;
    std::wstring tmp = dstExe + L".new";
    if (!WriteAllBytes(tmp.c_str(), data, size)) return false;
    bool moved = false;
    for (int i = 0; i < 25; ++i) {
        if (MoveFileExW(tmp.c_str(), dstExe.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            moved = true;
            break;
        }
        Sleep(160);
    }
    if (!moved) DeleteFileW(tmp.c_str());
    return moved;
}

struct InstallResult {
    bool ok = false;
    bool uiaActive = false;
    std::wstring msg;
};

std::wstring QuoteArg(const std::wstring& s) {
    return L"\"" + s + L"\"";
}

struct ElevatedRunResult {
    bool launched = false;
    bool timedOut = false;
    DWORD exitCode = 1;
};

ElevatedRunResult RunElevatedAndWait(const std::wstring& exe, const std::wstring& params, DWORD timeoutMs) {
    ElevatedRunResult r;
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    sei.lpVerb = L"runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = params.empty() ? nullptr : params.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) return r;
    r.launched = true;
    const DWORD wr = WaitForSingleObject(sei.hProcess, timeoutMs);
    if (wr == WAIT_TIMEOUT) {
        r.timedOut = true;
        r.exitCode = (DWORD)ERROR_TIMEOUT;
        TerminateProcess(sei.hProcess, 1);
        WaitForSingleObject(sei.hProcess, 2000);
    } else if (wr == WAIT_OBJECT_0) {
        GetExitCodeProcess(sei.hProcess, &r.exitCode);
    } else {
        r.exitCode = GetLastError();
        if (r.exitCode == 0) r.exitCode = 1;
    }
    CloseHandle(sei.hProcess);
    return r;
}

InstallResult DoInstall(const std::wstring& dirIn, bool autostart, bool launch, bool uiaccess) {
    InstallResult res;
    std::wstring dir = TrimDir(dirIn);
    if (dir.empty()) dir = DefaultInstallDir();
    dir = FullPathOf(dir);
    if (!IsSafeInstallDir(dir)) {
        res.msg = L"安装位置无效：请选择子文件夹，不能直接使用磁盘根目录或系统目录。";
        return res;
    }
    const DWORD dirAttr = GetFileAttributesW(dir.c_str());
    if (dirAttr != INVALID_FILE_ATTRIBUTES) {
        if (!(dirAttr & FILE_ATTRIBUTE_DIRECTORY)) {
            res.msg = L"安装位置不是文件夹。";
            return res;
        }
        bool existingInstall = GetFileAttributesW((dir + L"\\CursorMotion.exe").c_str()) != INVALID_FILE_ATTRIBUTES;
        std::wstring regLoc;
        if (!existingInstall && RegQueryStr(kUninstallKey, L"InstallLocation", regLoc) && !regLoc.empty() &&
            _wcsicmp(FullPathOf(TrimDir(regLoc)).c_str(), dir.c_str()) == 0) {
            existingInstall = true;
        }
        if (!existingInstall && !DirIsEmpty(dir)) {
            res.msg = L"安装位置不是空文件夹，请选择空目录或新建子文件夹。";
            return res;
        }
    }
    if (!EnsureDir(dir)) {
        res.msg = L"无法创建安装目录";
        return res;
    }
    std::wstring exe = dir + L"\\CursorMotion.exe";
    std::wstring setupCopy = dir + L"\\CursorMotionSetup.exe";
    StopRunningApp();
    Sleep(150);
    if (!ExtractPayload(exe)) {
        res.msg = L"释放主程序失败。";
        return res;
    }
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (_wcsicmp(self, setupCopy.c_str()) != 0) {
        if (!CopyFileW(self, setupCopy.c_str(), FALSE)) {
            res.msg = L"复制安装器失败。";
            return res;
        }
    }
    if (autostart) {
        std::wstring cmd = L"\"" + exe + L"\" --tray";
        RegSetStr(kRunKey, kRunValue, cmd.c_str());
    } else {
        RegDeleteValueIfExists(kRunKey, kRunValue);
    }
    wchar_t programs[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, programs))) {
        std::wstring lnk = std::wstring(programs) + L"\\CursorMotion.lnk";
        CreateShortcut(lnk, exe, L"--tray", L"CursorMotion 灵动鼠标");
    }
    RegSetStr(kUninstallKey, L"DisplayName", L"CursorMotion 灵动鼠标");
    RegSetStr(kUninstallKey, L"DisplayVersion", kSetupVersion);
    RegSetStr(kUninstallKey, L"Publisher", L"CursorMotion");
    std::wstring icon = L"\"" + exe + L"\",0";
    RegSetStr(kUninstallKey, L"DisplayIcon", icon.c_str());
    RegSetStr(kUninstallKey, L"InstallLocation", dir.c_str());
    std::wstring uninst = L"\"" + setupCopy + L"\" --uninstall";
    RegSetStr(kUninstallKey, L"UninstallString", uninst.c_str());
    std::wstring quninst = uninst + L" /S";
    RegSetStr(kUninstallKey, L"QuietUninstallString", quninst.c_str());
    RegSetDword(kUninstallKey, L"NoModify", 1);
    RegSetDword(kUninstallKey, L"NoRepair", 1);
    RegSetDword(kUninstallKey, L"EstimatedSize", 1500);

    bool uiaDone = false;
    std::wstring uiaNote;
    if (uiaccess) {
        std::wstring params = L"--uia-elevated-install --src=" + QuoteArg(exe) + L" --quiet";
        if (!launch) params += L" --no-launch";
        ElevatedRunResult er = RunElevatedAndWait(exe, params, 120000);
        if (er.launched && !er.timedOut && er.exitCode == 0) {
            uiaDone = true;
        } else if (!er.launched) {
            uiaNote = L"未完成管理员确认，已按标准模式安装；稍后可在设置里开启增强显示。";
        } else if (er.timedOut) {
            uiaNote = L"增强显示设置超时，已终止等待并回退标准模式；稍后可在设置里重试。";
        } else {
            uiaNote = L"增强显示未开启，已按标准模式安装；稍后可在设置里重试。";
        }
    }

    if (!uiaDone && launch) {
        std::wstring cmdline = L"\"" + exe + L"\" --tray";
        std::vector<wchar_t> buf(cmdline.begin(), cmdline.end());
        buf.push_back(0);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    res.ok = true;
    res.uiaActive = uiaDone;
    if (uiaDone)
        res.msg = L"安装完成，已开启增强显示并启动。";
    else if (!uiaccess)
        res.msg = L"安装完成，已启动，托盘区域可见灵动鼠标。";
    else
        res.msg = L"安装完成（标准模式）。" + uiaNote;
    return res;
}

std::wstring UpdateMarkerPath() {
    const std::wstring base = AppDataDir();
    if (base.empty()) return L"";
    return base + L"\\CursorMotion\\update_complete.txt";
}

bool WriteUpdateMarker() {
    std::wstring path = UpdateMarkerPath();
    if (path.empty()) return false;
    const size_t slash = path.find_last_of(L'\\');
    if (slash != std::wstring::npos) EnsureDir(path.substr(0, slash));
    const int n = WideCharToMultiByte(CP_UTF8, 0, kSetupVersion, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return false;
    std::string utf8((size_t)(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, kSetupVersion, -1, utf8.data(), n - 1, nullptr, nullptr);
    return WriteAllBytes(path, utf8.data(), utf8.size());
}

void RemoveUpdateMarker() {
    std::wstring path = UpdateMarkerPath();
    if (!path.empty()) DeleteFileW(path.c_str());
}

void PaintRoundRectGdi(HDC dc, RECT r, int rad, COLORREF fill) {
    HBRUSH br = CreateSolidBrush(fill);
    HRGN rgn = CreateRoundRectRgn(r.left, r.top, r.right + 1, r.bottom + 1, rad * 2, rad * 2);
    FillRgn(dc, rgn, br);
    DeleteObject(rgn);
    DeleteObject(br);
}

void FrameRoundRectGdi(HDC dc, RECT r, int rad, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, rad * 2, rad * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

class UpdateProgressWindow {
public:
    bool Run(HINSTANCE inst, const std::wstring& dir, bool autostart, bool launch, bool uiaccess, InstallResult& out) {
        inst_ = inst;
        dir_ = dir;
        autostart_ = autostart;
        launch_ = launch;
        uiaccess_ = uiaccess;
        out_ = &out;

        HDC sdc = GetDC(nullptr);
        dpi_ = sdc ? (UINT)GetDeviceCaps(sdc, LOGPIXELSX) : 96;
        if (sdc) ReleaseDC(nullptr, sdc);
        if (dpi_ == 0) dpi_ = 96;
        scale_ = (float)dpi_ / 96.0f;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &UpdateProgressWindow::WndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR | LR_SHARED);
        wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(2), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR | LR_SHARED);
        wc.lpszClassName = L"CursorMotionUpdateProgressWnd";
        RegisterClassExW(&wc);

        const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
        const DWORD exStyle = WS_EX_APPWINDOW;
        RECT wr{0, 0, S(480), S(230)};
        AdjustWindowRectEx(&wr, style, FALSE, exStyle);
        const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const int x = work.left + (work.right - work.left - ww) / 2;
        const int y = work.top + (work.bottom - work.top - wh) / 2;
        hwnd_ = CreateWindowExW(exStyle, L"CursorMotionUpdateProgressWnd", L"CursorMotion 更新", style, x, y, ww, wh,
                                nullptr, nullptr, inst, this);
        if (!hwnd_) return false;
        ApplyDwmStyle(hwnd_);
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
        SetFocus(hwnd_);

        if (launch_) WriteUpdateMarker();
        startTick_ = GetTickCount64();
        SetTimer(hwnd_, 1, 30, nullptr);
        thread_ = CreateThread(nullptr, 0, &UpdateProgressWindow::ThreadProc, this, 0, nullptr);
        if (!thread_) {
            RemoveUpdateMarker();
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
            return false;
        }

        MSG msg{};
        while (IsWindow(hwnd_) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (thread_) {
            WaitForSingleObject(thread_, INFINITE);
            CloseHandle(thread_);
            thread_ = nullptr;
        }
        *out_ = result_;
        return true;
    }

private:
    int S(float dip) const { return (int)(dip * scale_ + 0.5f); }

    static void ApplyDwmStyle(HWND hwnd) {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        if (!dwm) return;
        using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        Fn fn = reinterpret_cast<Fn>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
        if (fn) {
            const int round = 2;
            fn(hwnd, 33, &round, sizeof(round));
            const BOOL dark = FALSE;
            fn(hwnd, 20, &dark, sizeof(dark));
        }
        FreeLibrary(dwm);
    }

    static DWORD WINAPI ThreadProc(LPVOID p) {
        auto* self = reinterpret_cast<UpdateProgressWindow*>(p);
        self->result_ = DoInstall(self->dir_, self->autostart_, self->launch_, self->uiaccess_);
        PostMessageW(self->hwnd_, kMsgInstallDone, 0, 0);
        return 0;
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        UpdateProgressWindow* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = reinterpret_cast<UpdateProgressWindow*>(cs->lpCreateParams);
            if (self) {
                self->hwnd_ = hwnd;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
            }
        } else {
            self = reinterpret_cast<UpdateProgressWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        return self->HandleMessage(msg, wp, lp);
    }

    void CreateFonts() {
        auto mk = [&](int px, int weight) {
            return CreateFontW(-S((float)px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                               L"Microsoft YaHei UI");
        };
        fontTitle_ = mk(18, FW_BOLD);
        fontHeading_ = mk(14, FW_SEMIBOLD);
        fontBody_ = mk(10, FW_NORMAL);
        fontSmall_ = mk(9, FW_NORMAL);
    }

    void Paint(HDC target) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        const int w = rc.right - rc.left, h = rc.bottom - rc.top;
        HDC mem = CreateCompatibleDC(target);
        HBITMAP bmp = CreateCompatibleBitmap(target, w, h);
        HGDIOBJ oldBmp = SelectObject(mem, bmp);
        SetBkMode(mem, TRANSPARENT);

        HBRUSH bg = CreateSolidBrush(RGB(243, 245, 250));
        FillRect(mem, &rc, bg);
        DeleteObject(bg);
        RECT card{S(12), S(12), w - S(12), h - S(12)};
        PaintRoundRectGdi(mem, card, S(14), RGB(255, 255, 255));
        FrameRoundRectGdi(mem, card, S(14), RGB(229, 233, 240));

        auto text = [&](HFONT font, const std::wstring& s, int l, int t, int r, int b, COLORREF col, DWORD fmt) {
            if (!font || !fontBody_) return;
            HGDIOBJ old = SelectObject(mem, font);
            SetTextColor(mem, col);
            RECT tr{S((float)l), S((float)t), S((float)r), S((float)b)};
            DrawTextW(mem, s.c_str(), (int)s.size(), &tr, fmt | DT_NOPREFIX);
            SelectObject(mem, old);
        };
        text(fontTitle_, L"CursorMotion 更新", 32, 22, 320, 52, RGB(31, 36, 48),
             DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        text(fontSmall_, std::wstring(L"v") + kSetupVersion, 340, 26, 448, 46, RGB(138, 147, 166),
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

        if (failed_) {
            text(fontHeading_, L"更新失败", 32, 68, 448, 96, RGB(217, 83, 79), DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            text(fontBody_, detail_, 32, 102, 448, 134, RGB(91, 100, 117),
                 DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);
        } else if (done_) {
            text(fontHeading_, L"安装完成", 32, 68, 448, 96, RGB(43, 164, 113),
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            text(fontBody_, detail_, 32, 102, 448, 128, RGB(91, 100, 117), DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        } else {
            text(fontHeading_, L"正在安装新版本…", 32, 68, 448, 96, RGB(31, 36, 48),
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            text(fontBody_, L"正在更新程序文件并保留现有设置，请稍候。", 32, 102, 448, 128, RGB(91, 100, 117),
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        }

        const RECT track{S(32), S(146), w - S(32), S(158)};
        PaintRoundRectGdi(mem, track, S(6), RGB(229, 233, 240));
        if (failed_) {
            text(fontSmall_, L"请关闭后重试，或前往发布页手动下载安装包。", 32, 174, 448, 192, RGB(138, 147, 166),
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        } else if (done_) {
            RECT full = track;
            PaintRoundRectGdi(mem, full, S(6), RGB(43, 164, 113));
            text(fontSmall_, launch_ ? L"已重启 CursorMotion，可在托盘区域查看。" : L"更新已完成。", 32, 174, 448, 192,
                 RGB(138, 147, 166), DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        } else {
            const double t = (double)(GetTickCount64() - startTick_) / 1000.0;
            const int tw = track.right - track.left;
            const int segW = (int)(tw * 0.30);
            const int segL = track.left + (int)(fmod(t * 0.42, 1.0) * (tw - segW));
            RECT seg{segL, track.top, segL + segW, track.bottom};
            HRGN clip = CreateRoundRectRgn(track.left, track.top, track.right + 1, track.bottom + 1, S(12), S(12));
            SelectClipRgn(mem, clip);
            PaintRoundRectGdi(mem, seg, S(6), RGB(79, 110, 247));
            SelectClipRgn(mem, nullptr);
            DeleteObject(clip);
            text(fontSmall_, L"安装完成后将自动重启 CursorMotion。", 32, 174, 448, 192, RGB(138, 147, 166),
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        }
        BitBlt(target, 0, 0, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
    }

    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_CREATE:
                CreateFonts();
                return 0;
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC dc = BeginPaint(hwnd_, &ps);
                if (dc) Paint(dc);
                EndPaint(hwnd_, &ps);
                return 0;
            }
            case WM_TIMER:
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            case WM_CLOSE:
                return 0;
            case kMsgInstallDone:
                if (thread_) {
                    WaitForSingleObject(thread_, INFINITE);
                    CloseHandle(thread_);
                    thread_ = nullptr;
                }
                if (!result_.ok) {
                    RemoveUpdateMarker();
                    failed_ = true;
                    detail_ = result_.msg.empty() ? L"未能完成更新。" : result_.msg;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    UpdateWindow(hwnd_);
                    Sleep(700);
                    DestroyWindow(hwnd_);
                } else {
                    done_ = true;
                    detail_ = std::wstring(L"已更新到 v") + kSetupVersion +
                              (launch_ ? L"，正在重启 CursorMotion…" : L"。");
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    UpdateWindow(hwnd_);
                    Sleep(1000);
                    DestroyWindow(hwnd_);
                }
                return 0;
            case WM_DESTROY:
                KillTimer(hwnd_, 1);
                if (fontTitle_) DeleteObject(fontTitle_);
                if (fontHeading_) DeleteObject(fontHeading_);
                if (fontBody_) DeleteObject(fontBody_);
                if (fontSmall_) DeleteObject(fontSmall_);
                fontTitle_ = fontHeading_ = fontBody_ = fontSmall_ = nullptr;
                hwnd_ = nullptr;
                return 0;
            default:
                break;
        }
        return DefWindowProcW(hwnd_, msg, wp, lp);
    }

    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    float scale_ = 1.0f;
    std::wstring dir_;
    bool autostart_ = false;
    bool launch_ = true;
    bool uiaccess_ = false;
    bool done_ = false;
    bool failed_ = false;
    ULONGLONG startTick_ = 0;
    HANDLE thread_ = nullptr;
    InstallResult result_;
    InstallResult* out_ = nullptr;
    std::wstring detail_;
    HFONT fontTitle_ = nullptr;
    HFONT fontHeading_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontSmall_ = nullptr;
};

void CleanupUIAccessIfPresent(const std::wstring& localDir) {
    wchar_t pf[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH) == 0) return;
    std::wstring pfExe = std::wstring(pf) + L"\\CursorMotion\\CursorMotion.exe";
    if (GetFileAttributesW(pfExe.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    std::wstring localExe = localDir + L"\\CursorMotion.exe";
    std::wstring helper = (GetFileAttributesW(localExe.c_str()) != INVALID_FILE_ATTRIBUTES) ? localExe : pfExe;
    std::wstring cmdline = QuoteArg(helper) + L" --uiaccess-cleanup";
    std::vector<wchar_t> buf(cmdline.begin(), cmdline.end());
    buf.push_back(0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        if (WaitForSingleObject(pi.hProcess, 90000) == WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 3000);
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

std::wstring DoUninstall() {
    std::wstring dir;
    if (!RegQueryStr(kUninstallKey, L"InstallLocation", dir) || dir.empty()) dir = DefaultInstallDir();
    dir = TrimDir(dir);
    if (!IsSafeInstallDir(dir)) dir = DefaultInstallDir();
    StopRunningApp();
    Sleep(200);
    CleanupUIAccessIfPresent(dir);
    RegDeleteValueIfExists(kRunKey, kRunValue);
    // delete uninstall key values then key
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, KEY_SET_VALUE | KEY_READ, &k) == ERROR_SUCCESS) {
        static const wchar_t* vals[] = {L"DisplayName", L"DisplayVersion", L"Publisher", L"DisplayIcon",
                                        L"InstallLocation", L"UninstallString", L"QuietUninstallString",
                                        L"NoModify", L"NoRepair", L"EstimatedSize"};
        for (auto v : vals) RegDeleteValueW(k, v);
        RegCloseKey(k);
        RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
    }
    wchar_t programs[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, programs))) {
        std::wstring lnk = std::wstring(programs) + L"\\CursorMotion.lnk";
        DeleteFileW(lnk.c_str());
    }
    RemoveFileForced(dir + L"\\CursorMotion.exe");
    RemoveFileForced(dir + L"\\CursorMotion.exe.new");
    return dir;
}

int RunCleanup(const std::wstring& dir) {
    const std::wstring clean = FullPathOf(dir);
    if (IsSafeInstallDir(clean)) {
        Sleep(600);
        for (int i = 0; i < 25; ++i) {
            RemoveKnownInstallFiles(clean, true);
            if (RemoveDirectoryW(clean.c_str())) break;
            if (GetFileAttributesW(clean.c_str()) == INVALID_FILE_ATTRIBUTES) break;
            if (!DirIsEmpty(clean)) break;
            Sleep(200);
        }
    }
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring cmd = L"cmd.exe /c ping -n 2 127.0.0.1 >nul & del /f /q \"" + std::wstring(self) + L"\"";
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return 0;
}

[[noreturn]] void SpawnCleanupAndExit(const std::wstring& dir) {
    wchar_t tempDir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tempDir);
    std::wstring tmpExe = std::wstring(tempDir) + L"CursorMotionUninst_" + std::to_wstring(GetCurrentProcessId()) + L".exe";
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const std::wstring cleanDir = IsSafeInstallDir(dir) ? FullPathOf(dir) : L"";
    if (!cleanDir.empty() && CopyFileW(self, tmpExe.c_str(), FALSE)) {
        std::wstring cmd = L"\"" + tmpExe + L"\" --cleanup-after-exit \"" + cleanDir + L"\"";
        std::vector<wchar_t> buf(cmd.begin(), cmd.end());
        buf.push_back(0);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    ExitProcess(0);
}

void SetCtlText(HWND hDlg, int id, const wchar_t* text) {
    SetDlgItemTextW(hDlg, id, text);
}

INT_PTR CALLBACK SetupDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM) {
    switch (msg) {
        case WM_INITDIALOG: {
            SetWindowTextW(hDlg, L"CursorMotion 安装程序");
            HICON ic = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32,
                                          LR_DEFAULTCOLOR | LR_SHARED);
            if (ic) {
                SendMessageW(hDlg, WM_SETICON, ICON_BIG, (LPARAM)ic);
                SendMessageW(hDlg, WM_SETICON, ICON_SMALL, (LPARAM)ic);
            }
            HFONT big = CreateFontW(-24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                    CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
            SendDlgItemMessageW(hDlg, IDC_TXT_TITLE, WM_SETFONT, (WPARAM)big, TRUE);
            SetCtlText(hDlg, IDC_TXT_TITLE, L"CursorMotion 灵动鼠标");
            SetCtlText(hDlg, IDC_TXT_DESC,
                       L"灵动鼠标与动态特效，让每一次移动和点击都更有手感。");
            SetCtlText(hDlg, IDC_LBL_DIR, L"安装位置：");
            SetCtlText(hDlg, IDC_BTN_BROWSE, L"浏览…");
            SetCtlText(hDlg, IDC_CHK_START, L"安装完成后立即启动");
            SetCtlText(hDlg, IDC_CHK_AUTO, L"开机自动启动（登录 Windows 后自动运行，推荐）");
            SetCtlText(hDlg, IDC_CHK_UIA, L"在开始菜单、搜索和切换窗口时也显示灵动鼠标（需要一次管理员确认）");
            SetCtlText(hDlg, IDC_BTN_CLOSE, L"关闭");
            CheckDlgButton(hDlg, IDC_CHK_START, BST_CHECKED);
            CheckDlgButton(hDlg, IDC_CHK_AUTO, BST_CHECKED);
            CheckDlgButton(hDlg, IDC_CHK_UIA, BST_CHECKED);

            bool installed = RegKeyExists(kUninstallKey);
            std::wstring dir = DefaultInstallDir();
            if (installed) {
                std::wstring loc;
                if (RegQueryStr(kUninstallKey, L"InstallLocation", loc) && !loc.empty()) dir = loc;
            }
            SetCtlText(hDlg, IDC_EDT_DIR, dir.c_str());
            SetCtlText(hDlg, IDC_BTN_INSTALL, installed ? L"修复/重新安装" : L"安装");
            SetCtlText(hDlg, IDC_BTN_UNINSTALL, L"卸载");
            EnableWindow(GetDlgItem(hDlg, IDC_BTN_UNINSTALL), installed ? TRUE : FALSE);
            SetCtlText(hDlg, IDC_TXT_STATUS, installed ? L"检测到已安装，可「修复/重新安装」或「卸载」。" : L"点击「安装」开始。");
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDC_BTN_BROWSE) {
                wchar_t buf[MAX_PATH] = {};
                GetDlgItemTextW(hDlg, IDC_EDT_DIR, buf, MAX_PATH);
                BROWSEINFOW bi{};
                bi.lpszTitle = L"选择安装位置";
                bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
                if (pidl) {
                    if (SHGetPathFromIDListW(pidl, buf)) SetCtlText(hDlg, IDC_EDT_DIR, buf);
                    CoTaskMemFree(pidl);
                }
                return TRUE;
            }
            if (id == IDC_BTN_INSTALL) {
                wchar_t dirBuf[MAX_PATH] = {};
                GetDlgItemTextW(hDlg, IDC_EDT_DIR, dirBuf, MAX_PATH);
                std::wstring dir = TrimDir(dirBuf);
                if (dir.empty()) dir = DefaultInstallDir();
                bool autostart = IsDlgButtonChecked(hDlg, IDC_CHK_AUTO) == BST_CHECKED;
                bool launch = IsDlgButtonChecked(hDlg, IDC_CHK_START) == BST_CHECKED;
                bool uiaccess = IsDlgButtonChecked(hDlg, IDC_CHK_UIA) == BST_CHECKED;
                SetCtlText(hDlg, IDC_TXT_STATUS, uiaccess ? L"正在安装（如弹出管理员授权请点「是」）。" : L"正在安装。");
                UpdateWindow(hDlg);
                InstallResult r = DoInstall(dir, autostart, launch, uiaccess);
                if (r.ok) {
                    SetCtlText(hDlg, IDC_TXT_STATUS, r.msg.c_str());
                    SetCtlText(hDlg, IDC_BTN_INSTALL, L"修复/重新安装");
                    EnableWindow(GetDlgItem(hDlg, IDC_BTN_UNINSTALL), TRUE);
                } else {
                    SetCtlText(hDlg, IDC_TXT_STATUS, (L"安装失败：" + r.msg).c_str());
                }
                return TRUE;
            }
            if (id == IDC_BTN_UNINSTALL) {
                if (MessageBoxW(hDlg, L"确定要卸载 CursorMotion 灵动鼠标吗？", L"CursorMotion",
                                MB_YESNO | MB_ICONQUESTION) != IDYES)
                    return TRUE;
                SetCtlText(hDlg, IDC_TXT_STATUS, L"正在卸载。");
                UpdateWindow(hDlg);
                std::wstring dir = DoUninstall();
                SpawnCleanupAndExit(dir);
            }
            if (id == IDC_BTN_CLOSE || id == IDOK || id == IDCANCEL) {
                EndDialog(hDlg, 0);
                return TRUE;
            }
            break;
        }
        case WM_CLOSE:
            EndDialog(hDlg, 0);
            return TRUE;
    }
    return FALSE;
}

SetupArgs ParseArgs() {
    SetupArgs a;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return a;
    for (int i = 1; i < argc; ++i) {
        std::wstring s = argv[i];
        if (_wcsicmp(s.c_str(), L"/S") == 0 || _wcsicmp(s.c_str(), L"-s") == 0 || _wcsicmp(s.c_str(), L"--silent") == 0)
            a.silent = true;
        else if (_wcsicmp(s.c_str(), L"--uninstall") == 0)
            a.uninstall = true;
        else if (_wcsicmp(s.c_str(), L"--no-autostart") == 0)
            a.noAutostart = true;
        else if (_wcsicmp(s.c_str(), L"--no-launch") == 0)
            a.noLaunch = true;
        else if (_wcsicmp(s.c_str(), L"--uiaccess") == 0) {
            a.uiaccess = true;
            a.uiaccessExplicit = true;
        } else if (_wcsicmp(s.c_str(), L"--no-uiaccess") == 0) {
            a.uiaccess = false;
            a.uiaccessExplicit = true;
        } else if (_wcsicmp(s.c_str(), L"--update") == 0) {
            a.update = true;
        }
        else if (s.rfind(L"--dir=", 0) == 0)
            a.dir = s.substr(6);
        else if (_wcsicmp(s.c_str(), L"--cleanup-after-exit") == 0 && i + 1 < argc)
            a.cleanupDir = argv[++i];
    }
    LocalFree(argv);
    return a;
}

void WriteOut(const char* s) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, s, (DWORD)strlen(s), &w, nullptr);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetupArgs a = ParseArgs();

    if (!a.cleanupDir.empty()) return RunCleanup(a.cleanupDir);

    // Installers launched from the updater's Update folder (including older app versions that do
    // not pass --update) use the preference-preserving update path.
    if (!a.update) {
        wchar_t self[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, self, MAX_PATH)) {
            std::wstring selfPath = self;
            const size_t slash = selfPath.find_last_of(L"\\/");
            const std::wstring selfDir = slash == std::wstring::npos ? L"" : selfPath.substr(0, slash);
            const std::wstring base = AppDataDir();
            if (!base.empty()) {
                const std::wstring updateDir = base + L"\\CursorMotion\\Update";
                if (_wcsicmp(selfDir.c_str(), updateDir.c_str()) == 0) a.update = true;
            }
        }
    }

    if (a.update) {
        std::wstring dir;
        if (!a.dir.empty()) {
            dir = a.dir;
        } else if (!RegQueryStr(kUninstallKey, L"InstallLocation", dir) || dir.empty()) {
            dir = DefaultInstallDir();
        }
        dir = TrimDir(dir);
        if (!IsSafeInstallDir(dir)) dir = DefaultInstallDir();
        bool autostart = false;
        {
            wchar_t buf[1024] = {};
            DWORD cb = sizeof(buf);
            autostart = RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, buf, &cb) ==
                        ERROR_SUCCESS;
        }
        bool uiaccess = false;
        {
            wchar_t pf[MAX_PATH] = {};
            if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH)) {
                const std::wstring pfExe = std::wstring(pf) + L"\\CursorMotion\\CursorMotion.exe";
                uiaccess = GetFileAttributesW(pfExe.c_str()) != INVALID_FILE_ATTRIBUTES;
            }
        }
        if (a.uiaccessExplicit) uiaccess = a.uiaccess;
        const bool launch = !a.noLaunch;
        InstallResult r;
        bool shown = false;
        if (!a.silent) {
            UpdateProgressWindow ui;
            shown = ui.Run(hInst, dir, autostart, launch, uiaccess, r);
        }
        if (!shown) {
            if (launch) WriteUpdateMarker();
            r = DoInstall(dir, autostart, launch, uiaccess);
            if (!r.ok && launch) RemoveUpdateMarker();
        }
        if (!r.ok) {
            MessageBoxW(nullptr, (L"更新失败：" + r.msg + L"\n\n请稍后重试，或前往发布页手动下载安装。").c_str(),
                        L"CursorMotion 更新", MB_OK | MB_ICONWARNING);
        }
        CoUninitialize();
        return r.ok ? 0 : 1;
    }

    if (a.silent) {
        if (a.uninstall) {
            std::wstring dir = DoUninstall();
            SpawnCleanupAndExit(dir);
        }
        std::wstring dir = a.dir.empty() ? DefaultInstallDir() : a.dir;
        InstallResult r = DoInstall(dir, !a.noAutostart, !a.noLaunch, a.uiaccessExplicit && a.uiaccess);
        if (r.ok)
            WriteOut(r.uiaActive ? "install OK (UIAccess)\r\n" : "install OK\r\n");
        else
            WriteOut("install FAILED\r\n");
        CoUninitialize();
        return r.ok ? 0 : 1;
    }

    DialogBoxParamW(hInst, MAKEINTRESOURCEW(IDD_SETUP), nullptr, SetupDlgProc, 0);
    CoUninitialize();
    return 0;
}
