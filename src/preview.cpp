#include "preview.h"
#include "cursor.h"
#include "engine.h"
#include "render.h"
#include "util.h"
#include <d2d1_1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static const GUID kIID_IDWriteFactory = {
    0xb859ee5a, 0xd838, 0x4b5b, {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};

namespace {

struct CoScope {
    bool ok = false;
    CoScope() { ok = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); }
    ~CoScope() {
        if (ok) CoUninitialize();
    }
};

struct WicCanvas {
    ComPtr<IWICBitmap> bmp;
    ComPtr<ID2D1RenderTarget> rt;
};

bool MakeWicCanvas(IWICImagingFactory* wic, ID2D1Factory1* d2f, int w, int h, float dpi, WicCanvas& out) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (FAILED(wic->CreateBitmap((UINT)w, (UINT)h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, out.bmp.Put())))
        return false;
    D2D1_RENDER_TARGET_PROPERTIES rtp{};
    rtp.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    rtp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    rtp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    rtp.dpiX = dpi;
    rtp.dpiY = dpi;
    rtp.usage = D2D1_RENDER_TARGET_USAGE_NONE;
    rtp.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;
    return SUCCEEDED(d2f->CreateWicBitmapRenderTarget(out.bmp.Get(), &rtp, out.rt.Put()));
}

bool SaveWicPng(IWICImagingFactory* wic, IWICBitmap* bmp, const std::wstring& path) {
    ComPtr<IWICStream> st;
    if (FAILED(wic->CreateStream(st.Put()))) return false;
    if (FAILED(st->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    ComPtr<IWICBitmapEncoder> enc;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, enc.Put()))) return false;
    if (FAILED(enc->Initialize(st.Get(), WICBitmapEncoderNoCache))) return false;
    ComPtr<IWICBitmapFrameEncode> fr;
    if (FAILED(enc->CreateNewFrame(fr.Put(), nullptr))) return false;
    fr->Initialize(nullptr);
    UINT w = 0, h = 0;
    bmp->GetSize(&w, &h);
    fr->SetSize(w, h);
    fr->WriteSource(bmp, nullptr);
    fr->Commit();
    enc->Commit();
    return true;
}

bool SaveBgraPng(IWICImagingFactory* wic, const void* bgra, int w, int h, const std::wstring& path) {
    ComPtr<IWICBitmap> wb;
    if (FAILED(wic->CreateBitmapFromMemory((UINT)w, (UINT)h, GUID_WICPixelFormat32bppBGR, (UINT)(w * 4),
                                           (UINT)((size_t)w * (size_t)h * 4), (BYTE*)bgra, wb.Put())))
        return false;
    return SaveWicPng(wic, wb.Get(), path);
}

bool ComposeInto(IWICBitmap* dst, IWICBitmap* src, int dstX, int dstY) {
    UINT sw = 0, sh = 0;
    src->GetSize(&sw, &sh);
    WICRect sr{0, 0, (INT)sw, (INT)sh};
    WICRect dr{dstX, dstY, (INT)sw, (INT)sh};
    ComPtr<IWICBitmapLock> sl, dl;
    if (FAILED(src->Lock(&sr, WICBitmapLockRead, sl.Put()))) return false;
    if (FAILED(dst->Lock(&dr, WICBitmapLockWrite, dl.Put()))) return false;
    UINT ss = 0, ds = 0, sb = 0, db = 0;
    BYTE* sp = nullptr;
    BYTE* dp = nullptr;
    if (FAILED(sl->GetStride(&ss)) || FAILED(dl->GetStride(&ds))) return false;
    if (FAILED(sl->GetDataPointer(&sb, &sp)) || FAILED(dl->GetDataPointer(&db, &dp))) return false;
    for (UINT y = 0; y < sh; ++y) memcpy(dp + (size_t)y * ds, sp + (size_t)y * ss, (size_t)sw * 4);
    return true;
}

void BuildScenario(CursorEngine& e, EngineInput& in, int scenario, float scale, int theme) {
    in = EngineInput{};
    in.theme = theme;
    float W = kBaseW * scale;
    float H = kBaseH * scale;
    ScreenCtx sc;
    sc.monL = 0;
    sc.monT = 0;
    sc.monR = W;
    sc.monB = H;
    sc.workL = 0;
    sc.workT = 0;
    sc.workR = W;
    sc.workB = H;
    sc.scale = scale;
    const float dt = 1.0f / 60.0f;
    auto Ev = [](MouseEventType t, float x, float y, int data = 0) {
        MouseEvent m;
        m.type = t;
        m.x = x;
        m.y = y;
        m.data = data;
        return m;
    };
    auto Step = [&](int n) {
        for (int i = 0; i < n; ++i) e.Update(dt, sc, in);
    };

    if (scenario == 0) {  // move: micro-arc + trail
        float sx = W * 0.22f, sy = H * 0.72f;
        float ex = W * 0.62f, ey = H * 0.42f;
        e.Reset(sx, sy);
        const int N = 16;
        for (int i = 1; i <= N; ++i) {
            float t = (float)i / (float)N;
            float px = Lerpf(sx, ex, t);
            float py = Lerpf(sy, ey, t) - sinf(t * 3.14159f) * H * 0.10f;
            e.PushEvent(Ev(MouseEventType::Move, px, py));
            e.Update(dt, sc, in);
        }
    } else if (scenario == 1) {  // drag inertia
        float sx = W * 0.28f, sy = H * 0.55f;
        e.Reset(sx, sy);
        Step(10);
        e.PushEvent(Ev(MouseEventType::LDown, sx, sy));
        e.Update(dt, sc, in);
        for (int i = 1; i <= 18; ++i) {
            e.PushEvent(Ev(MouseEventType::Move, sx + W * 0.34f * (float)i / 18.0f, sy - H * 0.06f * (float)i / 18.0f));
            e.Update(dt, sc, in);
        }
    } else if (scenario == 2) {  // click bounce + ripple + sparks
        float sx = W * 0.48f, sy = H * 0.52f;
        e.Reset(sx, sy);
        Step(30);
        e.PushEvent(Ev(MouseEventType::LDown, sx, sy));
        Step(3);
        e.PushEvent(Ev(MouseEventType::LUp, sx, sy));
        Step(5);
    } else if (scenario == 3) {  // scroll down x3 then up x1 (direction flip -> one up chevron)
        float sx = W * 0.46f, sy = H * 0.55f;
        e.Reset(sx, sy);
        Step(20);
        e.PushEvent(Ev(MouseEventType::Wheel, sx, sy, -120));
        e.PushEvent(Ev(MouseEventType::Wheel, sx, sy, -120));
        e.PushEvent(Ev(MouseEventType::Wheel, sx, sy, -120));
        Step(4);
        e.PushEvent(Ev(MouseEventType::Wheel, sx, sy, 120));
        Step(8);
    } else if (scenario == 4) {  // shake-to-locate focus ring
        float sx = W * 0.5f, sy = H * 0.56f;
        e.Reset(sx, sy);
        Step(20);
        for (int i = 0; i < 10; ++i) {
            e.SetTarget(sx + ((i % 2) ? -55.0f : 55.0f) * scale, sy);
            e.Update(dt, sc, in);
        }
        Step(14);
    } else if (scenario == 5) {  // scroll down x3
        float sx = W * 0.46f, sy = H * 0.55f;
        e.Reset(sx, sy);
        Step(20);
        for (int i = 0; i < 3; ++i) e.PushEvent(Ev(MouseEventType::Wheel, sx, sy, -120));
        Step(8);
    } else if (scenario == 6) {  // scroll up x1
        float sx = W * 0.46f, sy = H * 0.55f;
        e.Reset(sx, sy);
        Step(20);
        e.PushEvent(Ev(MouseEventType::Wheel, sx, sy, 120));
        Step(8);
    } else if (scenario == 7) {  // horizontal scroll right x3
        float sx = W * 0.46f, sy = H * 0.55f;
        e.Reset(sx, sy);
        Step(20);
        for (int i = 0; i < 3; ++i) e.PushEvent(Ev(MouseEventType::WheelH, sx, sy, 120));
        Step(8);
    } else {  // horizontal scroll left x2
        float sx = W * 0.46f, sy = H * 0.55f;
        e.Reset(sx, sy);
        Step(20);
        for (int i = 0; i < 2; ++i) e.PushEvent(Ev(MouseEventType::WheelH, sx, sy, -120));
        Step(8);
    }
}

bool RenderPreparedCell(IWICImagingFactory* wic, ID2D1Factory1* d2f, Renderer& r, int cwDip, int chDip, float scale,
                        CursorKind kind, const CursorEngine& eng, const EngineInput& in, float timeSec, WicCanvas& cell) {
    const int pxW = (int)lroundf(cwDip * scale);
    const int pxH = (int)lroundf(chDip * scale);
    if (!MakeWicCanvas(wic, d2f, pxW, pxH, 96.0f * scale, cell)) return false;
    if (!r.AttachTarget(cell.rt.Get())) return false;

    ComPtr<ID2D1SolidColorBrush> bg;
    if (FAILED(cell.rt->CreateSolidColorBrush(D2D1_COLOR_F{1, 1, 1, 1}, bg.Put()))) return false;

    cell.rt->BeginDraw();
    cell.rt->Clear(D2D1_COLOR_F{1, 1, 1, 1});
    bg->SetColor(D2D1_COLOR_F{0.933f, 0.945f, 0.965f, 1.0f});
    cell.rt->FillRectangle(D2D1_RECT_F{0, 0, cwDip * 0.5f, (float)chDip}, bg.Get());
    bg->SetColor(D2D1_COLOR_F{0.110f, 0.125f, 0.161f, 1.0f});
    cell.rt->FillRectangle(D2D1_RECT_F{cwDip * 0.5f, 0, (float)cwDip, (float)chDip}, bg.Get());

    DrawCtx dc;
    dc.winX = 0;
    dc.winY = 0;
    dc.originX = 0;
    dc.originY = 0;
    dc.scale = scale;
    dc.kind = kind;
    dc.timeSec = timeSec;
    dc.monL = 0;
    dc.monT = 0;
    dc.monR = (float)cwDip * scale;
    dc.monB = (float)chDip * scale;
    dc.kindAppear = 1.0f;
    r.DrawScene(eng, in, dc);

    HRESULT hr = cell.rt->EndDraw();
    r.AttachTarget(nullptr);
    return SUCCEEDED(hr);
}

bool RenderCell(IWICImagingFactory* wic, ID2D1Factory1* d2f, Renderer& r, int cwDip, int chDip, float scale, int theme,
                int scenario, CursorKind kind, WicCanvas& cell) {
    CursorEngine eng;
    EngineInput in;
    if (scenario < 0) {
        in = EngineInput{};
        in.theme = theme;
        eng.Reset(cwDip * 0.5f * scale, chDip * 0.5f * scale);
    } else {
        BuildScenario(eng, in, scenario, scale, theme);
    }
    return RenderPreparedCell(wic, d2f, r, cwDip, chDip, scale, kind, eng, in, 0.42f, cell);
}

void BuildStyleScenario(CursorEngine& e, EngineInput& in, int family, int style, float scale, int theme, int cwDip,
                        int chDip, bool arc = false) {
    in = EngineInput{};
    in.theme = theme;
    in.arc = arc;
    in.pointerTilt = false;
    in.clickBounce = false;
    in.dragInertia = false;
    in.trail = false;
    in.glow = false;
    in.scroll = false;
    in.focus = false;
    in.kind = CursorKind::Arrow;

    const float W = (float)cwDip * scale;
    const float H = (float)chDip * scale;
    ScreenCtx sc;
    sc.monL = 0;
    sc.monT = 0;
    sc.monR = W;
    sc.monB = H;
    sc.workL = 0;
    sc.workT = 0;
    sc.workR = W;
    sc.workB = H;
    sc.scale = scale;
    const float dt = 1.0f / 60.0f;
    auto Ev = [](MouseEventType t, float x, float y, int data = 0) {
        MouseEvent m;
        m.type = t;
        m.x = x;
        m.y = y;
        m.data = data;
        return m;
    };
    auto Step = [&](int n) {
        for (int i = 0; i < n; ++i) e.Update(dt, sc, in);
    };

    if (family == 0) {  // trail
        in.trail = true;
        in.trailStyle = (TrailStyle)style;
        const float sx = W * 0.16f, ex = W * 0.78f, sy = H * 0.58f;
        e.Reset(sx, sy);
        for (int i = 1; i <= 24; ++i) {
            const float t = (float)i / 24.0f;
            const float px = Lerpf(sx, ex, t);
            const float py = sy - sinf(t * 3.14159f) * H * 0.20f + sinf(t * 18.0f) * H * 0.025f;
            e.SetTarget(px, py);
            e.Update(dt, sc, in);
        }
        return;
    }
    if (family == 1) {  // glow
        in.glow = true;
        in.glowStyle = (GlowStyle)style;
        e.Reset(W * 0.5f, H * 0.5f);
        Step(132);
        return;
    }
    if (family == 2) {  // click
        in.clickBounce = true;
        in.clickStyle = (ClickStyle)style;
        e.Reset(W * 0.5f, H * 0.5f);
        Step(20);
        e.PushEvent(Ev(MouseEventType::LDown, W * 0.5f, H * 0.5f));
        Step(3);
        e.PushEvent(Ev(MouseEventType::LUp, W * 0.5f, H * 0.5f));
        Step(6);
        return;
    }
    if (family == 4) {  // drag
        in.dragInertia = true;
        in.dragStyle = (DragStyle)style;
        const float sx = W * 0.20f, ex = W * 0.78f;
        const float sy = H * 0.64f, ey = H * 0.44f;
        e.Reset(sx, sy);
        e.PushEvent(Ev(MouseEventType::Move, sx, sy));
        e.PushEvent(Ev(MouseEventType::LDown, sx, sy));
        e.Update(dt, sc, in);
        for (int i = 1; i <= 38; ++i) {
            const float t = (float)i / 38.0f;
            const float px = Lerpf(sx, ex, t);
            const float py = Lerpf(sy, ey, t) - sinf(t * 3.14159f) * H * 0.14f;
            e.PushEvent(Ev(MouseEventType::Move, px, py));
            e.Update(dt, sc, in);
        }
        Step(1);
        return;
    }
    if (family == 5) {  // scroll
        in.scroll = true;
        in.scrollStyle = (ScrollStyle)style;
        e.Reset(W * 0.5f, H * 0.5f);
        Step(8);
        e.PushEvent(Ev(MouseEventType::Wheel, W * 0.5f, H * 0.5f, 120));
        Step(2);
        e.PushEvent(Ev(MouseEventType::Wheel, W * 0.5f, H * 0.5f, 120));
        Step(2);
        e.PushEvent(Ev(MouseEventType::Wheel, W * 0.5f, H * 0.5f, 120));
        Step(4);
        return;
    }
    // focus
    in.focus = true;
    in.focusStyle = (FocusStyle)style;
    in.focusSensitivity = FocusSensitivity::Low;
    e.Reset(W * 0.5f, H * 0.5f);
    for (int i = 0; i < 14; ++i) {
        e.SetTarget(W * 0.5f + ((i % 2) ? -55.0f : 55.0f) * scale, H * 0.5f);
        e.Update(dt, sc, in);
        if (e.FocusOn()) {
            Step(14);
            break;
        }
    }
}

void BuildTiltScenario(CursorEngine& e, EngineInput& in, int mode, float scale, int theme, int cwDip, int chDip) {
    in = EngineInput{};
    in.theme = theme;
    in.arc = false;
    in.clickBounce = false;
    in.dragInertia = false;
    in.trail = false;
    in.glow = false;
    in.scroll = false;
    in.focus = false;
    in.pointerTilt = true;
    in.intensity = EffectIntensity::Bold;
    in.kind = CursorKind::Arrow;

    const float W = (float)cwDip * scale;
    const float H = (float)chDip * scale;
    ScreenCtx sc;
    sc.monL = 0;
    sc.monT = 0;
    sc.monR = W;
    sc.monB = H;
    sc.workL = 0;
    sc.workT = 0;
    sc.workR = W;
    sc.workB = H;
    sc.scale = scale;
    const float dt = 1.0f / 60.0f;
    const float cy = H * 0.52f;

    if (mode == 0) {
        e.Reset(W * 0.55f, cy);
        for (int i = 0; i < 40; ++i) e.Update(dt, sc, in);
        return;
    }
    const bool leftward = mode == 3;
    float x = leftward ? W * 0.84f : W * 0.16f;
    e.Reset(x, cy);
    for (int i = 0; i < 30; ++i) {
        x += (leftward ? -15.0f : 15.0f) * scale;
        e.SetTarget(x, cy);
        e.Update(dt, sc, in);
    }
    if (mode == 2) {
        for (int i = 0; i < 24; ++i) e.Update(dt, sc, in);
    }
}

void WriteReport(const std::wstring& path, const std::string& text) {
    WriteTextStdout(text.c_str());
    if (!path.empty()) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"wb") == 0) {
            fwrite(text.data(), 1, text.size(), f);
            fclose(f);
        }
    }
}

struct ShotStats {
    int accentAll = 0;
    int accentCenter = 0;
    int diffCenter = 0;
    int diffAll = 0;
    int bb[4] = {0, 0, 0, 0};  // changed-pixel bbox (or accent bbox when no baseline)
};

bool GrabRaw(int x, int y, int w, int h, std::vector<uint8_t>& out) {
    HDC sdc = GetDC(nullptr);
    HDC mdc = CreateCompatibleDC(sdc);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbmp = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (hbmp && bits) {
        HGDIOBJ old = SelectObject(mdc, hbmp);
        BOOL blt = BitBlt(mdc, 0, 0, w, h, sdc, x, y, SRCCOPY);
        SelectObject(mdc, old);
        if (blt) {
            out.assign((const uint8_t*)bits, (const uint8_t*)bits + (size_t)w * (size_t)h * 4);
            ok = true;
        }
    }
    if (hbmp) DeleteObject(hbmp);
    DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);
    return ok;
}

void AnalyzeShot(const std::vector<uint8_t>& px, int w, int h, const std::vector<uint8_t>* base, ShotStats& s) {
    const int ccx = w / 2, ccy = h / 2;
    int minx = w, miny = h, maxx = -1, maxy = -1;
    const bool hasBase = base && base->size() == px.size();
    for (int yy = 0; yy < h; ++yy) {
        for (int xx = 0; xx < w; ++xx) {
            const size_t i = ((size_t)yy * w + xx) * 4;
            int b = px[i + 0], g = px[i + 1], r = px[i + 2];
            bool inCenter = xx >= ccx - 160 && xx <= ccx + 160 && yy >= ccy - 160 && yy <= ccy + 160;
            if (b > 150 && g > 110 && b > r + 30) {
                ++s.accentAll;
                if (inCenter) ++s.accentCenter;
            }
            bool changed = false;
            if (hasBase) {
                const uint8_t* q = base->data() + i;
                int d = abs((int)px[i + 0] - (int)q[0]) + abs((int)px[i + 1] - (int)q[1]) + abs((int)px[i + 2] - (int)q[2]);
                changed = d > 45;
            } else {
                changed = (b > 150 && g > 110 && b > r + 30);
            }
            if (changed) {
                if (hasBase) {
                    ++s.diffAll;
                    if (inCenter) ++s.diffCenter;
                }
                if (xx < minx) minx = xx;
                if (yy < miny) miny = yy;
                if (xx > maxx) maxx = xx;
                if (yy > maxy) maxy = yy;
            }
        }
    }
    s.bb[0] = minx;
    s.bb[1] = miny;
    s.bb[2] = maxx;
    s.bb[3] = maxy;
}

}  // namespace

int RunRenderPreview(const std::wstring& outPngPath, bool) {
    if (outPngPath.empty()) return 1;
    CoScope co;
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                (void**)wic.Put())))
        return 1;
    ComPtr<ID2D1Factory1> d2f;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_ID2D1Factory1, nullptr, (void**)d2f.Put())))
        return 1;
    ComPtr<IDWriteFactory> dw;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, kIID_IDWriteFactory, (IUnknown**)dw.Put()))) return 1;

    Renderer r;
    if (!r.Init(d2f.Get(), dw.Get())) return 1;

    std::wstring base = outPngPath;
    size_t dot = outPngPath.find_last_of(L'.');
    if (dot != std::wstring::npos) base = outPngPath.substr(0, dot);
    const std::wstring scrollPath = base + L"_scroll.png";
    const std::wstring scalePath = base + L"_scale.png";
    bool ok = true;

    // Sheet 1: 5 themes x 5 scenarios (move, drag, click, scroll flip, focus) at scale 1.0
    {
        const int cw = (int)kBaseW, ch = (int)kBaseH;
        const int kScenarios = 5;
        ComPtr<IWICBitmap> big;
        if (FAILED(wic->CreateBitmap((UINT)(cw * 5), (UINT)(ch * kScenarios), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapCacheOnLoad, big.Put())))
            return 1;
        for (int theme = 0; theme < 5 && ok; ++theme) {
            for (int scn = 0; scn < kScenarios && ok; ++scn) {
                WicCanvas cell;
                if (!RenderCell(wic.Get(), d2f.Get(), r, cw, ch, 1.0f, theme, scn, CursorKind::Arrow, cell)) {
                    ok = false;
                    break;
                }
                if (!ComposeInto(big.Get(), cell.bmp.Get(), theme * cw, scn * ch)) ok = false;
            }
        }
        if (ok) ok = SaveWicPng(wic.Get(), big.Get(), outPngPath);
    }

    // Sheet 1b: 5 themes x 4 scroll states (down x3, up x1, right x3, left x2)
    {
        const int cw = (int)kBaseW, ch = (int)kBaseH;
        ComPtr<IWICBitmap> big;
        if (FAILED(wic->CreateBitmap((UINT)(cw * 5), (UINT)(ch * 4), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                     big.Put())))
            return 1;
        for (int theme = 0; theme < 5 && ok; ++theme) {
            for (int row = 0; row < 4 && ok; ++row) {
                WicCanvas cell;
                if (!RenderCell(wic.Get(), d2f.Get(), r, cw, ch, 1.0f, theme, 5 + row, CursorKind::Arrow, cell)) {
                    ok = false;
                    break;
                }
                if (!ComposeInto(big.Get(), cell.bmp.Get(), theme * cw, row * ch)) ok = false;
            }
        }
        if (ok) ok = SaveWicPng(wic.Get(), big.Get(), scrollPath);
    }

    // Sheet 1c: every selectable style x 5 themes (styles down, themes across, light/dark split per cell).
    if (ok) {
        struct FamilySheet {
            const wchar_t* suffix;
            int family;
            int count;
        };
        const FamilySheet families[] = {
            {L"_styles_trail.png", 0, kTrailStyleCount},
            {L"_styles_glow.png", 1, kGlowStyleCount},
            {L"_styles_click.png", 2, kClickStyleCount},
            {L"_styles_focus.png", 3, kFocusStyleCount},
            {L"_styles_drag.png", 4, kDragStyleCount},
            {L"_styles_scroll.png", 5, kScrollStyleCount},
        };
        const int cw = 300, ch = 210;
        for (const auto& fam : families) {
            if (!ok) break;
            ComPtr<IWICBitmap> big;
            if (FAILED(wic->CreateBitmap((UINT)(cw * 5), (UINT)(ch * fam.count), GUID_WICPixelFormat32bppPBGRA,
                                         WICBitmapCacheOnLoad, big.Put())))
                return 1;
            for (int style = 0; style < fam.count && ok; ++style) {
                for (int theme = 0; theme < 5 && ok; ++theme) {
                    CursorEngine eng;
                    EngineInput in;
                    BuildStyleScenario(eng, in, fam.family, style, 1.0f, theme, cw, ch);
                    WicCanvas cell;
                    if (!RenderPreparedCell(wic.Get(), d2f.Get(), r, cw, ch, 1.0f, CursorKind::Arrow, eng, in, 2.2f, cell)) {
                        ok = false;
                        break;
                    }
                    if (!ComposeInto(big.Get(), cell.bmp.Get(), theme * cw, style * ch)) ok = false;
                }
            }
            if (ok) ok = SaveWicPng(wic.Get(), big.Get(), base + fam.suffix);
        }
    }

    // Sheet 1d: focus entry grows linearly from small to final; exit fades in place (row 1 entry, row 2 exit).
    if (ok) {
        const int cw = 300, ch = 210;
        ComPtr<IWICBitmap> big;
        if (FAILED(wic->CreateBitmap((UINT)(cw * 4), (UINT)(ch * 2), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                     big.Put())))
            return 1;
        ScreenCtx psc;
        psc.monL = 0;
        psc.monT = 0;
        psc.monR = kBaseW;
        psc.monB = kBaseH;
        psc.scale = 1.0f;
        EngineInput pin;
        pin.arc = false;
        pin.pointerTilt = false;
        pin.clickBounce = false;
        pin.dragInertia = false;
        pin.trail = false;
        pin.glow = false;
        pin.scroll = false;
        pin.focus = true;
        pin.focusStyle = FocusStyle::DoubleRing;
        pin.focusSensitivity = FocusSensitivity::Low;
        CursorEngine baseEng;
        baseEng.Reset(cw * 0.5f, ch * 0.5f);
        bool gotBase = false;
        for (int i = 0; i < 16; ++i) {
            baseEng.SetTarget(cw * 0.5f + ((i % 2) ? -55.0f : 55.0f), ch * 0.5f);
            baseEng.Update(1.0f / 60.0f, psc, pin);
            if (baseEng.FocusOn()) {
                gotBase = true;
                break;
            }
        }
        if (!gotBase) {
            ok = false;
        } else {
            const int entryFrames[4] = {0, 3, 7, 15};
            for (int c = 0; c < 4 && ok; ++c) {
                CursorEngine eng = baseEng;
                for (int i = 0; i < entryFrames[c]; ++i) eng.Update(1.0f / 60.0f, psc, pin);
                WicCanvas cell;
                if (!RenderPreparedCell(wic.Get(), d2f.Get(), r, cw, ch, 1.0f, CursorKind::Arrow, eng, pin, 2.2f, cell)) {
                    ok = false;
                    break;
                }
                if (!ComposeInto(big.Get(), cell.bmp.Get(), c * cw, 0)) ok = false;
            }
            CursorEngine full = baseEng;
            for (int i = 0; i < 15; ++i) full.Update(1.0f / 60.0f, psc, pin);
            MouseEvent dismiss;
            dismiss.type = MouseEventType::LDown;
            dismiss.x = cw * 0.5f;
            dismiss.y = ch * 0.5f;
            full.PushEvent(dismiss);
            full.Update(1.0f / 60.0f, psc, pin);
            const int exitFrames[4] = {1, 4, 7, 12};
            for (int c = 0; c < 4 && ok; ++c) {
                CursorEngine eng = full;
                for (int i = 1; i < exitFrames[c]; ++i) eng.Update(1.0f / 60.0f, psc, pin);
                WicCanvas cell;
                if (!RenderPreparedCell(wic.Get(), d2f.Get(), r, cw, ch, 1.0f, CursorKind::Arrow, eng, pin, 2.2f, cell)) {
                    ok = false;
                    break;
                }
                if (!ComposeInto(big.Get(), cell.bmp.Get(), c * cw, ch)) ok = false;
            }
            if (ok) ok = SaveWicPng(wic.Get(), big.Get(), base + L"_focus_frames.png");
        }
    }

    // Sheet 1e: custom effect palette on two themes; pointer colours stay with the selected theme.
    if (ok) {
        const int cw = 300, ch = 210;
        ComPtr<IWICBitmap> big;
        if (FAILED(wic->CreateBitmap((UINT)(cw * 4), (UINT)(ch * 2), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                     big.Put())))
            return 1;
        const int fams[4] = {0, 1, 2, 3};
        const int styles[4] = {(int)TrailStyle::Stardust, (int)GlowStyle::Aurora, (int)ClickStyle::Firework,
                               (int)FocusStyle::Crosshair};
        const int themes[2] = {0, 4};
        for (int row = 0; row < 2 && ok; ++row) {
            for (int c = 0; c < 4 && ok; ++c) {
                CursorEngine eng;
                EngineInput in;
                BuildStyleScenario(eng, in, fams[c], styles[c], 1.0f, themes[row], cw, ch);
                in.customPalette = true;
                in.effectPrimary = 0xFF8A4C;
                in.effectSecondary = 0x5AD7FF;
                WicCanvas cell;
                if (!RenderPreparedCell(wic.Get(), d2f.Get(), r, cw, ch, 1.0f, CursorKind::Arrow, eng, in, 2.2f, cell)) {
                    ok = false;
                    break;
                }
                if (!ComposeInto(big.Get(), cell.bmp.Get(), c * cw, row * ch)) ok = false;
            }
        }
        if (ok) ok = SaveWicPng(wic.Get(), big.Get(), base + L"_palette_custom.png");
    }

    // Sheet 1f: close-up of the star-based effects at 2x scale.
    if (ok) {
        struct StarCloseup {
            int family;
            int style;
        };
        const StarCloseup items[] = {
            {2, (int)ClickStyle::Starlight}, {2, (int)ClickStyle::Firework},  {0, (int)TrailStyle::Stardust},
            {1, (int)GlowStyle::Starlight}, {1, (int)GlowStyle::Orbit},  {4, (int)DragStyle::Stardust},
        };
        const int cw = 300, ch = 210;
        const float scale = 2.0f;
        const int pw = (int)lroundf(cw * scale), ph = (int)lroundf(ch * scale);
        ComPtr<IWICBitmap> big;
        if (FAILED(wic->CreateBitmap((UINT)(pw * 3), (UINT)(ph * 2), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                     big.Put())))
            return 1;
        for (int i = 0; i < 6 && ok; ++i) {
            CursorEngine eng;
            EngineInput in;
            BuildStyleScenario(eng, in, items[i].family, items[i].style, scale, 0, cw, ch);
            WicCanvas cell;
            if (!RenderPreparedCell(wic.Get(), d2f.Get(), r, cw, ch, scale, CursorKind::Arrow, eng, in, 2.2f, cell)) {
                ok = false;
                break;
            }
            if (!ComposeInto(big.Get(), cell.bmp.Get(), (i % 3) * pw, (i / 3) * ph)) ok = false;
        }
        if (ok) ok = SaveWicPng(wic.Get(), big.Get(), base + L"_stars_closeup.png");
    }

    // Sheet 1g: micro-arc compatibility with selected trail styles (no duplicate pointer; styles intact).
    if (ok) {
        const int styles[4] = {(int)TrailStyle::Flow, (int)TrailStyle::Ribbon, (int)TrailStyle::Stardust,
                               (int)TrailStyle::Afterimage};
        const int themes[3] = {0, 1, 4};
        const int cw = 300, ch = 210;
        ComPtr<IWICBitmap> big;
        if (FAILED(wic->CreateBitmap((UINT)(cw * 3), (UINT)(ch * 4), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapCacheOnLoad, big.Put())))
            return 1;
        for (int row = 0; row < 4 && ok; ++row) {
            for (int col = 0; col < 3 && ok; ++col) {
                CursorEngine eng;
                EngineInput in;
                BuildStyleScenario(eng, in, 0, styles[row], 1.0f, themes[col], cw, ch, true);
                WicCanvas cell;
                if (!RenderPreparedCell(wic.Get(), d2f.Get(), r, cw, ch, 1.0f, CursorKind::Arrow, eng, in, 2.2f,
                                        cell)) {
                    ok = false;
                    break;
                }
                if (!ComposeInto(big.Get(), cell.bmp.Get(), col * cw, row * ch)) ok = false;
            }
        }
        if (ok) ok = SaveWicPng(wic.Get(), big.Get(), base + L"_arc_compat.png");
    }

    // Sheet 1h: pointer tilt states (neutral, rightward lean/recovery, leftward lean) on themes 0 and 4.
    if (ok) {
        const int cw = 600, ch = 180;
        const int themes[2] = {0, 4};
        ComPtr<IWICBitmap> big;
        if (FAILED(wic->CreateBitmap((UINT)(cw * 4), (UINT)(ch * 2), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                     big.Put())))
            return 1;
        for (int row = 0; row < 2 && ok; ++row) {
            for (int mode = 0; mode < 4 && ok; ++mode) {
                CursorEngine eng;
                EngineInput in;
                BuildTiltScenario(eng, in, mode, 1.0f, themes[row], cw, ch);
                WicCanvas cell;
                if (!RenderPreparedCell(wic.Get(), d2f.Get(), r, cw, ch, 1.0f, CursorKind::Arrow, eng, in, 2.2f, cell)) {
                    ok = false;
                    break;
                }
                if (!ComposeInto(big.Get(), cell.bmp.Get(), mode * cw, row * ch)) ok = false;
            }
        }
        if (ok) ok = SaveWicPng(wic.Get(), big.Get(), base + L"_tilt_states.png");
    }

    // Sheet 2: all 16 cursor glyphs per theme (8 columns x 2 rows), one file per theme.
    if (ok) {
        const int cw = 300, ch = 220;
        const float ks = 1.5f;
        const int pw = (int)lroundf(cw * ks), ph = (int)lroundf(ch * ks);
        const int cols = 8;
        const int n = (int)CursorKind::Count;
        const int rows = (n + cols - 1) / cols;
        for (int theme = 0; theme < 5 && ok; ++theme) {
            ComPtr<IWICBitmap> big;
            if (FAILED(wic->CreateBitmap((UINT)(pw * cols), (UINT)(ph * rows), GUID_WICPixelFormat32bppPBGRA,
                                         WICBitmapCacheOnLoad, big.Put())))
                return 1;
            for (int i = 0; i < n && ok; ++i) {
                WicCanvas cell;
                if (!RenderCell(wic.Get(), d2f.Get(), r, cw, ch, ks, theme, -1, (CursorKind)i, cell)) {
                    ok = false;
                    break;
                }
                if (!ComposeInto(big.Get(), cell.bmp.Get(), (i % cols) * pw, (i / cols) * ph)) ok = false;
            }
            if (ok) ok = SaveWicPng(wic.Get(), big.Get(), base + L"_kinds_" + std::to_wstring(theme) + L".png");
        }
    }

    // Sheet 3: DPI scales 1.0 / 1.5 / 2.0 (theme 0, moving arrow)
    if (ok) {
        const float scales[3] = {1.0f, 1.5f, 2.0f};
        int totalW = 0, maxH = 0;
        for (float s : scales) {
            totalW += (int)lroundf(kBaseW * s);
            int hh = (int)lroundf(kBaseH * s);
            if (hh > maxH) maxH = hh;
        }
        ComPtr<IWICBitmap> big;
        if (FAILED(wic->CreateBitmap((UINT)totalW, (UINT)maxH, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                     big.Put())))
            return 1;
        int ox = 0;
        for (float s : scales) {
            WicCanvas cell;
            if (!RenderCell(wic.Get(), d2f.Get(), r, (int)kBaseW, (int)kBaseH, s, 0, 0, CursorKind::Arrow, cell)) {
                ok = false;
                break;
            }
            int pw = (int)lroundf(kBaseW * s);
            if (!ComposeInto(big.Get(), cell.bmp.Get(), ox, 0)) {
                ok = false;
                break;
            }
            ox += pw;
        }
        if (ok) ok = SaveWicPng(wic.Get(), big.Get(), scalePath);
    }

    r.AttachTarget(nullptr);
    std::string rep;
    rep += ok ? "render-preview OK\r\n" : "render-preview FAILED\r\n";
    rep += "sheets: main (5 themes x [move,drag,click,scroll-flip,focus]), scroll (5 themes x [down3,up1,right3,left2]), "
           "styles_{trail,glow,click,focus,drag,scroll} (all styles x 5 themes, light/dark), "
           "stars_closeup (star effects at 2x), arc_compat (micro-arc + Flow/Ribbon/Stardust/Afterimage), "
           "tilt_states (neutral, rightward lean/rebound, leftward lean on themes 0/4), "
           "focus_frames (entry 0/25/50/100% + exit), "
           "palette_custom (custom primary/secondary on themes 0/4), kinds_0..4 (16 glyphs per theme), scales 1.0/1.5/2.0\r\n";
    WriteReport(L"", rep);
    return ok ? 0 : 1;
}

int RunBenchmark(const std::wstring& outPath) {
    CoScope co;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory1> d2f;
    ComPtr<IDWriteFactory> dw;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                (void**)wic.Put())))
        return 1;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_ID2D1Factory1, nullptr, (void**)d2f.Put())))
        return 1;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, kIID_IDWriteFactory, (IUnknown**)dw.Put()))) return 1;

    Renderer r;
    if (!r.Init(d2f.Get(), dw.Get())) return 1;

    WicCanvas cell;
    if (!MakeWicCanvas(wic.Get(), d2f.Get(), (int)kBaseW, (int)kBaseH, 96.0f, cell)) return 1;
    if (!r.AttachTarget(cell.rt.Get())) return 1;

    CursorEngine eng;
    EngineInput in;
    BuildScenario(eng, in, 0, 1.0f, 0);
    in.pointerTilt = false;
    DrawCtx dc;
    dc.scale = 1.0f;
    dc.kind = CursorKind::Arrow;
    dc.timeSec = 0.42f;

    const int kWarmup = 10;
    const int kFrames = 300;
    for (int i = 0; i < kWarmup; ++i) {
        cell.rt->BeginDraw();
        cell.rt->Clear(D2D1_COLOR_F{0, 0, 0, 0});
        r.DrawScene(eng, in, dc);
        cell.rt->EndDraw();
    }
    double sumMs = 0, minMs = 1e9, maxMs = 0;
    int failFrames = 0;
    for (int i = 0; i < kFrames; ++i) {
        int64_t t0 = QpcNowUs();
        cell.rt->BeginDraw();
        cell.rt->Clear(D2D1_COLOR_F{0, 0, 0, 0});
        r.DrawScene(eng, in, dc);
        HRESULT hr = cell.rt->EndDraw();
        int64_t t1 = QpcNowUs();
        if (FAILED(hr)) ++failFrames;
        double ms = (double)(t1 - t0) / 1000.0;
        sumMs += ms;
        if (ms < minMs) minMs = ms;
        if (ms > maxMs) maxMs = ms;
    }

    // heavy style combination: Aurora halo + Firework trail + Firework click (fixed particle pool).
    EngineInput heavy;
    heavy.theme = 0;
    heavy.arc = false;
    heavy.pointerTilt = false;
    heavy.dragInertia = false;
    heavy.scroll = false;
    heavy.focus = false;
    heavy.trail = true;
    heavy.trailStyle = TrailStyle::Firework;
    heavy.glow = true;
    heavy.glowStyle = GlowStyle::Aurora;
    heavy.clickBounce = true;
    heavy.clickStyle = ClickStyle::Firework;
    CursorEngine heng;
    ScreenCtx hsc;
    hsc.monL = 0; hsc.monT = 0; hsc.monR = kBaseW; hsc.monB = kBaseH;
    hsc.workL = 0; hsc.workT = 0; hsc.workR = kBaseW; hsc.workB = kBaseH;
    hsc.scale = 1.0f;
    heng.Reset(120, 260);
    for (int i = 0; i < 26; ++i) {
        heng.SetTarget(120.0f + (float)i * 15.0f, 260.0f - sinf((float)i * 0.45f) * 60.0f);
        heng.Update(1.0f / 60.0f, hsc, heavy);
    }
    MouseEvent hd;
    hd.type = MouseEventType::LDown;
    hd.x = 500;
    hd.y = 250;
    heng.PushEvent(hd);
    heng.Update(1.0f / 60.0f, hsc, heavy);
    hd.type = MouseEventType::LUp;
    hd.x = 500;
    hd.y = 250;
    heng.PushEvent(hd);
    heng.Update(1.0f / 60.0f, hsc, heavy);
    double heavySumMs = 0, heavyMinMs = 1e9, heavyMaxMs = 0;
    int heavyFail = 0;
    for (int i = 0; i < kFrames; ++i) {
        int64_t t0 = QpcNowUs();
        cell.rt->BeginDraw();
        cell.rt->Clear(D2D1_COLOR_F{0, 0, 0, 0});
        r.DrawScene(heng, heavy, dc);
        HRESULT hr = cell.rt->EndDraw();
        int64_t t1 = QpcNowUs();
        if (FAILED(hr)) ++heavyFail;
        double ms = (double)(t1 - t0) / 1000.0;
        heavySumMs += ms;
        if (ms < heavyMinMs) heavyMinMs = ms;
        if (ms > heavyMaxMs) heavyMaxMs = ms;
    }

    // engine-only update cost
    CursorEngine e2;
    ScreenCtx sc;
    sc.monL = 0; sc.monT = 0; sc.monR = kBaseW; sc.monB = kBaseH;
    sc.workL = 0; sc.workT = 0; sc.workR = kBaseW; sc.workB = kBaseH;
    sc.scale = 1.0f;
    e2.Reset(100, 100);
    const int kIters = 20000;
    int64_t t0 = QpcNowUs();
    for (int i = 0; i < kIters; ++i) {
        MouseEvent ev;
        ev.type = MouseEventType::Move;
        ev.x = 100.0f + (float)(i % 400);
        ev.y = 100.0f + (float)((i * 7) % 240);
        e2.PushEvent(ev);
        e2.Update(1.0f / 60.0f, sc, in);
    }
    int64_t t1 = QpcNowUs();

    r.AttachTarget(nullptr);
    char buf[512];
    snprintf(buf, sizeof(buf), "render (WIC software, 600x420@96dpi): frames=%d avg=%.3fms min=%.3fms max=%.3fms fail=%d\r\n",
             kFrames, sumMs / kFrames, minMs, maxMs, failFrames);
    std::string rep = buf;
    snprintf(buf, sizeof(buf),
             "render heavy (Aurora+Firework trail+Firework click, particles=%d): frames=%d avg=%.3fms min=%.3fms "
             "max=%.3fms fail=%d\r\n",
             heng.ActiveParticles(), kFrames, heavySumMs / kFrames, heavyMinMs, heavyMaxMs, heavyFail);
    rep += buf;
    snprintf(buf, sizeof(buf), "engine update: iters=%d avg=%.3fus\r\n", kIters, (double)(t1 - t0) / kIters);
    rep += buf;
    WriteReport(outPath, rep);
    return (failFrames == 0 && heavyFail == 0) ? 0 : 1;
}

namespace {

std::atomic<int> g_probeClicks{0};
std::atomic<int> g_probeClicksUp{0};

LRESULT CALLBACK VerifyProbeProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_LBUTTONDOWN) g_probeClicks.fetch_add(1);
    if (m == WM_LBUTTONUP) g_probeClicksUp.fetch_add(1);
    return DefWindowProcW(h, m, w, l);
}

void PumpMessages() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

}  // namespace

int RunVerifyLive(const std::wstring& outDir) {
    CoScope co;
    EnsureDir(outDir);
    std::wstring reportPath = outDir + L"\\verify_live.txt";
    std::string rep;
    auto Add = [&](const std::string& s) {
        rep += s;
        rep += "\r\n";
    };

    if (IsSessionLocked()) {
        Add("SKIPPED: session is locked (secure desktop active). Run again after unlock.");
        WriteReport(reportPath, rep);
        return 2;
    }

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                (void**)wic.Put()))) {
        Add("FAIL: WIC factory");
        WriteReport(reportPath, rep);
        return 1;
    }

    cursor::RestoreSystemCursors();
    Sleep(200);
    bool preBlank = cursor::IsSystemArrowBlank();
    Add(std::string("pre: arrow ") + (preBlank ? "BLANK (unexpected)" : "normal"));

    POINT saved{};
    GetCursorPos(&saved);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int cx = sw / 2;
    int cy = sh / 2;
    int cw = 1000, ch = 760;
    int rx = cx - cw / 2;
    int ry = cy - ch / 2;

    std::wstring exe = GetModulePath();
    std::wstring cmd = L"\"" + exe + L"\" --tray";
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    bool spawned = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != FALSE;
    if (spawned) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    Add(std::string("spawn child: ") + (spawned ? "ok" : "FAILED"));
    if (!spawned) {
        WriteReport(reportPath, rep);
        return 1;
    }

    Sleep(1800);
    bool hidden = cursor::IsSystemArrowBlank();
    Add(std::string("arrow hidden after child start: ") + (hidden ? "yes" : "NO"));

    // Probe window: plain white window with the default arrow cursor, created after the arrow was
    // blanked so its class cursor resolves to the blank handle. It verifies that (a) the custom
    // pointer is drawn over arrow-context windows and (b) clicks pass through the overlay into
    // another process's window.
    WNDCLASSW pwc{};
    pwc.lpfnWndProc = VerifyProbeProc;
    pwc.hInstance = GetModuleHandleW(nullptr);
    pwc.lpszClassName = L"CmVerifyProbeWnd";
    pwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    pwc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    RegisterClassW(&pwc);
    g_probeClicks.store(0);
    g_probeClicksUp.store(0);
    int pw = 560, ph = 400;
    int pLeft = cx - pw / 2, pTop = cy - ph / 2;
    HWND probe = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"CmVerifyProbeWnd", L"", WS_POPUP, pLeft, pTop, pw,
                                 ph, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (probe) SetWindowPos(probe, HWND_TOPMOST, pLeft, pTop, pw, ph, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    Sleep(120);
    PumpMessages();
    Add(std::string("probe window: ") + (probe ? "shown" : "FAILED"));

    // Park the cursor outside the capture region so the baseline contains no overlay pixels.
    SetCursorPos(rx - 120, ry - 80);
    Sleep(450);
    std::vector<uint8_t> baseline;
    bool haveBase = GrabRaw(rx, ry, cw, ch, baseline);
    Add(std::string("baseline capture: ") + (haveBase ? "ok" : "FAILED"));

    struct PillStat {
        int pill = 0, above = 0, below = 0, left = 0;
        int accent = 0;
        int mw = 0, mh = 0;
        std::vector<uint8_t> mask;
    };
    // The scroll indicator must stay in one fixed slot right-above the pointer (v1.1.2 layout).
    // Count changed pixels in the pill rect and in the empty bands above/below/left of the pointer.
    auto AnalyzePill = [&](const std::vector<uint8_t>& px, int px0, int py0, float s, PillStat& out) {
        out = PillStat{};
        if (!haveBase || baseline.size() != px.size()) return;
        auto diffAt = [&](int xx, int yy) {
            size_t i = ((size_t)yy * cw + xx) * 4;
            return abs((int)px[i + 0] - (int)baseline[i + 0]) + abs((int)px[i + 1] - (int)baseline[i + 1]) +
                   abs((int)px[i + 2] - (int)baseline[i + 2]);
        };
        auto countRect = [&](float x0, float y0, float x1, float y1) {
            int X0 = px0 + (int)lroundf(x0 * s), X1 = px0 + (int)lroundf(x1 * s);
            int Y0 = py0 + (int)lroundf(y0 * s), Y1 = py0 + (int)lroundf(y1 * s);
            int n = 0;
            for (int yy = Y0; yy <= Y1; ++yy) {
                if (yy < 0 || yy >= ch) continue;
                for (int xx = X0; xx <= X1; ++xx) {
                    if (xx < 0 || xx >= cw) continue;
                    if (diffAt(xx, yy) > 45) ++n;
                }
            }
            return n;
        };
        out.pill = countRect(23.0f, -19.0f, 45.0f, 19.0f);
        out.above = countRect(-23.0f, -112.0f, 23.0f, -29.0f);
        out.below = countRect(-23.0f, 29.0f, 23.0f, 112.0f);
        out.left = countRect(-112.0f, -19.0f, -29.0f, 19.0f);
        const int X0 = px0 + (int)lroundf(24.0f * s), X1 = px0 + (int)lroundf(44.0f * s);
        const int Y0 = py0 + (int)lroundf(-18.0f * s), Y1 = py0 + (int)lroundf(18.0f * s);
        out.mw = X1 - X0 + 1;
        out.mh = Y1 - Y0 + 1;
        if (out.mw > 0 && out.mh > 0) out.mask.assign((size_t)out.mw * out.mh, 0);
        for (int yy = Y0; yy <= Y1; ++yy) {
            if (yy < 0 || yy >= ch) continue;
            for (int xx = X0; xx <= X1; ++xx) {
                if (xx < 0 || xx >= cw) continue;
                if (diffAt(xx, yy) <= 45) continue;
                size_t i = ((size_t)yy * cw + xx) * 4;
                const int b = px[i + 0], g = px[i + 1], r = px[i + 2];
                if (b > r + 40 && b > 120) {
                    ++out.accent;
                    if (!out.mask.empty()) out.mask[(size_t)(yy - Y0) * out.mw + (xx - X0)] = 1;
                }
            }
        }
    };
    auto MaskDiff = [](const PillStat& a, const PillStat& b) {
        if (a.mw != b.mw || a.mh != b.mh || a.mask.empty()) return 999999;
        int n = 0;
        for (size_t i = 0; i < a.mask.size(); ++i) n += (a.mask[i] != b.mask[i]) ? 1 : 0;
        return n;
    };
    auto Shot = [&](const wchar_t* file, ShotStats& st, PillStat* ps = nullptr, int px0 = 0, int py0 = 0) -> bool {
        std::vector<uint8_t> px;
        if (!GrabRaw(rx, ry, cw, ch, px)) return false;
        AnalyzeShot(px, cw, ch, haveBase ? &baseline : nullptr, st);
        if (ps) {
            float s = (float)GetDpiForSystem() / 96.0f;
            if (s < 1.0f) s = 1.0f;
            AnalyzePill(px, px0, py0, s, *ps);
        }
        return SaveBgraPng(wic.Get(), px.data(), cw, ch, outDir + L"\\" + file);
    };
    auto StatStr = [&](const ShotStats& s) {
        char buf[260];
        snprintf(buf, sizeof(buf), "accent=%d accentCenter=%d diffCenter=%d changed=%d bbox=%dx%d bboxCenter=(%d,%d)",
                 s.accentAll, s.accentCenter, s.diffCenter, s.diffAll, s.bb[2] - s.bb[0], s.bb[3] - s.bb[1],
                 rx + (s.bb[0] + s.bb[2]) / 2, ry + (s.bb[1] + s.bb[3]) / 2);
        return std::string(buf);
    };

    ShotStats stMove, stClickDown, stClickRel, stDrag, stScroll, stScrollUp, stScrollH, stX1;

    // move along a gentle arc
    for (int i = 1; i <= 14; ++i) {
        float t = (float)i / 14.0f;
        int px = (int)(cx - 220 + 220 * t);
        int py = (int)(cy + 140 - 140 * t - sinf(t * 3.14159f) * 60.0f);
        SetCursorPos(px, py);
        Sleep(9);
    }
    Sleep(140);
    PumpMessages();
    {
        CURSORINFO ci{};
        ci.cbSize = sizeof(ci);
        bool arrowCtx = SUCCEEDED(GetCursorInfo(&ci)) && ci.hCursor == LoadCursorW(nullptr, IDC_ARROW);
        Add(std::string("pointer context at target: ") + (arrowCtx ? "arrow (custom pointer drawn)" : "system cursor (I-beam/other)"));
    }
    // Let the overlay observe the updated cursor context and draw its next frame.
    Sleep(70);
    PumpMessages();
    bool s1 = Shot(L"shot_move.png", stMove);
    Add("shot_move saved=" + std::string(s1 ? "yes" : "no") + " " + StatStr(stMove));

    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    Sleep(45);
    bool s2 = Shot(L"shot_click_down.png", stClickDown);
    Add("shot_click_down saved=" + std::string(s2 ? "yes" : "no") + " " + StatStr(stClickDown));
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    Sleep(40);
    bool s2b = Shot(L"shot_click_release.png", stClickRel);
    Add("shot_click_release saved=" + std::string(s2b ? "yes" : "no") + " " + StatStr(stClickRel));
    Sleep(260);

    SetCursorPos(cx - 160, cy + 40);
    Sleep(60);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    for (int i = 1; i <= 12; ++i) {
        SetCursorPos(cx - 160 + i * 15, cy + 40 - i * 4);
        Sleep(10);
    }
    bool s3 = Shot(L"shot_drag.png", stDrag);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    Sleep(300);
    Add("shot_drag saved=" + std::string(s3 ? "yes" : "no") + " " + StatStr(stDrag));

    // Scroll direction regression: park at a known point, wheel down x3 then up x1.
    SetCursorPos(cx, cy + 20);
    Sleep(500);
    PumpMessages();
    const int bandPx0 = cx - rx;
    const int bandPy0 = (cy + 20) - ry;
    PillStat psDown, psUp, psRight;
    mouse_event(MOUSEEVENTF_WHEEL, 0, 0, (DWORD)(-360), 0);
    Sleep(110);
    PumpMessages();
    bool s4 = Shot(L"shot_scroll_down3.png", stScroll, &psDown, bandPx0, bandPy0);
    Add("shot_scroll_down3 saved=" + std::string(s4 ? "yes" : "no") + " pill=" + std::to_string(psDown.pill) +
        " accent=" + std::to_string(psDown.accent) + " emptyBands=" + std::to_string(psDown.above) + "/" +
        std::to_string(psDown.below) + "/" + std::to_string(psDown.left));
    mouse_event(MOUSEEVENTF_WHEEL, 0, 0, 120, 0);
    Sleep(110);
    PumpMessages();
    bool s5 = Shot(L"shot_scroll_up1.png", stScrollUp, &psUp, bandPx0, bandPy0);
    Add("shot_scroll_up1 saved=" + std::string(s5 ? "yes" : "no") + " pill=" + std::to_string(psUp.pill) +
        " accent=" + std::to_string(psUp.accent) + " emptyBands=" + std::to_string(psUp.above) + "/" +
        std::to_string(psUp.below) + "/" + std::to_string(psUp.left));
    Sleep(500);
    mouse_event(MOUSEEVENTF_HWHEEL, 0, 0, 360, 0);
    Sleep(110);
    PumpMessages();
    bool s6 = Shot(L"shot_scroll_right3.png", stScrollH, &psRight, bandPx0, bandPy0);
    Add("shot_scroll_right3 saved=" + std::string(s6 ? "yes" : "no") + " pill=" + std::to_string(psRight.pill) +
        " accent=" + std::to_string(psRight.accent) + " emptyBands=" + std::to_string(psRight.above) + "/" +
        std::to_string(psRight.below) + "/" + std::to_string(psRight.left));
    Sleep(450);
    mouse_event(MOUSEEVENTF_XDOWN, 0, 0, XBUTTON1, 0);
    Sleep(70);
    PumpMessages();
    bool s7 = Shot(L"shot_x1_down.png", stX1);
    mouse_event(MOUSEEVENTF_XUP, 0, 0, XBUTTON1, 0);
    Sleep(300);
    PumpMessages();
    Add("shot_x1_down saved=" + std::string(s7 ? "yes" : "no") + " " + StatStr(stX1));

    // Focus mode live check: a quick shake (any direction) enters a persistent focus ring;
    // the ring stays on while idle and a mouse click dismisses it.
    Sleep(650);
    SetCursorPos(cx, cy);
    Sleep(400);
    PumpMessages();
    {
        const int sw = GetSystemMetrics(SM_CXSCREEN);
        const int sh = GetSystemMetrics(SM_CYSCREEN);
        int amp = (sw > 0 && sh > 0) ? ((sw < sh ? sw : sh) / 12) : 90;
        if (amp < 90) amp = 90;
        if (amp > 260) amp = 260;
        for (int i = 0; i < 14; ++i) {
            mouse_event(MOUSEEVENTF_MOVE, (i % 2 == 0) ? amp : -amp, 0, 0, 0);
            Sleep(24);
        }
    }
    Sleep(300);
    PumpMessages();
    ShotStats stFocusOn, stFocusHold, stFocusOff;
    bool f1 = Shot(L"shot_focus_on.png", stFocusOn);
    Sleep(850);
    PumpMessages();
    bool f2 = Shot(L"shot_focus_hold.png", stFocusHold);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    Sleep(35);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    Sleep(950);
    PumpMessages();
    bool f3 = Shot(L"shot_focus_off.png", stFocusOff);
    Add("shot_focus saved=" + std::string((f1 && f2 && f3) ? "yes" : "no") + " on=" + StatStr(stFocusOn) + " hold=" +
        StatStr(stFocusHold) + " off=" + StatStr(stFocusOff));

    int clicks = g_probeClicks.load();
    int clicksUp = g_probeClicksUp.load();
    Add("click-through: probe window received " + std::to_string(clicks) + " down / " + std::to_string(clicksUp) + " up");
    if (probe) DestroyWindow(probe);

    HWND tray = FindWindowW(kWndClassTray, nullptr);
    bool stopped = false;
    if (tray) {
        PostMessageW(tray, kMsgExit, 0, 0);
        for (int i = 0; i < 40; ++i) {
            Sleep(100);
            if (!IsWindow(tray)) {
                stopped = true;
                break;
            }
        }
    } else {
        stopped = true;
    }
    Sleep(400);
    bool restored = !cursor::IsSystemArrowBlank();
    SetCursorPos(saved.x, saved.y);
    Add(std::string("child stopped: ") + (stopped ? "yes" : "NO"));
    Add(std::string("arrow restored after exit: ") + (restored ? "yes" : "NO"));

    bool overlaysShown = stMove.diffCenter > 200 && stClickRel.diffCenter > 200 && stDrag.diffCenter > 200 &&
                         stScroll.diffCenter > 200;
    bool pillPresent = psDown.pill > 150 && psUp.pill > 120 && psRight.pill > 150;
    bool pillFixed = psDown.above < 250 && psDown.below < 250 && psDown.left < 250 && psUp.above < 250 &&
                     psUp.below < 250 && psUp.left < 250 && psRight.above < 250 && psRight.below < 250 &&
                     psRight.left < 250;
    bool scrollDownOk = pillPresent && pillFixed && psDown.accent > psUp.accent + 25 && MaskDiff(psDown, psUp) > 60;
    bool scrollUpOk = pillPresent && pillFixed && psUp.accent > 40;
    bool scrollRightOk = pillPresent && pillFixed && MaskDiff(psDown, psRight) > 60;
    bool xButtonOk = stX1.diffCenter > 200;
    auto bbW = [](const ShotStats& s) { return s.bb[2] - s.bb[0]; };
    auto bbH = [](const ShotStats& s) { return s.bb[3] - s.bb[1]; };
    bool focusOnOk = bbW(stFocusOn) > 95 && bbH(stFocusOn) > 95 && stFocusOn.diffAll > stMove.diffAll + 1500;
    bool focusHoldOk = bbW(stFocusHold) > 95 && bbH(stFocusHold) > 95 && stFocusHold.diffAll > stMove.diffAll + 1500;
    bool focusOffOk = stFocusOff.diffAll < stFocusOn.diffAll / 3 && stFocusOff.diffAll < stMove.diffAll + 1000;
    bool focusOk = focusOnOk && focusHoldOk && focusOffOk;
    Add(std::string("scroll fixed pill: down3=") + (scrollDownOk ? "ok" : "FAIL") + " up1=" +
        (scrollUpOk ? "ok" : "FAIL") + " right3=" + (scrollRightOk ? "ok" : "FAIL") + " maskDiff=" +
        std::to_string(MaskDiff(psDown, psUp)) + "/" + std::to_string(MaskDiff(psDown, psRight)));
    Add(std::string("x1 button effect: ") + (xButtonOk ? "ok" : "FAIL"));
    Add(std::string("focus mode: on=") + (focusOnOk ? "ok" : "FAIL") + " hold=" + (focusHoldOk ? "ok" : "FAIL") +
        " clickOff=" + (focusOffOk ? "ok" : "FAIL"));
    bool clickThroughOk = clicks >= 1;
    bool pass = !preBlank && hidden && overlaysShown && scrollDownOk && scrollUpOk && scrollRightOk && xButtonOk &&
                focusOk && clickThroughOk && restored && stopped;
    Add(pass ? "RESULT: PASS" : "RESULT: FAIL");
    WriteReport(reportPath, rep);
    return pass ? 0 : 1;
}
