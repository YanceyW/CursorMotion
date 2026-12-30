#pragma once
#include "common.h"
#include "hook.h"
#include "render.h"
#include "util.h"
#include <d3d11.h>
#include <d2d1_1.h>
#include <dcomp.h>
#include <dwrite.h>
#include <dxgi1_2.h>
#include <atomic>
#include <thread>

class Overlay {
public:
    bool Start(HINSTANCE hInst, MouseHook* hook, bool forceWarp);
    void Stop();
    void SetEnabled(bool en) { enabled_.store(en); }
    void SetSuspended(bool s) { suspended_.store(s); }
    bool GfxOk() const { return gfxOk_.load(); }
    bool UsingWarp() const { return usingWarp_.load(); }
    // True while the system cursor is temporarily restored because a higher-band shell surface
    // (Start, Search, Task View, Alt+Tab...) sits above the overlay at the pointer.
    bool NativeCursorMode() const { return nativeCursor_.load(); }

private:
    void Run();
    bool InitGfx(bool warp);
    void ShutdownGfx();
    bool CreateSwapSurfaces(int w, int h, float scale);
    static LRESULT CALLBACK WndProcStatic(HWND h, UINT m, WPARAM w, LPARAM l);

    HINSTANCE hInst_ = nullptr;
    MouseHook* hook_ = nullptr;
    bool forceWarp_ = false;
    bool rendererInited_ = false;
    HWND hwnd_ = nullptr;
    DWORD threadId_ = 0;

    ComPtr<ID3D11Device> d3d_;
    ComPtr<ID3D11DeviceContext> d3dctx_;
    ComPtr<IDXGIDevice> dxgiDev_;
    ComPtr<IDXGIFactory2> dxgiFac_;
    ComPtr<ID2D1Factory1> d2f_;
    ComPtr<ID2D1Device> d2dev_;
    ComPtr<ID2D1DeviceContext> dc_;
    ComPtr<IDXGISwapChain1> swap_;
    ComPtr<ID2D1Bitmap1> target_;
    ComPtr<IDCompositionDevice> dcomp_;
    ComPtr<IDCompositionTarget> dcompTarget_;
    ComPtr<IDCompositionVisual> dcompVisual_;
    ComPtr<IDWriteFactory> dwrite_;
    Renderer renderer_;
    int curSwapW_ = 0;
    int curSwapH_ = 0;
    float curSwapScale_ = 0;

    std::atomic<bool> enabled_{false};
    std::atomic<bool> suspended_{false};
    std::atomic<bool> gfxOk_{false};
    std::atomic<bool> usingWarp_{false};
    std::atomic<bool> inited_{false};
    std::atomic<bool> stop_{false};
    std::atomic<bool> displayDirty_{false};
    std::atomic<bool> nativeCursor_{false};
    std::thread thread_;
};
