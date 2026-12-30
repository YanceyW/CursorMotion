#include "settings_dlg.h"
#include "settings_ui.h"
#include "config.h"
#include "autostart.h"
#include "app.h"
#include "uiaccess.h"
#include "update.h"
#include "util.h"
#include <commdlg.h>
#include <windowsx.h>
#include <cmath>
#include <d2d1_1.h>
#include <dwrite.h>

namespace {

constexpr wchar_t kSettingsClass[] = L"CursorMotionSettingsWnd";
constexpr UINT_PTR kTimerId = 1;
HWND g_settingsHwnd = nullptr;

struct SettingsHost {
    HINSTANCE inst = nullptr;
    HWND owner = nullptr;
    HWND hwnd = nullptr;
    UINT dpi = 96;
    float scale = 1.0f;
    float wDip = 980.0f;
    float hDip = 620.0f;
    bool trackingMouse = false;
    bool pickerBusy = false;
    COLORREF custColors[16]{};
    int64_t lastTickUs = 0;
    Config savedCfg;
    bool savedAutoStart = false;
    std::wstring lastSaveError;
    SettingsUi ui;
    Renderer renderer;
    ComPtr<ID2D1Factory1> d2f;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<ID2D1DCRenderTarget> rt;
};

static const GUID kSettingsIID_IDWriteFactory = {
    0xb859ee5a, 0xd838, 0x4b5b, {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};

void ApplyDwmStyle(HWND hwnd) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    Fn fn = reinterpret_cast<Fn>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
    if (fn) {
        const int round = 2;  // DWMWCP_ROUND
        fn(hwnd, 33, &round, sizeof(round));
        const BOOL dark = FALSE;
        fn(hwnd, 20, &dark, sizeof(dark));
    }
    FreeLibrary(dwm);
}

bool CreateGraphics(SettingsHost* host, HWND hwnd) {
    if (!host) return false;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_ID2D1Factory1, nullptr, (void**)host->d2f.Put())))
        return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, kSettingsIID_IDWriteFactory, (IUnknown**)host->dwrite.Put())))
        return false;
    if (!host->renderer.Init(host->d2f.Get(), host->dwrite.Get())) return false;
    if (!host->ui.Init(host->d2f.Get(), host->dwrite.Get())) return false;

    D2D1_RENDER_TARGET_PROPERTIES props{};
    props.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
    props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
    props.dpiX = (float)host->dpi;
    props.dpiY = (float)host->dpi;
    props.usage = D2D1_RENDER_TARGET_USAGE_NONE;
    props.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;
    if (FAILED(host->d2f->CreateDCRenderTarget(&props, host->rt.Put()))) return false;
    if (!host->renderer.AttachTarget(host->rt.Get())) return false;

    host->ui.SetState(GetConfig(), IsAutostartEnabled(), updater::HasUpdateSource());
    RECT rc{};
    GetClientRect(hwnd, &rc);
    host->scale = (float)host->dpi / 96.0f;
    host->wDip = (float)(rc.right - rc.left) / host->scale;
    host->hDip = (float)(rc.bottom - rc.top) / host->scale;
    host->ui.SetSize(host->wDip, host->hDip, host->scale);
    host->lastTickUs = QpcNowUs();
    return true;
}

void PickColor(SettingsHost* host, int which) {
    if (!host || host->pickerBusy) return;
    const Config& c = host->ui.GetConfig();
    const uint32_t cur = which == 0 ? c.effectPrimary : c.effectSecondary;
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = host->hwnd;
    cc.rgbResult = RGB((cur >> 16) & 0xFF, (cur >> 8) & 0xFF, cur & 0xFF);
    cc.lpCustColors = host->custColors;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    host->pickerBusy = true;
    const BOOL ok = ChooseColorW(&cc);
    host->pickerBusy = false;
    if (!ok) return;
    const uint32_t rgb = ((uint32_t)GetRValue(cc.rgbResult) << 16) | ((uint32_t)GetGValue(cc.rgbResult) << 8) |
                         (uint32_t)GetBValue(cc.rgbResult);
    host->ui.SetColor(which, rgb);
    InvalidateRect(host->hwnd, nullptr, FALSE);
}

bool IsSettingsDirty(const SettingsHost* host) {
    if (!host) return false;
    return !(host->ui.GetConfig() == host->savedCfg) || host->ui.AutoStart() != host->savedAutoStart;
}

bool TrySaveSettings(SettingsHost* host) {
    if (!host || !host->hwnd) return false;
    host->lastSaveError.clear();
    int bad = -1;
    if (!host->ui.ValidateColor(&bad)) {
        host->lastSaveError = bad == 0 ? L"主色格式不正确，请检查后再保存。" : L"点缀色格式不正确，请检查后再保存。";
        host->ui.SetStatusNote(bad == 0 ? L"主色格式不正确" : L"点缀色格式不正确", 3.2f);
        InvalidateRect(host->hwnd, nullptr, FALSE);
        return false;
    }
    const bool cfgSaved = AppApplyConfig(host->ui.GetConfig());
    const bool autoSaved = SetAutostartEnabled(host->ui.AutoStart());
    if (cfgSaved) host->savedCfg = GetConfig();
    if (autoSaved) host->savedAutoStart = host->ui.AutoStart();
    if (cfgSaved && autoSaved) {
        host->ui.SetStatusNote(L"已保存", 2.6f);
        InvalidateRect(host->hwnd, nullptr, FALSE);
        return true;
    }
    if (!cfgSaved && !autoSaved)
        host->lastSaveError = L"保存失败：无法写入配置文件和开机自启设置，请检查权限后重试。";
    else if (!cfgSaved)
        host->lastSaveError = L"已更新开机自启，但配置写入失败，请检查配置目录权限后重试。";
    else
        host->lastSaveError = L"配置已保存，但开机自启设置失败，请检查注册表权限后重试。";
    host->ui.SetStatusNote(host->lastSaveError, 4.0f);
    InvalidateRect(host->hwnd, nullptr, FALSE);
    return false;
}

void HandleActions(SettingsHost* host) {
    if (!host || !IsWindow(host->hwnd)) return;
    const UiAction a = host->ui.ConsumeAction();
    if (a == UiAction::None) return;
    if (a == UiAction::Save) {
        TrySaveSettings(host);
        return;
    }
    if (a == UiAction::PickPrimary) {
        PickColor(host, 0);
        return;
    }
    if (a == UiAction::PickSecondary) {
        PickColor(host, 1);
        return;
    }
    if (a == UiAction::RestorePointer) {
        Config live = GetConfig();
        live.enabled = false;
        const bool saved = AppApplyConfig(live);
        if (saved) {
            host->savedCfg = GetConfig();
        } else {
            host->ui.SetStatusNote(L"已暂停并还原光标，但配置保存失败", 4.0f);
        }
        InvalidateRect(host->hwnd, nullptr, FALSE);
        return;
    }
    if (a == UiAction::ToggleUia) {
        if (uiaccess::IsInstalled()) {
            if (MessageBoxW(host->hwnd,
                            L"关闭系统界面显示后，开始菜单、搜索和切换窗口时会改用 Windows 原生鼠标指针。\n\n"
                            L"关闭时需要一次管理员确认，是否继续？",
                            L"CursorMotion 系统界面显示", MB_YESNO | MB_ICONQUESTION) != IDYES)
                return;
            if (IsSettingsDirty(host) && !TrySaveSettings(host)) {
                MessageBoxW(host->hwnd, host->lastSaveError.c_str(), L"CursorMotion 设置", MB_OK | MB_ICONWARNING);
                return;
            }
            if (!uiaccess::LaunchRemove())
                MessageBoxW(host->hwnd, L"未能完成管理员确认（已取消或系统拒绝）。", L"CursorMotion",
                            MB_OK | MB_ICONWARNING);
            else
                PostMessageW(host->hwnd, WM_CLOSE, 0, 0);
        } else {
            if (MessageBoxW(host->hwnd,
                            L"开启后，开始菜单、搜索和切换窗口时也能看到灵动鼠标。\n\n"
                            L"需要一次管理员确认；关闭系统界面显示或卸载程序时会自动还原。是否继续？",
                            L"CursorMotion 系统界面显示", MB_YESNO | MB_ICONQUESTION) != IDYES)
                return;
            if (IsSettingsDirty(host) && !TrySaveSettings(host)) {
                MessageBoxW(host->hwnd, host->lastSaveError.c_str(), L"CursorMotion 设置", MB_OK | MB_ICONWARNING);
                return;
            }
            if (!uiaccess::LaunchInstall(false))
                MessageBoxW(host->hwnd, L"未能完成管理员确认（已取消或系统拒绝）。", L"CursorMotion",
                            MB_OK | MB_ICONWARNING);
            else
                PostMessageW(host->hwnd, WM_CLOSE, 0, 0);
        }
        return;
    }
    if (a == UiAction::CheckUpdate) {
        host->ui.SetStatusNote(L"检查中…", 5.0f);
        UpdateWindow(host->hwnd);
        updater::CheckAndPrompt(host->hwnd);
        if (IsWindow(host->hwnd)) {
            host->ui.SetStatusNote(L"", 0.0f);
            InvalidateRect(host->hwnd, nullptr, FALSE);
        }
        return;
    }
}

void PumpAction(SettingsHost* host) {
    if (!host) return;
    HandleActions(host);
    if (IsWindow(host->hwnd)) InvalidateRect(host->hwnd, nullptr, FALSE);
}

void UpdateLayout(SettingsHost* host) {
    if (!host || !host->hwnd) return;
    RECT rc{};
    GetClientRect(host->hwnd, &rc);
    host->scale = (float)host->dpi / 96.0f;
    host->wDip = fmaxf(200.0f, (float)(rc.right - rc.left) / host->scale);
    host->hDip = fmaxf(200.0f, (float)(rc.bottom - rc.top) / host->scale);
    host->ui.SetSize(host->wDip, host->hDip, host->scale);
}

LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsHost* host = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        host = reinterpret_cast<SettingsHost*>(cs->lpCreateParams);
        if (host) host->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)host);
    } else {
        host = reinterpret_cast<SettingsHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    switch (msg) {
        case WM_CREATE: {
            if (!CreateGraphics(host, hwnd)) return -1;
            SetTimer(hwnd, kTimerId, 16, nullptr);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_GETMINMAXINFO: {
            if (host) {
                MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
                const float sc = host->scale > 0.1f ? host->scale : 1.0f;
                RECT rc{0, 0, (int)ceilf(600.0f * sc), (int)ceilf(440.0f * sc)};
                const DWORD style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
                const DWORD exStyle = (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                AdjustWindowRectEx(&rc, style, FALSE, exStyle);
                mmi->ptMinTrackSize.x = rc.right - rc.left;
                mmi->ptMinTrackSize.y = rc.bottom - rc.top;
                return 0;
            }
            break;
        }
        case WM_ACTIVATE:
            if (host && LOWORD(wParam) != WA_INACTIVE) {
                host->lastTickUs = QpcNowUs();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_SETFOCUS:
            if (host) {
                host->lastTickUs = QpcNowUs();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_SIZE:
            if (host && host->rt) {
                UpdateLayout(host);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_DPICHANGED: {
            if (host) {
                host->dpi = (UINT)HIWORD(wParam);
                if (host->rt) host->rt->SetDpi((float)host->dpi, (float)host->dpi);
                const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
                if (suggested) SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                                            suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
                UpdateLayout(host);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_TIMER:
            if (wParam == kTimerId && host) {
                if (GetForegroundWindow() == hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd)) {
                    const int64_t now = QpcNowUs();
                    float dt = (float)((double)(now - host->lastTickUs) / 1e6);
                    host->lastTickUs = now;
                    dt = Clampf(dt, 0.001f, 0.05f);
                    host->ui.AdvancePreview(dt);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (host && host->rt) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                if (rc.right > 4 && rc.bottom > 4 && SUCCEEDED(host->rt->BindDC(hdc, &rc))) {
                    host->rt->BeginDraw();
                    host->rt->SetTransform(D2D1::Matrix3x2F::Identity());
                    host->ui.Render(host->rt.Get(), host->renderer);
                    const HRESULT hr = host->rt->EndDraw();
                    if (hr == D2DERR_RECREATE_TARGET) {
                        host->renderer.AttachTarget(nullptr);
                        host->rt.Reset();
                        D2D1_RENDER_TARGET_PROPERTIES props{};
                        props.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
                        props.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
                        props.dpiX = (float)host->dpi;
                        props.dpiY = (float)host->dpi;
                        props.usage = D2D1_RENDER_TARGET_USAGE_NONE;
                        props.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;
                        if (SUCCEEDED(host->d2f->CreateDCRenderTarget(&props, host->rt.Put())))
                            host->renderer.AttachTarget(host->rt.Get());
                    }
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!host) return 0;
            if (!host->trackingMouse) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                host->trackingMouse = true;
            }
            const float sc = host->scale > 0.1f ? host->scale : 1.0f;
            host->ui.OnMouseMove((float)(short)LOWORD(lParam) / sc, (float)(short)HIWORD(lParam) / sc);
            SetCursor(LoadCursorW(nullptr, host->ui.IsHandCursor() ? IDC_HAND : IDC_ARROW));
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (host) {
                host->trackingMouse = false;
                host->ui.OnMouseLeave();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && host) {
                SetCursor(LoadCursorW(nullptr, host->ui.IsHandCursor() ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: {
            if (!host) return 0;
            SetFocus(hwnd);
            SetCapture(hwnd);
            const float sc = host->scale > 0.1f ? host->scale : 1.0f;
            host->ui.OnMouseDown((float)(short)LOWORD(lParam) / sc, (float)(short)HIWORD(lParam) / sc);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            if (!host) return 0;
            const float sc = host->scale > 0.1f ? host->scale : 1.0f;
            host->ui.OnMouseUp((float)(short)LOWORD(lParam) / sc, (float)(short)HIWORD(lParam) / sc);
            if (GetCapture() == hwnd) ReleaseCapture();
            PumpAction(host);
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (host) host->ui.OnCaptureLost();
            return 0;
        case WM_CANCELMODE:
            if (host) host->ui.OnCaptureLost();
            return 0;
        case WM_MOUSEWHEEL: {
            if (!host) return 0;
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &pt);
            const float sc = host->scale > 0.1f ? host->scale : 1.0f;
            host->ui.OnWheel((float)pt.x / sc, (float)pt.y / sc, GET_WHEEL_DELTA_WPARAM(wParam));
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_KEYDOWN: {
            if (!host) return 0;
            host->ui.OnKeyDown((int)wParam, (GetKeyState(VK_CONTROL) & 0x8000) != 0);
            PumpAction(host);
            return 0;
        }
        case WM_CHAR: {
            if (!host) return 0;
            const wchar_t ch = (wchar_t)wParam;
            if (ch >= 32 && ch != 127) host->ui.OnChar(ch);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_CLOSE:
            if (host && IsSettingsDirty(host)) {
                const int r = MessageBoxW(hwnd, L"有尚未保存的修改，是否保存后关闭？", L"CursorMotion 设置",
                                          MB_YESNOCANCEL | MB_ICONQUESTION);
                if (r == IDCANCEL) return 0;
                if (r == IDYES && !TrySaveSettings(host)) {
                    MessageBoxW(hwnd, host->lastSaveError.c_str(), L"保存失败", MB_OK | MB_ICONWARNING);
                    return 0;
                }
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, kTimerId);
            if (g_settingsHwnd == hwnd) g_settingsHwnd = nullptr;
            if (host) {
                host->renderer.AttachTarget(nullptr);
                host->rt.Reset();
                host->dwrite.Reset();
                host->d2f.Reset();
                host->hwnd = nullptr;
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

void ShowSettingsDialog(HINSTANCE hInst, HWND owner) {
    if (g_settingsHwnd && IsWindow(g_settingsHwnd)) {
        ShowWindow(g_settingsHwnd, IsIconic(g_settingsHwnd) ? SW_RESTORE : SW_SHOW);
        BringWindowToTop(g_settingsHwnd);
        SetForegroundWindow(g_settingsHwnd);
        SetFocus(g_settingsHwnd);
        return;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = &SettingsWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR | LR_SHARED);
        wc.lpszClassName = kSettingsClass;
        wc.style = CS_HREDRAW | CS_VREDRAW;
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        registered = true;
    }

    SettingsHost host;
    host.inst = hInst;
    host.owner = owner;
    host.savedCfg = GetConfig();
    host.savedAutoStart = IsAutostartEnabled();
    {
        HDC sdc = GetDC(nullptr);
        host.dpi = sdc ? (UINT)GetDeviceCaps(sdc, LOGPIXELSX) : 96;
        if (sdc) ReleaseDC(nullptr, sdc);
        if (host.dpi < 48) host.dpi = 96;
        host.scale = (float)host.dpi / 96.0f;
    }

    HMONITOR mon = MonitorFromWindow(owner ? owner : GetDesktopWindow(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    const int workW = mi.rcWork.right - mi.rcWork.left;
    const int workH = mi.rcWork.bottom - mi.rcWork.top;

    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX;
    const DWORD exStyle = WS_EX_APPWINDOW;
    RECT rc{0, 0, (int)(980.0f * host.scale), (int)(620.0f * host.scale)};
    AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    int ww = rc.right - rc.left;
    int wh = rc.bottom - rc.top;
    if (ww > workW - 24) ww = workW - 24;
    if (wh > workH - 24) wh = workH - 24;
    int wx = mi.rcWork.left + (workW - ww) / 2;
    int wy = mi.rcWork.top + (workH - wh) / 2;

    HWND hwnd = CreateWindowExW(exStyle, kSettingsClass, L"CursorMotion 灵动鼠标 · 设置", style, wx, wy, ww, wh, owner,
                                nullptr, hInst, &host);
    if (!hwnd) return;
    g_settingsHwnd = hwnd;
    ApplyDwmStyle(hwnd);
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);

    MSG msg{};
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    if (g_settingsHwnd == hwnd) g_settingsHwnd = nullptr;
    if (owner && IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
}
