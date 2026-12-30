#include "tray.h"
#include "effects.h"
#include "render.h"
#include "update.h"
#include <string>

static NOTIFYICONDATAW g_nid{};
static bool g_trayAdded = false;
static int g_tipState = -1;  // -1 unknown, 0 paused, 1 running

bool TrayAdd(HWND hwnd, HINSTANCE hInst, UINT callbackMsg) {
    g_nid = {};
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = callbackMsg;
    int cx = GetSystemMetrics(SM_CXSMICON);
    int cy = GetSystemMetrics(SM_CYSMICON);
    g_nid.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(2), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR | LR_SHARED);
    if (!g_nid.hIcon) g_nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    std::wstring tip = std::wstring(kAppTitle) + L" v" + kAppVersion;
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE;
    g_tipState = -1;
    return g_trayAdded;
}

void TrayRemove() {
    if (g_trayAdded) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_trayAdded = false;
    }
}

void TrayUpdateTip(bool running) {
    const int state = running ? 1 : 0;
    if (!g_trayAdded || state == g_tipState) return;
    g_tipState = state;
    std::wstring tip = std::wstring(kAppTitle) + L" v" + kAppVersion + (running ? L" · 运行中" : L" · 已暂停");
    NOTIFYICONDATAW nid = g_nid;
    nid.uFlags = NIF_TIP;
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void TrayBalloon(const wchar_t* title, const wchar_t* text, DWORD flags) {
    if (!g_trayAdded) return;
    g_nid.uFlags = NIF_INFO;
    wcsncpy_s(g_nid.szInfoTitle, title, _TRUNCATE);
    wcsncpy_s(g_nid.szInfo, text, _TRUNCATE);
    g_nid.dwInfoFlags = flags;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
}

HMENU TrayBuildMenu(const Config& c) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (c.enabled ? MF_CHECKED : 0), kMenuEnable, L"启用灵动鼠标");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);

    auto addStyleFamily = [&](int family, const wchar_t* label, bool on, int style, const EffectChoice* choices,
                              int count) {
        HMENU sub = CreatePopupMenu();
        const UINT first = kMenuFxBase + (UINT)family * kMenuFxStride;
        AppendMenuW(sub, MF_STRING, first, L"关闭");
        AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < count; ++i) AppendMenuW(sub, MF_STRING, first + 1 + (UINT)i, choices[i].name);
        style = ClampStyle(style, count);
        const UINT checked = on ? first + 1 + (UINT)style : first;
        CheckMenuRadioItem(sub, first, first + 1 + (UINT)(count - 1), checked, MF_BYCOMMAND);
        AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, label);
    };

    addStyleFamily(kFxTrail, L"移动拖尾", c.trail, c.trailStyle, kTrailChoices, kTrailStyleCount);
    addStyleFamily(kFxGlow, L"光晕呼吸", c.glow, c.glowStyle, kGlowChoices, kGlowStyleCount);
    addStyleFamily(kFxClick, L"点击特效", c.clickBounce, c.clickStyle, kClickChoices, kClickStyleCount);
    addStyleFamily(kFxFocus, L"晃动聚光", c.focus, c.focusStyle, kFocusChoices, kFocusStyleCount);
    addStyleFamily(kFxDrag, L"拖拽特效", c.dragInertia, c.dragStyle, kDragChoices, kDragStyleCount);
    addStyleFamily(kFxScroll, L"滚轮提示", c.scroll, c.scrollStyle, kScrollChoices, kScrollStyleCount);

    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (c.arc ? MF_CHECKED : 0), kMenuArc, L"微弧拖尾");
    AppendMenuW(m, MF_STRING | (c.pointerTilt ? MF_CHECKED : 0), kMenuPointerTilt, L"指针摆头");

    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    HMENU themeMenu = CreatePopupMenu();
    for (int i = 0; i < Renderer::kThemeCount; ++i) {
        AppendMenuW(themeMenu, MF_STRING, kMenuThemeBase + (UINT)i, Renderer::ThemeName(i));
    }
    const int theme = (c.theme >= 0 && c.theme < Renderer::kThemeCount) ? c.theme : 0;
    CheckMenuRadioItem(themeMenu, kMenuThemeBase, kMenuThemeBase + Renderer::kThemeCount - 1,
                       kMenuThemeBase + (UINT)theme, MF_BYCOMMAND);
    AppendMenuW(m, MF_POPUP, (UINT_PTR)themeMenu, L"光标主题");

    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (updater::HasUpdateSource()) AppendMenuW(m, MF_STRING, kMenuUpdate, L"检查更新…");
    AppendMenuW(m, MF_STRING, kMenuSettings, L"设置…");
    AppendMenuW(m, MF_STRING, kMenuExit, L"退出");
    return m;
}

UINT TrayShowMenu(HWND hwnd, HMENU menu, POINT pt) {
    SetForegroundWindow(hwnd);
    UINT cmd = (UINT)TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    return cmd;
}
