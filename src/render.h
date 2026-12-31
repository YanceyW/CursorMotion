#pragma once
#include "common.h"
#include "engine.h"
#include "util.h"
#include <d2d1_1.h>
#include <dwrite.h>

struct DrawCtx {
    float winX = 0, winY = 0;        // physical px origin of overlay window (subtracted from engine coords)
    float originX = 0, originY = 0;  // DIP offset added when drawing (preview grid cells)
    float scale = 1.0f;
    CursorKind kind = CursorKind::None;  // None = draw nothing for the pointer (app custom cursor)
    float timeSec = 0;
    bool nativeMode = false;  // system cursor temporarily restored: leave the overlay empty
    // Physical monitor bounds, used to keep effects (scroll pill) on screen. 0-size = no clamping.
    float monL = 0, monT = 0, monR = 0, monB = 0;
    float kindAppear = 1.0f;  // 0..1 scale-in when the cursor kind changes
};

class Renderer {
public:
    // White outer stroke width for the SVG cores: 3.8 DIP stroke -> 1.9 DIP visible rim.
    static constexpr float kGlyphRim = 3.8f;

    static constexpr int kThemeCount = 5;
    static const wchar_t* ThemeName(int idx);
    static uint32_t ThemeAccentColor(int idx);
    static uint32_t ThemeAccent2Color(int idx);

    bool Init(ID2D1Factory1* factory, IDWriteFactory* dwrite);
    bool AttachTarget(ID2D1RenderTarget* rt);
    void SetTheme(int idx);
    int Theme() const { return m_theme; }

    void DrawScene(const CursorEngine& eng, const EngineInput& in, const DrawCtx& dc);

    // Draws one cursor glyph at local origin (0,0) with the given transform already applied;
    // used by both the overlay and the preview sheets.
    void DrawGlyph(CursorKind kind, D2D1_POINT_2F p, float press, float timeSec, float alpha = 1.0f);

    // Rasterizes the themed arrow into a cursor (hotspot at the arrow tip). Used when the pointer
    // is over higher-band shell surfaces the overlay cannot cover. Returns nullptr on failure.
    HCURSOR CreateThemedArrowCursor(int theme, int pixelSize, float scale);

private:
    bool CreateGradientBrush();
    void ApplyEffectPalette(uint32_t primary, uint32_t secondary);
    D2D1_COLOR_F Accent(float a) const;
    D2D1_COLOR_F Accent2(float a) const;
    bool BuildSvgGeometry(const wchar_t* d, ComPtr<ID2D1PathGeometry>& out);
    bool BuildShapeGeometries();
    void DrawArrowArt(D2D1_POINT_2F p, float press, float dragStretch, float stretchAngle, float rotation,
                      bool shadow, float alpha = 1.0f);
    void DrawStar(D2D1_POINT_2F c, float radius, float rotation, int kind, uint32_t rgb, float alpha);
    void DrawGlowOrb(D2D1_POINT_2F c, float radius, uint32_t rgb, float alpha);
    void DrawPetal(D2D1_POINT_2F c, float radius, float rotation, uint32_t rgb, float alpha);
    void DrawHeart(D2D1_POINT_2F c, float radius, float rotation, uint32_t rgb, float alpha);
    void DrawSnowflake(D2D1_POINT_2F c, float radius, float rotation, uint32_t rgb, float alpha);
    void DrawConfetti(D2D1_POINT_2F c, float radius, float rotation, uint32_t rgb, float alpha);

    ComPtr<ID2D1Factory1> m_factory;
    ComPtr<IDWriteFactory> m_dwrite;
    ID2D1RenderTarget* m_rt = nullptr;

    ComPtr<ID2D1SolidColorBrush> m_br;
    ComPtr<ID2D1RadialGradientBrush> m_brGrad;
    ComPtr<ID2D1RadialGradientBrush> m_brGrad2;
    uint32_t m_palPrimary = 0;
    uint32_t m_palSecondary = 0;
    bool m_palValid = false;
    // Cursor geometry built from assets/cursors/*.svg (embedded via build/cursor_svg_data.inc).
    struct GlyphGeo {
        ComPtr<ID2D1PathGeometry> outer;  // arrow white silhouette (Arrow/AppStarting/Help)
        ComPtr<ID2D1PathGeometry> inner;  // arrow theme-colour core
        ComPtr<ID2D1PathGeometry> core;   // core silhouette (white fill+stroke base)
        ComPtr<ID2D1PathGeometry> fill;   // theme-colour fill (core + hole subpaths)
        ComPtr<ID2D1PathGeometry> spin;   // rotating part (wait / app-starting spinner)
        float spinCx = 0.0f, spinCy = 0.0f;
    };
    GlyphGeo m_glyphs[(int)CursorKind::Count];
    bool BuildGlyphGeometries();
    ComPtr<ID2D1StrokeStyle> m_round;
    ComPtr<ID2D1PathGeometry> m_star4;
    ComPtr<ID2D1PathGeometry> m_star5;
    ComPtr<ID2D1PathGeometry> m_star8;
    ComPtr<ID2D1PathGeometry> m_petal;
    ComPtr<ID2D1PathGeometry> m_heart;
    ComPtr<ID2D1PathGeometry> m_radarWedge;
    ComPtr<IDWriteTextFormat> m_helpFmt;
    ComPtr<IDWriteTextLayout> m_helpLayout;

    int m_theme = 0;
    uint32_t m_accent = 0x4FC3F7;
    uint32_t m_accent2 = 0xFF7AB6;
    uint32_t m_fill = 0xFFFFFF;
    uint32_t m_stroke = 0x2FA8E0;
    uint32_t m_ptrOuterCol = 0xFFFFFF;
    uint32_t m_ptrInnerCol = 0x2F81F7;
};
