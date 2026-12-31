#include "app.h"
#include "config.h"
#include "autostart.h"
#include "cursor.h"
#include "effects.h"
#include "hook.h"
#include "overlay.h"
#include "tray.h"
#include "settings_dlg.h"
#include "update.h"
#include "util.h"
#include <algorithm>
#include <atomic>
#include <memory>
#include <shellapi.h>
#include <thread>
#include <wtsapi32.h>

namespace {

constexpr UINT kMsgAutoUpdateDone = WM_APP + 60;
constexpr int64_t kAutoUpdateStartupDelayUs = 8LL * 1000000;
constexpr int64_t kAutoUpdateWeeklyUs = 7LL * 24 * 3600 * 1000000;
constexpr int64_t kAutoUpdateBackoffUs[] = {
    5LL * 60 * 1000000,
    30LL * 60 * 1000000,
    2LL * 3600 * 1000000,
    6LL * 3600 * 1000000,
};

struct AppState {
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr;
    MouseHook hook;
    Overlay overlay;
    bool hookOk = false;
    bool paused = false;
    bool lastLocked = false;
    int reassertTick = 0;
    UINT taskbarCreatedMsg = 0;
    bool lastGfxOk = false;
    std::thread autoUpdateThread;
    std::atomic<bool> autoUpdateCancel{false};
    bool autoUpdateInFlight = false;
    bool autoUpdateCheckOk = false;
    bool autoUpdateNotifyPending = false;
    bool autoUpdateWasEnabled = true;
    int autoUpdateFailures = 0;
    int64_t nextAutoUpdateUs = 0;
    updater::Manifest autoUpdateManifest;
};

void StartAutoUpdateCheck(AppState* st) {
    if (!st || !st->hwnd || st->autoUpdateInFlight) return;
    if (st->autoUpdateThread.joinable()) st->autoUpdateThread.join();
    st->autoUpdateCancel.store(false);
    st->autoUpdateInFlight = true;
    st->autoUpdateCheckOk = false;
    st->autoUpdateThread = std::thread([st]() {
        updater::Manifest m;
        const bool fetched = updater::FetchLatestManifest(m, &st->autoUpdateCancel);
        const bool canceled = st->autoUpdateCancel.load();
        st->autoUpdateCheckOk = fetched && !canceled;
        if (st->autoUpdateCheckOk) st->autoUpdateManifest = std::move(m);
        PostMessageW(st->hwnd, kMsgAutoUpdateDone, canceled ? 1 : 0, 0);
    });
}

std::unique_ptr<AppState> g_st;

std::wstring ConsumeUpdateCompleteMarker() {
    const std::wstring path = GetAppDataDir() + L"\\update_complete.txt";
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return L"";
    char buf[128] = {};
    DWORD read = 0;
    ReadFile(h, buf, sizeof(buf) - 1, &read, nullptr);
    CloseHandle(h);
    DeleteFileW(path.c_str());
    std::string s(buf, read);
    while (!s.empty() && (s.back() == '\0' || s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

void ApplyEffective() {
    if (!g_st) return;
    Config cfg = GetConfig();
    bool canRun = cfg.enabled && !g_st->paused && g_st->hookOk && g_st->overlay.GfxOk();
    if (canRun) {
        // While a higher-band shell surface (Start/Search/...) is under the pointer the overlay
        // keeps the native cursor restored; do not re-blank it until that surface closes.
        if (!g_st->overlay.NativeCursorMode()) cursor::HideSystemCursors();
    } else {
        cursor::RestoreSystemCursors();
    }
    g_st->overlay.SetEnabled(cfg.enabled && g_st->overlay.GfxOk());
    TrayUpdateTip(cfg.enabled && !g_st->paused);
}

void HandleMenuCommand(UINT cmd) {
    Config c = GetConfig();
    bool changed = true;
    if (cmd == kMenuEnable)
        c.enabled = !c.enabled;
    else if (cmd == kMenuArc)
        c.arc = !c.arc;
    else if (cmd == kMenuPointerTilt)
        c.pointerTilt = !c.pointerTilt;
    else if (cmd == kMenuClick)
        c.clickBounce = !c.clickBounce;
    else if (cmd == kMenuDrag)
        c.dragInertia = !c.dragInertia;
    else if (cmd == kMenuTrail)
        c.trail = !c.trail;
    else if (cmd == kMenuGlow)
        c.glow = !c.glow;
    else if (cmd == kMenuScroll)
        c.scroll = !c.scroll;
    else if (cmd == kMenuFocus)
        c.focus = !c.focus;
    else if (cmd >= kMenuThemeBase && cmd < kMenuThemeBase + (UINT)Renderer::kThemeCount)
        c.theme = (int)(cmd - kMenuThemeBase);
    else if (cmd >= kMenuFxBase && cmd < kMenuFxBase + (UINT)kFxFamilyCount * kMenuFxStride) {
        const UINT rel = cmd - kMenuFxBase;
        const int family = (int)(rel / kMenuFxStride);
        const int slot = (int)(rel % kMenuFxStride);
        const int style = slot - 1;
        int count = 0;
        switch (family) {
            case kFxTrail: count = kTrailStyleCount; break;
            case kFxGlow: count = kGlowStyleCount; break;
            case kFxClick: count = kClickStyleCount; break;
            case kFxFocus: count = kFocusStyleCount; break;
            case kFxDrag: count = kDragStyleCount; break;
            case kFxScroll: count = kScrollStyleCount; break;
            default: count = 0; break;
        }
        if (slot > count) {
            changed = false;
        } else if (family == kFxTrail) {
            c.trail = slot > 0;
            if (slot > 0) c.trailStyle = style;
        } else if (family == kFxGlow) {
            c.glow = slot > 0;
            if (slot > 0) c.glowStyle = style;
        } else if (family == kFxClick) {
            c.clickBounce = slot > 0;
            if (slot > 0) c.clickStyle = style;
        } else if (family == kFxFocus) {
            c.focus = slot > 0;
            if (slot > 0) c.focusStyle = style;
        } else if (family == kFxDrag) {
            c.dragInertia = slot > 0;
            if (slot > 0) c.dragStyle = style;
        } else if (family == kFxScroll) {
            c.scroll = slot > 0;
            if (slot > 0) c.scrollStyle = style;
        }
    } else
        changed = false;
    if (changed) AppApplyConfig(c);
}

LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppState* st = g_st.get();
    if (msg == kMsgAutoUpdateDone && st) {
        if (st->autoUpdateThread.joinable()) st->autoUpdateThread.join();
        st->autoUpdateInFlight = false;
        const bool canceled = wParam != 0 || st->autoUpdateCancel.load();
        const int64_t nowUs = QpcNowUs();
        Config cfg = GetConfig();
        if (canceled || !cfg.autoUpdate) {
            st->nextAutoUpdateUs = nowUs + kAutoUpdateStartupDelayUs;
        } else if (!st->autoUpdateCheckOk) {
            const int idx = (int)std::min<size_t>((size_t)st->autoUpdateFailures,
                                                  sizeof(kAutoUpdateBackoffUs) / sizeof(kAutoUpdateBackoffUs[0]) - 1);
            st->autoUpdateFailures++;
            st->nextAutoUpdateUs = nowUs + kAutoUpdateBackoffUs[idx];
        } else {
            st->autoUpdateFailures = 0;
            st->nextAutoUpdateUs = nowUs + kAutoUpdateWeeklyUs;
            const updater::Manifest& m = st->autoUpdateManifest;
            const std::wstring notified = updater::GetNotifiedUpdateVersion();
            if (updater::ShouldNotifyForVersion(m.version, notified)) {
                updater::SetNotifiedUpdateVersion(m.version);
                st->autoUpdateNotifyPending = true;
                const std::wstring title = L"发现新版本 v" + m.version;
                TrayBalloon(title.c_str(), L"点击查看更新内容并安装", NIIF_INFO);
            } else {
                updater::PruneNotifiedUpdateVersion();
            }
        }
        return 0;
    }
    if (msg == kMsgTray) {
        UINT ev = (UINT)LOWORD(lParam);
        if (ev == NIN_BALLOONUSERCLICK) {
            if (st && st->autoUpdateNotifyPending && st->autoUpdateManifest.valid) {
                st->autoUpdateNotifyPending = false;
                updater::Manifest m = st->autoUpdateManifest;
                updater::CheckAndPrompt(hwnd, &m);
            }
            return 0;
        }
        if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
            HMENU menu = TrayBuildMenu(GetConfig());
            POINT pt;
            GetCursorPos(&pt);
            UINT cmd = TrayShowMenu(hwnd, menu, pt);
            DestroyMenu(menu);
            if (cmd == kMenuSettings)
                ShowSettingsDialog(st->inst, hwnd);
            else if (cmd == kMenuUpdate)
                updater::CheckAndPrompt(hwnd);
            else if (cmd == kMenuExit)
                PostMessageW(hwnd, kMsgExit, 0, 0);
            else if (cmd != 0)
                HandleMenuCommand(cmd);
        } else if (ev == WM_LBUTTONDBLCLK) {
            ShowSettingsDialog(st->inst, hwnd);
        }
        return 0;
    }
    if (msg == kMsgShowSettings) {
        ShowSettingsDialog(st->inst, hwnd);
        return 0;
    }
    if (msg == kMsgExit) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (st && st->taskbarCreatedMsg && msg == st->taskbarCreatedMsg) {
        TrayAdd(hwnd, st->inst, kMsgTray);
        return 0;
    }
    if (msg == WM_WTSSESSION_CHANGE && st) {
        if (wParam == WTS_SESSION_LOCK) {
            st->paused = true;
            st->overlay.SetSuspended(true);
            cursor::RestoreSystemCursors();
            TrayUpdateTip(false);
        } else if (wParam == WTS_SESSION_UNLOCK) {
            st->paused = false;
            st->lastLocked = false;
            st->overlay.SetSuspended(false);
            ApplyEffective();
        }
        return 0;
    }
    if (msg == WM_TIMER && wParam == 1 && st) {
        bool locked = IsSessionLocked();
        if (locked != st->lastLocked) {
            st->lastLocked = locked;
            st->paused = locked;
            st->overlay.SetSuspended(locked);
            if (locked) {
                cursor::RestoreSystemCursors();
                TrayUpdateTip(false);
            } else {
                ApplyEffective();
            }
        }
        bool gfxNow = st->overlay.GfxOk();
        if (gfxNow != st->lastGfxOk) {
            st->lastGfxOk = gfxNow;
            if (gfxNow) ApplyEffective();
        }
        if (!gfxNow && !st->paused) {
            // The overlay thread is retrying its graphics device; keep the native cursor visible.
            cursor::RestoreSystemCursors();
        }
        if (++st->reassertTick >= 8) {
            st->reassertTick = 0;
            Config cfg = GetConfig();
            if (cfg.enabled && !st->paused && st->hookOk && st->overlay.GfxOk() && !st->overlay.NativeCursorMode())
                cursor::HideSystemCursors();
        }
        const Config autoCfg = GetConfig();
        if (autoCfg.autoUpdate && updater::HasUpdateSource() && !st->autoUpdateInFlight && !st->paused &&
            QpcNowUs() >= st->nextAutoUpdateUs) {
            StartAutoUpdateCheck(st);
        }
        return 0;
    }
    if (msg == WM_CLOSE) {
        PostMessageW(hwnd, kMsgExit, 0, 0);
        return 0;
    }
    if (msg == WM_DESTROY) {
        KillTimer(hwnd, 1);
        if (st) {
            st->autoUpdateCancel.store(true);
            if (st->autoUpdateThread.joinable()) st->autoUpdateThread.join();
            st->autoUpdateInFlight = false;
            cursor::RestoreSystemCursors();
            TrayRemove();
            WTSUnRegisterSessionNotification(hwnd);
            st->overlay.Stop();
            st->hook.Stop();
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

bool AppApplyConfig(const Config& cfg) {
    const bool saved = SetConfigAndSave(cfg);
    if (g_st) {
        const bool wasEnabled = g_st->autoUpdateWasEnabled;
        g_st->autoUpdateWasEnabled = cfg.autoUpdate;
        if (!cfg.autoUpdate) {
            g_st->autoUpdateCancel.store(true);
            g_st->autoUpdateNotifyPending = false;
        } else if (!wasEnabled) {
            g_st->nextAutoUpdateUs = QpcNowUs() + kAutoUpdateStartupDelayUs;
        }
    }
    ApplyEffective();
    return saved;
}

int RunApp(HINSTANCE hInst, bool forceWarp) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    bool already = (GetLastError() == ERROR_ALREADY_EXISTS);
    if (already) {
        if (HWND h = FindWindowW(kWndClassTray, nullptr)) PostMessageW(h, kMsgShowSettings, 0, 0);
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    // Self-heal: undo a blank arrow left behind by a previous hard kill.
    cursor::RestoreSystemCursors();

    LoadConfig();

    g_st = std::make_unique<AppState>();
    AppState* st = g_st.get();
    st->inst = hInst;

    WNDCLASSW wc{};
    wc.lpfnWndProc = TrayWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kWndClassTray;
    RegisterClassW(&wc);
    st->hwnd = CreateWindowExW(0, kWndClassTray, kAppTitle, 0, 0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);
    if (!st->hwnd) {
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    st->taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
    WTSRegisterSessionNotification(st->hwnd, NOTIFY_FOR_THIS_SESSION);

    st->hookOk = st->hook.Start();
    bool gfxOk = st->overlay.Start(hInst, &st->hook, forceWarp);
    st->lastGfxOk = gfxOk;

    TrayAdd(st->hwnd, hInst, kMsgTray);
    if (!st->hookOk || !gfxOk) {
        st->autoUpdateNotifyPending = false;
        TrayBalloon(kAppTitle, L"灵动鼠标未能启动，请重新启动程序；如仍失败，请重新安装。", NIIF_WARNING);
    }

    Config cfg = GetConfig();
    st->lastLocked = IsSessionLocked();
    st->paused = st->lastLocked;
    st->overlay.SetSuspended(st->paused);
    ApplyEffective();

    const std::wstring updatedVersion = ConsumeUpdateCompleteMarker();
    if (updatedVersion == kAppVersion && st->hookOk && gfxOk) {
        st->autoUpdateNotifyPending = false;
        const std::wstring balloon = std::wstring(L"CursorMotion 已更新到 v") + updatedVersion + L" 并已重新启动。";
        TrayBalloon(L"更新完成", balloon.c_str(), NIIF_INFO);
    } else if (ConfigFileCreatedOnLoad() && st->hookOk && gfxOk) {
        st->autoUpdateNotifyPending = false;
        TrayBalloon(L"灵动鼠标已启动", L"双击托盘图标打开设置 · 右键切换效果与主题", NIIF_INFO);
    }
    st->autoUpdateWasEnabled = cfg.autoUpdate;
    st->nextAutoUpdateUs = QpcNowUs() + kAutoUpdateStartupDelayUs;
    SetTimer(st->hwnd, 1, 1000, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_st.reset();
    if (mutex) CloseHandle(mutex);
    return 0;
}
