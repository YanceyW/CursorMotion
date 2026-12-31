#include "render.h"
#include "cursor_svg_data.inc"
#include <cmath>
#include <vector>

namespace {

struct ThemeDef {
    const wchar_t* name;
    uint32_t accent;
    uint32_t accent2;
    uint32_t fill;
    uint32_t stroke;
    uint32_t ptrOuter;
    uint32_t ptrInner;
};

const ThemeDef kThemes[Renderer::kThemeCount] = {
    {L"极光蓝", 0x4FC3F7, 0xFF7AB6, 0xFFFFFF, 0x2FA8E0, 0xFFFFFF, 0x2F81F7},
    {L"霓虹粉", 0xFF4DA6, 0x7C5CFF, 0xFFFFFF, 0xFF4DA6, 0xFFFFFF, 0xFF4DA6},
    {L"翡翠绿", 0x2EE6A6, 0x35C6FF, 0xFFFFFF, 0x14B583, 0xFFFFFF, 0x12BF8E},
    {L"琥珀橙", 0xFFB74D, 0xFF6E6E, 0xFFFFFF, 0xF09A2E, 0xFFFFFF, 0xF59E0B},
    {L"极简白", 0xF2F5FA, 0xAAB4C6, 0xFFFFFF, 0x39404D, 0x16181D, 0xFFFFFF},
};

// Cursor geometry lives in assets/cursors/*.svg (E style: pure flat 2D, v1.1.2 silhouette).
// build.ps1 extracts the path data into build/cursor_svg_data.inc; the runtime parses it into
// Direct2D geometries (no raster cursor bitmaps, no third-party SVG library).

bool ParseSvgPath(const std::wstring& d, ID2D1GeometrySink* sink) {
    size_t i = 0;
    const size_t n = d.size();
    auto skipWs = [&] {
        while (i < n && (d[i] == L' ' || d[i] == L'\t' || d[i] == L'\r' || d[i] == L'\n' || d[i] == L',')) ++i;
    };
    auto readNum = [&](float& v) -> bool {
        skipWs();
        size_t s = i;
        while (i < n && (iswdigit(d[i]) || d[i] == L'.' || d[i] == L'-' || d[i] == L'+' || d[i] == L'e' || d[i] == L'E'))
            ++i;
        if (i == s) return false;
        wchar_t* end = nullptr;
        v = wcstof(d.c_str() + s, &end);
        return end != d.c_str() + s;
    };
    wchar_t cmd = 0;
    bool open = false;
    while (true) {
        skipWs();
        if (i >= n) break;
        if (iswalpha(d[i])) cmd = d[i++];
        if (cmd == L'M') {
            float x, y;
            if (!readNum(x) || !readNum(y)) return false;
            if (open) {
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                open = false;
            }
            sink->BeginFigure(D2D1_POINT_2F{x, y}, D2D1_FIGURE_BEGIN_FILLED);
            open = true;
            cmd = L'L';
        } else if (cmd == L'L') {
            float x, y;
            if (!readNum(x) || !readNum(y)) return false;
            sink->AddLine(D2D1_POINT_2F{x, y});
        } else if (cmd == L'C') {
            float x1, y1, x2, y2, x, y;
            if (!readNum(x1) || !readNum(y1) || !readNum(x2) || !readNum(y2) || !readNum(x) || !readNum(y))
                return false;
            sink->AddBezier(D2D1_BEZIER_SEGMENT{{x1, y1}, {x2, y2}, {x, y}});
        } else if (cmd == L'Z' || cmd == L'z') {
            if (open) {
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                open = false;
            }
            cmd = 0;
        } else {
            return false;
        }
    }
    if (open) sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    return true;
}

inline D2D1_COLOR_F Col(uint32_t rgb, float a) {
    return D2D1_COLOR_F{((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a};
}

inline uint32_t Darken(uint32_t rgb, float k) {
    const uint32_t r = (uint32_t)(((rgb >> 16) & 0xFF) * k);
    const uint32_t g = (uint32_t)(((rgb >> 8) & 0xFF) * k);
    const uint32_t b = (uint32_t)((rgb & 0xFF) * k);
    return ((r & 0xFF) << 16) | ((g & 0xFF) << 8) | (b & 0xFF);
}

inline D2D1_COLOR_F ColLerp(uint32_t rgbA, uint32_t rgbB, float t, float alpha) {
    t = Clampf(t, 0.0f, 1.0f);
    const float ar = ((rgbA >> 16) & 0xFF) / 255.0f, ag = ((rgbA >> 8) & 0xFF) / 255.0f, ab = (rgbA & 0xFF) / 255.0f;
    const float br = ((rgbB >> 16) & 0xFF) / 255.0f, bg = ((rgbB >> 8) & 0xFF) / 255.0f, bb = (rgbB & 0xFF) / 255.0f;
    return D2D1_COLOR_F{Lerpf(ar, br, t), Lerpf(ag, bg, t), Lerpf(ab, bb, t), alpha};
}

inline D2D1_MATRIX_3X2_F MatTranslate(float x, float y) {
    return D2D1_MATRIX_3X2_F{1, 0, 0, 1, x, y};
}
inline D2D1_MATRIX_3X2_F MatRotate(float a) {
    float c = cosf(a), s = sinf(a);
    return D2D1_MATRIX_3X2_F{c, s, -s, c, 0, 0};
}
inline D2D1_MATRIX_3X2_F MatScale(float x, float y) {
    return D2D1_MATRIX_3X2_F{x, 0, 0, y, 0, 0};
}
inline D2D1_MATRIX_3X2_F MatMul(const D2D1_MATRIX_3X2_F& a, const D2D1_MATRIX_3X2_F& b) {
    return D2D1_MATRIX_3X2_F{
        a.m11 * b.m11 + a.m12 * b.m21,
        a.m11 * b.m12 + a.m12 * b.m22,
        a.m21 * b.m11 + a.m22 * b.m21,
        a.m21 * b.m12 + a.m22 * b.m22,
        a.dx * b.m11 + a.dy * b.m21 + b.dx,
        a.dx * b.m12 + a.dy * b.m22 + b.dy,
    };
}

const D2D1_MATRIX_3X2_F kIdentity = {1, 0, 0, 1, 0, 0};

}  // namespace

const wchar_t* Renderer::ThemeName(int idx) {
    if (idx < 0 || idx >= kThemeCount) idx = 0;
    return kThemes[idx].name;
}

uint32_t Renderer::ThemeAccentColor(int idx) {
    if (idx < 0 || idx >= kThemeCount) idx = 0;
    return kThemes[idx].accent;
}

uint32_t Renderer::ThemeAccent2Color(int idx) {
    if (idx < 0 || idx >= kThemeCount) idx = 0;
    return kThemes[idx].accent2;
}

D2D1_COLOR_F Renderer::Accent(float a) const {
    return Col(m_accent, a);
}

D2D1_COLOR_F Renderer::Accent2(float a) const {
    return Col(m_accent2, a);
}

bool Renderer::BuildSvgGeometry(const wchar_t* d, ComPtr<ID2D1PathGeometry>& out) {
    if (FAILED(m_factory->CreatePathGeometry(out.Put()))) return false;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(out->Open(sink.Put()))) return false;
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    if (!ParseSvgPath(d, sink.Get())) return false;
    return SUCCEEDED(sink->Close());
}

bool Renderer::BuildGlyphGeometries() {
    for (int i = 0; i < (int)CursorKind::Count; ++i) {
        const SvgCursorDef& def = kSvgCursors[i];
        GlyphGeo& g = m_glyphs[i];
        if (def.outer && !BuildSvgGeometry(def.outer, g.outer)) return false;
        if (def.inner && !BuildSvgGeometry(def.inner, g.inner)) return false;
        if (def.core && !BuildSvgGeometry(def.core, g.core)) return false;
        if (def.spin && !BuildSvgGeometry(def.spin, g.spin)) return false;
        g.spinCx = def.spinCx;
        g.spinCy = def.spinCy;
        if (def.core) {
            if (def.hole) {
                std::wstring combined = std::wstring(def.core) + L" " + def.hole;
                if (!BuildSvgGeometry(combined.c_str(), g.fill)) return false;
            } else {
                if (!BuildSvgGeometry(def.core, g.fill)) return false;
            }
        }
    }
    return true;
}

bool Renderer::BuildShapeGeometries() {
    auto openSink = [&](ComPtr<ID2D1PathGeometry>& geo, ComPtr<ID2D1GeometrySink>& sink) -> bool {
        if (FAILED(m_factory->CreatePathGeometry(geo.Put()))) return false;
        if (FAILED(geo->Open(sink.Put()))) return false;
        sink->SetFillMode(D2D1_FILL_MODE_WINDING);
        return true;
    };

    // Concave four-point sparkle.
    {
        ComPtr<ID2D1GeometrySink> sink;
        if (!openSink(m_star4, sink)) return false;
        D2D1_POINT_2F p0{0.0f, -1.0f};
        sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_FILLED);
        for (int i = 0; i < 4; ++i) {
            const float a1 = -1.5707963f + (float)(i + 1) * 1.5707963f;
            const D2D1_POINT_2F p1{cosf(a1), sinf(a1)};
            const D2D1_POINT_2F ctrl{(p0.x + p1.x) * 0.03f, (p0.y + p1.y) * 0.03f};
            sink->AddBezier(D2D1_BEZIER_SEGMENT{ctrl, ctrl, p1});
            p0 = p1;
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return false;
    }

    // Five-point star.
    {
        ComPtr<ID2D1GeometrySink> sink;
        if (!openSink(m_star5, sink)) return false;
        for (int i = 0; i < 10; ++i) {
            const float ang = -1.5707963f + (float)i * 0.62831853f;
            const float r = (i % 2 == 0) ? 1.0f : 0.44f;
            const D2D1_POINT_2F pt{cosf(ang) * r, sinf(ang) * r};
            if (i == 0) sink->BeginFigure(pt, D2D1_FIGURE_BEGIN_FILLED);
            else sink->AddLine(pt);
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return false;
    }

    // Eight-point burst with four long axes and four short diagonals.
    {
        ComPtr<ID2D1GeometrySink> sink;
        if (!openSink(m_star8, sink)) return false;
        for (int i = 0; i < 16; ++i) {
            const float ang = -1.5707963f + (float)i * 0.39269908f;
            float r = 0.16f;
            if (i % 2 == 0) {
                const int spike = i / 2;
                r = (spike % 2 == 0) ? 1.0f : 0.52f;
            }
            const D2D1_POINT_2F pt{cosf(ang) * r, sinf(ang) * r};
            if (i == 0) sink->BeginFigure(pt, D2D1_FIGURE_BEGIN_FILLED);
            else sink->AddLine(pt);
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return false;
    }

    // Petal / leaf.
    {
        ComPtr<ID2D1GeometrySink> sink;
        if (!openSink(m_petal, sink)) return false;
        sink->BeginFigure(D2D1_POINT_2F{0.0f, -1.0f}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddBezier(D2D1_BEZIER_SEGMENT{{0.62f, -0.58f}, {0.62f, 0.58f}, {0.0f, 1.0f}});
        sink->AddBezier(D2D1_BEZIER_SEGMENT{{-0.62f, 0.58f}, {-0.62f, -0.58f}, {0.0f, -1.0f}});
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return false;
    }

    // Rounded heart.
    {
        ComPtr<ID2D1GeometrySink> sink;
        if (!openSink(m_heart, sink)) return false;
        sink->BeginFigure(D2D1_POINT_2F{0.0f, 0.86f}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddBezier(D2D1_BEZIER_SEGMENT{{-0.26f, 0.56f}, {-0.96f, 0.16f}, {-0.96f, -0.34f}});
        sink->AddBezier(D2D1_BEZIER_SEGMENT{{-0.96f, -0.78f}, {-0.52f, -0.93f}, {-0.25f, -0.72f}});
        sink->AddBezier(D2D1_BEZIER_SEGMENT{{-0.09f, -0.60f}, {-0.02f, -0.45f}, {0.0f, -0.30f}});
        sink->AddBezier(D2D1_BEZIER_SEGMENT{{0.02f, -0.45f}, {0.09f, -0.60f}, {0.25f, -0.72f}});
        sink->AddBezier(D2D1_BEZIER_SEGMENT{{0.52f, -0.93f}, {0.96f, -0.78f}, {0.96f, -0.34f}});
        sink->AddBezier(D2D1_BEZIER_SEGMENT{{0.96f, 0.16f}, {0.26f, 0.56f}, {0.0f, 0.86f}});
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return false;
    }

    // Radar wedge (~40 degrees) along +X.
    {
        ComPtr<ID2D1GeometrySink> sink;
        if (!openSink(m_radarWedge, sink)) return false;
        sink->BeginFigure(D2D1_POINT_2F{0.0f, 0.0f}, D2D1_FIGURE_BEGIN_FILLED);
        const float a0 = -0.35f, a1 = 0.35f;
        constexpr int kSteps = 10;
        for (int i = 0; i <= kSteps; ++i) {
            const float a = a0 + (a1 - a0) * (float)i / (float)kSteps;
            sink->AddLine(D2D1_POINT_2F{cosf(a), sinf(a)});
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return false;
    }
    return true;
}

bool Renderer::Init(ID2D1Factory1* factory, IDWriteFactory* dwrite) {
    if (!factory || !dwrite) return false;
    factory->AddRef();
    m_factory.Attach(factory);
    dwrite->AddRef();
    m_dwrite.Attach(dwrite);

    if (!BuildGlyphGeometries()) return false;
    if (!BuildShapeGeometries()) return false;

    D2D1_STROKE_STYLE_PROPERTIES sp{};
    sp.startCap = D2D1_CAP_STYLE_ROUND;
    sp.endCap = D2D1_CAP_STYLE_ROUND;
    sp.dashCap = D2D1_CAP_STYLE_ROUND;
    sp.lineJoin = D2D1_LINE_JOIN_ROUND;
    sp.miterLimit = 10.0f;
    sp.dashStyle = D2D1_DASH_STYLE_SOLID;
    if (FAILED(m_factory->CreateStrokeStyle(&sp, nullptr, 0, m_round.Put()))) return false;

    // "?" glyph for the help cursor badge
    if (SUCCEEDED(m_dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, 10.5f, L"en-us", m_helpFmt.Put()))) {
        m_helpFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_helpFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_helpFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        m_dwrite->CreateTextLayout(L"?", 1, m_helpFmt.Get(), 16.0f, 16.0f, m_helpLayout.Put());
    }

    SetTheme(0);
    return true;
}

bool Renderer::CreateGradientBrush() {
    if (!m_rt) return false;
    m_brGrad.Reset();
    m_brGrad2.Reset();
    auto make = [&](uint32_t rgb, ComPtr<ID2D1RadialGradientBrush>& out) -> bool {
        D2D1_GRADIENT_STOP stops[3] = {
            {0.0f, Col(rgb, 0.90f)},
            {0.55f, Col(rgb, 0.38f)},
            {1.0f, Col(rgb, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> gsc;
        if (FAILED(m_rt->CreateGradientStopCollection(stops, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, gsc.Put())))
            return false;
        D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES rp{};
        rp.center = D2D1_POINT_2F{0, 0};
        rp.gradientOriginOffset = D2D1_POINT_2F{0, 0};
        rp.radiusX = 30.0f;
        rp.radiusY = 30.0f;
        return SUCCEEDED(m_rt->CreateRadialGradientBrush(rp, gsc.Get(), out.Put()));
    };
    return make(m_accent, m_brGrad) && make(m_accent2, m_brGrad2);
}

void Renderer::ApplyEffectPalette(uint32_t primary, uint32_t secondary) {
    primary &= 0xFFFFFFu;
    secondary &= 0xFFFFFFu;
    if (m_palValid && primary == m_palPrimary && secondary == m_palSecondary) return;
    m_palPrimary = primary;
    m_palSecondary = secondary;
    m_palValid = true;
    m_accent = primary;
    m_accent2 = secondary;
    if (m_rt) CreateGradientBrush();
}

bool Renderer::AttachTarget(ID2D1RenderTarget* rt) {
    m_rt = rt;
    m_br.Reset();
    m_brGrad.Reset();
    m_brGrad2.Reset();
    m_palValid = false;
    if (!rt) return true;
    if (FAILED(rt->CreateSolidColorBrush(D2D1_COLOR_F{1, 1, 1, 1}, m_br.Put()))) return false;
    return CreateGradientBrush();
}

void Renderer::SetTheme(int idx) {
    if (idx < 0 || idx >= kThemeCount) idx = 0;
    m_theme = idx;
    m_accent = kThemes[idx].accent;
    m_accent2 = kThemes[idx].accent2;
    m_fill = kThemes[idx].fill;
    m_stroke = kThemes[idx].stroke;
    m_ptrOuterCol = kThemes[idx].ptrOuter;
    m_ptrInnerCol = kThemes[idx].ptrInner;
    m_palValid = false;
    if (m_rt) CreateGradientBrush();
}

void Renderer::DrawStar(D2D1_POINT_2F c, float radius, float rotation, int kind, uint32_t rgb, float alpha) {
    if (!m_rt || !m_br || alpha <= 0.002f || radius <= 0.08f) return;
    ID2D1PathGeometry* geo = kind == 5 ? m_star5.Get() : (kind == 8 ? m_star8.Get() : m_star4.Get());
    if (!geo) return;
    const float a = Clampf(alpha, 0.0f, 1.0f);
    if (radius >= 4.0f) {
        ID2D1RadialGradientBrush* grad = (rgb == m_accent2 ? m_brGrad2.Get() : m_brGrad.Get());
        if (grad) {
            const float hr = radius * 2.15f;
            grad->SetCenter(c);
            grad->SetRadiusX(hr);
            grad->SetRadiusY(hr);
            grad->SetOpacity(Clampf(0.26f * a, 0.0f, 1.0f));
            m_rt->FillEllipse(D2D1_ELLIPSE{c, hr, hr}, grad);
        }
    }
    const float rimW = fmaxf(0.55f, radius * 0.085f);
    const D2D1_MATRIX_3X2_F xf = MatMul(MatMul(MatRotate(rotation), MatScale(radius, radius)), MatTranslate(c.x, c.y));
    m_rt->SetTransform(xf);
    m_br->SetColor(Col(Darken(rgb, 0.55f), a * 0.40f));
    m_rt->DrawGeometry(geo, m_br.Get(), rimW / radius, m_round.Get());
    m_br->SetColor(Col(rgb, a));
    m_rt->FillGeometry(geo, m_br.Get());
    const float coreK = kind == 5 ? 0.44f : (kind == 8 ? 0.36f : 0.40f);
    m_rt->SetTransform(MatMul(MatMul(MatRotate(rotation), MatScale(radius * coreK, radius * coreK)), MatTranslate(c.x, c.y)));
    m_br->SetColor(Col(0xFFFFFF, a * 0.95f));
    m_rt->FillGeometry(geo, m_br.Get());
    m_rt->SetTransform(kIdentity);
}

void Renderer::DrawGlowOrb(D2D1_POINT_2F c, float radius, uint32_t rgb, float alpha) {
    if (!m_rt || !m_br || alpha <= 0.002f || radius <= 0.05f) return;
    const float a = Clampf(alpha, 0.0f, 1.0f);
    ID2D1RadialGradientBrush* grad = (rgb == m_accent2 ? m_brGrad2.Get() : m_brGrad.Get());
    if (grad) {
        const float hr = radius * 2.25f;
        grad->SetCenter(c);
        grad->SetRadiusX(hr);
        grad->SetRadiusY(hr);
        grad->SetOpacity(Clampf(0.46f * a, 0.0f, 1.0f));
        m_rt->FillEllipse(D2D1_ELLIPSE{c, hr, hr}, grad);
    }
    m_br->SetColor(Col(rgb, a * 0.55f));
    m_rt->FillEllipse(D2D1_ELLIPSE{c, radius * 0.55f, radius * 0.55f}, m_br.Get());
    m_br->SetColor(Col(0xFFFFFF, a * 0.90f));
    m_rt->FillEllipse(D2D1_ELLIPSE{c, fmaxf(0.7f, radius * 0.26f), fmaxf(0.7f, radius * 0.26f)}, m_br.Get());
}

void Renderer::DrawPetal(D2D1_POINT_2F c, float radius, float rotation, uint32_t rgb, float alpha) {
    if (!m_rt || !m_br || !m_petal || alpha <= 0.002f || radius <= 0.08f) return;
    const float a = Clampf(alpha, 0.0f, 1.0f);
    const D2D1_MATRIX_3X2_F xf = MatMul(MatMul(MatRotate(rotation), MatScale(radius, radius)), MatTranslate(c.x, c.y));
    m_rt->SetTransform(xf);
    m_br->SetColor(Col(Darken(rgb, 0.58f), a * 0.35f));
    m_rt->DrawGeometry(m_petal.Get(), m_br.Get(), fmaxf(0.55f, radius * 0.075f) / radius, m_round.Get());
    m_br->SetColor(Col(rgb, a));
    m_rt->FillGeometry(m_petal.Get(), m_br.Get());
    m_rt->SetTransform(kIdentity);
    const float cs = cosf(rotation), sn = sinf(rotation);
    auto pt = [&](float lx, float ly) {
        const float rx = lx * cs - ly * sn;
        const float ry = lx * sn + ly * cs;
        return D2D1_POINT_2F{c.x + rx * radius, c.y + ry * radius};
    };
    m_br->SetColor(Col(0xFFFFFF, a * 0.50f));
    m_rt->DrawLine(pt(0.0f, -0.78f), pt(0.0f, 0.78f), m_br.Get(), fmaxf(0.55f, radius * 0.075f), m_round.Get());
}

void Renderer::DrawHeart(D2D1_POINT_2F c, float radius, float rotation, uint32_t rgb, float alpha) {
    if (!m_rt || !m_br || !m_heart || alpha <= 0.002f || radius <= 0.08f) return;
    const float a = Clampf(alpha, 0.0f, 1.0f);
    const D2D1_MATRIX_3X2_F xf = MatMul(MatMul(MatRotate(rotation), MatScale(radius, radius)), MatTranslate(c.x, c.y));
    m_rt->SetTransform(xf);
    m_br->SetColor(Col(Darken(rgb, 0.58f), a * 0.38f));
    m_rt->DrawGeometry(m_heart.Get(), m_br.Get(), fmaxf(0.55f, radius * 0.080f) / radius, m_round.Get());
    m_br->SetColor(Col(rgb, a));
    m_rt->FillGeometry(m_heart.Get(), m_br.Get());
    m_rt->SetTransform(kIdentity);
    const float cs = cosf(rotation), sn = sinf(rotation);
    auto pt = [&](float lx, float ly) {
        const float rx = lx * cs - ly * sn;
        const float ry = lx * sn + ly * cs;
        return D2D1_POINT_2F{c.x + rx * radius, c.y + ry * radius};
    };
    m_br->SetColor(Col(0xFFFFFF, a * 0.55f));
    m_rt->FillEllipse(D2D1_ELLIPSE{pt(-0.34f, -0.36f), radius * 0.16f, radius * 0.11f}, m_br.Get());
}

void Renderer::DrawSnowflake(D2D1_POINT_2F c, float radius, float rotation, uint32_t rgb, float alpha) {
    if (!m_rt || !m_br || alpha <= 0.002f || radius <= 0.08f) return;
    const float a = Clampf(alpha, 0.0f, 1.0f);
    const float w = fmaxf(0.75f, radius * 0.14f);
    m_br->SetColor(Col(Darken(rgb, 0.55f), a * 0.35f));
    auto drawFlake = [&](const D2D1_COLOR_F& col, float width) {
        m_br->SetColor(col);
        for (int k = 0; k < 6; ++k) {
            const float ang = rotation + (float)k * 1.0471976f;
            const float ca = cosf(ang), sa = sinf(ang);
            const D2D1_POINT_2F tip{c.x + ca * radius, c.y + sa * radius};
            m_rt->DrawLine(c, tip, m_br.Get(), width, m_round.Get());
            for (float frac : {0.56f, 0.80f}) {
                const float bx = c.x + ca * radius * frac;
                const float by = c.y + sa * radius * frac;
                const float blen = radius * (frac < 0.7f ? 0.30f : 0.23f);
                for (float side : {-1.0f, 1.0f}) {
                    const float ba = ang + side * 0.95f;
                    m_rt->DrawLine(D2D1_POINT_2F{bx, by},
                                   D2D1_POINT_2F{bx + cosf(ba) * blen, by + sinf(ba) * blen}, m_br.Get(), width * 0.78f,
                                   m_round.Get());
                }
            }
        }
    };
    drawFlake(Col(Darken(rgb, 0.55f), a * 0.32f), w + 1.1f);
    drawFlake(Col(rgb, a), w);
    m_br->SetColor(Col(0xFFFFFF, a * 0.90f));
    m_rt->FillEllipse(D2D1_ELLIPSE{c, fmaxf(0.7f, radius * 0.18f), fmaxf(0.7f, radius * 0.18f)}, m_br.Get());
}

void Renderer::DrawConfetti(D2D1_POINT_2F c, float radius, float rotation, uint32_t rgb, float alpha) {
    if (!m_rt || !m_br || alpha <= 0.002f || radius <= 0.05f) return;
    const float a = Clampf(alpha, 0.0f, 1.0f);
    m_rt->SetTransform(MatMul(MatRotate(rotation), MatTranslate(c.x, c.y)));
    const float hw = radius * 1.05f;
    const float hh = radius * 0.62f;
    const float cr = fminf(hw, hh) * 0.35f;
    D2D1_ROUNDED_RECT rrc{{-hw, -hh, hw, hh}, cr, cr};
    m_br->SetColor(Col(Darken(rgb, 0.55f), a * 0.36f));
    m_rt->DrawRoundedRectangle(rrc, m_br.Get(), 0.8f / fmaxf(radius, 1.0f), m_round.Get());
    m_br->SetColor(Col(rgb, a));
    m_rt->FillRoundedRectangle(rrc, m_br.Get());
    m_br->SetColor(Col(0xFFFFFF, a * 0.45f));
    m_rt->DrawLine(D2D1_POINT_2F{-hw * 0.65f, 0.0f}, D2D1_POINT_2F{hw * 0.65f, 0.0f}, m_br.Get(),
                   fmaxf(0.55f, radius * 0.22f), m_round.Get());
    m_rt->SetTransform(kIdentity);
}

void Renderer::DrawArrowArt(D2D1_POINT_2F p, float press, float dragStretch, float stretchAngle, float rotation,
                            bool shadow, float alpha) {
    (void)shadow;  // E style is pure flat 2D: no drop shadow, no hairline edge
    const GlyphGeo& g = m_glyphs[(int)CursorKind::Arrow];
    if (!g.outer || !g.inner) return;
    D2D1_MATRIX_3X2_F local = kIdentity;
    if (dragStretch > 0.01f) {
        local = MatMul(MatRotate(-stretchAngle), MatScale(1.0f + 0.13f * dragStretch, 1.0f - 0.08f * dragStretch));
        local = MatMul(local, MatRotate(stretchAngle));
    }
    if (fabsf(rotation) > 0.0001f) local = MatMul(MatRotate(rotation), local);
    // Local (0,0) is the arrow tip/hotspot, so every transform above keeps the tip fixed at p.
    const D2D1_MATRIX_3X2_F m = MatMul(MatMul(MatScale(press, press), local), MatTranslate(p.x, p.y));
    m_rt->SetTransform(m);
    m_br->SetColor(Col(m_ptrOuterCol, alpha));
    m_rt->FillGeometry(g.outer.Get(), m_br.Get());
    m_br->SetColor(Col(m_ptrInnerCol, alpha));
    m_rt->FillGeometry(g.inner.Get(), m_br.Get());
    m_rt->SetTransform(kIdentity);
}

HCURSOR Renderer::CreateThemedArrowCursor(int theme, int pixelSize, float scale) {
    if (!m_factory || pixelSize < 8 || pixelSize > 256) return nullptr;
    if (scale < 0.5f) scale = 0.5f;
    const float padDip = 4.0f;
    const float padPx = padDip * scale;
    if (padPx + 22.0f * scale > (float)pixelSize) return nullptr;
    SetTheme(theme);

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = pixelSize;
    bi.bV5Height = -pixelSize;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    HDC screen = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP color = screen ? CreateDIBSection(screen, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    HDC mem = screen ? CreateCompatibleDC(screen) : nullptr;
    if (screen) ReleaseDC(nullptr, screen);
    if (!color || !bits || !mem) {
        if (color) DeleteObject(color);
        if (mem) DeleteDC(mem);
        return nullptr;
    }
    HGDIOBJ oldBmp = SelectObject(mem, color);

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f * scale,
        96.0f * scale);
    ComPtr<ID2D1DCRenderTarget> rt;
    HRESULT hr = m_factory->CreateDCRenderTarget(&props, rt.Put());
    RECT rc{0, 0, pixelSize, pixelSize};
    if (SUCCEEDED(hr)) hr = rt->BindDC(mem, &rc);
    if (SUCCEEDED(hr) && AttachTarget(rt.Get())) {
        rt->BeginDraw();
        rt->SetTransform(kIdentity);
        rt->Clear(D2D1_COLOR_F{0, 0, 0, 0});
        DrawArrowArt(D2D1_POINT_2F{padDip, padDip}, 1.0f, 0.0f, 0.0f, 0.0f, true, 1.0f);
        hr = rt->EndDraw();
        AttachTarget(nullptr);
    } else {
        hr = E_FAIL;
        AttachTarget(nullptr);
    }
    rt.Reset();
    GdiFlush();
    SelectObject(mem, oldBmp);
    DeleteDC(mem);
    if (FAILED(hr)) {
        DeleteObject(color);
        return nullptr;
    }

    const size_t maskStride = ((size_t)pixelSize + 15) / 16 * 2;
    std::vector<uint8_t> mask(maskStride * (size_t)pixelSize, 0);
    const uint8_t* px = (const uint8_t*)bits;
    for (int y = 0; y < pixelSize; ++y) {
        for (int x = 0; x < pixelSize; ++x) {
            if (px[((size_t)y * pixelSize + x) * 4 + 3] == 0)
                mask[(size_t)y * maskStride + x / 8] |= (uint8_t)(0x80u >> (x % 8));
        }
    }
    HBITMAP hMask = CreateBitmap(pixelSize, pixelSize, 1, 1, mask.data());
    if (!hMask) {
        DeleteObject(color);
        return nullptr;
    }
    ICONINFO ii{};
    ii.fIcon = FALSE;
    ii.xHotspot = (DWORD)lroundf(padPx);
    ii.yHotspot = (DWORD)lroundf(padPx);
    ii.hbmMask = hMask;
    ii.hbmColor = color;
    HCURSOR cur = (HCURSOR)CreateIconIndirect(&ii);
    DeleteObject(hMask);
    DeleteObject(color);
    return cur;
}

void Renderer::DrawGlyph(CursorKind kind, D2D1_POINT_2F p, float press, float timeSec, float alpha) {
    if (!m_rt || !m_br || kind == CursorKind::None || kind == CursorKind::Arrow) return;
    const int ki = (int)kind;
    if (ki < 0 || ki >= (int)CursorKind::Count) return;
    const GlyphGeo& g = m_glyphs[ki];
    const D2D1_COLOR_F outerCol = Col(m_ptrOuterCol, alpha);
    const D2D1_COLOR_F innerCol = Col(m_ptrInnerCol, alpha);
    const D2D1_MATRIX_3X2_F base = MatMul(MatScale(press, press), MatTranslate(p.x, p.y));

    // Companion arrow drawn inside AppStarting / Help (same SVG geometry as the Arrow cursor).
    if (g.outer && g.inner) {
        m_rt->SetTransform(base);
        m_br->SetColor(outerCol);
        m_rt->FillGeometry(g.outer.Get(), m_br.Get());
        m_br->SetColor(innerCol);
        m_rt->FillGeometry(g.inner.Get(), m_br.Get());
    }

    auto spinTransform = [&]() -> D2D1_MATRIX_3X2_F {
        const float angle = timeSec * 4.2f;
        return MatMul(MatMul(MatMul(MatTranslate(-g.spinCx, -g.spinCy), MatRotate(angle)), MatTranslate(g.spinCx, g.spinCy)), base);
    };

    if (g.core || g.spin) {
        // 1) white sticker base: fill + 3.8 DIP round stroke (= 1.9 DIP visible rim)
        m_br->SetColor(outerCol);
        if (g.core) {
            m_rt->SetTransform(base);
            m_rt->FillGeometry(g.core.Get(), m_br.Get());
            m_rt->DrawGeometry(g.core.Get(), m_br.Get(), kGlyphRim, m_round.Get());
        }
        if (g.spin) {
            m_rt->SetTransform(spinTransform());
            m_rt->FillGeometry(g.spin.Get(), m_br.Get());
            m_rt->DrawGeometry(g.spin.Get(), m_br.Get(), kGlyphRim, m_round.Get());
        }
        // 2) theme colour fill
        m_br->SetColor(innerCol);
        if (g.fill) {
            m_rt->SetTransform(base);
            m_rt->FillGeometry(g.fill.Get(), m_br.Get());
        }
        if (g.spin) {
            m_rt->SetTransform(spinTransform());
            m_rt->FillGeometry(g.spin.Get(), m_br.Get());
        }
    }

    if (kind == CursorKind::Help && m_helpLayout) {
        m_rt->SetTransform(base);
        m_br->SetColor(outerCol);
        m_rt->DrawTextLayout(D2D1_POINT_2F{20.8f - 8.0f, 15.8f - 8.0f}, m_helpLayout.Get(), m_br.Get(),
                             D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    m_rt->SetTransform(kIdentity);
}
void Renderer::DrawScene(const CursorEngine& eng, const EngineInput& in, const DrawCtx& dc) {
    if (!m_rt || !m_br) return;
    if (dc.nativeMode) return;
    if (in.theme != m_theme) SetTheme(in.theme);
    if (in.customPalette)
        ApplyEffectPalette(in.effectPrimary, in.effectSecondary);
    else
        ApplyEffectPalette(kThemes[m_theme].accent, kThemes[m_theme].accent2);

    const float sc = dc.scale > 0.1f ? dc.scale : 1.0f;
    auto toDip = [&](Vec2f q) -> D2D1_POINT_2F {
        return D2D1_POINT_2F{(q.x - dc.winX) / sc + dc.originX, (q.y - dc.winY) / sc + dc.originY};
    };
    auto fxColor = [&](int k, float alpha) -> D2D1_COLOR_F {
        if (k == 0 || k == 3) return Accent(alpha);
        if (k == 1 || k == 4) return Accent2(alpha);
        return Col(0xFFFFFF, alpha);
    };
    const CursorKind kind = dc.kind;
    const bool isArrow = (kind == CursorKind::Arrow);
    const D2D1_POINT_2F p = toDip(eng.TargetPos());

    const float fxDim = 1.0f - 0.90f * Clampf(eng.EffectDim(), 0.0f, 1.0f);
    const float intA = (in.intensity == EffectIntensity::Gentle ? 0.84f
                        : (in.intensity == EffectIntensity::Bold ? 1.16f : 1.0f)) * fxDim;
    const float intSize = in.intensity == EffectIntensity::Gentle ? 0.90f
                          : (in.intensity == EffectIntensity::Bold ? 1.12f : 1.0f);
    const float animT = eng.AnimTime();

    float focusOpen = 0.0f, focusOp = 0.0f;
    if (eng.FocusActive()) {
        focusOpen = Clampf(eng.FocusOpen(), 0.0f, 1.0f);
        focusOp = Clampf(eng.FocusOpacity(), 0.0f, 1.0f);
    }
    const float focusK = focusOpen * focusOp;
    const float focusAtten = 1.0f - 0.60f * focusOp;

    // 1. Glow halo, styled by GlowStyle. Level envelope makes disabling fade instead of cut.
    const float glowLevel = Clampf(eng.GlowLevel(), 0.0f, 1.0f);
    if (glowLevel > 0.002f && m_brGrad) {
        const float pulse = Clampf(eng.GlowPulse(), 0.0f, 1.0f);
        const float speedK = Clampf((eng.Speed() - 350.0f) / 900.0f, 0.0f, 1.0f);
        const float aEnv = glowLevel * intA * focusAtten;
        if (in.glowStyle == GlowStyle::Soft) {
            const float r = 36.0f * (0.65f + 0.35f * pulse) + 14.0f * speedK;
            m_brGrad->SetCenter(p);
            m_brGrad->SetRadiusX(r);
            m_brGrad->SetRadiusY(r);
            m_brGrad->SetOpacity((0.50f * pulse + 0.30f + 0.16f * speedK) * aEnv);
            m_rt->FillEllipse(D2D1_ELLIPSE{p, r, r}, m_brGrad.Get());
        } else if (in.glowStyle == GlowStyle::Pulse) {
            const float r = 20.0f + 9.0f * pulse + 8.0f * speedK;
            m_brGrad->SetCenter(p);
            m_brGrad->SetRadiusX(r * 1.55f);
            m_brGrad->SetRadiusY(r * 1.55f);
            m_brGrad->SetOpacity((0.26f * pulse + 0.18f + 0.10f * speedK) * aEnv);
            m_rt->FillEllipse(D2D1_ELLIPSE{p, r * 1.55f, r * 1.55f}, m_brGrad.Get());
            m_br->SetColor(Accent(Clampf((0.42f + 0.30f * pulse) * aEnv, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, r, r}, m_br.Get(), 1.6f, m_round.Get());
            const float r2 = r * 0.64f;
            m_br->SetColor(Accent2(Clampf((0.28f + 0.24f * (1.0f - pulse * 0.5f)) * aEnv, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, r2, r2}, m_br.Get(), 1.2f, m_round.Get());
        } else if (in.glowStyle == GlowStyle::Starlight) {
            const float r = 31.0f * (0.68f + 0.32f * pulse) + 10.0f * speedK;
            m_brGrad->SetCenter(p);
            m_brGrad->SetRadiusX(r);
            m_brGrad->SetRadiusY(r);
            m_brGrad->SetOpacity((0.34f * pulse + 0.16f + 0.12f * speedK) * aEnv);
            m_rt->FillEllipse(D2D1_ELLIPSE{p, r, r}, m_brGrad.Get());
            const float orbit = 24.0f + 5.0f * pulse + 4.0f * speedK;
            m_br->SetColor(Accent(Clampf(0.22f * aEnv, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, orbit, orbit}, m_br.Get(), 1.2f, m_round.Get());
            for (int i = 0; i < 6; ++i) {
                const float ang = (float)i * 1.0471976f + animT * 0.24f;
                const float tw = 0.65f + 0.35f * sinf(animT * 3.0f + (float)i * 1.6f);
                const int sk = (i % 2) ? 5 : 4;
                const float sr = (sk == 5 ? 5.6f : 4.6f) * (0.88f + 0.14f * tw);
                const uint32_t rgb = (i % 2) ? m_accent2 : m_accent;
                const D2D1_POINT_2F sp{p.x + cosf(ang) * orbit, p.y + sinf(ang) * orbit};
                DrawStar(sp, sr, ang + animT * (sk == 4 ? 0.25f : -0.18f) + (float)i, sk, rgb,
                         Clampf((0.58f + 0.38f * tw) * aEnv, 0.0f, 1.0f));
            }
        } else if (in.glowStyle == GlowStyle::Aurora) {
            if (m_brGrad2) {
                const float r1 = 38.0f + 6.0f * sinf(animT * 0.8f) + 10.0f * speedK;
                D2D1_POINT_2F c1{p.x + 4.0f * sinf(animT * 0.55f), p.y + 3.0f * cosf(animT * 0.47f)};
                m_brGrad->SetCenter(c1);
                m_brGrad->SetRadiusX(r1);
                m_brGrad->SetRadiusY(r1);
                m_brGrad->SetOpacity((0.44f * pulse + 0.12f + 0.08f * speedK) * aEnv);
                m_rt->FillEllipse(D2D1_ELLIPSE{c1, r1, r1}, m_brGrad.Get());
                const float r2 = 32.0f + 6.0f * sinf(animT * 0.67f + 1.2f) + 8.0f * speedK;
                D2D1_POINT_2F c2{p.x - 5.0f * sinf(animT * 0.48f + 0.8f), p.y + 4.0f * sinf(animT * 0.62f)};
                m_brGrad2->SetCenter(c2);
                m_brGrad2->SetRadiusX(r2);
                m_brGrad2->SetRadiusY(r2);
                m_brGrad2->SetOpacity((0.36f * pulse + 0.10f + 0.06f * speedK) * aEnv);
                m_rt->FillEllipse(D2D1_ELLIPSE{c2, r2, r2}, m_brGrad2.Get());
            } else {
                m_brGrad->SetCenter(p);
                m_brGrad->SetRadiusX(36.0f);
                m_brGrad->SetRadiusY(36.0f);
                m_brGrad->SetOpacity(0.45f * aEnv);
                m_rt->FillEllipse(D2D1_ELLIPSE{p, 36.0f, 36.0f}, m_brGrad.Get());
            }
        } else if (in.glowStyle == GlowStyle::Corona) {
            const float r = 30.0f + 9.0f * pulse + 10.0f * speedK;
            m_brGrad->SetCenter(p);
            m_brGrad->SetRadiusX(r);
            m_brGrad->SetRadiusY(r);
            m_brGrad->SetOpacity((0.34f * pulse + 0.12f + 0.10f * speedK) * aEnv);
            m_rt->FillEllipse(D2D1_ELLIPSE{p, r, r}, m_brGrad.Get());
            const int rays = 14;
            const float baseRot = animT * 0.22f;
            for (int i = 0; i < rays; ++i) {
                const float ang = baseRot + (float)i * 6.2831853f / (float)rays;
                const float mod = 0.55f + 0.45f * sinf(animT * 1.9f + (float)i * 1.3f);
                const float len = ((i % 2) ? (17.0f + 9.0f * mod) : (26.0f + 11.0f * mod)) * (0.9f + 0.22f * pulse);
                const float r0 = 6.0f + 3.0f * pulse;
                const float ca = cosf(ang), sa = sinf(ang);
                const D2D1_POINT_2F p0{p.x + ca * r0, p.y + sa * r0};
                const D2D1_POINT_2F p1{p.x + ca * (r0 + len), p.y + sa * (r0 + len)};
                m_br->SetColor(Accent2(Clampf(0.20f * aEnv, 0.0f, 1.0f)));
                m_rt->DrawLine(p0, p1, m_br.Get(), 4.2f + 1.2f * pulse, m_round.Get());
                const bool whiteRay = (i % 3) == 0;
                m_br->SetColor(whiteRay ? Col(0xFFFFFF, Clampf(0.50f * aEnv, 0.0f, 1.0f))
                                        : Col((i % 2) ? m_accent2 : m_accent, Clampf(0.62f * aEnv, 0.0f, 1.0f)));
                m_rt->DrawLine(p0, p1, m_br.Get(), whiteRay ? 1.1f : 1.6f, m_round.Get());
            }
        } else if (in.glowStyle == GlowStyle::Orbit) {
            const float r = 24.0f + 6.0f * pulse + 6.0f * speedK;
            m_brGrad->SetCenter(p);
            m_brGrad->SetRadiusX(r);
            m_brGrad->SetRadiusY(r);
            m_brGrad->SetOpacity((0.28f * pulse + 0.12f + 0.08f * speedK) * aEnv);
            m_rt->FillEllipse(D2D1_ELLIPSE{p, r, r}, m_brGrad.Get());
            auto orbit = [&](float phase, float rotSpeed, uint32_t rgb, float rx, float ry, bool backward) {
                const float rot = animT * rotSpeed + phase;
                const float cs = cosf(rot), sn = sinf(rot);
                m_rt->SetTransform(MatMul(MatRotate(rot), MatTranslate(p.x, p.y)));
                m_br->SetColor(Col(rgb, Clampf(0.24f * aEnv, 0.0f, 1.0f)));
                m_rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{0.0f, 0.0f}, rx, ry}, m_br.Get(), 1.2f, m_round.Get());
                m_rt->SetTransform(kIdentity);
                for (int si = 0; si < 2; ++si) {
                    const float dir = backward ? -1.0f : 1.0f;
                    const float ang = animT * dir * (1.05f + 0.30f * (float)si) + phase + (float)si * 3.1415927f;
                    const float lx = rx * cosf(ang), ly = ry * sinf(ang);
                    const D2D1_POINT_2F q{p.x + lx * cs - ly * sn, p.y + lx * sn + ly * cs};
                    const float ta = ang - dir * 0.34f;
                    const float tlx = rx * cosf(ta), tly = ry * sinf(ta);
                    const D2D1_POINT_2F t{p.x + tlx * cs - tly * sn, p.y + tlx * sn + tly * cs};
                    const float tw = 0.68f + 0.32f * sinf(animT * 2.8f + (float)si * 1.9f + phase);
                    m_br->SetColor(Col(rgb, Clampf(0.36f * aEnv * tw, 0.0f, 1.0f)));
                    m_rt->DrawLine(t, q, m_br.Get(), 2.2f, m_round.Get());
                    DrawStar(q, 4.4f + 0.8f * tw, rot + ang, (si % 2) ? 5 : 4, rgb,
                             Clampf(aEnv * (0.55f + 0.40f * tw), 0.0f, 1.0f));
                }
            };
            orbit(0.0f, 0.35f, m_accent, 29.0f, 12.0f, false);
            orbit(1.25f, -0.28f, m_accent2, 25.0f, 10.5f, true);
        } else if (in.glowStyle == GlowStyle::Wave) {
            const float r = 26.0f + 6.0f * pulse + 6.0f * speedK;
            m_brGrad->SetCenter(p);
            m_brGrad->SetRadiusX(r);
            m_brGrad->SetRadiusY(r);
            m_brGrad->SetOpacity((0.26f * pulse + 0.10f + 0.08f * speedK) * aEnv);
            m_rt->FillEllipse(D2D1_ELLIPSE{p, r, r}, m_brGrad.Get());
            for (int i = 0; i < 3; ++i) {
                float ph = fmodf(animT * 0.72f + (float)i / 3.0f, 1.0f);
                if (ph < 0.0f) ph += 1.0f;
                const float rad = 8.0f + ph * 30.0f;
                const float al = (1.0f - ph) * Clampf(ph / 0.12f, 0.0f, 1.0f) * 0.75f * aEnv;
                m_br->SetColor((i % 2) ? Accent2(Clampf(al, 0.0f, 1.0f)) : Accent(Clampf(al, 0.0f, 1.0f)));
                m_rt->DrawEllipse(D2D1_ELLIPSE{p, rad, rad}, m_br.Get(), Lerpf(2.2f, 0.9f, ph), m_round.Get());
            }
        } else if (in.glowStyle == GlowStyle::Hex) {
            const float r = 28.0f + 6.0f * pulse + 6.0f * speedK;
            m_brGrad->SetCenter(p);
            m_brGrad->SetRadiusX(r);
            m_brGrad->SetRadiusY(r);
            m_brGrad->SetOpacity((0.28f * pulse + 0.10f + 0.08f * speedK) * aEnv);
            m_rt->FillEllipse(D2D1_ELLIPSE{p, r, r}, m_brGrad.Get());
            auto hex = [&](float hr, float rot, uint32_t rgb, float alpha, float width) {
                m_br->SetColor(Col(rgb, Clampf(alpha, 0.0f, 1.0f)));
                D2D1_POINT_2F prev{};
                for (int k = 0; k <= 6; ++k) {
                    const float ang = rot + (float)k * 1.0471976f;
                    const D2D1_POINT_2F pt{p.x + cosf(ang) * hr, p.y + sinf(ang) * hr};
                    if (k > 0) m_rt->DrawLine(prev, pt, m_br.Get(), width, m_round.Get());
                    prev = pt;
                }
            };
            hex(24.0f + 4.0f * pulse, animT * 0.15f, m_accent, 0.52f * aEnv, 1.6f);
            hex(15.0f + 2.0f * pulse, -animT * 0.12f + 0.3f, m_accent2, 0.38f * aEnv, 1.2f);
            for (int k = 0; k < 6; ++k) {
                const float ang = animT * 0.15f + (float)k * 1.0471976f;
                const float tw = 0.60f + 0.40f * sinf(animT * 2.5f + (float)k * 1.4f);
                const float hr = 24.0f + 4.0f * pulse;
                const D2D1_POINT_2F q{p.x + cosf(ang) * hr, p.y + sinf(ang) * hr};
                m_br->SetColor(Col((k % 2) ? m_accent2 : m_accent, Clampf(0.85f * aEnv * tw, 0.0f, 1.0f)));
                const float dr = 1.9f + 0.9f * tw;
                m_rt->FillEllipse(D2D1_ELLIPSE{q, dr, dr}, m_br.Get());
                m_br->SetColor(Col(0xFFFFFF, Clampf(0.70f * aEnv * tw, 0.0f, 1.0f)));
                m_rt->FillEllipse(D2D1_ELLIPSE{q, dr * 0.36f, dr * 0.36f}, m_br.Get());
            }
        }
    }

    // 2. Ripples (linear expansion, short fade-in, alpha reaches zero at the end).
    for (const Ripple& rr : eng.Ripples()) {
        if (rr.age < rr.delay) continue;
        const float t = Clampf((rr.age - rr.delay) / rr.life, 0.0f, 1.0f);
        const float fin = Clampf(t / 0.09f, 0.0f, 1.0f);
        const float sizeK = rr.scale * (rr.kind >= 3 ? 1.10f : 1.0f) * intSize;
        const float rad = Lerpf(8.0f, 44.0f, t) * sizeK;
        const float alpha = fin * (1.0f - t) * 0.90f * intA;
        const float w = Lerpf(3.2f, 0.9f, t);
        D2D1_POINT_2F c = toDip(rr.pos);
        m_br->SetColor(fxColor(rr.kind, alpha));
        m_rt->DrawEllipse(D2D1_ELLIPSE{c, rad, rad}, m_br.Get(), w, m_round.Get());
    }

    // 3. Path trails: Flow (tapered two-color line) and Ribbon (two layered bands).
    if (eng.TrailCount() >= 2 && (in.trailStyle == TrailStyle::Flow || in.trailStyle == TrailStyle::Ribbon)) {
        const auto& tr = eng.Trail();
        const float life = in.trailStyle == TrailStyle::Ribbon ? 0.28f : 0.20f;
        if (in.trailStyle == TrailStyle::Flow) {
            for (size_t i = 0; i + 1 < tr.size(); ++i) {
                const float a = Clampf(1.0f - tr[i].age / life, 0.0f, 1.0f);
                const float w = (1.0f + 5.5f * a * a) * intSize;
                const float op = Clampf(0.55f * a * a * intA, 0.0f, 1.0f);
                m_br->SetColor(ColLerp(m_accent, m_accent2, (1.0f - a) * 0.85f, op));
                m_rt->DrawLine(toDip(tr[i].pos), toDip(tr[i + 1].pos), m_br.Get(), w, m_round.Get());
            }
        } else {
            for (size_t i = 0; i + 1 < tr.size(); ++i) {
                const float a = Clampf(1.0f - tr[i].age / life, 0.0f, 1.0f);
                const float head = a * a;
                const D2D1_POINT_2F a0 = toDip(tr[i].pos), a1 = toDip(tr[i + 1].pos);
                m_br->SetColor(ColLerp(m_accent, m_accent2, 0.85f, Clampf(0.26f * head * intA, 0.0f, 1.0f)));
                m_rt->DrawLine(a0, a1, m_br.Get(), (2.0f + 9.0f * a) * intSize, m_round.Get());
                m_br->SetColor(ColLerp(m_accent2, m_accent, 0.80f, Clampf(0.50f * head * intA, 0.0f, 1.0f)));
                m_rt->DrawLine(a0, a1, m_br.Get(), (1.0f + 4.5f * a) * intSize, m_round.Get());
            }
        }
    }

    // 3a. Electric arc trail: deterministic jitter reshaped every ~45 ms.
    if (in.trailStyle == TrailStyle::Arc && eng.TrailCount() >= 2) {
        const auto& tr = eng.Trail();
        const float life = 0.16f;
        const float flick = floorf(animT * 22.0f);
        const size_t count = tr.size() > 64 ? 64 : tr.size();
        const size_t first = tr.size() - count;
        D2D1_POINT_2F pj[64];
        float pa[64];
        for (size_t k = 0; k < count; ++k) {
            const auto& pt = tr[first + k];
            const size_t gi = first + k;
            const float a = Clampf(1.0f - pt.age / life, 0.0f, 1.0f);
            const Vec2f q = pt.pos;
            D2D1_POINT_2F dp = toDip(q);
            float tx = 0.0f, ty = 1.0f;
            if (k + 1 < count) {
                const D2D1_POINT_2F n = toDip(tr[first + k + 1].pos);
                tx = n.x - dp.x;
                ty = n.y - dp.y;
            } else if (k > 0) {
                const D2D1_POINT_2F pr = toDip(tr[first + k - 1].pos);
                tx = dp.x - pr.x;
                ty = dp.y - pr.y;
            }
            const float tl = sqrtf(tx * tx + ty * ty);
            if (tl > 0.001f) {
                tx /= tl;
                ty /= tl;
            } else {
                tx = 0.0f;
                ty = 1.0f;
            }
            const float h1 = sinf((float)gi * 12.9898f + flick * 17.13f);
            const float h2 = sinf((float)gi * 4.1414f + flick * 9.73f + 1.3f);
            const float off = (h1 * 0.78f + h2 * 0.22f) * 4.2f * intSize * (0.35f + 0.65f * a);
            pj[k] = D2D1_POINT_2F{dp.x - ty * off, dp.y + tx * off};
            pa[k] = a;
        }
        for (size_t k = 0; k + 1 < count; ++k) {
            const float a = fminf(pa[k], pa[k + 1]);
            if (a <= 0.01f) continue;
            m_br->SetColor(Accent2(Clampf(0.20f * a * a * intA, 0.0f, 1.0f)));
            m_rt->DrawLine(pj[k], pj[k + 1], m_br.Get(), (4.5f + 2.0f * a) * intSize, m_round.Get());
            m_br->SetColor(ColLerp(m_accent, m_accent2, 0.25f, Clampf(0.62f * a * a * intA, 0.0f, 1.0f)));
            m_rt->DrawLine(pj[k], pj[k + 1], m_br.Get(), (1.7f + 1.0f * a) * intSize, m_round.Get());
            m_br->SetColor(Col(0xFFFFFF, Clampf(0.50f * a * a * intA, 0.0f, 1.0f)));
            m_rt->DrawLine(pj[k], pj[k + 1], m_br.Get(), fmaxf(0.8f, 0.85f * intSize), m_round.Get());
        }
    }

    // 3c. Drag ribbon / tether (drag family).
    if (in.dragInertia && in.dragStyle == DragStyle::Ribbon && eng.DragTrail().size() >= 2) {
        const auto& tr = eng.DragTrail();
        const float life = 0.32f;
        for (size_t i = 0; i + 1 < tr.size(); ++i) {
            const float a = Clampf(1.0f - tr[i].age / life, 0.0f, 1.0f);
            const float taper = a * (0.35f + 0.65f * a);
            const D2D1_POINT_2F a0 = toDip(tr[i].pos), a1 = toDip(tr[i + 1].pos);
            m_br->SetColor(ColLerp(m_accent, m_accent2, 0.85f, Clampf(0.42f * taper * intA, 0.0f, 1.0f)));
            m_rt->DrawLine(a0, a1, m_br.Get(), (2.2f + 8.6f * a) * intSize, m_round.Get());
            m_br->SetColor(ColLerp(m_accent2, m_accent, 0.80f, Clampf(0.72f * taper * intA, 0.0f, 1.0f)));
            m_rt->DrawLine(a0, a1, m_br.Get(), (1.1f + 4.4f * a) * intSize, m_round.Get());
            m_br->SetColor(Col(0xFFFFFF, Clampf(0.30f * a * a * intA, 0.0f, 1.0f)));
            m_rt->DrawLine(a0, a1, m_br.Get(), fmaxf(0.7f, 1.0f * intSize), m_round.Get());
        }
    }
    if (in.dragInertia && in.dragStyle == DragStyle::Tether) {
        const Vec2f tgt = eng.TargetPos();
        const Vec2f lag = eng.LagPos();
        const D2D1_POINT_2F pt = toDip(tgt);
        const D2D1_POINT_2F pl = toDip(lag);
        const float dx = pt.x - pl.x, dy = pt.y - pl.y;
        const float len = sqrtf(dx * dx + dy * dy);
        if (len > 1.5f) {
            const float stretch = Clampf(eng.DragStretch(), 0.0f, 1.0f);
            const float base = eng.Dragging() ? (0.58f + 0.38f * stretch)
                                              : Clampf(stretch / 0.18f, 0.0f, 1.0f) * 0.70f;
            const float alpha = Clampf(base * intA, 0.0f, 1.0f);
            if (alpha > 0.012f) {
                m_br->SetColor(Accent2(Clampf(0.30f * alpha, 0.0f, 1.0f)));
                m_rt->DrawLine(pl, pt, m_br.Get(), 7.5f, m_round.Get());
                m_br->SetColor(Accent(Clampf(0.92f * alpha, 0.0f, 1.0f)));
                m_rt->DrawLine(pl, pt, m_br.Get(), 2.4f, m_round.Get());
                m_br->SetColor(Col(0xFFFFFF, Clampf(0.45f * alpha, 0.0f, 1.0f)));
                m_rt->DrawLine(pl, pt, m_br.Get(), 1.0f, m_round.Get());
                for (int k = 0; k < 4; ++k) {
                    float t = fmodf(animT * 0.85f + (float)k / 4.0f, 1.0f);
                    if (t < 0.0f) t += 1.0f;
                    const D2D1_POINT_2F node{pl.x + dx * t, pl.y + dy * t};
                    const float tw = 0.65f + 0.35f * sinf(animT * 5.0f + (float)k * 2.1f);
                    DrawGlowOrb(node, 3.0f + 0.9f * tw, (k % 2) ? m_accent2 : m_accent, alpha * tw);
                    m_br->SetColor(Col(0xFFFFFF, Clampf(0.75f * alpha * tw, 0.0f, 1.0f)));
                    const float cr = 0.9f + 0.35f * tw;
                    m_rt->FillEllipse(D2D1_ELLIPSE{node, cr, cr}, m_br.Get());
                }
            }
        }
    }

    // 3b. Standalone micro-arc comet (only when the selected trail is off; drains naturally).
    if (!in.trail && in.arc && eng.ArcTrailCount() >= 2) {
        const auto& at = eng.ArcTrail();
        for (size_t i = 0; i + 1 < at.size(); ++i) {
            const float a = Clampf(1.0f - at[i].age / 0.30f, 0.0f, 1.0f);
            const float w = (1.2f + 6.0f * a) * intSize;
            const float op = Clampf(0.26f * a * a * intA, 0.0f, 1.0f);
            m_br->SetColor(ColLerp(m_accent, m_accent2, (1.0f - a) * 0.85f, op));
            m_rt->DrawLine(toDip(at[i].pos), toDip(at[i + 1].pos), m_br.Get(), w, m_round.Get());
        }
    }

    // 4. Drag/afterimage ghosts (explicit styles only; fades in briefly and vanishes at life end).
    for (const Ghost& g : eng.Ghosts()) {
        const float t = Clampf(g.age / g.life, 0.0f, 1.0f);
        const float env = (1.0f - t) * Clampf(t / 0.10f, 0.0f, 1.0f);
        const float alpha = Clampf(g.alpha * env * intA, 0.0f, 1.0f);
        if (alpha <= 0.002f) continue;
        const D2D1_POINT_2F gp = toDip(g.pos);
        if (g.kind == CursorKind::Arrow)
            DrawArrowArt(gp, g.press, 0.0f, 0.0f, g.rotation, true, alpha);
        else
            DrawGlyph(g.kind, gp, g.press, dc.timeSec, alpha);
    }
    m_rt->SetTransform(kIdentity);

    // 5. Styled particles: trail, drag, then click bursts (all under the pointer).
    static const uint8_t kOriginOrder[3] = {0, 2, 1};
    for (int pass = 0; pass < 3; ++pass) {
        const uint8_t wantOrigin = kOriginOrder[pass];
        for (const FxParticle& q : eng.Particles()) {
            if (q.origin != wantOrigin) continue;
            const float t = Clampf(q.age / q.life, 0.0f, 1.0f);
            const float fin = q.fadeIn > 0.0f ? Clampf(q.age / q.fadeIn, 0.0f, 1.0f) : 1.0f;
            const float env = fin * (1.0f - t);
            if (env <= 0.002f) continue;
            const D2D1_POINT_2F qp = toDip(q.pos);
            const uint32_t rgb = q.colorSlot == 0 ? m_accent : (q.colorSlot == 1 ? m_accent2 : 0xFFFFFFu);
            const float alpha = Clampf(env * intA, 0.0f, 1.0f);
            if (q.shape == FxShape::Dot) {
                const float rad = fmaxf(0.7f, q.size * (1.0f - 0.35f * t));
                m_br->SetColor(Col(rgb, alpha));
                m_rt->FillEllipse(D2D1_ELLIPSE{qp, rad, rad}, m_br.Get());
            } else if (q.shape == FxShape::Star4 || q.shape == FxShape::Star5 || q.shape == FxShape::Star8) {
                const int kind = q.shape == FxShape::Star5 ? 5 : (q.shape == FxShape::Star8 ? 8 : 4);
                const float tw = 0.70f + 0.30f * sinf(q.age * 13.5f + q.phase);
                float r = q.size * (0.86f + 0.14f * tw) * (1.0f - 0.22f * t);
                float rot = q.rotation + q.spin * q.age;
                if (kind == 4) {
                    rot += q.age * 1.4f;
                } else if (kind == 5) {
                    rot += sinf(q.age * 3.8f + q.phase) * 0.28f;
                } else {
                    rot += q.age * 0.85f;
                    r *= 1.0f + 0.10f * sinf(q.age * 9.0f + q.phase);
                }
                DrawStar(qp, r, rot, kind, rgb, Clampf(alpha * (0.72f + 0.28f * tw), 0.0f, 1.0f));
            } else if (q.shape == FxShape::Streak) {
                const float sp = sqrtf(q.vel.x * q.vel.x + q.vel.y * q.vel.y);
                const float ang = sp > 1.0f ? atan2f(q.vel.y, q.vel.x) : 0.0f;
                const float len = q.size * 1.25f + fminf(7.0f, (sp / sc) * 0.012f);
                const float dx = cosf(ang) * len, dy = sinf(ang) * len;
                m_br->SetColor(Col(rgb, alpha));
                m_rt->DrawLine(D2D1_POINT_2F{qp.x - dx, qp.y - dy}, D2D1_POINT_2F{qp.x + dx, qp.y + dy}, m_br.Get(),
                               fmaxf(0.9f, q.size * 0.58f), m_round.Get());
            } else if (q.shape == FxShape::Bubble) {
                const float r = q.size * (0.78f + 0.32f * t);
                m_br->SetColor(Col(rgb, alpha * 0.88f));
                m_rt->DrawEllipse(D2D1_ELLIPSE{qp, r, r}, m_br.Get(), fmaxf(1.0f, q.size * 0.20f), m_round.Get());
                m_br->SetColor(Col(0xFFFFFF, alpha * 0.58f));
                m_rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{qp.x - r * 0.32f, qp.y - r * 0.32f},
                                               fmaxf(0.7f, r * 0.19f), fmaxf(0.7f, r * 0.19f)},
                                  m_br.Get());
            } else if (q.shape == FxShape::Petal) {
                DrawPetal(qp, q.size * (0.88f + 0.12f * env), q.rotation, rgb, alpha);
            } else if (q.shape == FxShape::Confetti) {
                DrawConfetti(qp, q.size * (0.88f + 0.12f * env), q.rotation, rgb, alpha);
            } else if (q.shape == FxShape::Snowflake) {
                DrawSnowflake(qp, q.size * (0.88f + 0.12f * env), q.rotation, rgb, alpha);
            } else if (q.shape == FxShape::Glow) {
                const float tw = 0.65f + 0.35f * sinf(q.age * 4.5f + q.phase);
                DrawGlowOrb(qp, q.size * (0.80f + 0.25f * tw), rgb, Clampf(alpha * tw, 0.0f, 1.0f));
            } else if (q.shape == FxShape::Heart) {
                DrawHeart(qp, q.size * (0.88f + 0.12f * env), q.rotation, rgb, alpha);
            }
        }
    }

    // 5b. Legacy click sparks (Classic style).
    for (const Spark& s : eng.Sparks()) {
        const float t = Clampf(s.age / s.life, 0.0f, 1.0f);
        const float fin = Clampf(t / 0.08f, 0.0f, 1.0f);
        const float alpha = Clampf(fin * (1.0f - t) * intA, 0.0f, 1.0f);
        const float rad = fmaxf(0.55f, s.size * (1.0f - 0.55f * t));
        D2D1_POINT_2F c = toDip(s.pos);
        m_br->SetColor(fxColor(s.kind, alpha));
        m_rt->FillEllipse(D2D1_ELLIPSE{c, rad, rad}, m_br.Get());
    }

    // 5c. Hold ring while any mouse button is held.
    if (in.clickBounce && eng.AnyButtonDown()) {
        m_br->SetColor(Accent(0.50f * fxDim));
        m_rt->DrawEllipse(D2D1_ELLIPSE{p, 12.6f, 12.6f}, m_br.Get(), 1.6f, m_round.Get());
    }

    // 6. Focus styles: all geometry grows linearly with FocusOpen, stays put while fading out.
    if (focusOpen > 0.001f || focusOp > 0.001f) {
        const float fAlpha = Clampf(focusOp * intA, 0.0f, 1.0f);
        const float rr = Lerpf(6.0f, 28.0f, focusOpen);
        const float haloR = Lerpf(14.0f, 40.0f, focusOpen);
        if (m_brGrad) {
            m_brGrad->SetCenter(p);
            m_brGrad->SetRadiusX(haloR);
            m_brGrad->SetRadiusY(haloR);
            m_brGrad->SetOpacity((in.focusStyle == FocusStyle::Crosshair ? 0.22f : 0.34f) * fAlpha);
            m_rt->FillEllipse(D2D1_ELLIPSE{p, haloR, haloR}, m_brGrad.Get());
        }
        if (in.focusStyle == FocusStyle::Starlight) {
            m_br->SetColor(Accent(Clampf(0.80f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr, rr}, m_br.Get(), 1.6f, m_round.Get());
            m_br->SetColor(Col(0xFFFFFF, Clampf(0.48f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr * 0.62f, rr * 0.62f}, m_br.Get(), 1.2f, m_round.Get());
            const float orbit = rr + 7.0f;
            m_br->SetColor(Accent(Clampf(0.18f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, orbit, orbit}, m_br.Get(), 1.0f, m_round.Get());
            for (int i = 0; i < 6; ++i) {
                const float ang = (float)i * 1.0471976f + animT * 0.35f;
                const float tw = 0.62f + 0.38f * sinf(animT * 3.2f + (float)i * 1.5f);
                const int sk = (i % 2) ? 5 : 4;
                const float baseR = Lerpf(1.6f, sk == 5 ? 7.4f : 6.2f, focusOpen);
                const D2D1_POINT_2F sp{p.x + cosf(ang) * orbit, p.y + sinf(ang) * orbit};
                DrawStar(sp, baseR * (0.86f + 0.16f * tw), ang + animT * 0.30f + (float)i, sk,
                         (i % 2) ? m_accent2 : m_accent, Clampf(fAlpha * (0.58f + 0.42f * tw), 0.0f, 1.0f));
            }
        } else if (in.focusStyle == FocusStyle::Crosshair) {
            const float q = rr;
            const float arm = Lerpf(7.0f, 10.0f, focusOpen);
            m_br->SetColor(Accent(Clampf(0.88f * fAlpha, 0.0f, 1.0f)));
            for (int cy = -1; cy <= 1; cy += 2) {
                for (int cx = -1; cx <= 1; cx += 2) {
                    const D2D1_POINT_2F c{p.x + (float)cx * q, p.y + (float)cy * q};
                    m_rt->DrawLine(c, D2D1_POINT_2F{c.x - (float)cx * arm, c.y}, m_br.Get(), 2.0f, m_round.Get());
                    m_rt->DrawLine(c, D2D1_POINT_2F{c.x, c.y - (float)cy * arm}, m_br.Get(), 2.0f, m_round.Get());
                }
            }
            m_br->SetColor(Col(0xFFFFFF, Clampf(0.62f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, Lerpf(2.8f, 6.5f, focusOpen), Lerpf(2.8f, 6.5f, focusOpen)}, m_br.Get(),
                              1.5f, m_round.Get());
        } else if (in.focusStyle == FocusStyle::Radar) {
            m_br->SetColor(Accent(Clampf(0.82f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr, rr}, m_br.Get(), 1.7f, m_round.Get());
            m_br->SetColor(Col(0xFFFFFF, Clampf(0.42f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr * 0.62f, rr * 0.62f}, m_br.Get(), 1.1f, m_round.Get());
            m_br->SetColor(Accent2(Clampf(0.65f * fAlpha, 0.0f, 1.0f)));
            for (int i = 0; i < 12; ++i) {
                const float ang = (float)i * 0.5235988f;
                const float ca = cosf(ang), sa = sinf(ang);
                const float r0 = rr * (i % 3 == 0 ? 1.02f : 1.07f);
                const float r1 = rr * (i % 3 == 0 ? 1.18f : 1.13f);
                m_rt->DrawLine(D2D1_POINT_2F{p.x + ca * r0, p.y + sa * r0},
                               D2D1_POINT_2F{p.x + ca * r1, p.y + sa * r1}, m_br.Get(), 1.4f, m_round.Get());
            }
            if (m_radarWedge) {
                const float sweep = animT * 1.15f;
                m_rt->SetTransform(MatMul(MatMul(MatRotate(sweep), MatScale(rr * 1.02f, rr * 1.02f)), MatTranslate(p.x, p.y)));
                m_br->SetColor(Accent(Clampf(0.34f * fAlpha, 0.0f, 1.0f)));
                m_rt->FillGeometry(m_radarWedge.Get(), m_br.Get());
                m_rt->SetTransform(kIdentity);
                const float ca = cosf(sweep + 0.35f), sa = sinf(sweep + 0.35f);
                m_br->SetColor(Accent2(Clampf(0.75f * fAlpha, 0.0f, 1.0f)));
                m_rt->DrawLine(p, D2D1_POINT_2F{p.x + ca * rr, p.y + sa * rr}, m_br.Get(), 1.5f, m_round.Get());
            }
            m_br->SetColor(Col(0xFFFFFF, Clampf(0.85f * fAlpha, 0.0f, 1.0f)));
            m_rt->FillEllipse(D2D1_ELLIPSE{p, fmaxf(1.2f, rr * 0.10f), fmaxf(1.2f, rr * 0.10f)}, m_br.Get());
        } else if (in.focusStyle == FocusStyle::Starburst) {
            m_br->SetColor(Accent(Clampf(0.45f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr, rr}, m_br.Get(), 1.3f, m_round.Get());
            m_br->SetColor(Accent2(Clampf(0.32f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr * 0.58f, rr * 0.58f}, m_br.Get(), 1.1f, m_round.Get());
            const float bigR = Lerpf(3.0f, 23.0f, focusOpen);
            DrawStar(p, bigR, animT * 0.25f, 4, m_accent, Clampf(fAlpha, 0.0f, 1.0f));
            const float orbit = rr + 7.0f;
            for (int i = 0; i < 4; ++i) {
                const float ang = (float)i * 1.5707963f + animT * 0.42f;
                const float tw = 0.60f + 0.40f * sinf(animT * 2.9f + (float)i * 1.7f);
                const D2D1_POINT_2F sp{p.x + cosf(ang) * orbit, p.y + sinf(ang) * orbit};
                const float sr = Lerpf(1.4f, (i % 2 ? 4.9f : 4.1f), focusOpen) * (0.86f + 0.14f * tw);
                DrawStar(sp, sr, ang + animT * 0.35f, (i % 2) ? 5 : 4, (i % 2) ? m_accent2 : m_accent,
                         Clampf(fAlpha * (0.55f + 0.40f * tw), 0.0f, 1.0f));
            }
        } else if (in.focusStyle == FocusStyle::Ripple) {
            m_br->SetColor(Accent(Clampf(0.38f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr, rr}, m_br.Get(), 1.2f, m_round.Get());
            for (int i = 0; i < 3; ++i) {
                float ph = fmodf(animT * 0.72f + (float)i / 3.0f, 1.0f);
                if (ph < 0.0f) ph += 1.0f;
                const float rad = rr * (0.16f + 0.84f * ph);
                const float al = (1.0f - ph) * Clampf(ph / 0.14f, 0.0f, 1.0f) * 0.78f * fAlpha;
                m_br->SetColor((i % 2) ? Accent2(Clampf(al, 0.0f, 1.0f)) : Accent(Clampf(al, 0.0f, 1.0f)));
                m_rt->DrawEllipse(D2D1_ELLIPSE{p, rad, rad}, m_br.Get(), Lerpf(2.0f, 0.9f, ph), m_round.Get());
            }
        } else {  // DoubleRing
            m_br->SetColor(Accent(Clampf(0.85f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr, rr}, m_br.Get(), 1.8f, m_round.Get());
            m_br->SetColor(Col(0xFFFFFF, Clampf(0.52f * fAlpha, 0.0f, 1.0f)));
            m_rt->DrawEllipse(D2D1_ELLIPSE{p, rr * 0.62f, rr * 0.62f}, m_br.Get(), 1.3f, m_round.Get());
            m_br->SetColor(Accent(Clampf(0.90f * fAlpha, 0.0f, 1.0f)));
            for (int i = 0; i < 4; ++i) {
                const float ang = (float)i * 1.5707963f;
                const float ca = cosf(ang), sa = sinf(ang);
                m_rt->DrawLine(D2D1_POINT_2F{p.x + ca * (rr + 5.0f), p.y + sa * (rr + 5.0f)},
                               D2D1_POINT_2F{p.x + ca * (rr + 10.0f), p.y + sa * (rr + 10.0f)}, m_br.Get(), 2.0f,
                               m_round.Get());
            }
        }
    }

    // 7. Pointer sprite: exact target, always above effects. Linear kind pop, mild focus enlargement.
    const float appearScale = 0.94f + 0.06f * Clampf(dc.kindAppear, 0.0f, 1.0f);
    const float pointerScale = Clampf(eng.PressScale(), 0.5f, 1.4f) * appearScale * (1.0f + 0.04f * focusK);
    if (isArrow) {
        DrawArrowArt(p, pointerScale, Clampf(eng.DragStretch(), 0.0f, 1.0f), eng.StretchAngle(), eng.TiltAngle(), true);
        m_rt->SetTransform(kIdentity);
    } else if (kind != CursorKind::None) {
        DrawGlyph(kind, p, pointerScale, dc.timeSec);
    }

    // 8. Scroll indicator: fixed slot at the pointer's upper-right, clamped to the monitor.
    if (eng.ScrollActive()) {
        const float age = eng.ScrollAge();
        const float life = eng.ScrollLife();
        const float a = Clampf(eng.ScrollShownAge() / 0.07f, 0.0f, 1.0f) * Clampf((life - age) / 0.25f, 0.0f, 1.0f) * fxDim;
        if (a > 0.01f) {
            const bool horiz = eng.ScrollAxis() == 1;
            const bool positive = eng.ScrollDir() >= 0;
            const int n = eng.ScrollCount();
            float left = p.x + 24.0f;
            float top = p.y - 18.0f;
            auto clampSlot = [&](float w, float h) {
                if (dc.monR > dc.monL && dc.monB > dc.monT) {
                    const float mL = (dc.monL - dc.winX) / sc + dc.originX;
                    const float mT = (dc.monT - dc.winY) / sc + dc.originY;
                    const float mR = (dc.monR - dc.winX) / sc + dc.originX;
                    const float mB = (dc.monB - dc.winY) / sc + dc.originY;
                    const float pad = 4.0f;
                    left = Clampf(left, mL + pad, mR - pad - w);
                    top = Clampf(top, mT + pad, mB - pad - h);
                }
            };
            auto drawChevron = [&](D2D1_POINT_2F c, float dx, float dy, float size, uint32_t rgb, float alpha, float w) {
                const float px = -dy, py = dx;
                m_br->SetColor(Col(rgb, Clampf(alpha, 0.0f, 1.0f)));
                const D2D1_POINT_2F tip{c.x + dx * size * 0.55f, c.y + dy * size * 0.55f};
                m_rt->DrawLine(D2D1_POINT_2F{tip.x - dx * size - px * size * 0.85f, tip.y - dy * size - py * size * 0.85f}, tip,
                               m_br.Get(), w, m_round.Get());
                m_rt->DrawLine(D2D1_POINT_2F{tip.x - dx * size + px * size * 0.85f, tip.y - dy * size + py * size * 0.85f}, tip,
                               m_br.Get(), w, m_round.Get());
            };
            const float dirX = horiz ? (positive ? 1.0f : -1.0f) : 0.0f;
            const float dirY = horiz ? 0.0f : (positive ? -1.0f : 1.0f);

            if (in.scrollStyle == ScrollStyle::Capsule) {
                clampSlot(20.0f, 36.0f);
                const float pillW = 20.0f, pillH = 36.0f;
                D2D1_ROUNDED_RECT pill{{left, top, left + pillW, top + pillH}, 10.0f, 10.0f};
                m_br->SetColor(D2D1_COLOR_F{0, 0, 0, 0.55f * a});
                m_rt->FillRoundedRectangle(pill, m_br.Get());
                m_br->SetColor(Accent(0.85f * a));
                m_rt->DrawRoundedRectangle(pill, m_br.Get(), 1.0f, m_round.Get());
                const float midX = left + pillW * 0.5f;
                const float midY = top + pillH * 0.5f;
                m_br->SetColor(Accent(0.95f * a));
                for (int i = 0; i < n; ++i) {
                    const float cs = (float)i - (float)(n - 1) * 0.5f;
                    if (!horiz) {
                        const float cy = midY + cs * 8.0f;
                        const float apexY = cy + (positive ? -2.6f : 2.6f);
                        const float endY = cy + (positive ? 2.1f : -2.1f);
                        m_rt->DrawLine(D2D1_POINT_2F{midX - 4.6f, endY}, D2D1_POINT_2F{midX, apexY}, m_br.Get(), 2.0f,
                                       m_round.Get());
                        m_rt->DrawLine(D2D1_POINT_2F{midX, apexY}, D2D1_POINT_2F{midX + 4.6f, endY}, m_br.Get(), 2.0f,
                                       m_round.Get());
                    } else {
                        const float cx = midX + cs * 8.0f;
                        const float apexX = cx + (positive ? 2.6f : -2.6f);
                        const float endX = cx + (positive ? -2.1f : 2.1f);
                        m_rt->DrawLine(D2D1_POINT_2F{endX, midY - 4.6f}, D2D1_POINT_2F{apexX, midY}, m_br.Get(), 2.0f,
                                       m_round.Get());
                        m_rt->DrawLine(D2D1_POINT_2F{apexX, midY}, D2D1_POINT_2F{endX, midY + 4.6f}, m_br.Get(), 2.0f,
                                       m_round.Get());
                    }
                }
            } else if (in.scrollStyle == ScrollStyle::Dial) {
                clampSlot(24.0f, 36.0f);
                const D2D1_POINT_2F c{left + 12.0f, top + 18.0f};
                m_br->SetColor(D2D1_COLOR_F{0, 0, 0, 0.48f * a});
                m_rt->FillEllipse(D2D1_ELLIPSE{c, 12.0f, 12.0f}, m_br.Get());
                m_br->SetColor(Accent(0.75f * a));
                m_rt->DrawEllipse(D2D1_ELLIPSE{c, 10.2f, 10.2f}, m_br.Get(), 1.7f, m_round.Get());
                drawChevron(c, dirX, dirY, 7.2f, m_accent2, 0.42f * a, 4.4f);
                drawChevron(c, dirX, dirY, 6.4f, 0xFFFFFF, 0.98f * a, 2.3f);
            } else if (in.scrollStyle == ScrollStyle::Arrows) {
                clampSlot(20.0f, 36.0f);
                const float midX = left + 10.0f;
                const float midY = top + 18.0f;
                for (int i = 0; i < n; ++i) {
                    const float cs = (float)i - (float)(n - 1) * 0.5f;
                    const D2D1_POINT_2F c{horiz ? midX + cs * 9.0f : midX, horiz ? midY : midY + cs * 9.0f};
                    drawChevron(c, dirX, dirY, 7.0f, m_accent2, 0.24f * a, 4.6f);
                    drawChevron(c, dirX, dirY, 7.0f, m_accent, 0.96f * a, 2.2f);
                    drawChevron(c, dirX, dirY, 4.2f, 0xFFFFFF, 0.55f * a, 0.9f);
                }
            } else if (in.scrollStyle == ScrollStyle::MiniWheel) {
                clampSlot(20.0f, 36.0f);
                const D2D1_POINT_2F c{left + 10.0f, top + 18.0f};
                m_rt->SetTransform(MatMul(MatRotate(horiz ? 1.5707963f : 0.0f), MatTranslate(c.x, c.y)));
                D2D1_ROUNDED_RECT body{{-6.0f, -9.0f, 6.0f, 9.0f}, 6.0f, 6.0f};
                m_br->SetColor(D2D1_COLOR_F{0, 0, 0, 0.42f * a});
                m_rt->FillRoundedRectangle(body, m_br.Get());
                m_br->SetColor(Accent(0.86f * a));
                m_rt->DrawRoundedRectangle(body, m_br.Get(), 1.3f, m_round.Get());
                m_br->SetColor(Col(0xFFFFFF, 0.35f * a));
                m_rt->DrawLine(D2D1_POINT_2F{-6.0f, -2.4f}, D2D1_POINT_2F{6.0f, -2.4f}, m_br.Get(), 1.0f, m_round.Get());
                m_br->SetColor(Accent(0.75f * a));
                m_rt->DrawLine(D2D1_POINT_2F{0.0f, -8.4f}, D2D1_POINT_2F{0.0f, -3.4f}, m_br.Get(), 1.6f, m_round.Get());
                for (int i = 0; i < 3; ++i) {
                    const float y = positive ? (-7.0f + 2.1f * (float)i) : (7.0f - 2.1f * (float)i);
                    m_br->SetColor(i < n ? Accent2(0.95f * a) : Col(0xFFFFFF, 0.16f * a));
                    const float w = i < n ? 2.6f : 1.6f;
                    m_rt->DrawLine(D2D1_POINT_2F{-w, y}, D2D1_POINT_2F{w, y}, m_br.Get(), 1.4f, m_round.Get());
                }
                m_rt->SetTransform(kIdentity);
                drawChevron(D2D1_POINT_2F{c.x + (horiz ? (positive ? 10.5f : -10.5f) : 0.0f),
                                          c.y + (horiz ? 0.0f : (positive ? -11.0f : 11.0f))},
                            dirX, dirY, 3.6f, m_accent, 0.90f * a, 1.5f);
            } else {  // SegBar
                const float slotW = horiz ? 36.0f : 20.0f;
                const float slotH = horiz ? 20.0f : 36.0f;
                clampSlot(slotW, slotH);
                D2D1_ROUNDED_RECT bg{{left, top, left + slotW, top + slotH}, fminf(slotW, slotH) * 0.46f,
                                     fminf(slotW, slotH) * 0.46f};
                m_br->SetColor(D2D1_COLOR_F{0, 0, 0, 0.48f * a});
                m_rt->FillRoundedRectangle(bg, m_br.Get());
                m_br->SetColor(Accent(0.55f * a));
                m_rt->DrawRoundedRectangle(bg, m_br.Get(), 1.0f, m_round.Get());
                const float midX = left + slotW * 0.5f;
                const float midY = top + slotH * 0.5f;
                for (int i = 0; i < 3; ++i) {
                    const float cs = (float)i - 1.0f;
                    const D2D1_POINT_2F c{horiz ? midX + cs * 8.0f : midX, horiz ? midY : midY + cs * 7.0f};
                    const bool lit = i < n;
                    m_br->SetColor(lit ? ((i % 2) ? Accent2(0.95f * a) : Accent(0.95f * a)) : Col(0xFFFFFF, 0.16f * a));
                    if (horiz)
                        m_rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{c.x - 2.4f, c.y - 4.4f, c.x + 2.4f, c.y + 4.4f, 2.0f, 2.0f},
                                                   m_br.Get());
                    else
                        m_rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{c.x - 4.4f, c.y - 2.4f, c.x + 4.4f, c.y + 2.4f, 2.0f, 2.0f},
                                                   m_br.Get());
                }
                const D2D1_POINT_2F ac{horiz ? (positive ? left + slotW - 4.5f : left + 4.5f) : midX,
                                       horiz ? midY : (positive ? top + 4.5f : top + slotH - 4.5f)};
                drawChevron(ac, dirX, dirY, 4.8f, 0xFFFFFF, 0.90f * a, 1.8f);
            }
        }
    }

    m_rt->SetTransform(kIdentity);
}
