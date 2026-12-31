#include "update.h"
#include "common.h"
#include "util.h"
#include <d2d1_1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

#if defined(__has_include)
#  if __has_include("update_config.h")
#    include "update_config.h"
#  endif
#endif
#ifndef CM_UPDATE_REPO
#define CM_UPDATE_REPO "OWNER/CursorMotion"
#endif
#ifndef CM_UPDATE_MIRROR
#define CM_UPDATE_MIRROR ""
#endif

namespace updater {

namespace {

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring ConfigIniPath() {
    return GetAppDataDir() + L"\\config.ini";
}

std::wstring TempDir() {
    wchar_t buf[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, buf);
    return buf;
}

std::wstring GetCfgStr(const wchar_t* key) {
    wchar_t buf[1024] = {};
    GetPrivateProfileStringW(L"Update", key, L"", buf, 1024, ConfigIniPath().c_str());
    return buf;
}

constexpr size_t kMaxResponseTextBytes = 256 * 1024;
constexpr size_t kMaxManifestNotesChars = 64 * 1024;
constexpr long long kMaxSetupBytes = 256LL * 1024 * 1024;

bool IsHttpsUrl(const std::wstring& url) {
    if (url.size() < 8 || url.size() > 4096) return false;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) return false;
    return uc.nScheme == INTERNET_SCHEME_HTTPS && uc.dwHostNameLength > 0 && uc.dwUrlPathLength > 0;
}

bool IsValidSha256Hex(const std::wstring& s) {
    if (s.size() != 64) return false;
    for (wchar_t c : s) {
        const bool digit = c >= L'0' && c <= L'9';
        const bool lower = c >= L'a' && c <= L'f';
        const bool upper = c >= L'A' && c <= L'F';
        if (!digit && !lower && !upper) return false;
    }
    return true;
}

bool IsValidManifestVersion(const std::wstring& v) {
    if (v.empty() || v.size() > 32) return false;
    int dots = 0;
    bool haveDigit = false;
    for (size_t i = 0; i < v.size(); ++i) {
        const wchar_t c = v[i];
        if (c >= L'0' && c <= L'9') {
            haveDigit = true;
        } else if (c == L'.' && haveDigit && i + 1 < v.size()) {
            ++dots;
            haveDigit = false;
        } else {
            return false;
        }
    }
    return haveDigit && dots == 2;
}

bool IsSafeSetupName(const std::wstring& name) {
    if (name.empty() || name.size() > 128 || name.front() == L' ' || name.back() == L' ' || name.back() == L'.')
        return false;
    if (name == L"." || name == L".." || name.front() == L'.') return false;
    for (wchar_t c : name) {
        if (c < 32 || c == 127 || c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' || c == L'"' ||
            c == L'<' || c == L'>' || c == L'|')
            return false;
    }
    if (name.find(L"..") != std::wstring::npos) return false;
    if (name.size() <= 4 || _wcsicmp(name.c_str() + name.size() - 4, L".exe") != 0) return false;
    const std::wstring base = name.substr(0, name.find(L'.'));
    if (_wcsicmp(base.c_str(), L"CON") == 0 || _wcsicmp(base.c_str(), L"PRN") == 0 ||
        _wcsicmp(base.c_str(), L"AUX") == 0 || _wcsicmp(base.c_str(), L"NUL") == 0)
        return false;
    if (base.size() == 4 && (_wcsnicmp(base.c_str(), L"COM", 3) == 0 || _wcsnicmp(base.c_str(), L"LPT", 3) == 0) &&
        base[3] >= L'1' && base[3] <= L'9')
        return false;
    return true;
}

// Returns false when the transfer fails or when progress asks to abort (e.g. user cancellation).
using HttpProgress = std::function<bool(unsigned long long done, unsigned long long total)>;

bool HttpGet(const std::wstring& url, std::string* textOut, const std::wstring& savePath, int timeoutMs,
             const std::atomic<bool>* cancel = nullptr, const HttpProgress& progress = {},
             unsigned long long maxBytes = 0) {
    auto canceled = [&]() { return cancel && cancel->load(std::memory_order_relaxed); };
    if (canceled() || !IsHttpsUrl(url)) return false;
    HINTERNET hSession = WinHttpOpen((std::wstring(L"CursorMotion/") + kAppVersion).c_str(),
                                     WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    std::wstring host;
    std::wstring path;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256] = {};
    wchar_t pathBuf[2048] = {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) {
        WinHttpCloseHandle(hSession);
        return false;
    }
    host = hostBuf;
    path = pathBuf;
    const DWORD flags = WINHTTP_FLAG_SECURE;
    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }
    const std::wstring headers = std::wstring(L"User-Agent: CursorMotion/") + kAppVersion +
                                 L"\r\nAccept: application/json, */*\r\nCache-Control: no-cache\r\n";
    bool ok = !canceled() &&
              WinHttpSendRequest(hReq, headers.c_str(), (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) != FALSE &&
              WinHttpReceiveResponse(hReq, nullptr) != FALSE;
    DWORD status = 0, sz = sizeof(status);
    if (ok) {
        ok = WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX) != FALSE &&
             status == 200;
    }
    unsigned long long total = 0;
    if (ok) {
        DWORD cl = 0, clSz = sizeof(cl);
        if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &cl, &clSz, WINHTTP_NO_HEADER_INDEX)) {
            total = cl;
        }
    }
    FILE* f = nullptr;
    if (ok && savePath.empty() && total > kMaxResponseTextBytes) ok = false;
    if (ok && maxBytes > 0 && total > maxBytes) ok = false;
    if (ok && !savePath.empty()) {
        if (_wfopen_s(&f, savePath.c_str(), L"wb") != 0) ok = false;
    }
    std::string all;
    unsigned long long done = 0;
    while (ok) {
        if (canceled()) {
            ok = false;
            break;
        }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hReq, &avail)) {
            ok = false;
            break;
        }
        if (avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(hReq, chunk.data(), avail, &read)) {
            ok = false;
            break;
        }
        if (read == 0) break;
        if (f) {
            if (fwrite(chunk.data(), 1, read, f) != read) {
                ok = false;
                break;
            }
        } else {
            if (all.size() + read > kMaxResponseTextBytes) {
                ok = false;
                break;
            }
            all.append(chunk.data(), read);
        }
        done += read;
        if (progress && !progress(done, total)) {
            ok = false;
            break;
        }
        if (maxBytes > 0 && done > maxBytes) {
            ok = false;
            break;
        }
    }
    if (f) fclose(f);
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    if (canceled()) ok = false;
    if (ok && textOut) *textOut = all;
    return ok;
}

void AppendUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

bool ReadJsonStringAt(const std::string& s, size_t& pos, std::string& raw) {
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) ++pos;
    if (pos >= s.size() || s[pos] != '"') return false;
    ++pos;
    raw.clear();
    while (pos < s.size() && s[pos] != '"') {
        if (s[pos] == '\\' && pos + 1 < s.size()) {
            char c = s[++pos];
            switch (c) {
                case 'n': raw += '\n'; break;
                case 'r': raw += '\r'; break;
                case 't': raw += '\t'; break;
                case 'u': {
                    if (pos + 4 < s.size()) {
                        unsigned cp = 0;
                        for (int k = 1; k <= 4; ++k) {
                            char h = s[pos + k];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                        }
                        pos += 4;
                        AppendUtf8(raw, cp);
                    }
                    break;
                }
                default: raw += c; break;
            }
            ++pos;
        } else {
            raw += s[pos++];
        }
    }
    if (pos >= s.size()) return false;
    ++pos;
    return true;
}

bool JsonString(const std::string& s, const char* key, std::wstring& out) {
    const std::string pat = std::string("\"") + key + "\"";
    size_t pos = s.find(pat);
    if (pos == std::string::npos) return false;
    pos = s.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    std::string raw;
    if (!ReadJsonStringAt(s, pos, raw)) return false;
    out = Utf8ToWide(raw);
    return true;
}

bool JsonNumber(const std::string& s, const char* key, long long& out) {
    const std::string pat = std::string("\"") + key + "\"";
    size_t pos = s.find(pat);
    if (pos == std::string::npos) return false;
    pos = s.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) ++pos;
    size_t start = pos;
    while (pos < s.size() && (s[pos] >= '0' && s[pos] <= '9')) ++pos;
    if (pos == start) return false;
    out = _wtoi64(Utf8ToWide(s.substr(start, pos - start)).c_str());
    return true;
}

bool JsonStringArray(const std::string& s, const char* key, std::vector<std::wstring>& out) {
    const std::string pat = std::string("\"") + key + "\"";
    size_t pos = s.find(pat);
    if (pos == std::string::npos) return false;
    pos = s.find('[', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    auto skipWs = [&]() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) ++pos;
    };
    for (;;) {
        skipWs();
        if (pos >= s.size()) return false;
        if (s[pos] == ']') return true;
        std::string raw;
        if (!ReadJsonStringAt(s, pos, raw)) return false;
        out.push_back(Utf8ToWide(raw));
        if (out.size() > 16) return false;
        skipWs();
        if (pos < s.size() && s[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < s.size() && s[pos] == ']') return true;
        return false;
    }
}

bool ParseManifest(const std::string& body, Manifest& m) {
    if (body.empty() || body.size() > kMaxResponseTextBytes) return false;
    Manifest t;
    // Reject pre-v1.0 cached manifests (e.g. stale jsDelivr branch caches of removed versions).
    long long schema = 0;
    if (!JsonNumber(body, "schema", schema) || schema < 2) return false;
    if (!JsonString(body, "version", t.version) || !IsValidManifestVersion(t.version)) return false;
    if (JsonString(body, "notes", t.notes) && t.notes.size() > kMaxManifestNotesChars) return false;
    if (!JsonString(body, "setup", t.setup) || !IsSafeSetupName(t.setup)) return false;
    if (!JsonString(body, "sha256", t.sha256) || !IsValidSha256Hex(t.sha256)) return false;
    if (!JsonString(body, "url", t.url) || !IsHttpsUrl(t.url)) return false;
    if (JsonString(body, "page", t.page) && !t.page.empty() && !IsHttpsUrl(t.page)) return false;
    if (!JsonNumber(body, "size", t.size) || t.size <= 0 || t.size > kMaxSetupBytes) return false;
    if (body.find("\"mirrors\"") != std::string::npos && !JsonStringArray(body, "mirrors", t.mirrors)) return false;
    for (const auto& u : t.mirrors) {
        if (!IsHttpsUrl(u)) return false;
    }
    t.valid = true;
    m = t;
    return true;
}

std::vector<int> ParseVer(std::wstring v) {
    while (!v.empty() && (v[0] < L'0' || v[0] > L'9')) v.erase(v.begin());
    std::vector<int> parts;
    int cur = 0;
    bool has = false;
    for (wchar_t c : v) {
        if (c >= L'0' && c <= L'9') {
            cur = cur * 10 + (int)(c - L'0');
            has = true;
        } else {
            parts.push_back(has ? cur : 0);
            cur = 0;
            has = false;
        }
    }
    parts.push_back(has ? cur : 0);
    while (parts.size() < 3) parts.push_back(0);
    return parts;
}

int CompareVer(const std::wstring& a, const std::wstring& b) {
    auto pa = ParseVer(a);
    auto pb = ParseVer(b);
    for (size_t i = 0; i < 3; ++i) {
        if (pa[i] != pb[i]) return pa[i] < pb[i] ? -1 : 1;
    }
    return 0;
}

std::wstring ResolveUpdateRepo() {
    std::wstring repo = GetCfgStr(L"Repo");
    if (repo.empty()) repo = Utf8ToWide(CM_UPDATE_REPO);
    return repo;
}

// Candidate list is a compatibility contract: old clients still query the earlier entries, so
// existing URLs must never be removed or renamed. New fallbacks are only appended at the end.
std::vector<std::wstring> BuildManifestUrlsFor(const std::wstring& cfgUrl, const std::wstring& compiledMirror,
                                               const std::wstring& repo) {
    std::vector<std::wstring> manifestUrls;
    if (!cfgUrl.empty()) manifestUrls.push_back(cfgUrl);
    if (!compiledMirror.empty()) manifestUrls.push_back(compiledMirror);
    if (!repo.empty() && repo != L"OWNER/CursorMotion") {
        // Live GitHub Release manifest via public accelerators: authoritative release content, so a
        // stale jsDelivr branch cache cannot hide a new version.
        manifestUrls.push_back(L"https://gh-proxy.com/https://github.com/" + repo +
                               L"/releases/latest/download/update.json");
        manifestUrls.push_back(L"https://ghproxy.net/https://github.com/" + repo +
                               L"/releases/latest/download/update.json");
        // v1.0.3 baseline URLs (kept forever).
        manifestUrls.push_back(L"https://fastly.jsdelivr.net/gh/" + repo + L"@mirror/update.json");
        manifestUrls.push_back(L"https://gcore.jsdelivr.net/gh/" + repo + L"@mirror/update.json");
        manifestUrls.push_back(L"https://github.com/" + repo + L"/releases/latest/download/update.json");
        manifestUrls.push_back(L"https://cdn.jsdelivr.net/gh/" + repo + L"@mirror/update.json");
        manifestUrls.push_back(L"https://raw.githubusercontent.com/" + repo + L"/main/update.json");
        // Additional fallbacks for the root main/update.json manifest (appended only).
        manifestUrls.push_back(L"https://fastly.jsdelivr.net/gh/" + repo + L"@main/update.json");
        manifestUrls.push_back(L"https://gcore.jsdelivr.net/gh/" + repo + L"@main/update.json");
        manifestUrls.push_back(L"https://cdn.jsdelivr.net/gh/" + repo + L"@main/update.json");
    }
    return manifestUrls;
}

bool IsLiveManifestSource(const std::wstring& url) {
    // GitHub Release "latest/download/update.json" endpoints read the authoritative release
    // directly (including the gh-proxy / ghproxy accelerators); jsDelivr branches may be cached.
    return url.find(L"/releases/latest/download/update.json") != std::wstring::npos;
}

bool FetchLatestFromUrls(const std::vector<std::wstring>& urls, const std::atomic<bool>* cancel,
                         const std::function<void(size_t, size_t)>& onAttempt, Manifest& out) {
    Manifest best;
    bool found = false;
    for (size_t i = 0; i < urls.size(); ++i) {
        if (cancel && cancel->load()) return false;
        if (onAttempt) onAttempt(i, urls.size());
        std::string body;
        Manifest candidate;
        if (HttpGet(urls[i], &body, L"", 6000, cancel) && ParseManifest(body, candidate)) {
            if (!found || CompareVer(candidate.version, best.version) > 0) {
                best = candidate;
                found = true;
            }
            // A strictly newer version is all callers need. If it is not newer, a live Release
            // source is authoritative (no need to probe slow/blocked fallbacks); a cached mirror
            // continues checking so a stale CDN entry cannot hide a new release.
            if (CompareVer(candidate.version, kAppVersion) > 0 || IsLiveManifestSource(urls[i])) break;
        }
    }
    if (cancel && cancel->load()) return false;
    if (found) out = best;
    return found;
}

std::wstring UpdateStatePath() {
    return GetAppDataDir() + L"\\update_state.ini";
}

std::wstring ReadNotifiedVersionAt(const std::wstring& path) {
    wchar_t buf[64] = {};
    GetPrivateProfileStringW(L"Update", L"NotifiedVersion", L"", buf, 64, path.c_str());
    return buf;
}

bool WriteNotifiedVersionAt(const std::wstring& path, const std::wstring& version) {
    if (version.empty()) {
        DeleteFileW(path.c_str());
        return true;
    }
    const std::wstring tmp = path + L".tmp." + std::to_wstring(GetCurrentProcessId());
    DeleteFileW(tmp.c_str());
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    bool ok = WritePrivateProfileStringW(L"Update", L"NotifiedVersion", version.c_str(), tmp.c_str()) != FALSE;
    if (!ok) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

std::string Sha256Hex(const std::wstring& path) {
    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    if (!CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return "";
    if (!CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
        CryptReleaseContext(prov, 0);
        return "";
    }
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        CryptDestroyHash(hash);
        CryptReleaseContext(prov, 0);
        return "";
    }
    std::vector<BYTE> buf(65536);
    DWORD read = 0;
    bool ok = true;
    while (ReadFile(f, buf.data(), (DWORD)buf.size(), &read, nullptr) && read > 0) {
        if (!CryptHashData(hash, buf.data(), read, 0)) {
            ok = false;
            break;
        }
    }
    CloseHandle(f);
    BYTE digest[32];
    DWORD len = sizeof(digest);
    ok = ok && CryptGetHashParam(hash, HP_HASHVAL, digest, &len, 0);
    CryptDestroyHash(hash);
    CryptReleaseContext(prov, 0);
    if (!ok) return "";
    std::string hex;
    char tmp[3];
    for (int i = 0; i < 32; ++i) {
        snprintf(tmp, sizeof(tmp), "%02x", digest[i]);
        hex += tmp;
    }
    return hex;
}

void OpenUrl(const std::wstring& url) {
    if (IsHttpsUrl(url)) ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s)
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}

constexpr wchar_t kUpdateWndClass[] = L"CursorMotionUpdateWnd";
constexpr UINT kMsgUpdateCheck = WM_APP + 41;
constexpr UINT kMsgUpdateProgress = WM_APP + 42;
constexpr UINT kMsgUpdateDownload = WM_APP + 43;
constexpr UINT kMsgUpdateWorkerDone = WM_APP + 44;
constexpr UINT_PTR kUpdateTimerId = 1;

const GUID kUpdateIID_IDWriteFactory = {
    0xb859ee5a, 0xd838, 0x4b5b, {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};

enum class UpdatePhase {
    Checking,
    UpToDate,
    Found,
    Downloading,
    Verifying,
    Verified,
    Error
};

enum UpdateCheckResult {
    CheckNewer = 1,
    CheckLatest = 2,
    CheckFailed = 3
};

enum UpdateDownloadEvent {
    DlDownloading = 1,
    DlVerifying = 2,
    DlVerified = 3,
    DlCanceled = 4,
    DlFailed = 5
};

enum UpdateButtonId {
    BtnClose = 1,
    BtnOpenPage,
    BtnUpdateNow,
    BtnCancelDownload,
    BtnStartInstall,
    BtnRetryCheck,
    BtnRetryDownload
};

struct URect {
    float l = 0, t = 0, r = 0, b = 0;
    float W() const { return r - l; }
    float H() const { return b - t; }
    bool Contains(float x, float y) const { return x >= l && x <= r && y >= t && y <= b; }
};

struct UpdateButton {
    int id = 0;
    std::wstring label;
    URect rect;
    bool primary = false;
};

D2D1_COLOR_F Col(uint32_t hex, float a = 1.0f) {
    return D2D1::ColorF((float)((hex >> 16) & 0xFF) / 255.0f, (float)((hex >> 8) & 0xFF) / 255.0f,
                        (float)(hex & 0xFF) / 255.0f, a);
}

constexpr uint32_t kColBg = 0xF3F5FA;
constexpr uint32_t kColCard = 0xFFFFFF;
constexpr uint32_t kColBorder = 0xE5E9F0;
constexpr uint32_t kColText = 0x1F2430;
constexpr uint32_t kColSub = 0x5B6475;
constexpr uint32_t kColMuted = 0x8A93A6;
constexpr uint32_t kColAccent = 0x4F6EF7;
constexpr uint32_t kColAccentHover = 0x4260E8;
constexpr uint32_t kColAccentDown = 0x3852CC;
constexpr uint32_t kColGreen = 0x2BA471;
constexpr uint32_t kColRed = 0xD9534F;
constexpr uint32_t kColTrack = 0xE5E9F0;
constexpr uint32_t kColSoft = 0xF7F8FC;

void ApplyUpdateDwmStyle(HWND hwnd) {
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

struct UpdateDialogResult {
    bool install = false;
    bool upToDate = false;
    std::wstring foundVersion;
    std::wstring file;
    std::wstring dir;
};

class UpdateDialog {
public:
    UpdateDialog() = default;
    ~UpdateDialog() {
        if (worker_.joinable()) {
            cancel_.store(true);
            worker_.join();
        }
    }

    bool Run(HWND owner, std::vector<std::wstring> manifestUrls, std::wstring page, UpdateDialogResult& result,
             const Manifest* preloaded = nullptr) {
        owner_ = owner;
        manifestUrls_ = std::move(manifestUrls);
        page_ = std::move(page);
        canCheck_ = !manifestUrls_.empty();
        result_ = &result;

        UINT dpi = 0;
        if (owner_ && IsWindow(owner_)) {
            using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
            auto fn = reinterpret_cast<GetDpiForWindowFn>(
                GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
            if (fn) dpi = fn(owner_);
        }
        if (dpi == 0) {
            HDC dc = GetDC(nullptr);
            dpi = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
            if (dc) ReleaseDC(nullptr, dc);
        }
        if (dpi == 0) dpi = 96;
        dpi_ = dpi;
        scale_ = (float)dpi_ / 96.0f;
        wDip_ = 560.0f;
        hDip_ = 500.0f;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &UpdateDialog::WndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32,
                                     LR_DEFAULTCOLOR | LR_SHARED);
        wc.hIconSm = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(2), IMAGE_ICON, 16, 16,
                                       LR_DEFAULTCOLOR | LR_SHARED);
        wc.lpszClassName = kUpdateWndClass;
        RegisterClassExW(&wc);

        const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
        const DWORD exStyle = WS_EX_APPWINDOW;
        RECT wr{0, 0, (int)(wDip_ * scale_), (int)(hDip_ * scale_)};
        AdjustWindowRectEx(&wr, style, FALSE, exStyle);
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        int x = 0, y = 0;
        RECT work{};
        if (owner_ && IsWindow(owner_)) {
            RECT orc{};
            GetWindowRect(owner_, &orc);
            HMONITOR mon = MonitorFromWindow(owner_, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{sizeof(mi)};
            if (mon && GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
            else SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            x = orc.left + (orc.right - orc.left - ww) / 2;
            y = orc.top + (orc.bottom - orc.top - wh) / 2;
        } else {
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            x = work.left + (work.right - work.left - ww) / 2;
            y = work.top + (work.bottom - work.top - wh) / 2;
        }
        if (x < work.left) x = work.left;
        if (y < work.top) y = work.top;
        if (x + ww > work.right) x = work.right - ww;
        if (y + wh > work.bottom) y = work.bottom - wh;

        hwnd_ = CreateWindowExW(exStyle, kUpdateWndClass, L"CursorMotion 更新", style, x, y, ww, wh, owner_, nullptr,
                                wc.hInstance, this);
        if (!hwnd_) return false;
        ApplyUpdateDwmStyle(hwnd_);
        if (!InitGraphics()) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
            return false;
        }
        animStartUs_ = QpcNowUs();
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
        SetFocus(hwnd_);
        SetTimer(hwnd_, kUpdateTimerId, 16, nullptr);

        if (preloaded && preloaded->valid) {
            pendingManifest_ = *preloaded;
            pendingPage_ = preloaded->page.empty() ? page_ : preloaded->page;
            const bool newer = CompareVer(preloaded->version, kAppVersion) > 0;
            PostMessageW(hwnd_, kMsgUpdateCheck, newer ? CheckNewer : CheckLatest, 0);
        } else if (canCheck_) {
            StartCheck();
        } else {
            phase_ = UpdatePhase::Error;
            errorStep_ = 0;
            SetStatus(L"当前版本暂不支持在线更新，请稍后再试或手动下载安装包。");
            InvalidateRect(hwnd_, nullptr, FALSE);
        }

        MSG msg{};
        while (IsWindow(hwnd_) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (worker_.joinable()) {
            cancel_.store(true);
            worker_.join();
        }
        if (result_) *result_ = localResult_;
        return true;
    }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        UpdateDialog* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = reinterpret_cast<UpdateDialog*>(cs->lpCreateParams);
            if (self) {
                self->hwnd_ = hwnd;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
            }
        } else {
            self = reinterpret_cast<UpdateDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        return self->HandleMessage(msg, wp, lp);
    }

    bool InitGraphics() {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_ID2D1Factory1, nullptr,
                                     (void**)d2f_.Put())))
            return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, kUpdateIID_IDWriteFactory,
                                       (IUnknown**)dwrite_.Put())))
            return false;
        auto makeFmt = [&](float size, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& out) -> bool {
            HRESULT hr = dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                   DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", out.Put());
            if (FAILED(hr)) {
                hr = dwrite_->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                               DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", out.Put());
            }
            if (FAILED(hr)) return false;
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            return true;
        };
        if (!makeFmt(21.0f, DWRITE_FONT_WEIGHT_BOLD, fmtTitle_)) return false;
        if (!makeFmt(17.0f, DWRITE_FONT_WEIGHT_BOLD, fmtH2_)) return false;
        if (!makeFmt(12.5f, DWRITE_FONT_WEIGHT_NORMAL, fmtBody_)) return false;
        if (!makeFmt(12.5f, DWRITE_FONT_WEIGHT_BOLD, fmtBodyBold_)) return false;
        if (!makeFmt(11.0f, DWRITE_FONT_WEIGHT_NORMAL, fmtSmall_)) return false;
        if (!makeFmt(11.0f, DWRITE_FONT_WEIGHT_BOLD, fmtSmallBold_)) return false;
        if (!makeFmt(12.0f, DWRITE_FONT_WEIGHT_BOLD, fmtBtn_)) return false;
        if (!makeFmt(10.5f, DWRITE_FONT_WEIGHT_NORMAL, fmtStep_)) return false;
        if (!makeFmt(10.5f, DWRITE_FONT_WEIGHT_BOLD, fmtStepBold_)) return false;
        if (!makeFmt(24.0f, DWRITE_FONT_WEIGHT_BOLD, fmtIcon_)) return false;
        fmtBody_->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 20.0f, 15.0f);

        D2D1_RENDER_TARGET_PROPERTIES props{};
        props.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
        props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
        props.dpiX = (float)dpi_;
        props.dpiY = (float)dpi_;
        props.usage = D2D1_RENDER_TARGET_USAGE_NONE;
        props.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;
        if (FAILED(d2f_->CreateDCRenderTarget(&props, rt_.Put()))) return false;

        RECT rc{};
        GetClientRect(hwnd_, &rc);
        wDip_ = (float)(rc.right - rc.left) / scale_;
        hDip_ = (float)(rc.bottom - rc.top) / scale_;
        return true;
    }

    void SetStatus(const std::wstring& s) {
        std::lock_guard<std::mutex> lk(textMx_);
        statusText_ = s;
    }

    std::wstring GetStatus() const {
        std::lock_guard<std::mutex> lk(textMx_);
        return statusText_;
    }

    void JoinWorker() {
        if (worker_.joinable()) {
            cancel_.store(false);
            worker_.join();
        }
    }

    void PreparePaths(const Manifest& m) {
        std::wstring dir = GetAppDataDir();
        EnsureDir(dir);
        dir += L"\\Update";
        EnsureDir(dir);
        std::wstring name = m.setup.empty() ? (std::wstring(L"CursorMotionSetup-v") + m.version + L".exe") : m.setup;
        for (auto& c : name)
            if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' || c == L'"' || c == L'<' || c == L'>' ||
                c == L'|')
                c = L'_';
        if (name.empty()) name = L"CursorMotionSetup.exe";
        updateDir_ = dir;
        filePath_ = dir + L"\\" + name;
    }

    void StartCheck() {
        if (!canCheck_) return;
        JoinWorker();
        cancel_.store(false);
        phase_ = UpdatePhase::Checking;
        notesScroll_ = 0;
        foundNote_.clear();
        SetStatus(L"正在连接更新服务…");
        InvalidateRect(hwnd_, nullptr, FALSE);
        const int gen = ++workerGen_;
        worker_ = std::thread([this, gen] {
            DoCheck();
            PostMessageW(hwnd_, kMsgUpdateWorkerDone, (WPARAM)gen, 0);
        });
    }

    void StartDownload() {
        if (phase_ != UpdatePhase::Found) return;
        JoinWorker();
        std::vector<std::wstring> urls;
        // Mirrors first: on networks where github.com is unreachable the official URL would burn
        // the whole per-attempt timeout before switching. Every attempt is still size/SHA-256 checked.
        for (const auto& u : manifest_.mirrors) urls.push_back(u);
        if (!manifest_.url.empty() && std::find(urls.begin(), urls.end(), manifest_.url) == urls.end())
            urls.push_back(manifest_.url);
        if (urls.empty()) {
            phase_ = UpdatePhase::Error;
            errorStep_ = 1;
            SetStatus(L"暂时没有可用的下载地址，请打开发布页手动下载。");
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        downloadUrls_ = std::move(urls);
        cancel_.store(false);
        bytesDone_.store(0);
        totalBytes_.store(manifest_.size > 0 ? (unsigned long long)manifest_.size : 0ULL);
        speed_.store(0.0);
        eta_.store(-1);
        dlAttempt_.store(0);
        dlAttempts_.store((int)downloadUrls_.size());
        phase_ = UpdatePhase::Downloading;
        SetStatus(L"正在连接下载服务…");
        InvalidateRect(hwnd_, nullptr, FALSE);
        const int gen = ++workerGen_;
        worker_ = std::thread([this, gen] {
            DoDownload();
            PostMessageW(hwnd_, kMsgUpdateWorkerDone, (WPARAM)gen, 0);
        });
    }

    void DoCheck() {
        Manifest found;
        const bool fetched = FetchLatestFromUrls(manifestUrls_, &cancel_, [&](size_t i, size_t total) {
            if (i == 0) {
                SetStatus(L"正在连接更新服务…");
            } else {
                SetStatus(L"线路 " + std::to_wstring(i + 1) + L"/" + std::to_wstring(total) +
                          L" 未响应，正在尝试备用线路…");
            }
            PostMessageW(hwnd_, kMsgUpdateProgress, 0, 0);
        }, found);
        if (cancel_.load()) return;
        if (!fetched) {
            SetStatus(L"无法连接更新服务，请检查网络连接后重试。");
            PostMessageW(hwnd_, kMsgUpdateCheck, CheckFailed, 0);
            return;
        }
        pendingManifest_ = found;
        pendingPage_ = found.page.empty() ? page_ : found.page;
        const bool newer = CompareVer(found.version, kAppVersion) > 0;
        PostMessageW(hwnd_, kMsgUpdateCheck, newer ? CheckNewer : CheckLatest, 0);
    }

    void DoDownload() {
        EnsureDir(updateDir_);
        const unsigned long long expected = manifest_.size > 0 ? (unsigned long long)manifest_.size : 0ULL;
        bool verifyFailed = false;
        for (size_t i = 0; i < downloadUrls_.size(); ++i) {
            if (cancel_.load()) {
                DeleteFileW(filePath_.c_str());
                PostMessageW(hwnd_, kMsgUpdateDownload, DlCanceled, 0);
                return;
            }
            dlAttempt_.store((int)i + 1);
            SetStatus(i == 0 ? L"正在下载安装包…"
                             : L"正在切换备用线路 " + std::to_wstring(i + 1) + L"/" +
                                   std::to_wstring(downloadUrls_.size()) + L"…");
            bytesDone_.store(0);
            totalBytes_.store(expected);
            speed_.store(0.0);
            eta_.store(-1);
            PostMessageW(hwnd_, kMsgUpdateDownload, DlDownloading, 0);
            DeleteFileW(filePath_.c_str());

            const auto started = std::chrono::steady_clock::now();
            auto lastPost = started;
            auto lastSample = started;
            unsigned long long lastSampleBytes = 0;
            double smoothSpeed = 0.0;
            bool tooLarge = false;
            HttpProgress cb = [&](unsigned long long done, unsigned long long httpTotal) -> bool {
                if (cancel_.load(std::memory_order_relaxed)) return false;
                if (expected > 0 && done > expected) {
                    tooLarge = true;
                    return false;
                }
                const auto now = std::chrono::steady_clock::now();
                const unsigned long long total = expected > 0 ? expected : httpTotal;
                bytesDone_.store(done);
                totalBytes_.store(total);
                double dtSample = std::chrono::duration<double>(now - lastSample).count();
                if (dtSample >= 0.2 || done == 0 || (total > 0 && done >= total)) {
                    double inst = dtSample > 0.01 ? (double)(done - lastSampleBytes) / dtSample : 0.0;
                    if (inst < 0.0) inst = 0.0;
                    smoothSpeed = smoothSpeed <= 0.0 ? inst : (smoothSpeed * 0.65 + inst * 0.35);
                    lastSample = now;
                    lastSampleBytes = done;
                    speed_.store(smoothSpeed);
                    if (total > done && smoothSpeed > 1.0) {
                        long long eta = (long long)std::ceil((double)(total - done) / smoothSpeed);
                        eta_.store(eta > 359999 ? 359999 : eta);
                    } else if (total > 0 && done >= total) {
                        eta_.store(0);
                    } else {
                        eta_.store(-1);
                    }
                }
                if (now - lastPost >= std::chrono::milliseconds(70) || (total > 0 && done >= total)) {
                    PostMessageW(hwnd_, kMsgUpdateProgress, 0, 0);
                    lastPost = now;
                }
                return true;
            };
            const bool ok = HttpGet(downloadUrls_[i], nullptr, filePath_, 30000, &cancel_, cb, expected);
            if (cancel_.load()) {
                DeleteFileW(filePath_.c_str());
                PostMessageW(hwnd_, kMsgUpdateDownload, DlCanceled, 0);
                return;
            }
            if (!ok) {
                if (tooLarge) verifyFailed = true;
                DeleteFileW(filePath_.c_str());
                continue;
            }
            WIN32_FILE_ATTRIBUTE_DATA fad{};
            if (!GetFileAttributesExW(filePath_.c_str(), GetFileExInfoStandard, &fad)) {
                DeleteFileW(filePath_.c_str());
                continue;
            }
            unsigned long long fsize = ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
            if (expected > 0 && fsize != expected) {
                verifyFailed = true;
                DeleteFileW(filePath_.c_str());
                continue;
            }
            bytesDone_.store(fsize);
            totalBytes_.store(fsize);
            eta_.store(0);
            PostMessageW(hwnd_, kMsgUpdateDownload, DlVerifying, 0);
            const std::string h = Sha256Hex(filePath_);
            if (manifest_.sha256.empty() || Lower(Utf8ToWide(h)) != Lower(manifest_.sha256)) {
                verifyFailed = true;
                DeleteFileW(filePath_.c_str());
                continue;
            }
            if (cancel_.load()) {
                DeleteFileW(filePath_.c_str());
                PostMessageW(hwnd_, kMsgUpdateDownload, DlCanceled, 0);
                return;
            }
            PostMessageW(hwnd_, kMsgUpdateDownload, DlVerified, 0);
            return;
        }
        if (cancel_.load()) {
            DeleteFileW(filePath_.c_str());
            PostMessageW(hwnd_, kMsgUpdateDownload, DlCanceled, 0);
            return;
        }
        SetStatus(verifyFailed ? L"更新包校验失败，文件可能已损坏，请重试或打开发布页手动下载。"
                               : L"更新下载失败，请检查网络连接后重试，或打开发布页手动下载。");
        PostMessageW(hwnd_, kMsgUpdateDownload, DlFailed, verifyFailed ? 2 : 1);
    }

    void CloseRequest() {
        if (closing_) return;
        closing_ = true;
        cancel_.store(true);
        hoverId_ = 0;
        pressId_ = 0;
        if (worker_.joinable()) {
            SetStatus(L"正在取消…");
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            DestroyWindow(hwnd_);
        }
    }

    void FinishInstall() {
        localResult_.install = true;
        localResult_.file = filePath_;
        localResult_.dir = updateDir_;
        closing_ = true;
        DestroyWindow(hwnd_);
    }

    void AddButton(std::vector<UpdateButton>& list, int id, const std::wstring& label, bool primary, float& right) const {
        const float bw = 112.0f, bh = 36.0f, gap = 10.0f;
        UpdateButton b;
        b.id = id;
        b.label = label;
        b.primary = primary;
        b.rect = {right - bw, hDip_ - 64.0f, right, hDip_ - 28.0f};
        right -= bw + gap;
        list.push_back(b);
    }

    void BuildButtons() {
        buttons_.clear();
        if (closing_ || !result_) return;
        float right = wDip_ - 36.0f;
        // Added right-to-left: primary action goes rightmost, matching the settings footer.
        switch (phase_) {
            case UpdatePhase::UpToDate:
                AddButton(buttons_, BtnClose, L"关闭", true, right);
                if (!page_.empty()) AddButton(buttons_, BtnOpenPage, L"查看发布页", false, right);
                break;
            case UpdatePhase::Found:
                AddButton(buttons_, BtnUpdateNow, L"立即更新", true, right);
                AddButton(buttons_, BtnClose, L"稍后", false, right);
                if (!page_.empty()) AddButton(buttons_, BtnOpenPage, L"查看发布页", false, right);
                break;
            case UpdatePhase::Downloading:
                AddButton(buttons_, BtnCancelDownload, L"取消下载", false, right);
                break;
            case UpdatePhase::Verified:
                AddButton(buttons_, BtnStartInstall, L"开始安装", true, right);
                AddButton(buttons_, BtnClose, L"稍后", false, right);
                break;
            case UpdatePhase::Error: {
                const bool canRetry = errorStep_ == 0 ? canCheck_ : true;
                if (canRetry) {
                    AddButton(buttons_, errorStep_ == 0 ? BtnRetryCheck : BtnRetryDownload, L"重试", true, right);
                    AddButton(buttons_, BtnClose, L"关闭", false, right);
                } else {
                    AddButton(buttons_, BtnClose, L"关闭", true, right);
                }
                if (!page_.empty()) AddButton(buttons_, BtnOpenPage, L"查看发布页", false, right);
                break;
            }
            default:
                break;
        }
    }

    int HitButton(float x, float y) const {
        for (const auto& b : buttons_)
            if (b.rect.Contains(x, y)) return b.id;
        return 0;
    }

    void OnButton(int id) {
        if (closing_) return;
        switch (id) {
            case BtnClose:
                CloseRequest();
                break;
            case BtnOpenPage:
                OpenUrl(page_);
                break;
            case BtnUpdateNow:
                StartDownload();
                break;
            case BtnCancelDownload:
                cancel_.store(true);
                SetStatus(L"正在取消下载…");
                InvalidateRect(hwnd_, nullptr, FALSE);
                break;
            case BtnStartInstall:
                if (phase_ == UpdatePhase::Verified) FinishInstall();
                break;
            case BtnRetryCheck:
                StartCheck();
                break;
            case BtnRetryDownload:
                phase_ = UpdatePhase::Found;
                StartDownload();
                break;
            default:
                break;
        }
    }

    void OnTimer() {
        if (phase_ == UpdatePhase::Checking || phase_ == UpdatePhase::Downloading || phase_ == UpdatePhase::Verifying ||
            closing_) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_ERASEBKGND:
                return 1;
            case WM_SIZE:
                if (scale_ > 0) {
                    wDip_ = (float)LOWORD(lp) / scale_;
                    hDip_ = (float)HIWORD(lp) / scale_;
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            case WM_DPICHANGED: {
                const UINT newDpi = HIWORD(wp);
                if (newDpi > 0) {
                    dpi_ = newDpi;
                    scale_ = (float)dpi_ / 96.0f;
                    if (rt_) rt_->SetDpi((float)dpi_, (float)dpi_);
                    const RECT* r = reinterpret_cast<const RECT*>(lp);
                    if (r) SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                                        SWP_NOZORDER | SWP_NOACTIVATE);
                }
                return 0;
            }
            case WM_TIMER:
                if (wp == kUpdateTimerId) OnTimer();
                return 0;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC hdc = BeginPaint(hwnd_, &ps);
                if (hdc && rt_) {
                    RECT rc{};
                    GetClientRect(hwnd_, &rc);
                    rt_->BindDC(hdc, &rc);
                    rt_->BeginDraw();
                    Render(rt_.Get());
                    HRESULT hr = rt_->EndDraw();
                    if (hr == D2DERR_RECREATE_TARGET) {
                        rt_.Reset();
                        D2D1_RENDER_TARGET_PROPERTIES props{};
                        props.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
                        props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
                        props.dpiX = (float)dpi_;
                        props.dpiY = (float)dpi_;
                        if (d2f_->CreateDCRenderTarget(&props, rt_.Put()) == S_OK)
                            InvalidateRect(hwnd_, nullptr, FALSE);
                    }
                }
                EndPaint(hwnd_, &ps);
                return 0;
            }
            case WM_MOUSEMOVE: {
                const float x = (float)(short)LOWORD(lp) / scale_;
                const float y = (float)(short)HIWORD(lp) / scale_;
                BuildButtons();
                const int hit = HitButton(x, y);
                if (hit != hoverId_) {
                    hoverId_ = hit;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                if (!trackingMouse_) {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                    TrackMouseEvent(&tme);
                    trackingMouse_ = true;
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                trackingMouse_ = false;
                if (hoverId_) {
                    hoverId_ = 0;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            case WM_SETCURSOR:
                if (LOWORD(lp) == HTCLIENT && hoverId_ != 0) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                break;
            case WM_LBUTTONDOWN: {
                const float x = (float)(short)LOWORD(lp) / scale_;
                const float y = (float)(short)HIWORD(lp) / scale_;
                BuildButtons();
                const int hit = HitButton(x, y);
                if (hit) {
                    pressId_ = hit;
                    SetCapture(hwnd_);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }
            case WM_LBUTTONUP: {
                const float x = (float)(short)LOWORD(lp) / scale_;
                const float y = (float)(short)HIWORD(lp) / scale_;
                const int was = pressId_;
                pressId_ = 0;
                if (GetCapture() == hwnd_) ReleaseCapture();
                BuildButtons();
                if (was && HitButton(x, y) == was) OnButton(was);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            case WM_CAPTURECHANGED:
                if (pressId_) {
                    pressId_ = 0;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            case WM_MOUSEWHEEL:
                if (phase_ == UpdatePhase::Found && notesMaxScroll_ > 0.5f) {
                    const int delta = (short)HIWORD(wp);
                    notesScroll_ -= (float)delta / 120.0f * 48.0f;
                    if (notesScroll_ < 0) notesScroll_ = 0;
                    if (notesScroll_ > notesMaxScroll_) notesScroll_ = notesMaxScroll_;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            case WM_KEYDOWN:
                if (wp == VK_ESCAPE) {
                    CloseRequest();
                    return 0;
                }
                if (wp == VK_RETURN) {
                    if (phase_ == UpdatePhase::Found) OnButton(BtnUpdateNow);
                    else if (phase_ == UpdatePhase::Verified) OnButton(BtnStartInstall);
                    else if (phase_ == UpdatePhase::Error) OnButton(errorStep_ == 0 ? BtnRetryCheck : BtnRetryDownload);
                    else if (phase_ == UpdatePhase::UpToDate) OnButton(BtnClose);
                    return 0;
                }
                break;
            case WM_CLOSE:
                CloseRequest();
                return 0;
            case WM_DESTROY:
                KillTimer(hwnd_, kUpdateTimerId);
                if (worker_.joinable()) {
                    cancel_.store(true);
                    worker_.join();
                }
                hwnd_ = nullptr;
                return 0;
            case kMsgUpdateCheck: {
                if (worker_.joinable()) worker_.join();
                if (closing_) break;
                if (wp == CheckNewer) {
                    manifest_ = pendingManifest_;
                    page_ = pendingPage_;
                    PreparePaths(manifest_);
                    phase_ = UpdatePhase::Found;
                    localResult_.foundVersion = manifest_.version;
                    notesScroll_ = 0;
                    foundNote_.clear();
                    SetStatus(L"");
                } else if (wp == CheckLatest) {
                    phase_ = UpdatePhase::UpToDate;
                    localResult_.upToDate = true;
                } else {
                    phase_ = UpdatePhase::Error;
                    errorStep_ = 0;
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            case kMsgUpdateProgress:
                if (!closing_) InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            case kMsgUpdateDownload:
                if (closing_) return 0;
                if (wp == DlDownloading) {
                    phase_ = UpdatePhase::Downloading;
                } else if (wp == DlVerifying) {
                    phase_ = UpdatePhase::Verifying;
                } else if (wp == DlVerified) {
                    phase_ = UpdatePhase::Verified;
                    SetStatus(L"");
                } else if (wp == DlCanceled) {
                    phase_ = UpdatePhase::Found;
                    foundNote_ = L"下载已取消，可重新开始";
                    bytesDone_.store(0);
                    totalBytes_.store(0);
                    speed_.store(0.0);
                    eta_.store(-1);
                } else if (wp == DlFailed) {
                    phase_ = UpdatePhase::Error;
                    errorStep_ = (lp == 2) ? 2 : 1;
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            case kMsgUpdateWorkerDone:
                if ((int)wp != workerGen_.load()) return 0;
                if (worker_.joinable()) worker_.join();
                if (closing_) {
                    DestroyWindow(hwnd_);
                } else {
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            default:
                break;
        }
        return DefWindowProcW(hwnd_, msg, wp, lp);
    }

    void Render(ID2D1RenderTarget* rt) {
        const float W = wDip_, H = hDip_;
        auto B = [&](uint32_t hex, float a = 1.0f) {
            ComPtr<ID2D1SolidColorBrush> b;
            rt->CreateSolidColorBrush(Col(hex, a), b.Put());
            return b;
        };
        auto fillRect = [&](const URect& r, uint32_t hex, float a = 1.0f) {
            auto b = B(hex, a);
            if (b) rt->FillRectangle(D2D1::RectF(r.l, r.t, r.r, r.b), b.Get());
        };
        auto fillRound = [&](const URect& r, float rad, uint32_t hex, float a = 1.0f) {
            auto b = B(hex, a);
            if (b) rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.l, r.t, r.r, r.b), rad, rad), b.Get());
        };
        auto strokeRound = [&](const URect& r, float rad, uint32_t hex, float width = 1.0f, float a = 1.0f) {
            auto b = B(hex, a);
            if (b) rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.l, r.t, r.r, r.b), rad, rad), b.Get(), width);
        };
        auto drawText = [&](const std::wstring& s, IDWriteTextFormat* fmt, const URect& r, uint32_t hex,
                            DWRITE_TEXT_ALIGNMENT al = DWRITE_TEXT_ALIGNMENT_LEADING,
                            DWRITE_PARAGRAPH_ALIGNMENT pal = DWRITE_PARAGRAPH_ALIGNMENT_NEAR, float a = 1.0f) {
            if (!fmt || s.empty()) return;
            auto b = B(hex, a);
            if (!b) return;
            fmt->SetTextAlignment(al);
            fmt->SetParagraphAlignment(pal);
            rt->DrawTextW(s.c_str(), (UINT32)s.size(), fmt, D2D1::RectF(r.l, r.t, r.r, r.b), b.Get(),
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        auto drawSpinner = [&](float cx, float cy, float rad) {
            const double t = (double)(QpcNowUs() - animStartUs_) / 1000000.0;
            const int head = (int)(t * 8.0) % 8;
            for (int i = 0; i < 8; ++i) {
                const int phaseIdx = (i - head + 8) % 8;
                const float frac = (float)phaseIdx / 7.0f;
                const float angle = (float)i * 3.14159265f * 2.0f / 8.0f - 3.14159265f / 2.0f;
                const float px = cx + cosf(angle) * rad;
                const float py = cy + sinf(angle) * rad;
                const float rr = 2.3f;
                auto b = B(kColAccent, 0.15f + 0.85f * frac);
                if (b)
                    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, py), rr, rr), b.Get());
            }
        };
        auto drawCheckCircle = [&](float cx, float cy, uint32_t color, const wchar_t* mark, bool check) {
            auto b = B(color);
            if (b) rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 23.0f, 23.0f), b.Get());
            if (check) {
                auto wb = B(0xFFFFFF);
                if (wb) {
                    rt->DrawLine(D2D1::Point2F(cx - 9.0f, cy + 1.0f), D2D1::Point2F(cx - 2.0f, cy + 8.0f), wb.Get(), 2.8f);
                    rt->DrawLine(D2D1::Point2F(cx - 2.0f, cy + 8.0f), D2D1::Point2F(cx + 10.0f, cy - 7.0f), wb.Get(), 2.8f);
                }
            } else if (mark) {
                URect tr{cx - 20.0f, cy - 20.0f, cx + 20.0f, cy + 20.0f};
                drawText(mark, fmtIcon_.Get(), tr, 0xFFFFFF, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        };

        rt->Clear(Col(kColBg));
        fillRound({16.0f, 16.0f, W - 16.0f, H - 16.0f}, 14.0f, kColCard);
        strokeRound({16.5f, 16.5f, W - 16.5f, H - 16.5f}, 14.0f, kColBorder, 1.0f);
        const float L = 36.0f, R = W - 36.0f, CW = R - L;

        drawText(L"CursorMotion 更新", fmtTitle_.Get(), {L, 26.0f, R - 80.0f, 58.0f}, kColText);
        drawText(std::wstring(L"当前 v") + kAppVersion, fmtSmall_.Get(), {R - 110.0f, 34.0f, R, 54.0f}, kColMuted,
                 DWRITE_TEXT_ALIGNMENT_TRAILING);

        if (closing_) {
            drawSpinner(W / 2.0f, 230.0f, 16.0f);
            drawText(L"正在取消…", fmtH2_.Get(), {L, 268.0f, R, 298.0f}, kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
            drawText(L"请稍候，正在安全结束当前操作。", fmtBody_.Get(), {L, 304.0f, R, 328.0f}, kColSub,
                     DWRITE_TEXT_ALIGNMENT_CENTER);
            return;
        }

        // Four-step status strip.
        {
            const wchar_t* labels[4] = {L"检查更新", L"下载安装包", L"校验文件", L"开始安装"};
            int doneCount = 0, active = -1, err = -1;
            switch (phase_) {
                case UpdatePhase::Checking: active = 0; break;
                case UpdatePhase::UpToDate: doneCount = 1; break;
                case UpdatePhase::Found: doneCount = 1; break;
                case UpdatePhase::Downloading: doneCount = 1; active = 1; break;
                case UpdatePhase::Verifying: doneCount = 2; active = 2; break;
                case UpdatePhase::Verified: doneCount = 3; active = 3; break;
                case UpdatePhase::Error: err = errorStep_; doneCount = errorStep_; break;
            }
            const float cy = 86.0f;
            const float colW = CW / 4.0f;
            const float xs[4] = {L + colW * 0.5f, L + colW * 1.5f, L + colW * 2.5f, L + colW * 3.5f};
            for (int i = 0; i < 3; ++i) {
                const bool reachedNext = i < doneCount;
                const float x1 = xs[i] + 13.0f, x2 = xs[i + 1] - 13.0f;
                auto lb = B(reachedNext ? kColAccent : kColTrack);
                if (lb) rt->DrawLine(D2D1::Point2F(x1, cy), D2D1::Point2F(x2, cy), lb.Get(), 2.0f);
            }
            for (int i = 0; i < 4; ++i) {
                int st = 0;
                if (i < doneCount) st = 2;
                if (i == active) st = 1;
                if (i == err) st = 3;
                uint32_t fill = st == 0 ? kColTrack : (st == 3 ? kColRed : kColAccent);
                auto b = B(fill);
                if (b) rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(xs[i], cy), 10.0f, 10.0f), b.Get());
                URect nr{xs[i] - 12.0f, cy - 10.0f, xs[i] + 12.0f, cy + 10.0f};
                if (st == 2) {
                    auto wb = B(0xFFFFFF);
                    if (wb) {
                        rt->DrawLine(D2D1::Point2F(xs[i] - 4.5f, cy + 0.5f), D2D1::Point2F(xs[i] - 1.0f, cy + 4.0f),
                                     wb.Get(), 2.0f);
                        rt->DrawLine(D2D1::Point2F(xs[i] - 1.0f, cy + 4.0f), D2D1::Point2F(xs[i] + 5.0f, cy - 4.0f),
                                     wb.Get(), 2.0f);
                    }
                } else if (st == 3) {
                    drawText(L"!", fmtStepBold_.Get(), nr, 0xFFFFFF, DWRITE_TEXT_ALIGNMENT_CENTER,
                             DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                } else {
                    wchar_t num[4] = {};
                    swprintf(num, 4, L"%d", i + 1);
                    drawText(num, fmtStepBold_.Get(), nr, st == 0 ? kColMuted : 0xFFFFFF,
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                }
                URect lr{xs[i] - colW * 0.5f, cy + 14.0f, xs[i] + colW * 0.5f, cy + 34.0f};
                drawText(labels[i], (st == 1 || i == active) ? fmtStepBold_.Get() : fmtStep_.Get(), lr,
                         st == 0 ? kColMuted : (st == 3 ? kColRed : (st == 1 ? kColAccent : kColSub)),
                         DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }

        buttons_.clear();

        switch (phase_) {
            case UpdatePhase::Checking: {
                drawSpinner(W / 2.0f, 230.0f, 16.0f);
                drawText(L"正在检查更新…", fmtH2_.Get(), {L, 268.0f, R, 298.0f}, kColText,
                         DWRITE_TEXT_ALIGNMENT_CENTER);
                drawText(GetStatus(), fmtBody_.Get(), {L, 304.0f, R, 330.0f}, kColSub, DWRITE_TEXT_ALIGNMENT_CENTER);
                drawText(L"正在从官方发布页或镜像获取版本信息", fmtSmall_.Get(), {L, 342.0f, R, 362.0f}, kColMuted,
                         DWRITE_TEXT_ALIGNMENT_CENTER);
                break;
            }
            case UpdatePhase::UpToDate: {
                drawCheckCircle(W / 2.0f, 198.0f, kColGreen, nullptr, true);
                drawText(L"当前已是最新版本", fmtH2_.Get(), {L, 238.0f, R, 268.0f}, kColText,
                         DWRITE_TEXT_ALIGNMENT_CENTER);
                drawText(std::wstring(L"CursorMotion v") + kAppVersion + L" 无需更新。", fmtBody_.Get(),
                         {L, 274.0f, R, 300.0f}, kColSub, DWRITE_TEXT_ALIGNMENT_CENTER);
                drawText(L"有新版本时，可在设置 → 系统 → 检查更新中查看。", fmtSmall_.Get(), {L, 310.0f, R, 332.0f},
                         kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
                break;
            }
            case UpdatePhase::Found: {
                drawText(std::wstring(L"发现新版本 v") + manifest_.version, fmtH2_.Get(), {L, 128.0f, R, 158.0f},
                         kColText);
                std::wstring sub = std::wstring(L"当前版本 v") + kAppVersion + L" · ";
                if (manifest_.size > 0) sub += L"安装包大小 " + FormatByteSize((unsigned long long)manifest_.size);
                else sub += L"安装包大小计算中";
                drawText(sub, fmtSmall_.Get(), {L, 160.0f, R, 180.0f}, kColSub);
                drawText(L"更新内容", fmtSmallBold_.Get(), {L, 190.0f, L + 120.0f, 208.0f}, kColText);
                if (!foundNote_.empty())
                    drawText(foundNote_, fmtSmall_.Get(), {R - 220.0f, 190.0f, R, 208.0f}, kColAccent,
                             DWRITE_TEXT_ALIGNMENT_TRAILING);
                const URect card{L, 212.0f, R, 414.0f};
                fillRound(card, 10.0f, kColSoft);
                strokeRound({card.l + 0.5f, card.t + 0.5f, card.r - 0.5f, card.b - 0.5f}, 10.0f, kColBorder, 1.0f);
                const float pad = 14.0f;
                notesViewH_ = card.H() - pad * 2.0f;
                std::wstring notes = manifest_.notes;
                if (notes.empty()) notes = L"本次更新未附带说明。";
                fmtBody_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                fmtBody_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
                ComPtr<IDWriteTextLayout> layout;
                if (dwrite_ && fmtBody_ &&
                    SUCCEEDED(dwrite_->CreateTextLayout(notes.c_str(), (UINT32)notes.size(), fmtBody_.Get(),
                                                        card.W() - pad * 2.0f - 8.0f, 2000.0f, layout.Put()))) {
                    DWRITE_TEXT_METRICS tm{};
                    layout->GetMetrics(&tm);
                    notesMaxScroll_ = tm.height > notesViewH_ ? tm.height - notesViewH_ : 0.0f;
                    if (notesScroll_ > notesMaxScroll_) notesScroll_ = notesMaxScroll_;
                    rt->PushAxisAlignedClip(
                        D2D1::RectF(card.l + pad, card.t + pad, card.r - pad - 8.0f, card.b - pad),
                        D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    auto tb = B(kColText);
                    if (tb)
                        rt->DrawTextLayout(D2D1::Point2F(card.l + pad, card.t + pad - notesScroll_), layout.Get(),
                                           tb.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    rt->PopAxisAlignedClip();
                    if (notesMaxScroll_ > 0.5f) {
                        const float trackX = card.r - 8.0f, trackTop = card.t + 8.0f, trackH = card.H() - 16.0f;
                        fillRound({trackX, trackTop, trackX + 3.0f, trackTop + trackH}, 1.5f, kColTrack);
                        const float thumbH = std::max(24.0f, trackH * notesViewH_ / (notesViewH_ + notesMaxScroll_));
                        const float thumbT =
                            trackTop + (trackH - thumbH) * (notesMaxScroll_ > 0 ? notesScroll_ / notesMaxScroll_ : 0.0f);
                        fillRound({trackX, thumbT, trackX + 3.0f, thumbT + thumbH}, 1.5f, 0xB8C0D2);
                    }
                }
                break;
            }
            case UpdatePhase::Downloading: {
                drawText(std::wstring(L"正在下载 v") + manifest_.version, fmtH2_.Get(), {L, 130.0f, R, 160.0f},
                         kColText);
                const int attempt = dlAttempt_.load(), attempts = dlAttempts_.load();
                drawText(GetStatus(), fmtSmall_.Get(), {L, 162.0f, R - 90.0f, 182.0f}, kColSub);
                if (attempts > 1)
                    drawText(L"线路 " + std::to_wstring(std::max(1, attempt)) + L"/" + std::to_wstring(attempts),
                             fmtSmall_.Get(), {R - 90.0f, 162.0f, R, 182.0f}, kColMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);

                const unsigned long long done = bytesDone_.load();
                const unsigned long long total = totalBytes_.load();
                const double spd = speed_.load();
                const long long eta = eta_.load();
                const bool known = total > 0;
                const float frac = known ? Clampf((float)done / (float)total, 0.0f, 1.0f) : 0.0f;
                const URect track{L, 206.0f, R, 218.0f};
                fillRound(track, 6.0f, kColTrack);
                if (known) {
                    if (frac > 0.004f) {
                        const URect fill{L, 206.0f, L + std::max(12.0f, track.W() * frac), 218.0f};
                        fillRound(fill, 6.0f, kColAccent);
                    }
                } else {
                    const double t = (double)(QpcNowUs() - animStartUs_) / 1000000.0;
                    const float segW = track.W() * 0.28f;
                    const float pos = (float)fmod(t * 0.45, 1.0);
                    const float segL = track.l + pos * (track.W() - segW);
                    rt->PushAxisAlignedClip(D2D1::RectF(track.l, track.t, track.r, track.b),
                                            D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    fillRound({segL, 206.0f, segL + segW, 218.0f}, 6.0f, kColAccent);
                    rt->PopAxisAlignedClip();
                }

                std::wstring line1 = known ? (L"已下载 " + FormatByteSize(done) + L" / " + FormatByteSize(total))
                                           : (L"已下载 " + FormatByteSize(done));
                wchar_t pctBuf[16] = {};
                if (known) swprintf(pctBuf, 16, L"%d%%", (int)(frac * 100.0f + 0.5f));
                drawText(line1, fmtBody_.Get(), {L, 234.0f, R - 80.0f, 258.0f}, kColText);
                drawText(pctBuf, fmtBodyBold_.Get(), {R - 80.0f, 234.0f, R, 258.0f}, kColAccent,
                         DWRITE_TEXT_ALIGNMENT_TRAILING);

                drawText(L"网速 " + FormatSpeed(spd), fmtSmall_.Get(), {L, 266.0f, L + 220.0f, 286.0f}, kColSub);
                std::wstring etaText = L"预计剩余时间计算中…";
                if (known && eta >= 0) {
                    etaText = eta <= 1 ? L"即将完成" : (L"预计还需" + FormatEta(eta));
                }
                drawText(etaText, fmtSmall_.Get(), {R - 240.0f, 266.0f, R, 286.0f}, kColSub,
                         DWRITE_TEXT_ALIGNMENT_TRAILING);
                drawText(L"下载完成后会自动校验文件完整性，请保持网络连接。", fmtSmall_.Get(), {L, 312.0f, R, 334.0f},
                         kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
                break;
            }
            case UpdatePhase::Verifying: {
                drawSpinner(W / 2.0f, 208.0f, 16.0f);
                drawText(L"正在校验安装包…", fmtH2_.Get(), {L, 246.0f, R, 276.0f}, kColText,
                         DWRITE_TEXT_ALIGNMENT_CENTER);
                drawText(L"正在核对文件大小与 SHA-256，请稍候。", fmtBody_.Get(), {L, 282.0f, R, 306.0f}, kColSub,
                         DWRITE_TEXT_ALIGNMENT_CENTER);
                const URect track{L, 326.0f, R, 336.0f};
                fillRound(track, 5.0f, kColTrack);
                fillRound({track.l, track.t, track.r, track.b}, 5.0f, kColAccent);
                break;
            }
            case UpdatePhase::Verified: {
                drawCheckCircle(W / 2.0f, 190.0f, kColGreen, nullptr, true);
                drawText(L"更新已准备就绪", fmtH2_.Get(), {L, 230.0f, R, 260.0f}, kColText,
                         DWRITE_TEXT_ALIGNMENT_CENTER);
                drawText(std::wstring(L"CursorMotion v") + manifest_.version + L" 安装包已下载并通过完整性校验。",
                         fmtBody_.Get(), {L, 266.0f, R, 290.0f}, kColSub, DWRITE_TEXT_ALIGNMENT_CENTER);
                drawText(L"点击“开始安装”后，程序将退出并自动完成安装和重启。", fmtSmall_.Get(),
                         {L, 300.0f, R, 322.0f}, kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
                break;
            }
            case UpdatePhase::Error: {
                drawCheckCircle(W / 2.0f, 184.0f, kColRed, L"!", false);
                drawText(errorStep_ == 0 ? L"检查更新失败"
                                          : (errorStep_ == 2 ? L"更新包校验失败" : L"下载更新失败"),
                         fmtH2_.Get(), {L, 222.0f, R, 252.0f}, kColText, DWRITE_TEXT_ALIGNMENT_CENTER);
                drawText(GetStatus(), fmtBody_.Get(), {L + 24.0f, 260.0f, R - 24.0f, 312.0f}, kColSub,
                         DWRITE_TEXT_ALIGNMENT_CENTER);
                if (!page_.empty())
                    drawText(L"也可以点击“查看发布页”手动下载安装包。", fmtSmall_.Get(), {L, 322.0f, R, 344.0f},
                             kColMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
                break;
            }
        }

        BuildButtons();
        if (hoverId_) {
            bool valid = false;
            for (const auto& b : buttons_)
                if (b.id == hoverId_) valid = true;
            if (!valid) hoverId_ = 0;
        }
        for (const auto& b : buttons_) {
            const bool hov = hoverId_ == b.id && !closing_;
            const bool pressed = pressId_ == b.id;
            const float r = 9.0f;
            if (b.primary) {
                uint32_t fill = pressed ? kColAccentDown : (hov ? kColAccentHover : kColAccent);
                fillRound(b.rect, r, fill);
                drawText(b.label, fmtBtn_.Get(), b.rect, 0xFFFFFF, DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            } else {
                fillRound(b.rect, r, hov ? 0xF3F5FA : 0xFFFFFF);
                strokeRound({b.rect.l + 0.5f, b.rect.t + 0.5f, b.rect.r - 0.5f, b.rect.b - 0.5f}, r, 0xD7DDEA, 1.0f);
                drawText(b.label, fmtBtn_.Get(), b.rect, kColText, DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
    }

    HWND owner_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    float scale_ = 1.0f;
    float wDip_ = 560.0f;
    float hDip_ = 500.0f;
    ComPtr<ID2D1Factory1> d2f_;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<ID2D1DCRenderTarget> rt_;
    ComPtr<IDWriteTextFormat> fmtTitle_, fmtH2_, fmtBody_, fmtBodyBold_, fmtSmall_, fmtSmallBold_, fmtBtn_, fmtStep_,
        fmtStepBold_, fmtIcon_;

    UpdatePhase phase_ = UpdatePhase::Checking;
    int errorStep_ = 0;
    bool canCheck_ = true;
    bool closing_ = false;
    bool trackingMouse_ = false;
    int hoverId_ = 0;
    int pressId_ = 0;
    int64_t animStartUs_ = 0;

    std::vector<std::wstring> manifestUrls_;
    std::vector<std::wstring> downloadUrls_;
    std::wstring page_;
    Manifest manifest_;
    Manifest pendingManifest_;
    std::wstring pendingPage_;
    std::wstring updateDir_;
    std::wstring filePath_;
    std::wstring foundNote_;

    std::atomic<bool> cancel_{false};
    std::atomic<int> workerGen_{0};
    std::thread worker_;
    mutable std::mutex textMx_;
    std::wstring statusText_;
    std::atomic<unsigned long long> bytesDone_{0};
    std::atomic<unsigned long long> totalBytes_{0};
    std::atomic<double> speed_{0.0};
    std::atomic<long long> eta_{-1};
    std::atomic<int> dlAttempt_{0};
    std::atomic<int> dlAttempts_{1};

    std::vector<UpdateButton> buttons_;
    float notesScroll_ = 0.0f;
    float notesMaxScroll_ = 0.0f;
    float notesViewH_ = 0.0f;
    UpdateDialogResult localResult_;
    UpdateDialogResult* result_ = nullptr;
};

}  // namespace

std::wstring FormatByteSize(unsigned long long bytes) {
    wchar_t buf[64] = {};
    if (bytes < 1024ULL) {
        swprintf(buf, 64, L"%llu B", bytes);
    } else if (bytes < 1024ULL * 1024ULL) {
        swprintf(buf, 64, L"%.1f KB", (double)bytes / 1024.0);
    } else if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        swprintf(buf, 64, L"%.1f MB", (double)bytes / (1024.0 * 1024.0));
    } else {
        swprintf(buf, 64, L"%.2f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

std::wstring FormatSpeed(double bytesPerSec) {
    if (bytesPerSec <= 0.0) return L"0 KB/s";
    wchar_t buf[64] = {};
    if (bytesPerSec < 1024.0) {
        swprintf(buf, 64, L"%.0f B/s", bytesPerSec);
    } else if (bytesPerSec < 1024.0 * 1024.0) {
        swprintf(buf, 64, L"%.1f KB/s", bytesPerSec / 1024.0);
    } else {
        swprintf(buf, 64, L"%.1f MB/s", bytesPerSec / (1024.0 * 1024.0));
    }
    return buf;
}

std::wstring FormatEta(long long seconds) {
    if (seconds < 0) return L"";
    if (seconds <= 1) return L"即将完成";
    wchar_t buf[64] = {};
    if (seconds < 60) {
        swprintf(buf, 64, L"约 %lld 秒", seconds);
    } else if (seconds < 3600) {
        long long m = seconds / 60, s = seconds % 60;
        if (s == 0) swprintf(buf, 64, L"约 %lld 分钟", m);
        else swprintf(buf, 64, L"约 %lld 分 %lld 秒", m, s);
    } else {
        swprintf(buf, 64, L"约 %lld 小时 %lld 分", seconds / 3600, (seconds % 3600) / 60);
    }
    return buf;
}

std::wstring CompiledRepo() {
    return Utf8ToWide(CM_UPDATE_REPO);
}

std::wstring CompiledMirror() {
    return Utf8ToWide(CM_UPDATE_MIRROR);
}

bool HasCompiledUpdateSource() {
    const std::wstring mir = CompiledMirror();
    if (!mir.empty()) return true;
    const std::wstring repo = CompiledRepo();
    return !repo.empty() && repo != L"OWNER/CursorMotion";
}

std::string UpdateInfoText() {
    std::string out;
    out += "repo=" + WideToUtf8(CompiledRepo()) + "\r\n";
    out += "mirror=" + WideToUtf8(CompiledMirror()) + "\r\n";
    out += std::string("has_source=") + (HasCompiledUpdateSource() ? "1" : "0") + "\r\n";
    return out;
}

bool HasUpdateSource() {
    if (!GetCfgStr(L"Url").empty()) return true;
    if (HasCompiledUpdateSource()) return true;
    const std::wstring repo = GetCfgStr(L"Repo");
    return !repo.empty() && repo != L"OWNER/CursorMotion";
}

std::vector<std::wstring> BuildManifestUrls() {
    return BuildManifestUrlsFor(GetCfgStr(L"Url"), CompiledMirror(), ResolveUpdateRepo());
}

bool FetchLatestManifest(Manifest& out, const std::atomic<bool>* cancel) {
    const std::vector<std::wstring> urls = BuildManifestUrls();
    if (urls.empty()) return false;
    return FetchLatestFromUrls(urls, cancel, {}, out);
}

bool SelfTestManifestContract() {
    const std::wstring repo = L"YanceyW/CursorMotion";
    const std::vector<std::wstring> base = BuildManifestUrlsFor(L"", L"", repo);
    auto has = [&](const std::vector<std::wstring>& urls, const std::wstring& needle) {
        return std::find(urls.begin(), urls.end(), needle) != urls.end();
    };
    const std::wstring gh = L"https://github.com/" + repo;
    // v1.0.3 baseline candidates must never disappear or be renamed.
    const std::vector<std::wstring> required = {
        L"https://gh-proxy.com/" + gh + L"/releases/latest/download/update.json",
        L"https://ghproxy.net/" + gh + L"/releases/latest/download/update.json",
        L"https://fastly.jsdelivr.net/gh/" + repo + L"@mirror/update.json",
        L"https://gcore.jsdelivr.net/gh/" + repo + L"@mirror/update.json",
        gh + L"/releases/latest/download/update.json",
        L"https://cdn.jsdelivr.net/gh/" + repo + L"@mirror/update.json",
        L"https://raw.githubusercontent.com/" + repo + L"/main/update.json",
        // Legacy @main fallbacks resolved from the main root update.json.
        L"https://fastly.jsdelivr.net/gh/" + repo + L"@main/update.json",
        L"https://gcore.jsdelivr.net/gh/" + repo + L"@main/update.json",
        L"https://cdn.jsdelivr.net/gh/" + repo + L"@main/update.json",
    };
    for (const auto& url : required) {
        if (!has(base, url) || !IsHttpsUrl(url)) return false;
    }
    // Custom config URL and build-time mirror remain first-class entries.
    const std::wstring custom = L"https://example.com/update.json";
    const std::wstring mirror = L"https://mirror.example.com/update.json";
    const std::vector<std::wstring> prefixed = BuildManifestUrlsFor(custom, mirror, repo);
    if (prefixed.size() < base.size() + 2 || prefixed[0] != custom || prefixed[1] != mirror) return false;
    return true;
}

std::wstring GetNotifiedUpdateVersion() {
    return ReadNotifiedVersionAt(UpdateStatePath());
}

bool SetNotifiedUpdateVersion(const std::wstring& version) {
    EnsureDir(GetAppDataDir());
    return WriteNotifiedVersionAt(UpdateStatePath(), version);
}

void PruneNotifiedUpdateVersion() {
    const std::wstring notified = GetNotifiedUpdateVersion();
    if (!notified.empty() && CompareVer(notified, kAppVersion) <= 0) SetNotifiedUpdateVersion(L"");
}

bool ShouldNotifyForVersion(const std::wstring& foundVersion, const std::wstring& notifiedVersion) {
    if (!IsValidManifestVersion(foundVersion)) return false;
    if (CompareVer(foundVersion, kAppVersion) <= 0) return false;
    if (notifiedVersion.empty()) return true;
    return CompareVer(foundVersion, notifiedVersion) != 0;
}

bool SelfTestAutoUpdateState() {
    if (!ShouldNotifyForVersion(L"99.0.0", L"")) return false;
    if (ShouldNotifyForVersion(L"99.0.0", L"99.0.0")) return false;
    if (!ShouldNotifyForVersion(L"99.0.0", L"1.0.0")) return false;
    if (ShouldNotifyForVersion(kAppVersion, L"")) return false;
    const std::wstring path =
        TempDir() + L"CursorMotion_update_state_selftest_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
    DeleteFileW(path.c_str());
    if (!WriteNotifiedVersionAt(path, L"99.0.0") || ReadNotifiedVersionAt(path) != L"99.0.0") return false;
    if (!WriteNotifiedVersionAt(path, L"100.0.0") || ReadNotifiedVersionAt(path) != L"100.0.0") return false;
    if (!WriteNotifiedVersionAt(path, L"") || !ReadNotifiedVersionAt(path).empty()) return false;
    DeleteFileW(path.c_str());
    return true;
}

void CheckAndPrompt(HWND owner, const Manifest* preloaded) {
    const std::wstring repo = ResolveUpdateRepo();
    std::wstring page = GetCfgStr(L"Page");
    if (page.empty() && !repo.empty() && repo != L"OWNER/CursorMotion") page = L"https://github.com/" + repo + L"/releases";
    const std::vector<std::wstring> manifestUrls = BuildManifestUrls();
    UpdateDialogResult res;
    {
        UpdateDialog dlg;
        if (!dlg.Run(owner, manifestUrls, page, res, preloaded)) {
            MessageBoxW(owner, L"暂时无法打开更新窗口，请稍后再试。", L"CursorMotion 更新", MB_OK | MB_ICONINFORMATION);
            return;
        }
    }
    // A manual check counts as the user seeing this version: clear or advance the auto-notify state.
    if (res.upToDate) {
        SetNotifiedUpdateVersion(L"");
    } else if (!res.foundVersion.empty()) {
        SetNotifiedUpdateVersion(res.foundVersion);
    }
    if (!res.install || res.file.empty()) return;
    HINSTANCE h = ShellExecuteW(owner, L"open", res.file.c_str(), L"--update", res.dir.c_str(), SW_SHOWNORMAL);
    if ((INT_PTR)h <= 32) {
        MessageBoxW(owner, L"无法启动安装程序，请稍后重试或打开发布页手动下载。", L"CursorMotion 更新",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    if (HWND tray = FindWindowW(kWndClassTray, nullptr)) PostMessageW(tray, kMsgExit, 0, 0);
}

int RunUpdateSelfTest(const std::wstring& manifestUrl, const std::wstring& outPath) {
    std::string rep;
    auto add = [&](const std::string& s) {
        rep += s;
        rep += "\r\n";
    };
    bool ok = false;
    std::string body;
    if (HttpGet(manifestUrl, &body, L"", 8000)) {
        add("manifest bytes=" + std::to_string(body.size()));
        Manifest m;
        if (ParseManifest(body, m)) {
            add("manifest OK version=" + WideToUtf8(m.version) + " setup=" + WideToUtf8(m.setup));
            add("size=" + std::to_string(m.size) + " sha256=" + WideToUtf8(m.sha256));
            add("url=" + WideToUtf8(m.url) + " mirrors=" + std::to_string(m.mirrors.size()));
            add(std::string("newer than current=") + (CompareVer(m.version, kAppVersion) > 0 ? "yes" : "no"));
            std::vector<std::wstring> urls;
            if (!m.url.empty()) urls.push_back(m.url);
            for (const auto& u : m.mirrors) urls.push_back(u);
            if (!urls.empty()) {
                std::wstring tmp = TempDir() + L"CursorMotion_update_test.exe";
                DeleteFileW(tmp.c_str());
                bool dl = false;
                for (const auto& u : urls) {
                    if (HttpGet(u, nullptr, tmp, 30000, nullptr, HttpProgress(), (unsigned long long)m.size)) {
                        dl = true;
                        break;
                    }
                }
                if (dl) {
                    WIN32_FILE_ATTRIBUTE_DATA fad{};
                    long long fsize = -1;
                    if (GetFileAttributesExW(tmp.c_str(), GetFileExInfoStandard, &fad))
                        fsize = ((long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
                    bool sizeOk = (m.size > 0 && fsize == m.size);
                    bool hashOk = !m.sha256.empty() && Lower(Utf8ToWide(Sha256Hex(tmp))) == Lower(m.sha256);
                    add(std::string("download=") + (dl ? "ok" : "FAIL") + " downloaded_bytes=" + std::to_string(fsize) +
                        " size_ok=" + (sizeOk ? "yes" : "no") + " hash_ok=" + (hashOk ? "yes" : "no"));
                    ok = sizeOk && hashOk;
                } else {
                    add("download=FAIL");
                }
                DeleteFileW(tmp.c_str());
            } else {
                ok = true;
            }
        } else {
            add("manifest parse FAILED");
        }
    } else {
        add("manifest fetch FAILED");
    }
    add(ok ? "RESULT: PASS" : "RESULT: FAIL");
    WriteTextStdout(rep.c_str());
    if (!outPath.empty()) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, outPath.c_str(), L"wb") == 0) {
            fwrite(rep.data(), 1, rep.size(), f);
            fclose(f);
        }
    }
    return ok ? 0 : 1;
}

bool SelfTestManifestValidation() {
    const std::string sha(64, 'a');
    const std::string url =
        "https://github.com/YanceyW/CursorMotion/releases/download/v1.0.2/CursorMotionSetup-v1.0.2.exe";
    const std::string page = "https://github.com/YanceyW/CursorMotion/releases/tag/v1.0.2";
    const std::string mirror =
        "https://gh-proxy.com/https://github.com/YanceyW/CursorMotion/releases/download/v1.0.2/"
        "CursorMotionSetup-v1.0.2.exe";
    auto build = [](const std::string& version, const std::string& setup, const std::string& hash, long long size,
                    const std::string& u, const std::string& p, const std::string& m) {
        return std::string("{\"schema\":2,\"version\":\"") + version + "\",\"notes\":\"notes\",\"setup\":\"" + setup +
               "\",\"sha256\":\"" + hash + "\",\"url\":\"" + u + "\",\"page\":\"" + p +
               "\",\"size\":" + std::to_string(size) + ",\"mirrors\":[\"" + m + "\"]}";
    };
    auto accepts = [](const std::string& body) {
        Manifest t;
        return ParseManifest(body, t) && t.valid;
    };
    auto rejects = [](const std::string& body) {
        Manifest t;
        return !ParseManifest(body, t);
    };
    const std::string valid = build("1.0.2", "CursorMotionSetup-v1.0.2.exe", sha, 1295872, url, page, mirror);
    if (!accepts(valid)) return false;
    if (!rejects(build("1.0.2", "CursorMotionSetup-v1.0.2.exe", "", 1295872, url, page, mirror))) return false;
    if (!rejects(build("1.0.2", "CursorMotionSetup-v1.0.2.exe", std::string(63, 'a'), 1295872, url, page, mirror)))
        return false;
    if (!rejects(build("1.0.2", "CursorMotionSetup-v1.0.2.exe", std::string(64, 'z'), 1295872, url, page, mirror)))
        return false;
    if (!rejects(build("1.0.2", "CursorMotionSetup-v1.0.2.exe", sha, 0, url, page, mirror))) return false;
    if (!rejects(build("1.0.2", "CursorMotionSetup-v1.0.2.exe", sha, 256LL * 1024 * 1024 + 1, url, page, mirror)))
        return false;
    if (!rejects(build("1.0.2", "CursorMotionSetup-v1.0.2.exe", sha, 1295872,
                       "http://github.com/YanceyW/CursorMotion/releases/download/v1.0.2/a.exe", page, mirror)))
        return false;
    {
        const std::string malformedMirrors =
            valid.substr(0, valid.find('[')) + "[123]}";
        if (!rejects(malformedMirrors)) return false;
    }
    if (!rejects(build("1.0.2", "CursorMotionSetup-v1.0.2.exe", sha, 1295872, url, page,
                       "http://cdn.jsdelivr.net/gh/YanceyW/CursorMotion@mirror/a.exe")))
        return false;
    if (!rejects(build("1.0.2", "CursorMotionSetup-v1.0.2.exe", sha, 1295872, url,
                       "http://github.com/YanceyW/CursorMotion/releases", mirror)))
        return false;
    if (!rejects(build("1.0.2", "..\\CursorMotionSetup.exe", sha, 1295872, url, page, mirror))) return false;
    if (!rejects(build("1.0.2", "CON.exe", sha, 1295872, url, page, mirror))) return false;
    if (!rejects(build("1.0", "CursorMotionSetup-v1.0.2.exe", sha, 1295872, url, page, mirror))) return false;
    if (!rejects(build("1.0.2-beta", "CursorMotionSetup-v1.0.2.exe", sha, 1295872, url, page, mirror))) return false;
    return true;
}

}  // namespace updater
