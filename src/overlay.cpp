#include "overlay.h"
#include "config.h"
#include "cursor.h"
#include "uiaccess.h"
#include "util.h"
#include <cmath>
#include <cwchar>
#include <mmsystem.h>

static const GUID kIID_IDCompositionDevice = {
    0xc37ea93a, 0xe7aa, 0x450d, {0xb1, 0x6f, 0x97, 0x46, 0xcb, 0x04, 0x07, 0xf3}};
static const GUID kIID_IDWriteFactory = {
    0xb859ee5a, 0xd838, 0x4b5b, {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};

static Overlay* g_overlayForWnd = nullptr;

namespace {

using PFN_GetWindowBand = BOOL(WINAPI*)(HWND, DWORD*);

PFN_GetWindowBand GetWindowBandProc() {
    static PFN_GetWindowBand fn = []() -> PFN_GetWindowBand {
        HMODULE u = GetModuleHandleW(L"user32.dll");
        return u ? reinterpret_cast<PFN_GetWindowBand>(reinterpret_cast<void*>(GetProcAddress(u, "GetWindowBand")))
                 : nullptr;
    }();
    return fn;
}

// Start, Search, Task View, Alt+Tab, notification center, the emoji panel and full-screen UWP
// CoreWindows live in higher window bands that normal topmost windows can never cover (and a
// normal process cannot create/join those bands). Detect them via the window under the pointer:
// when one is present the overlay temporarily hands the pointer back to the native cursor.
bool HigherBandSurfaceAt(POINT pt, HWND overlay) {
    HWND under = WindowFromPoint(pt);
    if (!under) return false;
    HWND root = GetAncestor(under, GA_ROOT);
    if (!root || root == overlay) return false;
    RECT rc{};
    if (!GetWindowRect(root, &rc)) return false;
    if (rc.right - rc.left <= 4 || rc.bottom - rc.top <= 4) return false;  // 1x1 DWM helper windows
    if (PFN_GetWindowBand fn = GetWindowBandProc()) {
        DWORD band = 0;
        if (fn(root, &band)) return band > 1;
    }
    wchar_t cls[64] = {};
    if (GetClassNameW(root, cls, 64)) {
        return wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0 ||
               wcscmp(cls, L"XamlExplorerHostIslandWindow") == 0 ||
               wcscmp(cls, L"Shell_LightDismissOverlay") == 0 || wcscmp(cls, L"MultitaskingViewFrame") == 0;
    }
    return false;
}

// Registers only to get our message queue woken on foreground changes (Start/Search via keyboard).
void CALLBACK ForegroundEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {}

}  // namespace

bool Overlay::Start(HINSTANCE hInst, MouseHook* hook, bool forceWarp) {
    hInst_ = hInst;
    hook_ = hook;
    forceWarp_ = forceWarp;
    inited_.store(false);
    stop_.store(false);
    usingWarp_.store(false);
    gfxOk_.store(false);
    thread_ = std::thread([this] { Run(); });
    for (int i = 0; i < 500 && !inited_.load(); ++i) Sleep(10);
    return gfxOk_.load();
}

void Overlay::Stop() {
    stop_.store(true);
    if (threadId_) PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
    if (thread_.joinable()) thread_.join();
    threadId_ = 0;
}

LRESULT CALLBACK Overlay::WndProcStatic(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_DPICHANGED:
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
            if (g_overlayForWnd) g_overlayForWnd->displayDirty_.store(true);
            return 0;
        default:
            return DefWindowProcW(h, m, w, l);
    }
}

bool Overlay::InitGfx(bool warp) {
    renderer_.AttachTarget(nullptr);
    if (dc_) dc_->SetTarget(nullptr);
    for (auto& layer : layers_) {
        layer.target.Reset();
        layer.swap.Reset();
        layer.visual.Reset();
        layer.w = layer.h = 0;
    }
    activeLayer_ = 0;
    dcompTarget_.Reset();
    dcomp_.Reset();
    dc_.Reset();
    d2dev_.Reset();
    dxgiFac_.Reset();
    dxgiDev_.Reset();
    d3dctx_.Reset();
    d3d_.Reset();
    curSwapW_ = curSwapH_ = 0;
    curSwapScale_ = 0;

    D3D_FEATURE_LEVEL fl{};
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT hr = E_FAIL;
    if (!warp) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                               d3d_.Put(), &fl, d3dctx_.Put());
    }
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                               d3d_.Put(), &fl, d3dctx_.Put());
        usingWarp_.store(true);
    }
    if (FAILED(hr) || !d3d_) return false;
    if (FAILED(d3d_->QueryInterface(IID_IDXGIDevice, (void**)dxgiDev_.Put()))) return false;

    if (!d2f_) {
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_ID2D1Factory1, nullptr, (void**)d2f_.Put());
        if (FAILED(hr)) return false;
    }
    if (!dwrite_) {
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, kIID_IDWriteFactory, (IUnknown**)dwrite_.Put());
        if (FAILED(hr)) return false;
    }
    if (FAILED(d2f_->CreateDevice(dxgiDev_.Get(), d2dev_.Put()))) return false;
    if (FAILED(d2dev_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc_.Put()))) return false;
    dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(dxgiDev_->GetAdapter(adapter.Put()))) return false;
    if (FAILED(adapter->GetParent(IID_IDXGIFactory2, (void**)dxgiFac_.Put()))) return false;

    if (!rendererInited_) {
        if (!renderer_.Init(d2f_.Get(), dwrite_.Get())) return false;
        rendererInited_ = true;
    }

    if (FAILED(DCompositionCreateDevice(dxgiDev_.Get(), kIID_IDCompositionDevice, (void**)dcomp_.Put()))) return false;
    if (FAILED(dcomp_->CreateTargetForHwnd(hwnd_, TRUE, dcompTarget_.Put()))) return false;
    for (auto& layer : layers_) {
        if (FAILED(dcomp_->CreateVisual(layer.visual.Put()))) return false;
    }
    if (FAILED(dcompTarget_->SetRoot(layers_[activeLayer_].visual.Get()))) return false;
    return true;
}

void Overlay::ShutdownGfx() {
    renderer_.AttachTarget(nullptr);
    if (dc_) dc_->SetTarget(nullptr);
    for (auto& layer : layers_) {
        layer.target.Reset();
        layer.swap.Reset();
        layer.visual.Reset();
        layer.w = layer.h = 0;
    }
    activeLayer_ = 0;
    dcompTarget_.Reset();
    dcomp_.Reset();
    dc_.Reset();
    d2dev_.Reset();
    dxgiFac_.Reset();
    dxgiDev_.Reset();
    d3dctx_.Reset();
    d3d_.Reset();
    curSwapW_ = curSwapH_ = 0;
    curSwapScale_ = 0;
}

bool Overlay::CreateSwapSurfaces(int w, int h, float scale) {
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    if (dc_) dc_->SetTarget(nullptr);
    renderer_.AttachTarget(nullptr);
    for (auto& layer : layers_) layer.target.Reset();
    for (auto& layer : layers_) {
        if (!layer.swap) {
            DXGI_SWAP_CHAIN_DESC1 scd{};
            scd.Width = (UINT)w;
            scd.Height = (UINT)h;
            scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            scd.SampleDesc.Count = 1;
            scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            scd.BufferCount = 2;
            scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            scd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
            if (FAILED(dxgiFac_->CreateSwapChainForComposition(d3d_.Get(), &scd, nullptr, layer.swap.Put()))) return false;
            if (FAILED(layer.visual->SetContent(layer.swap.Get()))) return false;
            layer.w = w;
            layer.h = h;
        } else if (layer.w != w || layer.h != h) {
            if (FAILED(layer.swap->ResizeBuffers(2, (UINT)w, (UINT)h, DXGI_FORMAT_B8G8R8A8_UNORM, 0))) return false;
            layer.w = w;
            layer.h = h;
        }
        ComPtr<IDXGISurface> surf;
        if (FAILED(layer.swap->GetBuffer(0, IID_IDXGISurface, (void**)surf.Put()))) return false;
        D2D1_BITMAP_PROPERTIES1 bp{};
        bp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        bp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
        bp.dpiX = 96.0f * scale;
        bp.dpiY = 96.0f * scale;
        bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
        if (FAILED(dc_->CreateBitmapFromDxgiSurface(surf.Get(), &bp, layer.target.Put()))) return false;
    }
    if (FAILED(dcompTarget_->SetRoot(layers_[activeLayer_].visual.Get()))) return false;
    if (FAILED(dcomp_->Commit())) return false;
    dc_->SetTarget(layers_[activeLayer_].target.Get());
    if (!renderer_.AttachTarget(dc_.Get())) return false;
    curSwapW_ = w;
    curSwapH_ = h;
    curSwapScale_ = scale;
    return true;
}

void Overlay::Run() {
    threadId_ = GetCurrentThreadId();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hInst_;
    wc.lpszClassName = kWndClassOverlay;
    RegisterClassW(&wc);

    int vxOrigin = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vyOrigin = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vwOrigin = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vhOrigin = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    // WS_EX_LAYERED + WS_EX_TRANSPARENT makes the window transparent to hit-testing across
    // processes (plain WS_EX_TRANSPARENT / WM_NCHITTEST only works within one thread).
    hwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        kWndClassOverlay, L"", WS_POPUP, vxOrigin, vyOrigin, vwOrigin, vhOrigin, nullptr, nullptr, hInst_, nullptr);
    if (!hwnd_) {
        gfxOk_.store(false);
        inited_.store(true);
        CoUninitialize();
        return;
    }
    SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
    g_overlayForWnd = this;

    bool ok = InitGfx(forceWarp_);
    if (!ok) ok = InitGfx(true);
    if (ok) {
        POINT pt{};
        GetCursorPos(&pt);
        MonitorCtx mc;
        float s = 1.0f;
        if (GetMonitorCtxAtPoint(pt, mc)) s = mc.scale;
        int w = (int)lroundf(kBaseW * s);
        int h = (int)lroundf(kBaseH * s);
        if (!CreateSwapSurfaces(w, h, s)) ok = false;
    }
    gfxOk_.store(ok);
    inited_.store(true);
    if (!ok) {
        if (hwnd_) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        CoUninitialize();
        return;
    }

    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    bool useTimer = timer != nullptr;
    if (!useTimer) timeBeginPeriod(1);
    HWINEVENTHOOK fgHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, ForegroundEventProc, 0, 0,
                                           WINEVENT_OUTOFCONTEXT);

    double lastScheduledSec = 0.0;
    auto schedule = [&](double sec) {
        lastScheduledSec = sec;
        if (!useTimer) return;
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)(sec * 10000000.0);
        SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
    };

    CursorEngine engine;
    POINT ptCur{};
    GetCursorPos(&ptCur);
    engine.Reset((float)ptCur.x, (float)ptCur.y);
    const bool uiAccessMode = uiaccess::IsCurrentProcessUIAccess();
    int64_t lastBandLiftUs = 0;
    CursorKind prevKindDetected = CursorKind::None;
    bool havePrevKind = false;
    int64_t kindChangeUs = 0;
    float drawnAppear = 1.0f;

    Config cfg = GetConfig();
    uint64_t lastCfgVer = GetConfigVersion();

    bool visible = false;
    bool lastEnabled = false;
    float surfOriginX = 0, surfOriginY = 0, surfOriginScale = 0;
    bool surfCentered = false;
    bool drewOnce = false;
    int boundLayer = -1;
    CursorKind drawnKind = CursorKind::None;
    int drawnTheme = -1;
    uint64_t drawnCfgVer = 0;
    float drawnPx = 1e9f, drawnPy = 1e9f;
    bool drawnNativeMode = false;
    uint32_t nativeEpoch = 0;
    int64_t lastTickUs = QpcNowUs();
    int64_t lastGfxRetryUs = 0;
    int64_t lastZCheckUs = 0;
    bool zCheckDirty = true;
    schedule(0.01);

    // Kind identification: handles from GetCursorInfo are cached; the bitmap tag lets us
    // recognise per-app copies of our blank cursors (e.g. WinForms' Cursor objects) too.
    struct KindCacheEntry {
        HCURSOR h = nullptr;
        int8_t slot = -1;
    };
    KindCacheEntry kindCache[64];
    int kindCacheNext = 0;
    uint32_t kindEpochSeen = 0;
    auto detectKind = [&](HCURSOR h) -> CursorKind {
        if (!h) return CursorKind::None;
        uint32_t ep = cursor::Epoch();
        if (ep != kindEpochSeen) {
            kindEpochSeen = ep;
            for (auto& e : kindCache) e = {};
            kindCacheNext = 0;
        }
        for (const auto& e : kindCache) {
            if (e.h == h) return e.slot >= 0 ? kCursorSlots[e.slot].kind : CursorKind::None;
        }
        int slot = cursor::IdentifyCursor(h);
        if (slot < 0 || slot >= kCursorSlotCount) slot = -1;
        kindCache[kindCacheNext] = {h, (int8_t)slot};
        kindCacheNext = (kindCacheNext + 1) % 64;
        return slot >= 0 ? kCursorSlots[slot].kind : CursorKind::None;
    };

    // Keeps our transparent overlay above other topmost windows that cover the pointer area
    // (tray flyout, system menus, topmost apps): they would otherwise hide the self-drawn
    // pointer while the system cursor is blank. Windows elsewhere on screen (e.g. 1x1 DWM
    // helper windows) are ignored so we do not re-order every frame.
    auto ensureTopmostAt = [&](POINT pt) {
        if (!hwnd_) return;
        HWND w = GetWindow(hwnd_, GW_HWNDPREV);
        for (int i = 0; w && i < 48; w = GetWindow(w, GW_HWNDPREV), ++i) {
            if (!IsWindowVisible(w)) continue;
            if (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TRANSPARENT) continue;
            RECT rc{};
            if (!GetWindowRect(w, &rc)) continue;
            if (rc.right <= rc.left || rc.bottom <= rc.top) continue;
            const int pad = 64;
            if (pt.x < rc.left - pad || pt.x > rc.right + pad || pt.y < rc.top - pad || pt.y > rc.bottom + pad) continue;
            SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
            return;
        }
    };

    bool running = true;
    HANDLE waitHandles[2];
    DWORD waitCount = 0;
    DWORD hookHandleIdx = 0xFFFFFFFFu;
    if (useTimer) waitHandles[waitCount++] = timer;
    if (hook_ && hook_->WakeEvent()) {
        hookHandleIdx = waitCount;
        waitHandles[waitCount++] = hook_->WakeEvent();
    }

    HMONITOR lastHm = nullptr;
    MonitorCtx lastMc{};
    HMONITOR fxHm = nullptr;
    float fxScale = 0.0f;
    bool effectsSuppressedPrev = false;

    while (running && !stop_.load()) {
        DWORD w;
        if (waitCount > 0)
            w = MsgWaitForMultipleObjects(waitCount, waitHandles, FALSE, useTimer ? INFINITE : 4, QS_ALLINPUT);
        else
            w = MsgWaitForMultipleObjects(0, nullptr, FALSE, 4, QS_ALLINPUT);
        if (w == WAIT_FAILED) break;
        bool wokeByHook = (hookHandleIdx != 0xFFFFFFFFu) && (w == WAIT_OBJECT_0 + hookHandleIdx);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running || stop_.load()) break;
        if (wokeByHook) {
            if (hook_) {
                MouseEvent ev;
                while (hook_->Pop(ev)) {
                    engine.PushEvent(ev);
                    if (ev.type != MouseEventType::Move) zCheckDirty = true;
                }
            }
            if (lastScheduledSec >= 0.03) schedule(0.004);
            continue;
        }
        if (!gfxOk_.load()) {
            int64_t nowRetryUs = QpcNowUs();
            if (nowRetryUs - lastGfxRetryUs > 2000000) {
                lastGfxRetryUs = nowRetryUs;
                POINT q{};
                GetCursorPos(&q);
                MonitorCtx qmc;
                float qs = 1.0f;
                if (GetMonitorCtxAtPoint(q, qmc)) qs = qmc.scale;
                ShutdownGfx();
                bool rok = InitGfx(forceWarp_ || usingWarp_.load());
                if (rok) rok = CreateSwapSurfaces((int)lroundf(kSurfaceW * qs), (int)lroundf(kSurfaceH * qs), qs);
                gfxOk_.store(rok);
                surfCentered = false;
                drewOnce = false;
                boundLayer = -1;
            }
            schedule(0.25);
            continue;
        }

        uint64_t ver = GetConfigVersion();
        if (ver != lastCfgVer) {
            cfg = GetConfig();
            lastCfgVer = ver;
        }

        if (hook_) {
            MouseEvent ev;
            while (hook_->Pop(ev)) {
                engine.PushEvent(ev);
                if (ev.type != MouseEventType::Move) zCheckDirty = true;
            }
        }
        POINT pt{};
        GetCursorPos(&pt);
        engine.SetTarget((float)pt.x, (float)pt.y);

        int64_t nowUs = QpcNowUs();
        float dt = (float)((double)(nowUs - lastTickUs) / 1e6);
        lastTickUs = nowUs;
        if (dt < 0.0005f) dt = 0.0005f;

        bool enabled = enabled_.load() && !suspended_.load();
        if (!enabled) {
            if (visible) {
                ShowWindow(hwnd_, SW_HIDE);
                visible = false;
            }
            lastEnabled = false;
            engine.Reset((float)pt.x, (float)pt.y);
            schedule(0.1);
            continue;
        }
        if (!lastEnabled) {
            engine.Reset((float)pt.x, (float)pt.y);
            surfCentered = false;
            drewOnce = false;
        }
        lastEnabled = true;

        if (displayDirty_.exchange(false)) {
            lastHm = nullptr;
            vxOrigin = GetSystemMetrics(SM_XVIRTUALSCREEN);
            vyOrigin = GetSystemMetrics(SM_YVIRTUALSCREEN);
            vwOrigin = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            vhOrigin = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            SetWindowPos(hwnd_, HWND_TOPMOST, vxOrigin, vyOrigin, vwOrigin, vhOrigin, SWP_NOACTIVATE);
            surfCentered = false;
            drewOnce = false;
        }
        HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        if (hm != lastHm) {
            if (!GetMonitorCtxAtPoint(pt, lastMc)) {
                lastMc.monitor = {0, 0, 1920, 1080};
                lastMc.work = {0, 0, 1920, 1080};
                lastMc.scale = 1.0f;
                lastMc.dpi = 96;
                lastMc.refreshHz = 60;
            }
            lastHm = hm;
        }
        const MonitorCtx& mc = lastMc;
        const float scale = mc.scale;

        // Higher-band shell surfaces (Start/Search/Task View/Alt+Tab/...) sit above every normal
        // topmost window: temporarily restore the native cursor there so the pointer stays visible.
        const bool highBand = HigherBandSurfaceAt(pt, hwnd_);
        if (uiAccessMode) {
            // A signed UIAccess overlay may sit above the higher-band shell surfaces; keep the
            // custom pointer active and periodically re-assert topmost while over them.
            if (nativeCursor_.load()) {
                nativeCursor_.store(false);
                cursor::HideSystemCursors();
            }
            if (highBand && nowUs - lastBandLiftUs > 60000) {
                lastBandLiftUs = nowUs;
                if (hwnd_)
                    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
            }
        } else {
            const bool nativeNow = nativeCursor_.load();
            if (highBand) {
                if (!nativeNow) {
                    nativeCursor_.store(true);
                    cursor::RestoreSystemCursors(false);
                    nativeEpoch = cursor::Epoch();
                } else if (cursor::Epoch() != nativeEpoch) {
                    // Something else touched the cursor scheme while we are in native fallback
                    // (e.g. a racing re-assert): restore the native cursors again.
                    cursor::RestoreSystemCursors(false);
                    nativeEpoch = cursor::Epoch();
                }
            } else if (nativeNow) {
                nativeCursor_.store(false);
                cursor::HideSystemCursors();
            }
        }

        CURSORINFO ci{};
        ci.cbSize = sizeof(ci);
        bool showing = SUCCEEDED(GetCursorInfo(&ci)) && (ci.flags & CURSOR_SHOWING) != 0;
        CursorKind kind = showing ? detectKind(ci.hCursor) : CursorKind::None;
        // App-drawn custom cursors (browser middle-click autoscroll, pen/pan, ...) are not part of
        // the 16 system slots: leave the native cursor untouched and pause our effects instead of
        // stacking a glow/ripple on top of an icon we cannot replace.
        const bool externalCursor = showing && kind == CursorKind::None;

        if (!havePrevKind || kind != prevKindDetected) {
            if (havePrevKind && kind != CursorKind::None && prevKindDetected != CursorKind::None)
                kindChangeUs = nowUs;
            else
                kindChangeUs = 0;
            prevKindDetected = kind;
            havePrevKind = true;
        }
        const float appearT =
            kindChangeUs ? Clampf((float)(nowUs - kindChangeUs) / 1000000.0f / 0.11f, 0.0f, 1.0f) : 1.0f;

        if (hm != fxHm || fabsf(scale - fxScale) > 0.001f) {
            if (fxHm) engine.ClearTransient(true);
            fxHm = hm;
            fxScale = scale;
        }

        EngineInput in;
        in.arc = cfg.arc;
        in.pointerTilt = cfg.pointerTilt;
        in.clickBounce = cfg.clickBounce;
        in.dragInertia = cfg.dragInertia;
        in.trail = cfg.trail;
        in.glow = cfg.glow;
        in.scroll = cfg.scroll;
        in.focus = cfg.focus;
        in.dimOnText = cfg.dimOnText;
        in.dimOnHand = cfg.dimOnHand;
        in.theme = cfg.theme;
        in.trailStyle = static_cast<TrailStyle>(cfg.trailStyle);
        in.glowStyle = static_cast<GlowStyle>(cfg.glowStyle);
        in.clickStyle = static_cast<ClickStyle>(cfg.clickStyle);
        in.focusStyle = static_cast<FocusStyle>(cfg.focusStyle);
        in.dragStyle = static_cast<DragStyle>(cfg.dragStyle);
        in.scrollStyle = static_cast<ScrollStyle>(cfg.scrollStyle);
        in.focusSensitivity = static_cast<FocusSensitivity>(cfg.focusSensitivity);
        in.intensity = static_cast<EffectIntensity>(cfg.effectIntensity);
        in.kind = kind;
        in.customPalette = cfg.customPalette;
        in.effectPrimary = cfg.effectPrimary;
        in.effectSecondary = cfg.effectSecondary;
        const bool effectsSuppressed = externalCursor || nativeCursor_.load();
        if (effectsSuppressed) {
            if (!effectsSuppressedPrev) engine.ClearTransient(false);
            in.arc = in.pointerTilt = in.clickBounce = in.dragInertia = in.trail = in.glow = in.scroll = false;
            in.focus = false;
            in.dimOnText = in.dimOnHand = false;
        }
        effectsSuppressedPrev = effectsSuppressed;

        ScreenCtx sc;
        sc.monL = (float)mc.monitor.left;
        sc.monT = (float)mc.monitor.top;
        sc.monR = (float)mc.monitor.right;
        sc.monB = (float)mc.monitor.bottom;
        sc.workL = (float)mc.work.left;
        sc.workT = (float)mc.work.top;
        sc.workR = (float)mc.work.right;
        sc.workB = (float)mc.work.bottom;
        sc.scale = scale;

        engine.Update(dt, sc, in);

        int winW = (int)lroundf(kSurfaceW * scale);
        int winH = (int)lroundf(kSurfaceH * scale);

        auto recreate = [&]() {
            ShutdownGfx();
            bool rok = InitGfx(forceWarp_ || usingWarp_.load());
            if (rok) rok = CreateSwapSurfaces(winW, winH, scale);
            gfxOk_.store(rok);
            surfCentered = false;
            drewOnce = false;
        };

        if (winW != curSwapW_ || winH != curSwapH_ || fabsf(scale - curSwapScale_) > 0.001f) {
            if (!CreateSwapSurfaces(winW, winH, scale)) {
                recreate();
                if (!gfxOk_.load()) {
                    schedule(0.2);
                    continue;
                }
            }
            surfCentered = false;
            drewOnce = false;
            boundLayer = -1;
        }

        bool busy = engine.Busy();
        bool continuous = engine.ContinuousAnimation();
        bool spinning = (kind == CursorKind::Wait || kind == CursorKind::AppStarting);
        const bool nativeMode = nativeCursor_.load() || externalCursor;
        // When everything is static (no finite animation, no continuous style, same kind/theme/position),
        // skip the D2D pass + Present; in native-cursor mode only redraw on state transitions (one clear).
        const bool appearAnim = appearT < 0.999f || fabsf(drawnAppear - appearT) > 0.001f;
        const bool needDraw = !drewOnce || !visible || kind != drawnKind || cfg.theme != drawnTheme ||
                              lastCfgVer != drawnCfgVer || nativeMode != drawnNativeMode || appearAnim ||
                              (!nativeMode && (busy || continuous || spinning || fabsf((float)pt.x - drawnPx) > 0.01f ||
                                               fabsf((float)pt.y - drawnPy) > 0.01f));
        if (needDraw) {
            const float rpx = engine.RenderPos().x;
            const float rpy = engine.RenderPos().y;
            bool recenter = !surfCentered || fabsf(scale - surfOriginScale) > 0.001f;
            if (!recenter) {
                float l = surfOriginX + kMarginL * scale;
                float r = surfOriginX + winW - kMarginR * scale;
                float t = surfOriginY + kMarginT * scale;
                float b = surfOriginY + winH - kMarginB * scale;
                if (rpx < l || rpx > r || rpy < t || rpy > b) recenter = true;
            }
            if (recenter) {
                surfOriginX = (float)lroundf(rpx - winW * 0.5f);
                surfOriginY = (float)lroundf(rpy - winH * 0.5f);
                surfOriginScale = scale;
                surfCentered = true;
            }

            // The overlay HWND stays fixed over the whole virtual screen; DComposition moves the
            // visual. Empirically (PMv2-aware full-screen window): DComp offsets and swapchain
            // content map 1:1 to physical pixels, so no DPI conversion is needed here.
            const int drawLayerIdx = recenter ? (1 - activeLayer_) : activeLayer_;
            RenderLayer& layer = layers_[drawLayerIdx];
            if (recenter) {
                // Stage the offset on the inactive layer; it is not root yet, so the old
                // visible layer stays untouched until the new frame is ready to be shown.
                layer.visual->SetOffsetX(surfOriginX - (float)vxOrigin);
                layer.visual->SetOffsetY(surfOriginY - (float)vyOrigin);
            }
            if (boundLayer != drawLayerIdx) {
                dc_->SetTarget(layer.target.Get());
                if (!renderer_.AttachTarget(dc_.Get())) {
                    recreate();
                    schedule(0.05);
                    continue;
                }
                boundLayer = drawLayerIdx;
            }
            dc_->SetDpi(96.0f * scale, 96.0f * scale);
            dc_->BeginDraw();
            dc_->Clear(D2D1_COLOR_F{0, 0, 0, 0});
            DrawCtx dctx;
            dctx.winX = surfOriginX;
            dctx.winY = surfOriginY;
            dctx.originX = 0;
            dctx.originY = 0;
            dctx.scale = scale;
            dctx.kind = kind;
            dctx.timeSec = (float)((double)nowUs / 1e6);
            dctx.nativeMode = nativeMode;
            dctx.monL = sc.monL;
            dctx.monT = sc.monT;
            dctx.monR = sc.monR;
            dctx.monB = sc.monB;
            dctx.kindAppear = appearT;
            renderer_.DrawScene(engine, in, dctx);
            HRESULT hr = dc_->EndDraw();
            if (hr == D2DERR_RECREATE_TARGET) {
                recreate();
                schedule(0.05);
                continue;
            }
            hr = layer.swap->Present(0, 0);
            if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
                recreate();
                schedule(0.1);
                continue;
            }
            if (recenter) {
                // Atomically swap the prepared layer in: offset, content and root change in one
                // DirectComposition commit, so no stale frame can ever be shown at the new offset.
                dcompTarget_->SetRoot(layer.visual.Get());
                dcomp_->Commit();
                activeLayer_ = drawLayerIdx;
            }
            if (!visible) {
                ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
                visible = true;
                zCheckDirty = true;
            }
            drewOnce = true;
            drawnKind = kind;
            drawnTheme = cfg.theme;
            drawnCfgVer = lastCfgVer;
            drawnPx = (float)pt.x;
            drawnPy = (float)pt.y;
            drawnNativeMode = nativeMode;
            drawnAppear = appearT;
        }
        if (visible) {
            int64_t zNow = QpcNowUs();
            if (zCheckDirty || zNow - lastZCheckUs > 60000) {
                lastZCheckUs = zNow;
                zCheckDirty = false;
                ensureTopmostAt(pt);
            }
        }

        int activeFps = cfg.fps > 0 ? cfg.fps : mc.refreshHz;
        if (activeFps < 30) activeFps = 30;
        if (activeFps > 240) activeFps = 240;
        double interval = nativeMode                          ? 0.10
                         : (busy || appearT < 0.999f) ? (1.0 / (double)activeFps)
                         : spinning                    ? (1.0 / 30.0)
                         : continuous                  ? (1.0 / 30.0)
                                                       : 0.25;
        schedule(interval);
    }

    if (fgHook) UnhookWinEvent(fgHook);
    if (timer) CloseHandle(timer);
    if (!useTimer) timeEndPeriod(1);
    ShutdownGfx();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    g_overlayForWnd = nullptr;
    d2f_.Reset();
    dwrite_.Reset();
    CoUninitialize();
}
