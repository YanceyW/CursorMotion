#include "uiaccess.h"
#include "common.h"
#include "cursor.h"
#include "util.h"
#include <shellapi.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <cstdio>
#include <cstring>

namespace uiaccess {

namespace {

constexpr wchar_t kCertSubject[] = L"CN=CursorMotion Local UIAccess";
constexpr wchar_t kRunSubKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kUninstallSubKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CursorMotion";

// Same DPI/compatibility declarations as src\app.manifest, plus trustInfo uiAccess="true".
const char kUiAccessManifest[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\n"
    "  <assemblyIdentity version=\"1.0.4.0\" processorArchitecture=\"amd64\" name=\"CursorMotion\" type=\"win32\"/>\n"
    "  <description>CursorMotion - lively 2D cursor effects</description>\n"
    "  <trustInfo xmlns=\"urn:schemas-microsoft-com:asm.v3\">\n"
    "    <security>\n"
    "      <requestedPrivileges>\n"
    "        <requestedExecutionLevel level=\"asInvoker\" uiAccess=\"true\"/>\n"
    "      </requestedPrivileges>\n"
    "    </security>\n"
    "  </trustInfo>\n"
    "  <asmv3:application xmlns:asmv3=\"urn:schemas-microsoft-com:asm.v3\">\n"
    "    <asmv3:windowsSettings>\n"
    "      <dpiAware xmlns=\"http://schemas.microsoft.com/SMI/2005/WindowsSettings\">true/pm</dpiAware>\n"
    "      <dpiAwareness xmlns=\"http://schemas.microsoft.com/SMI/2016/WindowsSettings\">PerMonitorV2</dpiAwareness>\n"
    "    </asmv3:windowsSettings>\n"
    "  </asmv3:application>\n"
    "  <compatibility xmlns=\"urn:schemas-microsoft-com:compatibility.v1\">\n"
    "    <application>\n"
    "      <supportedOS Id=\"{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}\"/>\n"
    "    </application>\n"
    "  </compatibility>\n"
    "</assembly>\n";

std::wstring GetEnvDir(const wchar_t* name, const wchar_t* fallback) {
    wchar_t buf[MAX_PATH] = {};
    if (GetEnvironmentVariableW(name, buf, MAX_PATH) > 0) return buf;
    return fallback;
}

std::wstring DirOf(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : path.substr(0, pos);
}

std::wstring TempDir() {
    wchar_t buf[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, buf);
    return buf;
}

std::wstring Quote(const std::wstring& s) {
    return L"\"" + s + L"\"";
}

std::wstring PsEscape(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\'') out += L"''";
        else out += c;
    }
    return out;
}

bool IsProcessElevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION te{};
    DWORD sz = sizeof(te);
    bool ok = GetTokenInformation(tok, TokenElevation, &te, sz, &sz) && te.TokenIsElevated != 0;
    CloseHandle(tok);
    return ok;
}

bool FileExistsW(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool EnsureDirW(const std::wstring& dir) {
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

void DeleteDirRecursive(const std::wstring& dir) {
    std::wstring pattern = dir + L"\\*";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring p = dir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                DeleteDirRecursive(p);
            } else {
                SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(p.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

bool RunHiddenPowerShell(const std::wstring& scriptText, DWORD& exitCode, DWORD timeoutMs = 90000) {
    const std::wstring ps1 = TempDir() + L"CursorMotion_uia_" + std::to_wstring(GetCurrentProcessId()) + L".ps1";
    HANDLE hFile = CreateFileW(ps1.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, scriptText.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::vector<char> bytes;
    bytes.push_back((char)0xEF);
    bytes.push_back((char)0xBB);
    bytes.push_back((char)0xBF);
    if (utf8Len > 1) {
        size_t old = bytes.size();
        bytes.resize(old + (size_t)utf8Len - 1);
        WideCharToMultiByte(CP_UTF8, 0, scriptText.c_str(), -1, bytes.data() + old, utf8Len - 1, nullptr, nullptr);
    }
    DWORD written = 0;
    WriteFile(hFile, bytes.data(), (DWORD)bytes.size(), &written, nullptr);
    CloseHandle(hFile);

    wchar_t sysDir[MAX_PATH] = {};
    std::wstring psExe = L"powershell.exe";
    if (GetSystemDirectoryW(sysDir, MAX_PATH) > 0) {
        std::wstring full = std::wstring(sysDir) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
        if (FileExistsW(full)) psExe = full;
    }
    std::wstring cmd = Quote(psExe) + L" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + Quote(ps1);
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    BOOL started = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (!started) {
        DeleteFileW(ps1.c_str());
        return false;
    }
    const DWORD wr = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (wr == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
        exitCode = (DWORD)ERROR_TIMEOUT;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        DeleteFileW(ps1.c_str());
        return false;
    }
    exitCode = 1;
    bool waitOk = (wr == WAIT_OBJECT_0);
    if (waitOk) {
        GetExitCodeProcess(pi.hProcess, &exitCode);
    } else {
        exitCode = GetLastError();
        if (exitCode == 0) exitCode = 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    DeleteFileW(ps1.c_str());
    return waitOk;
}

void StripAuthenticodeSignature(const std::wstring& exePath) {
    HMODULE hImg = LoadLibraryW(L"imagehlp.dll");
    if (!hImg) return;
    using EnumFn = BOOL(WINAPI*)(HANDLE, DWORD, PDWORD, PDWORD, DWORD);
    using RemoveFn = BOOL(WINAPI*)(HANDLE, DWORD);
    auto pEnum = reinterpret_cast<EnumFn>(reinterpret_cast<void*>(GetProcAddress(hImg, "ImageEnumerateCertificates")));
    auto pRemove = reinterpret_cast<RemoveFn>(reinterpret_cast<void*>(GetProcAddress(hImg, "ImageRemoveCertificate")));
    if (pEnum && pRemove) {
        HANDLE h = CreateFileW(exePath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                               nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD count = 0;
            if (pEnum(h, 0xFF, &count, nullptr, 0) && count > 0) {
                for (DWORD i = count; i > 0; --i) pRemove(h, i - 1);
            }
            CloseHandle(h);
        }
    }
    FreeLibrary(hImg);
}

WORD DetectManifestLanguage(const std::wstring& exePath) {
    WORD found = 0;
    HMODULE m = LoadLibraryExW(exePath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    if (m) {
        EnumResourceLanguagesW(
            m, MAKEINTRESOURCEW(24), MAKEINTRESOURCEW(1),
            [](HMODULE, LPCWSTR, LPCWSTR, WORD lang, LONG_PTR lp) -> BOOL {
                *reinterpret_cast<WORD*>(lp) = lang;
                return FALSE;
            },
            reinterpret_cast<LONG_PTR>(&found));
        FreeLibrary(m);
    }
    return found ? found : (WORD)0x0409;
}

bool EmbedUiAccessManifest(const std::wstring& exePath, WORD lang) {
    HANDLE h = BeginUpdateResourceW(exePath.c_str(), FALSE);
    if (!h) return false;
    const DWORD len = (DWORD)strlen(kUiAccessManifest);
    BOOL ok = UpdateResourceW(h, MAKEINTRESOURCEW(24), MAKEINTRESOURCEW(1), lang, (LPVOID)kUiAccessManifest, len);
    if (!ok) {
        EndUpdateResourceW(h, TRUE);
        return false;
    }
    return EndUpdateResourceW(h, FALSE) != FALSE;
}

bool SignAuthenticode(const std::wstring& target) {
    const std::wstring esc = PsEscape(target);
    const std::wstring subject = kCertSubject;
    std::wstring ps;
    ps += L"$ErrorActionPreference = 'Stop'\r\n";
    ps += L"$target = '" + esc + L"'\r\n";
    ps += L"$subject = '" + subject + L"'\r\n";
    ps += L"$now = Get-Date\r\n";
    ps += L"$cert = Get-ChildItem Cert:\\LocalMachine\\My | Where-Object { $_.Subject -eq $subject -and $_.HasPrivateKey -and $_.NotAfter -gt $now } | Sort-Object NotAfter -Descending | Select-Object -First 1\r\n";
    ps += L"if (-not $cert) {\r\n";
    ps += L"  $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject -CertStoreLocation 'Cert:\\LocalMachine\\My' -KeyAlgorithm RSA -KeyLength 2048 -HashAlgorithm SHA256 -NotAfter $now.AddYears(5) -FriendlyName 'CursorMotion Local UIAccess'\r\n";
    ps += L"}\r\n";
    ps += L"$tp = $cert.Thumbprint\r\n";
    ps += L"$needRoot = -not (Get-ChildItem Cert:\\LocalMachine\\Root | Where-Object { $_.Thumbprint -eq $tp })\r\n";
    ps += L"$needPub  = -not (Get-ChildItem Cert:\\LocalMachine\\TrustedPublisher | Where-Object { $_.Thumbprint -eq $tp })\r\n";
    ps += L"if ($needRoot -or $needPub) {\r\n";
    ps += L"  $cer = Join-Path $env:TEMP ('CursorMotion_LocalUIAccess_' + $PID + '.cer')\r\n";
    ps += L"  Export-Certificate -Cert $cert -FilePath $cer -Force | Out-Null\r\n";
    ps += L"  if ($needRoot) { Import-Certificate -FilePath $cer -CertStoreLocation 'Cert:\\LocalMachine\\Root' | Out-Null }\r\n";
    ps += L"  if ($needPub)  { Import-Certificate -FilePath $cer -CertStoreLocation 'Cert:\\LocalMachine\\TrustedPublisher' | Out-Null }\r\n";
    ps += L"  Remove-Item $cer -Force -ErrorAction SilentlyContinue\r\n";
    ps += L"}\r\n";
    ps += L"$signed = $false\r\n";
    ps += L"$lastErr = ''\r\n";
    ps += L"for ($attempt = 1; $attempt -le 20; $attempt++) {\r\n";
    ps += L"  try {\r\n";
    ps += L"    $sig = Set-AuthenticodeSignature -FilePath $target -Certificate $cert -HashAlgorithm SHA256\r\n";
    ps += L"    $verify = Get-AuthenticodeSignature -FilePath $target\r\n";
    ps += L"    if ($verify.Status -eq 'Valid') { $signed = $true; break }\r\n";
    ps += L"    $lastErr = 'Verify status: ' + $verify.Status\r\n";
    ps += L"  } catch {\r\n";
    ps += L"    $lastErr = $_.Exception.Message\r\n";
    ps += L"  }\r\n";
    ps += L"  Start-Sleep -Milliseconds 300\r\n";
    ps += L"}\r\n";
    ps += L"if (-not $signed) { throw ('Failed to sign UIAccess binary: ' + $lastErr) }\r\n";
    DWORD rc = 1;
    if (!RunHiddenPowerShell(ps, rc)) return false;
    return rc == 0;
}

void RemoveCertificates() {
    std::wstring ps;
    ps += L"$ErrorActionPreference = 'SilentlyContinue'\r\n";
    ps += L"$subject = '" + std::wstring(kCertSubject) + L"'\r\n";
    ps += L"foreach ($store in @('Cert:\\LocalMachine\\My','Cert:\\LocalMachine\\Root','Cert:\\LocalMachine\\TrustedPublisher')) {\r\n";
    ps += L"  Get-ChildItem $store | Where-Object { $_.Subject -eq $subject } | ForEach-Object { Remove-Item $_.PSPath -Force }\r\n";
    ps += L"}\r\n";
    DWORD rc = 0;
    RunHiddenPowerShell(ps, rc, 30000);
}

bool CreateShortcut(const std::wstring& lnkPath, const std::wstring& exePath, const std::wstring& args,
                    const std::wstring& desc) {
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))) return false;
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

void SetRunValue(const std::wstring& exePath) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunSubKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    std::wstring cmd = Quote(exePath) + L" --tray";
    RegSetValueExW(k, L"CursorMotion", 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}

void DeleteRunValue() {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunSubKey, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
        RegDeleteValueW(k, L"CursorMotion");
        RegCloseKey(k);
    }
}

void DeleteUninstallKey() {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallSubKey, 0, KEY_SET_VALUE | KEY_READ, &k) == ERROR_SUCCESS) {
        static const wchar_t* vals[] = {L"DisplayName", L"DisplayVersion", L"Publisher", L"DisplayIcon",
                                        L"InstallLocation", L"UninstallString", L"QuietUninstallString",
                                        L"NoModify", L"NoRepair", L"EstimatedSize"};
        for (auto v : vals) RegDeleteValueW(k, v);
        RegCloseKey(k);
        RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallSubKey);
    }
}

void UpdateShortcut(const std::wstring& exePath) {
    wchar_t programs[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, programs))) {
        std::wstring lnk = std::wstring(programs) + L"\\CursorMotion.lnk";
        if (FileExistsW(exePath))
            CreateShortcut(lnk, exePath, L"--tray", L"CursorMotion 灵动鼠标");
        else
            DeleteFileW(lnk.c_str());
    }
}

void LaunchViaExplorer(const std::wstring& exePath) {
    if (!FileExistsW(exePath)) return;
    // Launching through explorer drops the elevated token and lets Windows grant UIAccess based
    // on the signed manifest (the app defaults to tray mode without CLI arguments).
    ShellExecuteW(nullptr, L"open", L"explorer.exe", Quote(exePath).c_str(), nullptr, SW_SHOWNORMAL);
}

void StopAppAndRestoreCursors() {
    for (int round = 0; round < 3; ++round) {
        HWND h = FindWindowW(kWndClassTray, nullptr);
        if (!h) break;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        PostMessageW(h, kMsgExit, 0, 0);
        for (int i = 0; i < 30 && IsWindow(h); ++i) Sleep(100);
        if (IsWindow(h) && pid && pid != GetCurrentProcessId()) {
            HANDLE hp = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
            if (hp) {
                TerminateProcess(hp, 0);
                WaitForSingleObject(hp, 2000);
                CloseHandle(hp);
            }
        }
    }
    Sleep(180);
    cursor::RestoreSystemCursors(true);
}

void ScheduleTempDelete(const std::wstring& tempPath) {
    if (tempPath.empty()) return;
    std::wstring cmd = L"cmd.exe /c ping -n 2 127.0.0.1 >nul & del /f /q " + Quote(tempPath);
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

bool InstallCore(const std::wstring& srcExe, bool quiet, bool launch, std::wstring& err) {
    if (!IsProcessElevated()) {
        err = L"需要管理员确认才能开启增强显示。";
        return false;
    }
    if (!FileExistsW(srcExe)) {
        err = L"找不到要安装的程序文件，请重新安装 CursorMotion。";
        return false;
    }
    const std::wstring dir = InstalledDir();
    if (!EnsureDirW(dir)) {
        err = L"无法准备增强显示所需的程序文件，请检查安全软件拦截后重试。";
        return false;
    }
    const std::wstring target = InstalledExe();
    const std::wstring staging = dir + L"\\CursorMotion.new.exe";
    DeleteFileW(staging.c_str());
    StopAppAndRestoreCursors();
    if (!CopyFileW(srcExe.c_str(), staging.c_str(), FALSE)) {
        err = L"无法准备增强显示所需的程序文件，请检查磁盘空间或安全软件后重试。";
        return false;
    }
    StripAuthenticodeSignature(staging);
    const WORD lang = DetectManifestLanguage(staging);
    if (!EmbedUiAccessManifest(staging, lang)) {
        DeleteFileW(staging.c_str());
        err = L"无法完成增强显示设置，请重新安装 CursorMotion 后重试。";
        return false;
    }
    if (!SignAuthenticode(staging)) {
        DeleteFileW(staging.c_str());
        err = L"无法完成增强显示设置，请确认系统组件完整后重试。";
        return false;
    }
    bool replaced = false;
    for (int i = 0; i < 25 && !replaced; ++i) {
        replaced = MoveFileExW(staging.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        if (!replaced) Sleep(200);
    }
    for (int i = 0; i < 10 && !replaced; ++i) {
        replaced = CopyFileW(staging.c_str(), target.c_str(), FALSE) != FALSE;
        if (!replaced) Sleep(200);
    }
    if (!replaced) {
        DeleteFileW(staging.c_str());
        err = L"增强显示设置未能完成，请关闭正在运行的 CursorMotion 后重试。";
        return false;
    }
    DeleteFileW(staging.c_str());
    SetRunValue(target);
    UpdateShortcut(target);
    if (launch) LaunchViaExplorer(target);
    (void)quiet;
    return true;
}

void CleanupCore(bool restoreFallback, const std::wstring& fallback, const std::wstring& tempSelf) {
    StopAppAndRestoreCursors();
    DeleteDirRecursive(InstalledDir());
    RemoveCertificates();
    if (restoreFallback) {
        if (FileExistsW(fallback)) {
            SetRunValue(fallback);
            UpdateShortcut(fallback);
            LaunchViaExplorer(fallback);
        } else {
            DeleteRunValue();
            UpdateShortcut(L"");
            DeleteUninstallKey();
        }
    }
    ScheduleTempDelete(tempSelf);
}

std::wstring LocalFallbackCandidate() {
    std::wstring exe = LocalFallbackExe();
    if (FileExistsW(exe)) return exe;
    std::wstring self = GetModulePath();
    if (_wcsicmp(DirOf(self).c_str(), InstalledDir().c_str()) != 0) return self;
    return L"";
}

bool SpawnElevated(const std::wstring& exe, const std::wstring& args, bool wait, DWORD* exitCode) {
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    sei.lpVerb = L"runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = args.empty() ? nullptr : args.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) return false;
    if (wait && sei.hProcess) {
        const DWORD wr = WaitForSingleObject(sei.hProcess, 120000);
        if (wr == WAIT_TIMEOUT) {
            TerminateProcess(sei.hProcess, 1);
            WaitForSingleObject(sei.hProcess, 2000);
            if (exitCode) *exitCode = (DWORD)ERROR_TIMEOUT;
        } else if (wr == WAIT_OBJECT_0) {
            DWORD rc = 1;
            GetExitCodeProcess(sei.hProcess, &rc);
            if (exitCode) *exitCode = rc;
        } else {
            DWORD err = GetLastError();
            if (exitCode) *exitCode = err ? err : 1;
        }
    }
    if (sei.hProcess) CloseHandle(sei.hProcess);
    return true;
}

std::wstring MakeTempHelperPath(const wchar_t* tag) {
    return TempDir() + L"CursorMotion_" + tag + L"_" + std::to_wstring(GetCurrentProcessId()) + L".exe";
}

bool PrepareTempHelper(std::wstring& outTemp) {
    outTemp = MakeTempHelperPath(L"uia_helper");
    DeleteFileW(outTemp.c_str());
    return CopyFileW(GetModulePath().c_str(), outTemp.c_str(), FALSE) != FALSE;
}

bool OptHas(const std::vector<std::wstring>& args, const wchar_t* name) {
    for (const auto& a : args)
        if (_wcsicmp(a.c_str(), name) == 0) return true;
    return false;
}

std::wstring OptVal(const std::vector<std::wstring>& args, const wchar_t* prefix) {
    for (const auto& a : args) {
        size_t n = wcslen(prefix);
        if (a.size() >= n && _wcsnicmp(a.c_str(), prefix, n) == 0) return a.substr(n);
    }
    return L"";
}

}  // namespace

bool IsCurrentProcessUIAccess() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    DWORD uia = 0, sz = sizeof(uia);
    bool ok = GetTokenInformation(tok, static_cast<TOKEN_INFORMATION_CLASS>(26), &uia, sizeof(uia), &sz) && uia != 0;
    CloseHandle(tok);
    return ok;
}

std::wstring InstalledDir() {
    return GetEnvDir(L"ProgramFiles", L"C:\\Program Files") + L"\\CursorMotion";
}

std::wstring InstalledExe() {
    return InstalledDir() + L"\\CursorMotion.exe";
}

std::wstring LocalFallbackExe() {
    return GetEnvDir(L"LOCALAPPDATA", L"") + L"\\Programs\\CursorMotion\\CursorMotion.exe";
}

bool IsInstalled() {
    return FileExistsW(InstalledExe());
}

bool LaunchInstall(bool quiet) {
    std::wstring self = GetModulePath();
    std::wstring args = L"--uia-elevated-install --src=" + Quote(self);
    if (quiet) args += L" --quiet";
    return SpawnElevated(self, args, false, nullptr);
}

bool LaunchRemove() {
    std::wstring temp;
    if (!PrepareTempHelper(temp)) return false;
    std::wstring fallback = LocalFallbackCandidate();
    std::wstring args = L"--uia-elevated-remove --fallback=" + Quote(fallback) + L" --temp=" + Quote(temp);
    if (!SpawnElevated(temp, args, false, nullptr)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

bool LaunchCleanupAndWait() {
    std::wstring temp;
    if (!PrepareTempHelper(temp)) return false;
    std::wstring args = L"--uia-elevated-clean --temp=" + Quote(temp);
    DWORD rc = 1;
    bool ok = SpawnElevated(temp, args, true, &rc);
    if (!ok) DeleteFileW(temp.c_str());
    return ok && rc == 0;
}

int CliMain(const std::vector<std::wstring>& args) {
    const bool elevInstall = OptHas(args, L"--uia-elevated-install");
    const bool elevRemove = OptHas(args, L"--uia-elevated-remove");
    const bool elevClean = OptHas(args, L"--uia-elevated-clean");
    const bool pubInstall = OptHas(args, L"--uiaccess-install");
    const bool pubRemove = OptHas(args, L"--uiaccess-remove");
    const bool pubClean = OptHas(args, L"--uiaccess-cleanup");
    if (!elevInstall && !elevRemove && !elevClean && !pubInstall && !pubRemove && !pubClean) return -1;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int rc = 0;

    if (elevInstall) {
        std::wstring src = OptVal(args, L"--src=");
        if (src.empty()) src = GetModulePath();
        const bool quiet = OptHas(args, L"--quiet");
        const bool launch = !OptHas(args, L"--no-launch");
        std::wstring err;
        if (!InstallCore(src, quiet, launch, err)) {
            rc = 1;
            if (!quiet) MessageBoxW(nullptr, err.c_str(), L"CursorMotion 增强显示", MB_OK | MB_ICONWARNING);
        }
    } else if (elevRemove) {
        const std::wstring fallback = OptVal(args, L"--fallback=");
        const std::wstring temp = OptVal(args, L"--temp=");
        CleanupCore(true, fallback, temp);
    } else if (elevClean) {
        const std::wstring temp = OptVal(args, L"--temp=");
        CleanupCore(false, L"", temp);
    } else if (pubInstall) {
        std::wstring src = OptVal(args, L"--src=");
        if (src.empty()) src = GetModulePath();
        const bool quiet = OptHas(args, L"--quiet");
        if (IsProcessElevated()) {
            std::wstring err;
            if (!InstallCore(src, quiet, !OptHas(args, L"--no-launch"), err)) {
                rc = 1;
                if (!quiet) MessageBoxW(nullptr, err.c_str(), L"CursorMotion 增强显示", MB_OK | MB_ICONWARNING);
            }
        } else {
            std::wstring cmdArgs = L"--uia-elevated-install --src=" + Quote(src);
            if (quiet) cmdArgs += L" --quiet";
            if (OptHas(args, L"--no-launch")) cmdArgs += L" --no-launch";
            const bool wait = OptHas(args, L"--wait");
            DWORD helperRc = 1;
            if (!SpawnElevated(GetModulePath(), cmdArgs, wait, &helperRc)) rc = 1223;
            else rc = wait ? (int)helperRc : 0;
        }
    } else if (pubRemove) {
        rc = LaunchRemove() ? 0 : 1;
    } else if (pubClean) {
        rc = LaunchCleanupAndWait() ? 0 : 1;
        if (rc != 0) {
            // If already elevated, clean in place (only safe when not running from Program Files).
            if (IsProcessElevated() && _wcsicmp(DirOf(GetModulePath()).c_str(), InstalledDir().c_str()) != 0) {
                CleanupCore(false, L"", L"");
                rc = 0;
            }
        }
    }
    CoUninitialize();
    return rc;
}

}  // namespace uiaccess
