#include "settings_ui.h"
#include "effects.h"
#include "uiaccess.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

namespace {

constexpr uint32_t kBg = 0xF3F5FA;
constexpr uint32_t kWhite = 0xFFFFFF;
constexpr uint32_t kText = 0x1F2430;
constexpr uint32_t kText2 = 0x5B6475;
constexpr uint32_t kMuted = 0x8A93A3;
constexpr uint32_t kBorder = 0xE5E9F0;
constexpr uint32_t kAccent = 0x4F6EF7;
constexpr uint32_t kAccentSoft = 0xEEF4FF;
constexpr uint32_t kHover = 0xF5F7FC;
constexpr uint32_t kPressed = 0xE8EDF8;
constexpr uint32_t kDanger = 0xD9534F;
constexpr uint32_t kSuccess = 0x2BA471;
constexpr uint32_t kDisabled = 0xC9D0DC;
constexpr uint32_t kScrollTrack = 0xE3E8F2;
constexpr uint32_t kScrollBorder = 0xD2DAE8;
constexpr uint32_t kScrollArrow = 0x7A8BA8;

inline D2D1_COLOR_F ColorF(uint32_t rgb, float a = 1.0f) {
    return D2D1_COLOR_F{((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a};
}

inline uint32_t MixRgb(uint32_t a, uint32_t b, float t) {
    const float r = Lerpf((float)((a >> 16) & 0xFF), (float)((b >> 16) & 0xFF), t);
    const float g = Lerpf((float)((a >> 8) & 0xFF), (float)((b >> 8) & 0xFF), t);
    const float bl = Lerpf((float)(a & 0xFF), (float)(b & 0xFF), t);
    return ((uint32_t)Clampf(r, 0.0f, 255.0f) << 16) | ((uint32_t)Clampf(g, 0.0f, 255.0f) << 8) |
           (uint32_t)Clampf(bl, 0.0f, 255.0f);
}

inline D2D1_RECT_F ToD2D(const UiRect& r) {
    return D2D1_RECT_F{r.l, r.t, r.r, r.b};
}

enum : int {
    UID_NONE = 0,
    UID_NAV = 100,
    UID_MASTER = 110,
    UID_FX_CARD = 200,
    UID_FX_COMBO = 210,
    UID_FX_SWITCH = 220,
    UID_SENS = 230,
    UID_ARC_SWITCH = 240,
    UID_TILT_SWITCH = 241,
    UID_SCROLL_TRACK = 242,
    UID_SCROLL_THUMB = 243,
    UID_SCROLL_UP = 244,
    UID_SCROLL_DOWN = 245,
    UID_DIM_TEXT = 250,
    UID_DIM_HAND = 251,
    UID_PAL_MODE = 300,
    UID_PAL_SWATCH = 310,
    UID_PAL_HEX = 320,
    UID_PAL_SWAP = 330,
    UID_PAL_RESET = 331,
    UID_INTEN = 340,
    UID_THEME = 400,
    UID_FPS = 420,
    UID_SYS_AUTO = 500,
    UID_SYS_UIA = 501,
    UID_SYS_UPDATE = 502,
    UID_SYS_RESET = 503,
    UID_SYS_RESTORE = 504,
    UID_SYS_AUTO_UPDATE = 505,
    UID_CHIP = 600,
    UID_SAVE = 701,
    UID_DROP_ITEM = 800,
};

const wchar_t* kPageTitles[] = {L"特效", L"配色", L"外观", L"系统"};
const wchar_t* kPageSubs[] = {
    L"挑选每一种效果的样子，右侧会实时演示。",
    L"调整动态特效使用的颜色与强弱。",
    L"选择光标外观、动画流畅度与指针避让。",
    L"启动、系统界面显示与维护。",
};
const wchar_t* kFamilyNames[] = {L"移动拖尾", L"光晕呼吸", L"点击特效", L"晃动聚光", L"拖拽特效", L"滚轮提示"};
const wchar_t* kChipLabels[] = {L"全部", L"移动拖尾", L"光晕呼吸", L"点击特效", L"晃动聚光", L"拖拽特效", L"滚轮提示"};
const int kFpsValues[] = {0, 60, 120, 144, 240};
const wchar_t* kFpsLabels[] = {L"自动", L"60", L"120", L"144", L"240"};

}  // namespace

SettingsUi::SettingsUi() {
    hexText_[0] = L"#4FC3F7";
    hexText_[1] = L"#FF7AB6";
}

SettingsUi::~SettingsUi() {
    auto rel = [](IDWriteTextFormat*& f) {
        if (f) f->Release();
        f = nullptr;
    };
    rel(fmtTitle_);
    rel(fmtPage_);
    rel(fmtSub_);
    rel(fmtCardTitle_);
    rel(fmtBody_);
    rel(fmtBodyBold_);
    rel(fmtSmall_);
    rel(fmtSmallBold_);
    rel(fmtTiny_);
    rel(fmtButton_);
    rel(fmtMono_);
}

bool SettingsUi::Init(ID2D1Factory1* factory, IDWriteFactory* dwrite) {
    factory_ = factory;
    dwrite_ = dwrite;
    if (!factory_ || !dwrite_) return false;

    if (FAILED(factory_->CreatePathGeometry(miniArrow_.Put()))) return false;
    {
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(miniArrow_->Open(sink.Put()))) return false;
        sink->SetFillMode(D2D1_FILL_MODE_WINDING);
        sink->BeginFigure(D2D1_POINT_2F{0.0f, 0.0f}, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1_POINT_2F{0.0f, 1.30f});
        sink->AddLine(D2D1_POINT_2F{0.34f, 0.98f});
        sink->AddLine(D2D1_POINT_2F{0.60f, 1.52f});
        sink->AddLine(D2D1_POINT_2F{0.84f, 1.40f});
        sink->AddLine(D2D1_POINT_2F{0.58f, 0.88f});
        sink->AddLine(D2D1_POINT_2F{1.00f, 0.84f});
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return false;
    }

    auto makeFmt = [&](float size, DWRITE_FONT_WEIGHT weight, bool wrap, const wchar_t* family,
                       IDWriteTextFormat** out) -> bool {
        if (FAILED(dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, size, L"zh-cn", out)))
            return false;
        (*out)->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        (*out)->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        return true;
    };
    if (!makeFmt(22.0f, DWRITE_FONT_WEIGHT_BOLD, false, L"Microsoft YaHei UI", &fmtTitle_)) return false;
    if (!makeFmt(19.0f, DWRITE_FONT_WEIGHT_BOLD, false, L"Microsoft YaHei UI", &fmtPage_)) return false;
    if (!makeFmt(11.5f, DWRITE_FONT_WEIGHT_NORMAL, true, L"Microsoft YaHei UI", &fmtSub_)) return false;
    if (!makeFmt(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, L"Microsoft YaHei UI", &fmtCardTitle_)) return false;
    if (!makeFmt(12.0f, DWRITE_FONT_WEIGHT_NORMAL, true, L"Microsoft YaHei UI", &fmtBody_)) return false;
    if (!makeFmt(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, L"Microsoft YaHei UI", &fmtBodyBold_)) return false;
    if (!makeFmt(11.0f, DWRITE_FONT_WEIGHT_NORMAL, true, L"Microsoft YaHei UI", &fmtSmall_)) return false;
    if (!makeFmt(11.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, L"Microsoft YaHei UI", &fmtSmallBold_)) return false;
    if (!makeFmt(10.5f, DWRITE_FONT_WEIGHT_NORMAL, true, L"Microsoft YaHei UI", &fmtTiny_)) return false;
    if (!makeFmt(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, L"Microsoft YaHei UI", &fmtButton_)) return false;
    if (!makeFmt(12.0f, DWRITE_FONT_WEIGHT_NORMAL, false, L"Consolas", &fmtMono_)) return false;
    return true;
}

void SettingsUi::SetState(const Config& cfg, bool autostart, bool hasUpdateSource) {
    cfg_ = cfg;
    autoStart_ = autostart;
    hasUpdateSource_ = hasUpdateSource;
    page_ = SettingsPage::Effects;
    lastPage_ = SettingsPage::Effects;
    previewMode_ = PreviewMode::All;
    contentScroll_ = 0.0f;
    openDropdown_ = 0;
    dropHover_ = -1;
    editingColor_ = -1;
    colorError_ = false;
    selectAll_ = false;
    statusNote_.clear();
    statusTimer_ = 0.0f;
    focusId_ = 0;
    hoverId_ = 0;
    activeId_ = 0;
    action_ = UiAction::None;
    snapshotDropFamily_ = -1;
    snapshotFocusColor_ = -1;
    SyncHexFromMode();
    BuildLayout();
    EnsurePreviewSize();
    RefreshPreview();
}

void SettingsUi::SetSize(float widthDip, float heightDip, float scale) {
    wDip_ = widthDip > 100.0f ? widthDip : 100.0f;
    hDip_ = heightDip > 100.0f ? heightDip : 100.0f;
    scale_ = scale > 0.1f ? scale : 1.0f;
    BuildLayout();
    EnsurePreviewSize();
}

void SettingsUi::BuildLayout() {
    layout_ = Layout{};
    const float sidebarW = 184.0f;
    const float pad = 24.0f;
    const float footerH = 64.0f;
    const float mainX = sidebarW + pad;
    const bool showPreview = wDip_ >= 820.0f;
    const float previewW = showPreview ? Clampf(wDip_ * 0.34f, 270.0f, 340.0f) : 0.0f;
    const float gap = showPreview ? 20.0f : 0.0f;
    const float leftW = showPreview ? fmaxf(220.0f, wDip_ - mainX - pad - previewW - gap)
                                    : fmaxf(220.0f, wDip_ - mainX - pad);
    const float contentBottom = hDip_ - footerH - 16.0f;

    layout_.sidebar = {0, 0, sidebarW, hDip_};
    layout_.brand = {16, 18, sidebarW - 12, 62};
    for (int i = 0; i < 4; ++i) layout_.nav[i] = {10, 86.0f + i * 46.0f, sidebarW - 10, 86.0f + i * 46.0f + 40.0f};
    layout_.masterCard = {10, hDip_ - 116.0f, sidebarW - 10, hDip_ - 42.0f};
    layout_.masterSwitch = {layout_.masterCard.r - 50, layout_.masterCard.t + 12, layout_.masterCard.r - 8,
                            layout_.masterCard.t + 36};
    layout_.pageTitle = {mainX, 20, mainX + leftW, 50};
    layout_.pageSub = {mainX, 50, mainX + leftW, 74};
    layout_.content = {mainX, 84, mainX + leftW, contentBottom};
    layout_.footer = {0, hDip_ - footerH, wDip_, hDip_};
    layout_.btnSave = {wDip_ - pad - 96, hDip_ - footerH + 14, wDip_ - pad, hDip_ - footerH + 50};

    if (showPreview) {
        layout_.previewCard = {wDip_ - pad - previewW, 24, wDip_ - pad, contentBottom};
        const float cardInner = previewW - 28.0f;
        const float canvasH = Clampf(layout_.previewCard.H() - 224.0f, 220.0f, 300.0f);
        layout_.previewCanvas = {layout_.previewCard.l + 14, layout_.previewCard.t + 44,
                                 layout_.previewCard.l + 14 + cardInner, layout_.previewCard.t + 44 + canvasH};
        const float cy = layout_.previewCanvas.b + 10.0f;
        const float chipH = 26.0f;
        const float chipSmallW = Clampf((layout_.previewCanvas.W() - 54.0f - 24.0f) / 3.0f, 52.0f, 70.0f);
        float x = layout_.previewCanvas.l;
        const float widths[7] = {54.0f, chipSmallW, chipSmallW, chipSmallW, chipSmallW, chipSmallW, chipSmallW};
        for (int i = 0; i < 4; ++i) {
            layout_.chips[i] = {x, cy, x + widths[i], cy + chipH};
            x += widths[i] + 8.0f;
        }
        x = layout_.previewCanvas.l;
        for (int i = 4; i < 7; ++i) {
            layout_.chips[i] = {x, cy + 34.0f, x + widths[i], cy + 34.0f + chipH};
            x += widths[i] + 8.0f;
        }
        const float capT = cy + 34.0f + chipH + 10.0f;
        layout_.caption = {layout_.previewCanvas.l, capT, layout_.previewCanvas.r, capT + 38.0f};
        layout_.progress = {layout_.previewCanvas.l, layout_.previewCard.b - 18.0f, layout_.previewCanvas.r,
                            layout_.previewCard.b - 14.0f};
    }

    contentMaxScroll_ = 0.0f;
    const bool stackSliders = leftW < 340.0f;
    const float inlineSliderW = Clampf(leftW * 0.52f, 190.0f, 230.0f);
    if (page_ == SettingsPage::Effects) {
        const float baseT = layout_.content.t - contentScroll_;
        const float gapX = 12.0f;
        const int cols = stackSliders ? 1 : 2;
        const float cardW = (leftW - gapX * (cols - 1)) / cols;
        const float cardH = 108.0f;
        const float rowGap = 10.0f;
        for (int i = 0; i < 6; ++i) {
            const int col = i % cols;
            const int row = i / cols;
            UiRect card{mainX + col * (cardW + gapX), baseT + row * (cardH + rowGap),
                        mainX + col * (cardW + gapX) + cardW, baseT + row * (cardH + rowGap) + cardH};
            layout_.fxCards[i] = card;
            layout_.fxSwitch[i] = {card.r - 48, card.t + 9, card.r - 8, card.t + 33};
            layout_.fxCombo[i] = {card.l + 12, card.t + 36, card.r - 12, card.t + 66};
        }
        const int rows = (6 + cols - 1) / cols;
        const float below = baseT + rows * cardH + (rows - 1) * rowGap + 10.0f;
        const float sensH = stackSliders ? 90.0f : 58.0f;
        layout_.sensRow = {mainX, below, mainX + leftW, below + sensH};
        if (stackSliders) {
            layout_.sensSlider = {layout_.sensRow.l + 12.0f, layout_.sensRow.t + 44.0f, layout_.sensRow.r - 12.0f,
                                  layout_.sensRow.t + 88.0f};
        } else {
            layout_.sensSlider = {layout_.sensRow.r - 12.0f - inlineSliderW, layout_.sensRow.t + 4.0f,
                                  layout_.sensRow.r - 12.0f, layout_.sensRow.t + 54.0f};
        }
        layout_.arcRow = {mainX, layout_.sensRow.b + 8.0f, mainX + leftW, layout_.sensRow.b + 8.0f + 36.0f};
        layout_.arcSwitch = {layout_.arcRow.r - 48, layout_.arcRow.t + 6, layout_.arcRow.r - 8, layout_.arcRow.t + 30};
        layout_.tiltRow = {mainX, layout_.arcRow.b + 8.0f, mainX + leftW, layout_.arcRow.b + 8.0f + 36.0f};
        layout_.tiltSwitch = {layout_.tiltRow.r - 48, layout_.tiltRow.t + 6, layout_.tiltRow.r - 8, layout_.tiltRow.t + 30};
        const float totalH = layout_.tiltRow.b - baseT;
        contentMaxScroll_ = fmaxf(0.0f, totalH - layout_.content.H());
    } else if (page_ == SettingsPage::Palette) {
        const float baseT = layout_.content.t - contentScroll_;
        const float modeW = (leftW - 12.0f) * 0.5f;
        for (int i = 0; i < 2; ++i)
            layout_.palModes[i] = {mainX + i * (modeW + 12.0f), baseT, mainX + i * (modeW + 12.0f) + modeW, baseT + 64.0f};
        const float cardT = baseT + 76.0f;
        const UiRect colorCard{mainX, cardT, mainX + leftW, cardT + 176.0f};
        for (int i = 0; i < 2; ++i) {
            const float ry = colorCard.t + 14.0f + i * 58.0f;
            layout_.palSwatch[i] = {colorCard.l + 16, ry, colorCard.l + 56, ry + 40};
            layout_.palHex[i] = {colorCard.l + 68, ry + 12, colorCard.l + 206, ry + 42};
        }
        layout_.palSwap = {colorCard.l + 16, colorCard.t + 132, colorCard.l + 128, colorCard.t + 162};
        layout_.palReset = {colorCard.l + 140, colorCard.t + 132, colorCard.l + 286, colorCard.t + 162};
        const float intenH = stackSliders ? 96.0f : 76.0f;
        const UiRect intenCard{mainX, cardT + 188.0f, mainX + leftW, cardT + 188.0f + intenH};
        layout_.intenRow = intenCard;
        if (stackSliders) {
            layout_.intenSlider = {intenCard.l + 12.0f, intenCard.t + 48.0f, intenCard.r - 12.0f, intenCard.t + 92.0f};
        } else {
            layout_.intenSlider = {intenCard.r - 12.0f - inlineSliderW, intenCard.t + 10.0f, intenCard.r - 12.0f,
                                   intenCard.t + 60.0f};
        }
        contentMaxScroll_ = fmaxf(0.0f, (intenCard.b - baseT) - layout_.content.H());
    } else if (page_ == SettingsPage::Appearance) {
        const float baseT = layout_.content.t - contentScroll_;
        const float cardW = (leftW - 12.0f) * 0.5f;
        const float cardH = 68.0f;
        for (int i = 0; i < 5; ++i) {
            const int col = i % 2;
            const int row = i / 2;
            layout_.themeCards[i] = {mainX + col * (cardW + 12.0f), baseT + row * (cardH + 10.0f),
                                     mainX + col * (cardW + 12.0f) + cardW, baseT + row * (cardH + 10.0f) + cardH};
        }
        const UiRect fpsCard{mainX, baseT + 240.0f, mainX + leftW, baseT + 240.0f + 112.0f};
        layout_.intenRow = fpsCard;
        layout_.fpsSlider = {fpsCard.l + 16.0f, fpsCard.t + 60.0f, fpsCard.r - 16.0f, fpsCard.t + 104.0f};
        const UiRect dimCard{mainX, baseT + 360.0f, mainX + leftW, baseT + 360.0f + 96.0f};
        layout_.dimCard = dimCard;
        layout_.dimTextRow = {dimCard.l, dimCard.t + 24.0f, dimCard.r, dimCard.t + 60.0f};
        layout_.dimTextSwitch = {dimCard.r - 48.0f, layout_.dimTextRow.t + 6.0f, dimCard.r - 8.0f, layout_.dimTextRow.t + 30.0f};
        layout_.dimHandRow = {dimCard.l, dimCard.t + 60.0f, dimCard.r, dimCard.t + 96.0f};
        layout_.dimHandSwitch = {dimCard.r - 48.0f, layout_.dimHandRow.t + 6.0f, dimCard.r - 8.0f, layout_.dimHandRow.t + 30.0f};
        contentMaxScroll_ = fmaxf(0.0f, (dimCard.b - baseT) - layout_.content.H());
    } else {
        const float baseT = layout_.content.t - contentScroll_;
        layout_.sysAutoRow = {mainX, baseT, mainX + leftW, baseT + 52.0f};
        layout_.sysAutoSwitch = {layout_.sysAutoRow.r - 48, layout_.sysAutoRow.t + 14, layout_.sysAutoRow.r - 8,
                                 layout_.sysAutoRow.t + 38};
        float y = baseT + 60.0f;
        layout_.sysUiaRow = {mainX, y, mainX + leftW, y + 88.0f};
        layout_.sysUiaBtn = {layout_.sysUiaRow.r - 94, layout_.sysUiaRow.t + 46, layout_.sysUiaRow.r - 14,
                             layout_.sysUiaRow.t + 76};
        y += 98.0f;
        layout_.sysUpdateRow = {};
        layout_.sysUpdateBtn = {};
        layout_.sysUpdateAutoRow = {};
        layout_.sysUpdateAutoSwitch = {};
        if (hasUpdateSource_) {
            layout_.sysUpdateRow = {mainX, y, mainX + leftW, y + 124.0f};
            layout_.sysUpdateBtn = {layout_.sysUpdateRow.r - 108, layout_.sysUpdateRow.t + 20,
                                    layout_.sysUpdateRow.r - 14, layout_.sysUpdateRow.t + 50};
            layout_.sysUpdateAutoRow = {layout_.sysUpdateRow.l, layout_.sysUpdateRow.t + 58,
                                        layout_.sysUpdateRow.r, layout_.sysUpdateRow.b};
            layout_.sysUpdateAutoSwitch = {layout_.sysUpdateRow.r - 48, layout_.sysUpdateRow.t + 74,
                                           layout_.sysUpdateRow.r - 8, layout_.sysUpdateRow.t + 98};
            y += 134.0f;
        }
        layout_.sysMaintRow = {mainX, y, mainX + leftW, y + 104.0f};
        layout_.sysResetBtn = {layout_.sysMaintRow.l + 14, layout_.sysMaintRow.t + 36, layout_.sysMaintRow.l + 142,
                               layout_.sysMaintRow.t + 68};
        layout_.sysRestoreBtn = {layout_.sysMaintRow.l + 152, layout_.sysMaintRow.t + 36, layout_.sysMaintRow.l + 316,
                                 layout_.sysMaintRow.t + 68};
        contentMaxScroll_ = fmaxf(0.0f, (layout_.sysMaintRow.b - baseT) - layout_.content.H());
    }
    if (contentScroll_ > contentMaxScroll_) contentScroll_ = contentMaxScroll_;
    if (contentScroll_ < 0.0f) contentScroll_ = 0.0f;
    UpdateScrollLayout();
    previewCanvasW_ = layout_.previewCanvas.W();
    previewCanvasH_ = layout_.previewCanvas.H();
    UpdateDropdownLayout();
}

void SettingsUi::UpdateScrollLayout() {
    layout_.scrollTrack = {};
    layout_.scrollThumb = {};
    layout_.scrollUp = {};
    layout_.scrollDown = {};
    layout_.scrollInnerTop = 0.0f;
    layout_.scrollInnerH = 0.0f;
    if (contentMaxScroll_ <= 0.0f) return;

    const float trackX = layout_.content.r + 4.0f;
    const float trackW = 10.0f;
    const float trackTop = layout_.content.t + 2.0f;
    const float trackH = layout_.content.H() - 4.0f;
    layout_.scrollTrack = {trackX, trackTop, trackX + trackW, trackTop + trackH};
    layout_.scrollUp = {trackX, trackTop, trackX + trackW, trackTop + 15.0f};
    layout_.scrollDown = {trackX, trackTop + trackH - 15.0f, trackX + trackW, trackTop + trackH};

    const float innerTop = trackTop + 15.0f;
    const float innerH = fmaxf(24.0f, trackH - 30.0f);
    const float thumbH =
        fminf(innerH, fmaxf(30.0f, innerH * layout_.content.H() / (layout_.content.H() + contentMaxScroll_)));
    const float maxY = innerH - thumbH;
    const float ty = innerTop + (contentMaxScroll_ > 0.0f ? (contentScroll_ / contentMaxScroll_) * maxY : 0.0f);
    layout_.scrollInnerTop = innerTop;
    layout_.scrollInnerH = innerH;
    layout_.scrollThumb = {trackX + 1.5f, ty, trackX + trackW - 1.5f, ty + thumbH};
}

void SettingsUi::ScrollContentTo(float scroll) {
    const float next = Clampf(scroll, 0.0f, contentMaxScroll_);
    if (fabsf(next - contentScroll_) < 0.001f) return;
    contentScroll_ = next;
    editingColor_ = -1;
    BuildLayout();
}

void SettingsUi::ScrollContentBy(float delta) {
    ScrollContentTo(contentScroll_ + delta);
}

void SettingsUi::ScrollToThumbTop(float thumbTop) {
    const float thumbH = layout_.scrollThumb.H();
    const float maxY = layout_.scrollInnerH - thumbH;
    if (maxY <= 0.001f || contentMaxScroll_ <= 0.0f) return;
    const float top = Clampf(thumbTop, layout_.scrollInnerTop, layout_.scrollInnerTop + maxY);
    ScrollContentTo((top - layout_.scrollInnerTop) / maxY * contentMaxScroll_);
}

void SettingsUi::EnsurePreviewSize() {
    if (previewCanvasW_ <= 0.5f || previewCanvasH_ <= 0.5f) {
        previewCfgValid_ = false;
        return;
    }
    if (!previewCfgValid_ || fabsf(previewCfgW_ - previewCanvasW_) > 0.1f || fabsf(previewCfgH_ - previewCanvasH_) > 0.1f ||
        fabsf(previewCfgScale_ - scale_) > 0.001f) {
        previewRunner_.Configure(cfg_, previewMode_, previewCanvasW_, previewCanvasH_, scale_);
        previewRunner_.Restart(previewEngine_);
        previewInput_ = previewRunner_.Input();
        previewCfgW_ = previewCanvasW_;
        previewCfgH_ = previewCanvasH_;
        previewCfgScale_ = scale_;
        previewCfgValid_ = true;
    }
}

void SettingsUi::RefreshPreview() {
    if (previewCanvasW_ <= 0.5f || previewCanvasH_ <= 0.5f) {
        previewCfgValid_ = false;
        return;
    }
    previewRunner_.Configure(cfg_, previewMode_, previewCanvasW_, previewCanvasH_, scale_);
    previewRunner_.Restart(previewEngine_);
    previewInput_ = previewRunner_.Input();
    previewCfgW_ = previewCanvasW_;
    previewCfgH_ = previewCanvasH_;
    previewCfgScale_ = scale_;
    previewCfgValid_ = true;
}

void SettingsUi::AdvancePreview(float dt) {
    const float d = Clampf(dt, 0.0f, 0.05f);
    if (statusTimer_ > 0.0f) {
        statusTimer_ -= d;
        if (statusTimer_ <= 0.0f) statusNote_.clear();
    }
    caretTimer_ += d;
    if (caretTimer_ >= 0.52f) {
        caretTimer_ = 0.0f;
        caretOn_ = !caretOn_;
    }
    if (previewCanvasW_ > 0.5f && previewCanvasH_ > 0.5f && !previewRunner_.Paused()) {
        previewRunner_.Advance(d, previewEngine_);
        previewInput_ = previewRunner_.Input();
    }
}

void SettingsUi::SetPage(SettingsPage page) {
    if (page < SettingsPage::Effects || page >= SettingsPage::Count) page = SettingsPage::Effects;
    if (page_ != page) {
        StopEditingColor();
        openDropdown_ = 0;
        dropHover_ = -1;
        contentScroll_ = 0.0f;
    }
    page_ = page;
    lastPage_ = page;
    BuildLayout();
}

void SettingsUi::SetPreviewMode(PreviewMode mode, bool restart) {
    if (mode < PreviewMode::All || mode >= PreviewMode::Count) mode = PreviewMode::All;
    previewMode_ = mode;
    if (restart) RefreshPreview();
}

void SettingsUi::SetColor(int which, uint32_t rgb) {
    if (which < 0 || which > 1) return;
    rgb &= 0xFFFFFFu;
    cfg_.customPalette = true;
    if (which == 0)
        cfg_.effectPrimary = rgb;
    else
        cfg_.effectSecondary = rgb;
    hexText_[which] = FormatHexColor(rgb);
    colorError_ = false;
    editingColor_ = -1;
    selectAll_ = false;
    RefreshPreview();
}

void SettingsUi::SetStatusNote(const std::wstring& text, float seconds) {
    statusNote_ = text;
    statusTimer_ = seconds;
}

bool SettingsUi::ValidateColor(int* badWhich) const {
    if (!cfg_.customPalette) return true;
    uint32_t c = 0;
    if (!ParseHexColor(hexText_[0], &c)) {
        if (badWhich) *badWhich = 0;
        return false;
    }
    if (!ParseHexColor(hexText_[1], &c)) {
        if (badWhich) *badWhich = 1;
        return false;
    }
    return true;
}

std::wstring SettingsUi::HexText(int which) const {
    return which == 0 ? hexText_[0] : hexText_[1];
}

void SettingsUi::SyncHexFromMode() {
    if (cfg_.customPalette) {
        hexText_[0] = FormatHexColor(cfg_.effectPrimary);
        hexText_[1] = FormatHexColor(cfg_.effectSecondary);
    } else {
        const int theme = (cfg_.theme >= 0 && cfg_.theme < Renderer::kThemeCount) ? cfg_.theme : 0;
        cfg_.effectPrimary = Renderer::ThemeAccentColor(theme);
        cfg_.effectSecondary = Renderer::ThemeAccent2Color(theme);
        hexText_[0] = FormatHexColor(cfg_.effectPrimary);
        hexText_[1] = FormatHexColor(cfg_.effectSecondary);
    }
}

void SettingsUi::StopEditingColor() {
    if (editingColor_ >= 0) {
        uint32_t c = 0;
        if (ParseHexColor(hexText_[editingColor_], &c)) hexText_[editingColor_] = FormatHexColor(c);
    }
    editingColor_ = -1;
    selectAll_ = false;
    caretOn_ = true;
}

void SettingsUi::UpdateColorEdit() {
    if (editingColor_ < 0) return;
    uint32_t rgb = 0;
    if (ParseHexColor(hexText_[editingColor_], &rgb)) {
        colorError_ = false;
        if (editingColor_ == 0)
            cfg_.effectPrimary = rgb;
        else
            cfg_.effectSecondary = rgb;
        RefreshPreview();
    } else {
        colorError_ = true;
    }
}

bool SettingsUi::FamilyEnabled(const Config& cfg, int family) const {
    switch (family) {
        case 0: return cfg.trail;
        case 1: return cfg.glow;
        case 2: return cfg.clickBounce;
        case 3: return cfg.focus;
        case 4: return cfg.dragInertia;
        case 5: return cfg.scroll;
        default: return false;
    }
}

int SettingsUi::FamilyStyle(const Config& cfg, int family) const {
    switch (family) {
        case 0: return ClampStyle(cfg.trailStyle, kTrailStyleCount, kDefaultTrailStyle);
        case 1: return ClampStyle(cfg.glowStyle, kGlowStyleCount, kDefaultGlowStyle);
        case 2: return ClampStyle(cfg.clickStyle, kClickStyleCount, kDefaultClickStyle);
        case 3: return ClampStyle(cfg.focusStyle, kFocusStyleCount, kDefaultFocusStyle);
        case 4: return ClampStyle(cfg.dragStyle, kDragStyleCount, kDefaultDragStyle);
        case 5: return ClampStyle(cfg.scrollStyle, kScrollStyleCount, kDefaultScrollStyle);
        default: return 0;
    }
}

int SettingsUi::FamilyCount(int family) const {
    switch (family) {
        case 0: return kTrailStyleCount;
        case 1: return kGlowStyleCount;
        case 2: return kClickStyleCount;
        case 3: return kFocusStyleCount;
        case 4: return kDragStyleCount;
        case 5: return kScrollStyleCount;
        default: return 0;
    }
}

const EffectChoice* SettingsUi::FamilyChoice(int family, int style) const {
    switch (family) {
        case 0: return TrailChoice(style);
        case 1: return GlowChoice(style);
        case 2: return ClickChoice(style);
        case 3: return FocusChoice(style);
        case 4: return DragChoice(style);
        case 5: return ScrollChoice(style);
        default: return TrailChoice(0);
    }
}

const EffectChoice* SettingsUi::FamilyChoiceAt(int family, int index) const {
    return FamilyChoice(family, ClampStyle(index, FamilyCount(family)));
}

void SettingsUi::SetFamilyEnabled(int family, bool on) {
    switch (family) {
        case 0: cfg_.trail = on; break;
        case 1: cfg_.glow = on; break;
        case 2: cfg_.clickBounce = on; break;
        case 3: cfg_.focus = on; break;
        case 4: cfg_.dragInertia = on; break;
        case 5: cfg_.scroll = on; break;
        default: break;
    }
    RefreshPreview();
}

void SettingsUi::SetFamilyStyle(int family, int style) {
    style = ClampStyle(style, FamilyCount(family));
    switch (family) {
        case 0: cfg_.trailStyle = style; cfg_.trail = true; break;
        case 1: cfg_.glowStyle = style; cfg_.glow = true; break;
        case 2: cfg_.clickStyle = style; cfg_.clickBounce = true; break;
        case 3: cfg_.focusStyle = style; cfg_.focus = true; break;
        case 4: cfg_.dragStyle = style; cfg_.dragInertia = true; break;
        case 5: cfg_.scrollStyle = style; cfg_.scroll = true; break;
        default: break;
    }
    previewMode_ = static_cast<PreviewMode>(family + 1);
    RefreshPreview();
}

void SettingsUi::SelectPreviewForFamily(int family) {
    if (family < 0 || family > 5) return;
    previewMode_ = static_cast<PreviewMode>(family + 1);
    RefreshPreview();
}

void SettingsUi::ApplyPaletteSwatchColor(int which, uint32_t rgb) {
    SetColor(which, rgb);
}

std::wstring SettingsUi::PreviewStyleName() const {
    const PreviewMode fam = previewRunner_.ActiveFamily();
    if (fam == PreviewMode::All || previewRunner_.Paused()) return L"";
    const int idx = (int)fam - 1;
    if (idx < 0 || idx > 5) return L"";
    return FamilyChoice(idx, FamilyStyle(cfg_, idx))->name;
}

std::wstring SettingsUi::PreviewCaption() const {
    if (!cfg_.enabled) return L"灵动鼠标已暂停";
    if (previewRunner_.Paused()) return L"没有启用中的特效";
    if (previewRunner_.Mode() == PreviewMode::All) return L"全部特效";
    const PreviewMode active = previewRunner_.ActiveFamily();
    const int idx = (int)active - 1;
    if (idx < 0 || idx > 5) return L"";
    std::wstring text = std::wstring(kFamilyNames[idx]) + L" · " + PreviewStyleName();
    if (previewRunner_.PreviewOnly()) text += L"（已关闭 · 仅预览）";
    return text;
}

UiRect SettingsUi::ScrollRect(const UiRect& r) const {
    return r;
}
void SettingsUi::UpdateDropdownLayout() {
    layout_.dropFamily = -1;
    layout_.dropCount = 0;
    layout_.dropVisible = 0;
    layout_.dropFirst = 0;
    layout_.dropLast = 0;
    if (openDropdown_ <= 0) return;
    const int family = openDropdown_ - 1;
    if (family < 0 || family > 5) return;
    layout_.dropFamily = family;
    layout_.dropCount = FamilyCount(family);
    layout_.dropVisible = std::min(layout_.dropCount, 8);
    const int sel = FamilyStyle(cfg_, family);
    const int maxScroll = std::max(0, layout_.dropCount - layout_.dropVisible);
    dropScroll_ = std::max(0, std::min(dropScroll_, maxScroll));
    if (sel < dropScroll_) dropScroll_ = sel;
    if (sel >= dropScroll_ + layout_.dropVisible) dropScroll_ = sel - layout_.dropVisible + 1;
    dropScroll_ = std::max(0, std::min(dropScroll_, maxScroll));
    layout_.dropFirst = dropScroll_;
    layout_.dropLast = std::min(layout_.dropCount, dropScroll_ + layout_.dropVisible);
    layout_.dropRowH = 28.0f;
    const float width = 196.0f;
    const float height = layout_.dropVisible * layout_.dropRowH + 8.0f;
    const UiRect anchor = layout_.fxCombo[family];
    float x = anchor.l;
    if (x + width > wDip_ - 12.0f) x = wDip_ - 12.0f - width;
    if (x < 12.0f) x = 12.0f;
    float y = anchor.b + 4.0f;
    if (y + height > hDip_ - 12.0f) y = anchor.t - height - 4.0f;
    if (y < 12.0f) y = 12.0f;
    layout_.dropRect = {x, y, x + width, y + height};
    for (int i = layout_.dropFirst; i < layout_.dropLast; ++i) {
        const float iy = layout_.dropRect.t + 4.0f + (float)(i - layout_.dropFirst) * layout_.dropRowH;
        layout_.dropItems[i] = {layout_.dropRect.l + 4.0f, iy, layout_.dropRect.r - 4.0f, iy + layout_.dropRowH - 2.0f};
    }
    layout_.dropContentBottom = layout_.dropRect.b;
}

int SettingsUi::DropdownHit(float x, float y) const {
    if (openDropdown_ <= 0) return -1;
    for (int i = layout_.dropFirst; i < layout_.dropLast; ++i) {
        if (layout_.dropItems[i].Contains(x, y)) return i;
    }
    return -1;
}

int SettingsUi::HitTest(float x, float y) const {
    for (int i = 0; i < 4; ++i)
        if (layout_.nav[i].Contains(x, y)) return UID_NAV + i;
    if (layout_.masterCard.Contains(x, y)) return UID_MASTER;
    if (layout_.btnSave.Contains(x, y)) return UID_SAVE;
    if (layout_.previewCard.W() > 0.5f) {
        for (int i = 0; i < 7; ++i)
            if (layout_.chips[i].Contains(x, y)) return UID_CHIP + i;
    }
    if (layout_.scrollTrack.W() > 0.0f) {
        if (layout_.scrollUp.Contains(x, y)) return UID_SCROLL_UP;
        if (layout_.scrollDown.Contains(x, y)) return UID_SCROLL_DOWN;
        if (layout_.scrollThumb.Contains(x, y)) return UID_SCROLL_THUMB;
        if (layout_.scrollTrack.Contains(x, y)) return UID_SCROLL_TRACK;
    }
    if (!layout_.content.Contains(x, y)) return UID_NONE;
    if (page_ == SettingsPage::Effects) {
        for (int i = 0; i < 6; ++i) {
            if (layout_.fxCombo[i].Contains(x, y)) return UID_FX_COMBO + i;
            if (layout_.fxSwitch[i].Contains(x, y)) return UID_FX_SWITCH + i;
            if (layout_.fxCards[i].Contains(x, y)) return UID_FX_CARD + i;
        }
        if (layout_.sensSlider.Contains(x, y)) return UID_SENS;
        if (layout_.arcRow.Contains(x, y)) return UID_ARC_SWITCH;
        if (layout_.tiltRow.Contains(x, y)) return UID_TILT_SWITCH;
    } else if (page_ == SettingsPage::Palette) {
        for (int i = 0; i < 2; ++i) {
            if (layout_.palSwatch[i].Contains(x, y)) return UID_PAL_SWATCH + i;
            if (layout_.palHex[i].Contains(x, y)) return UID_PAL_HEX + i;
            if (layout_.palModes[i].Contains(x, y)) return UID_PAL_MODE + i;
        }
        if (layout_.palSwap.Contains(x, y)) return UID_PAL_SWAP;
        if (layout_.palReset.Contains(x, y)) return UID_PAL_RESET;
        if (layout_.intenSlider.Contains(x, y)) return UID_INTEN;
    } else if (page_ == SettingsPage::Appearance) {
        for (int i = 0; i < 5; ++i)
            if (layout_.themeCards[i].Contains(x, y)) return UID_THEME + i;
        if (layout_.fpsSlider.Contains(x, y)) return UID_FPS;
        if (layout_.dimTextRow.Contains(x, y)) return UID_DIM_TEXT;
        if (layout_.dimHandRow.Contains(x, y)) return UID_DIM_HAND;
    } else {
        if (layout_.sysAutoRow.Contains(x, y)) return UID_SYS_AUTO;
        if (layout_.sysUiaBtn.Contains(x, y)) return UID_SYS_UIA;
        if (hasUpdateSource_ && layout_.sysUpdateBtn.Contains(x, y)) return UID_SYS_UPDATE;
        if (hasUpdateSource_ && layout_.sysUpdateAutoRow.Contains(x, y)) return UID_SYS_AUTO_UPDATE;
        if (layout_.sysResetBtn.Contains(x, y)) return UID_SYS_RESET;
        if (layout_.sysRestoreBtn.Contains(x, y)) return UID_SYS_RESTORE;
    }
    return UID_NONE;
}

void SettingsUi::OpenDropdown(int family) {
    openDropdown_ = family + 1;
    dropHover_ = -1;
    dropScroll_ = 0;
    previewMode_ = static_cast<PreviewMode>(family + 1);
    RefreshPreview();
    BuildLayout();
}

void SettingsUi::CloseDropdown() {
    openDropdown_ = 0;
    dropHover_ = -1;
    dropScroll_ = 0;
    BuildLayout();
}

void SettingsUi::SelectDropdownIndex(int idx) {
    if (openDropdown_ <= 0) return;
    const int family = openDropdown_ - 1;
    if (idx < 0 || idx >= FamilyCount(family)) return;
    openDropdown_ = 0;
    dropHover_ = -1;
    SetFamilyStyle(family, idx);
    BuildLayout();
}

void SettingsUi::Activate(int id) {
    if (id == UID_NONE) return;
    if (id >= UID_NAV && id < UID_NAV + 4) {
        SetPage(static_cast<SettingsPage>(id - UID_NAV));
        return;
    }
    if (id == UID_MASTER) {
        cfg_.enabled = !cfg_.enabled;
        RefreshPreview();
        return;
    }
    if (id == UID_SAVE) {
        int bad = -1;
        if (!ValidateColor(&bad)) {
            colorError_ = true;
            SetStatusNote(L"颜色格式应为 #RRGGBB，请检查主色和点缀色。", 3.0f);
            focusId_ = UID_PAL_HEX + (bad < 0 ? 0 : bad);
            return;
        }
        action_ = UiAction::Save;
        return;
    }
    if (id >= UID_CHIP && id < UID_CHIP + 7) {
        SetPreviewMode(static_cast<PreviewMode>(id - UID_CHIP));
        return;
    }
    if (id >= UID_FX_CARD && id < UID_FX_CARD + 6) {
        SelectPreviewForFamily(id - UID_FX_CARD);
        return;
    }
    if (id >= UID_FX_COMBO && id < UID_FX_COMBO + 6) {
        OpenDropdown(id - UID_FX_COMBO);
        return;
    }
    if (id >= UID_FX_SWITCH && id < UID_FX_SWITCH + 6) {
        const int family = id - UID_FX_SWITCH;
        SetFamilyEnabled(family, !FamilyEnabled(cfg_, family));
        previewMode_ = static_cast<PreviewMode>(family + 1);
        RefreshPreview();
        return;
    }
    if (id == UID_SENS || id == UID_INTEN || id == UID_FPS) return;
    if (id >= UID_SCROLL_TRACK && id <= UID_SCROLL_DOWN) return;
    if (id == UID_ARC_SWITCH) {
        cfg_.arc = !cfg_.arc;
        RefreshPreview();
        return;
    }
    if (id == UID_TILT_SWITCH) {
        cfg_.pointerTilt = !cfg_.pointerTilt;
        previewMode_ = PreviewMode::All;
        RefreshPreview();
        return;
    }
    if (id == UID_DIM_TEXT) {
        cfg_.dimOnText = !cfg_.dimOnText;
        RefreshPreview();
        return;
    }
    if (id == UID_DIM_HAND) {
        cfg_.dimOnHand = !cfg_.dimOnHand;
        RefreshPreview();
        return;
    }
    if (id >= UID_PAL_MODE && id < UID_PAL_MODE + 2) {
        const bool custom = (id - UID_PAL_MODE) == 1;
        if (custom != cfg_.customPalette) {
            cfg_.customPalette = custom;
            SyncHexFromMode();
            RefreshPreview();
        }
        return;
    }
    if (id >= UID_PAL_SWATCH && id < UID_PAL_SWATCH + 2) {
        action_ = (id == UID_PAL_SWATCH) ? UiAction::PickPrimary : UiAction::PickSecondary;
        return;
    }
    if (id >= UID_PAL_HEX && id < UID_PAL_HEX + 2) {
        const int which = id - UID_PAL_HEX;
        if (!cfg_.customPalette) {
            cfg_.customPalette = true;
            SyncHexFromMode();
            RefreshPreview();
        }
        editingColor_ = which;
        colorError_ = false;
        selectAll_ = true;
        caretOn_ = true;
        caretTimer_ = 0.0f;
        focusId_ = id;
        return;
    }
    if (id == UID_PAL_SWAP) {
        if (cfg_.customPalette) {
            std::swap(cfg_.effectPrimary, cfg_.effectSecondary);
            std::swap(hexText_[0], hexText_[1]);
            colorError_ = false;
            RefreshPreview();
        }
        return;
    }
    if (id == UID_PAL_RESET) {
        cfg_.customPalette = true;
        const int theme = (cfg_.theme >= 0 && cfg_.theme < Renderer::kThemeCount) ? cfg_.theme : 0;
        cfg_.effectPrimary = Renderer::ThemeAccentColor(theme);
        cfg_.effectSecondary = Renderer::ThemeAccent2Color(theme);
        hexText_[0] = FormatHexColor(cfg_.effectPrimary);
        hexText_[1] = FormatHexColor(cfg_.effectSecondary);
        colorError_ = false;
        editingColor_ = -1;
        RefreshPreview();
        return;
    }
    if (id >= UID_THEME && id < UID_THEME + 5) {
        cfg_.theme = id - UID_THEME;
        SyncHexFromMode();
        RefreshPreview();
        return;
    }
    if (id == UID_SYS_AUTO) {
        autoStart_ = !autoStart_;
        return;
    }
    if (id == UID_SYS_UIA) {
        action_ = UiAction::ToggleUia;
        return;
    }
    if (id == UID_SYS_UPDATE) {
        action_ = UiAction::CheckUpdate;
        return;
    }
    if (id == UID_SYS_AUTO_UPDATE) {
        cfg_.autoUpdate = !cfg_.autoUpdate;
        return;
    }
    if (id == UID_SYS_RESET) {
        const bool keepAuto = autoStart_;
        const bool keepAutoUpdate = cfg_.autoUpdate;
        cfg_ = Config{};
        autoStart_ = keepAuto;
        cfg_.autoUpdate = keepAutoUpdate;
        openDropdown_ = 0;
        editingColor_ = -1;
        colorError_ = false;
        contentScroll_ = 0.0f;
        SyncHexFromMode();
        RefreshPreview();
        SetStatusNote(L"已恢复默认设置，点击「保存」后生效。", 3.0f);
        BuildLayout();
        return;
    }
    if (id == UID_SYS_RESTORE) {
        cfg_.enabled = false;
        RefreshPreview();
        SetStatusNote(L"已暂停灵动鼠标并还原系统光标。", 2.8f);
        action_ = UiAction::RestorePointer;
        return;
    }
}

void SettingsUi::FocusOrder(std::vector<int>& order) const {
    order.push_back(UID_MASTER);
    if (page_ == SettingsPage::Effects) {
        for (int i = 0; i < 6; ++i) {
            order.push_back(UID_FX_SWITCH + i);
            order.push_back(UID_FX_COMBO + i);
        }
        order.push_back(UID_SENS);
        order.push_back(UID_ARC_SWITCH);
        order.push_back(UID_TILT_SWITCH);
    } else if (page_ == SettingsPage::Palette) {
        order.push_back(UID_PAL_MODE);
        order.push_back(UID_PAL_MODE + 1);
        for (int i = 0; i < 2; ++i) {
            order.push_back(UID_PAL_SWATCH + i);
            order.push_back(UID_PAL_HEX + i);
        }
        order.push_back(UID_PAL_SWAP);
        order.push_back(UID_PAL_RESET);
        order.push_back(UID_INTEN);
    } else if (page_ == SettingsPage::Appearance) {
        for (int i = 0; i < 5; ++i) order.push_back(UID_THEME + i);
        order.push_back(UID_FPS);
        order.push_back(UID_DIM_TEXT);
        order.push_back(UID_DIM_HAND);
    } else {
        order.push_back(UID_SYS_AUTO);
        order.push_back(UID_SYS_UIA);
        if (hasUpdateSource_) {
            order.push_back(UID_SYS_AUTO_UPDATE);
            order.push_back(UID_SYS_UPDATE);
        }
        order.push_back(UID_SYS_RESET);
        order.push_back(UID_SYS_RESTORE);
    }
    for (int i = 0; i < 7; ++i) order.push_back(UID_CHIP + i);
    order.push_back(UID_SAVE);
}

void SettingsUi::CycleFocus(int dir) {
    std::vector<int> order;
    FocusOrder(order);
    if (order.empty()) return;
    int idx = -1;
    for (int i = 0; i < (int)order.size(); ++i)
        if (order[i] == focusId_) idx = i;
    idx = idx < 0 ? (dir > 0 ? 0 : (int)order.size() - 1) : (idx + dir + (int)order.size()) % (int)order.size();
    focusId_ = order[idx];
}

int SettingsUi::SliderCount(int id) const {
    if (id == UID_SENS || id == UID_INTEN) return 3;
    if (id == UID_FPS) return 5;
    return 0;
}

int SettingsUi::SliderIndex(int id) const {
    if (id == UID_SENS) return std::max(0, std::min(2, cfg_.focusSensitivity));
    if (id == UID_INTEN) return std::max(0, std::min(2, cfg_.effectIntensity));
    if (id == UID_FPS) {
        for (int i = 0; i < 5; ++i)
            if (kFpsValues[i] == cfg_.fps) return i;
        return 0;
    }
    return 0;
}

UiRect SettingsUi::SliderRect(int id) const {
    if (id == UID_SENS) return layout_.sensSlider;
    if (id == UID_INTEN) return layout_.intenSlider;
    if (id == UID_FPS) return layout_.fpsSlider;
    return UiRect{};
}

int SettingsUi::SliderIndexFromX(float left, float right, float x, int count) {
    if (count <= 1 || right <= left) return 0;
    const float t = Clampf((x - left) / (right - left), 0.0f, 1.0f);
    int idx = (int)lroundf(t * (float)(count - 1));
    if (idx < 0) idx = 0;
    if (idx >= count) idx = count - 1;
    return idx;
}

void SettingsUi::SetSliderIndex(int id, int index) {
    const int count = SliderCount(id);
    if (count <= 0) return;
    index = std::max(0, std::min(count - 1, index));
    if (index == SliderIndex(id)) return;
    if (id == UID_SENS)
        cfg_.focusSensitivity = index;
    else if (id == UID_INTEN)
        cfg_.effectIntensity = index;
    else if (id == UID_FPS)
        cfg_.fps = kFpsValues[index];
    if (id != UID_FPS) RefreshPreview();
}

void SettingsUi::UpdateSliderFromX(int id, float x) {
    const UiRect r = SliderRect(id);
    if (r.W() <= 0.0f) return;
    const int count = SliderCount(id);
    if (count <= 0) return;
    SetSliderIndex(id, SliderIndexFromX(r.l + 10.0f, r.r - 10.0f, x, count));
}

void SettingsUi::OnCaptureLost() {
    activeId_ = 0;
    sliderDrag_ = 0;
    scrollDrag_ = 0;
}

void SettingsUi::OnMouseMove(float x, float y) {
    if (openDropdown_ > 0) {
        dropHover_ = DropdownHit(x, y);
        hoverId_ = 0;
        hoverHand_ = dropHover_ >= 0 || layout_.dropRect.Contains(x, y);
        return;
    }
    if (sliderDrag_ != 0) {
        UpdateSliderFromX(sliderDrag_, x);
        hoverId_ = sliderDrag_;
        hoverHand_ = true;
        return;
    }
    if (scrollDrag_ != 0) {
        ScrollToThumbTop(y - scrollDragOffset_);
        hoverId_ = UID_SCROLL_THUMB;
        hoverHand_ = true;
        return;
    }
    const int id = HitTest(x, y);
    hoverId_ = id;
    hoverHand_ = id != UID_NONE;
}

void SettingsUi::OnMouseLeave() {
    hoverId_ = 0;
    dropHover_ = -1;
    hoverHand_ = false;
    if (sliderDrag_ == 0 && scrollDrag_ == 0) activeId_ = 0;
}

void SettingsUi::OnMouseDown(float x, float y) {
    if (openDropdown_ > 0) {
        const int idx = DropdownHit(x, y);
        if (idx >= 0) {
            activeId_ = UID_DROP_ITEM;
            dropHover_ = idx;
        } else if (!layout_.dropRect.Contains(x, y)) {
            CloseDropdown();
            activeId_ = 0;
        }
        return;
    }
    const int id = HitTest(x, y);
    if (id == UID_NONE) {
        StopEditingColor();
        activeId_ = 0;
        return;
    }
    if (id == UID_SCROLL_UP || id == UID_SCROLL_DOWN || id == UID_SCROLL_TRACK || id == UID_SCROLL_THUMB) {
        StopEditingColor();
        activeId_ = id;
        if (id == UID_SCROLL_UP) {
            ScrollContentBy(-48.0f);
        } else if (id == UID_SCROLL_DOWN) {
            ScrollContentBy(48.0f);
        } else if (id == UID_SCROLL_TRACK) {
            scrollDrag_ = 1;
            scrollDragOffset_ = layout_.scrollThumb.H() * 0.5f;
            activeId_ = UID_SCROLL_THUMB;
            ScrollToThumbTop(y - scrollDragOffset_);
        } else {
            scrollDrag_ = 1;
            scrollDragOffset_ = y - layout_.scrollThumb.t;
        }
        return;
    }
    activeId_ = id;
    focusId_ = id;
    if (id == UID_PAL_HEX || id == UID_PAL_HEX + 1) {
        Activate(id);
        activeId_ = 0;
        return;
    }
    StopEditingColor();
    if (id == UID_SENS || id == UID_INTEN || id == UID_FPS) {
        sliderDrag_ = id;
        UpdateSliderFromX(id, x);
    }
}

void SettingsUi::OnMouseUp(float x, float y) {
    if (openDropdown_ > 0) {
        const int idx = DropdownHit(x, y);
        const bool wasItem = activeId_ == UID_DROP_ITEM;
        activeId_ = 0;
        if (wasItem && idx >= 0) SelectDropdownIndex(idx);
        return;
    }
    if (sliderDrag_ != 0) {
        const int id = sliderDrag_;
        sliderDrag_ = 0;
        activeId_ = 0;
        UpdateSliderFromX(id, x);
        return;
    }
    if (scrollDrag_ != 0) {
        scrollDrag_ = 0;
        activeId_ = 0;
        const int id = HitTest(x, y);
        hoverId_ = id;
        hoverHand_ = id != UID_NONE;
        return;
    }
    const int id = activeId_;
    activeId_ = 0;
    if (id == UID_NONE) return;
    if (id >= UID_SCROLL_TRACK && id <= UID_SCROLL_DOWN) return;
    if (HitTest(x, y) == id) Activate(id);
}

void SettingsUi::OnWheel(float x, float y, int delta) {
    if (openDropdown_ > 0) {
        const int maxScroll = std::max(0, layout_.dropCount - layout_.dropVisible);
        dropScroll_ = std::max(0, std::min(dropScroll_ - delta / 120, maxScroll));
        UpdateDropdownLayout();
        return;
    }
    if ((layout_.content.Contains(x, y) || layout_.scrollTrack.Contains(x, y)) && contentMaxScroll_ > 0.0f) {
        ScrollContentBy(-(float)delta / 120.0f * 48.0f);
    }
}

void SettingsUi::OnKeyDown(int vk, bool ctrl) {
    if (editingColor_ >= 0) {
        if (ctrl && (vk == 'A' || vk == 'a')) {
            selectAll_ = true;
            caretOn_ = true;
            caretTimer_ = 0.0f;
            return;
        }
        if (ctrl && (vk == 'C' || vk == 'c')) {
            if (OpenClipboard(nullptr)) {
                EmptyClipboard();
                const std::wstring& s = hexText_[editingColor_];
                const size_t bytes = (s.size() + 1) * sizeof(wchar_t);
                if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
                    if (void* dst = GlobalLock(mem)) {
                        memcpy(dst, s.c_str(), bytes);
                        GlobalUnlock(mem);
                        if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
                    } else {
                        GlobalFree(mem);
                    }
                }
                CloseClipboard();
            }
            return;
        }
        if (ctrl && (vk == 'V' || vk == 'v')) {
            std::wstring pasted;
            if (OpenClipboard(nullptr)) {
                if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                    if (const wchar_t* src = (const wchar_t*)GlobalLock(h)) {
                        pasted = src;
                        GlobalUnlock(h);
                    }
                }
                CloseClipboard();
            }
            std::wstring filtered;
            for (wchar_t c : pasted) {
                if (c == L'#' && filtered.empty()) {
                    filtered.push_back(c);
                } else if ((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F')) {
                    filtered.push_back(c >= L'a' && c <= L'f' ? (wchar_t)(c - L'a' + L'A') : c);
                }
                if (filtered.size() >= 7) break;
            }
            if (!filtered.empty()) {
                std::wstring& s = hexText_[editingColor_];
                if (selectAll_) s.clear();
                s += filtered;
                if (s.size() > 7) s.resize(7);
                selectAll_ = false;
                caretOn_ = true;
                caretTimer_ = 0.0f;
                UpdateColorEdit();
            }
            return;
        }
        if (vk == VK_BACK) {
            if (selectAll_)
                hexText_[editingColor_].clear();
            else if (!hexText_[editingColor_].empty())
                hexText_[editingColor_].pop_back();
            selectAll_ = false;
            UpdateColorEdit();
            return;
        }
        if (vk == VK_DELETE) {
            if (selectAll_) hexText_[editingColor_].clear();
            selectAll_ = false;
            UpdateColorEdit();
            return;
        }
        if (vk == VK_RETURN || vk == VK_ESCAPE) {
            StopEditingColor();
            return;
        }
        if (vk == VK_TAB) {
            StopEditingColor();
            CycleFocus((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
            return;
        }
        return;
    }
    if (openDropdown_ > 0) {
        const int family = openDropdown_ - 1;
        const int count = layout_.dropCount;
        if (vk == VK_ESCAPE) {
            CloseDropdown();
            return;
        }
        if (vk == VK_UP || vk == VK_DOWN) {
            int sel = dropHover_ >= 0 ? dropHover_ : FamilyStyle(cfg_, family);
            sel += (vk == VK_DOWN ? 1 : -1);
            if (sel < 0) sel = count - 1;
            if (sel >= count) sel = 0;
            dropHover_ = sel;
            const int maxScroll = std::max(0, count - layout_.dropVisible);
            if (sel < dropScroll_) dropScroll_ = sel;
            if (sel >= dropScroll_ + layout_.dropVisible) dropScroll_ = sel - layout_.dropVisible + 1;
            dropScroll_ = std::max(0, std::min(dropScroll_, maxScroll));
            UpdateDropdownLayout();
            return;
        }
        if (vk == VK_RETURN || vk == VK_SPACE) {
            SelectDropdownIndex(dropHover_ >= 0 ? dropHover_ : FamilyStyle(cfg_, family));
            return;
        }
        if (vk == VK_TAB) {
            CloseDropdown();
            CycleFocus((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
            return;
        }
        return;
    }
    if (vk == VK_TAB) {
        CycleFocus((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
        return;
    }
    if (vk == VK_RETURN) {
        if (focusId_ == UID_SAVE || focusId_ == 0)
            Activate(UID_SAVE);
        else
            Activate(focusId_);
        return;
    }
    if (vk == VK_SPACE) {
        if (focusId_ != 0) Activate(focusId_);
        return;
    }
    if (vk == VK_HOME || vk == VK_END) {
        if (focusId_ == UID_SENS || focusId_ == UID_INTEN || focusId_ == UID_FPS) {
            const int last = SliderCount(focusId_) - 1;
            SetSliderIndex(focusId_, vk == VK_HOME ? 0 : last);
            return;
        }
    }
    if (vk == VK_LEFT || vk == VK_RIGHT) {
        const int dir = vk == VK_RIGHT ? 1 : -1;
        if (focusId_ == UID_SENS || focusId_ == UID_INTEN || focusId_ == UID_FPS) {
            SetSliderIndex(focusId_, SliderIndex(focusId_) + dir);
        } else if (focusId_ >= UID_FX_COMBO && focusId_ < UID_FX_COMBO + 6) {
            const int family = focusId_ - UID_FX_COMBO;
            const int count = FamilyCount(family);
            int style = FamilyStyle(cfg_, family) + dir;
            if (style < 0) style = count - 1;
            if (style >= count) style = 0;
            SetFamilyStyle(family, style);
        } else if (focusId_ >= UID_CHIP && focusId_ < UID_CHIP + 7) {
            int mode = (focusId_ - UID_CHIP) + dir;
            mode = std::max(0, std::min(6, mode));
            focusId_ = UID_CHIP + mode;
            SetPreviewMode(static_cast<PreviewMode>(mode));
        } else if (focusId_ >= UID_THEME && focusId_ < UID_THEME + 5) {
            int t = cfg_.theme + dir;
            if (t < 0) t = Renderer::kThemeCount - 1;
            if (t >= Renderer::kThemeCount) t = 0;
            Activate(UID_THEME + t);
            focusId_ = UID_THEME + t;
        }
        return;
    }
    if (vk == VK_UP || vk == VK_DOWN) {
        if (contentMaxScroll_ > 0.0f) {
            contentScroll_ = Clampf(contentScroll_ + (vk == VK_DOWN ? 32.0f : -32.0f), 0.0f, contentMaxScroll_);
            BuildLayout();
        }
    }
}

void SettingsUi::OnChar(wchar_t ch) {
    if (editingColor_ < 0) return;
    const bool valid = (ch == L'#') || (ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'f') ||
                       (ch >= L'A' && ch <= L'F');
    if (!valid) return;
    std::wstring& s = hexText_[editingColor_];
    if (selectAll_) {
        s.clear();
        selectAll_ = false;
    }
    if (s.size() < 7) s.push_back(ch);
    caretOn_ = true;
    caretTimer_ = 0.0f;
    UpdateColorEdit();
}

UiAction SettingsUi::ConsumeAction() {
    const UiAction a = action_;
    action_ = UiAction::None;
    return a;
}

void SettingsUi::SnapshotOpenFamilyDropdown(int family) {
    if (family < 0 || family > 5) family = 2;
    SetPage(SettingsPage::Effects);
    previewMode_ = static_cast<PreviewMode>(family + 1);
    RefreshPreview();
    openDropdown_ = family + 1;
    dropHover_ = -1;
    dropScroll_ = 0;
    BuildLayout();
}

void SettingsUi::SnapshotFocusColorField(int which) {
    SetPage(SettingsPage::Palette);
    cfg_.customPalette = true;
    SyncHexFromMode();
    RefreshPreview();
    editingColor_ = which;
    selectAll_ = false;
    focusId_ = UID_PAL_HEX + which;
    BuildLayout();
}
void SettingsUi::DrawText(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const std::wstring& text, const UiRect& r,
                          IDWriteTextFormat* fmt, uint32_t color, float alpha, DWRITE_TEXT_ALIGNMENT align,
                          DWRITE_PARAGRAPH_ALIGNMENT valign) {
    if (!fmt || text.empty()) return;
    fmt->SetTextAlignment(align);
    fmt->SetParagraphAlignment(valign);
    br->SetColor(ColorF(color, Clampf(alpha, 0.0f, 1.0f)));
    rt->DrawText(text.c_str(), (UINT32)text.size(), fmt, ToD2D(r), br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void SettingsUi::DrawCard(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, float radius, bool elevated) {
    if (elevated) {
        br->SetColor(ColorF(0x1B2440, 0.035f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t + 2.0f, r.r, r.b + 2.0f}, radius + 1.0f, radius + 1.0f}, br);
    }
    br->SetColor(ColorF(kWhite, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, radius, radius}, br);
    br->SetColor(ColorF(kBorder, 1.0f));
    rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, radius, radius}, br, 1.0f);
}

void SettingsUi::DrawFocusRing(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, float radius) {
    br->SetColor(ColorF(kAccent, 0.85f));
    rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{r.l - 2.0f, r.t - 2.0f, r.r + 2.0f, r.b + 2.0f}, radius + 2.0f, radius + 2.0f},
                             br, 1.6f);
}

void SettingsUi::DrawSwitch(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, bool on, bool hover,
                            bool focus) {
    const float w = 38.0f, h = 22.0f;
    const float x = r.l + (r.W() - w) * 0.5f;
    const float y = r.t + (r.H() - h) * 0.5f;
    if (focus) DrawFocusRing(rt, br, UiRect{x, y, x + w, y + h}, h * 0.5f);
    br->SetColor(ColorF(on ? (hover ? MixRgb(kAccent, kWhite, 0.10f) : kAccent) : (hover ? 0xC5CDDD : 0xD5DBE6), 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{x, y, x + w, y + h}, h * 0.5f, h * 0.5f}, br);
    const float kx = on ? x + w - 11.0f : x + 11.0f;
    br->SetColor(ColorF(0x1B2440, 0.12f));
    rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{kx, y + h * 0.5f + 1.0f}, 8.3f, 8.3f}, br);
    br->SetColor(ColorF(kWhite, 1.0f));
    rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{kx, y + h * 0.5f}, 8.0f, 8.0f}, br);
}

void SettingsUi::DrawCombo(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, const std::wstring& text,
                           bool hover, bool open, bool focus) {
    if (focus) DrawFocusRing(rt, br, r, 8.0f);
    br->SetColor(ColorF(hover || open ? 0xF8FAFF : kWhite, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 8.0f, 8.0f}, br);
    br->SetColor(ColorF(open || hover ? kAccent : 0xDCE2EC, open ? 0.95f : 1.0f));
    rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 8.0f, 8.0f}, br, open ? 1.4f : 1.0f);
    DrawText(rt, br, text, UiRect{r.l + 10.0f, r.t, r.r - 28.0f, r.b}, fmtBodyBold_, kText, 1.0f,
             DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    const float cx = r.r - 15.0f, cy = (r.t + r.b) * 0.5f;
    br->SetColor(ColorF(kText2, 1.0f));
    rt->DrawLine(D2D1_POINT_2F{cx - 4.0f, cy - 2.0f}, D2D1_POINT_2F{cx, cy + 2.0f}, br, 1.6f, nullptr);
    rt->DrawLine(D2D1_POINT_2F{cx, cy + 2.0f}, D2D1_POINT_2F{cx + 4.0f, cy - 2.0f}, br, 1.6f, nullptr);
}

void SettingsUi::DrawPillButton(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r,
                                const std::wstring& text, bool primary, bool hover, bool pressed, bool focus,
                                bool danger, bool disabled) {
    if (focus) DrawFocusRing(rt, br, r, 9.0f);
    uint32_t bg = kWhite;
    uint32_t fg = kText;
    uint32_t border = 0xD8DFEA;
    if (primary) {
        bg = hover ? MixRgb(kAccent, kWhite, 0.12f) : kAccent;
        if (pressed) bg = MixRgb(kAccent, 0x000000, 0.12f);
        fg = kWhite;
        border = bg;
    } else if (danger) {
        bg = hover ? 0xFFF5F5 : kWhite;
        fg = kDanger;
        border = hover ? kDanger : 0xE8D5D5;
    } else {
        bg = hover ? kHover : kWhite;
        if (pressed) bg = kPressed;
    }
    if (disabled) {
        bg = 0xF1F3F8;
        fg = kDisabled;
        border = 0xE6EAF2;
    }
    br->SetColor(ColorF(bg, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 9.0f, 9.0f}, br);
    br->SetColor(ColorF(border, 1.0f));
    rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 9.0f, 9.0f}, br, 1.0f);
    DrawText(rt, br, text, UiRect{r.l + 4.0f, r.t, r.r - 4.0f, r.b}, fmtButton_, fg, 1.0f,
             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

void SettingsUi::DrawSlider(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r,
                            const wchar_t* const* labels, int count, int selected, int id, bool hover, bool focused,
                            bool dragging) {
    (void)id;
    if (count <= 0 || r.W() < 40.0f) return;
    const int sel = std::max(0, std::min(count - 1, selected));
    if (focused) DrawFocusRing(rt, br, r, 10.0f);
    const float trackL = r.l + 10.0f;
    const float trackR = r.r - 10.0f;
    const float trackY = r.t + 16.0f;
    const float span = trackR - trackL;
    const float tx = count > 1 ? trackL + span * (float)sel / (float)(count - 1) : trackL;

    br->SetColor(ColorF(0xE1E6EF, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{trackL, trackY - 2.0f, trackR, trackY + 2.0f}, 2.0f, 2.0f}, br);
    if (count > 1 && tx > trackL) {
        br->SetColor(ColorF(kAccent, 1.0f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{trackL, trackY - 2.0f, tx, trackY + 2.0f}, 2.0f, 2.0f}, br);
    }
    for (int i = 0; i < count; ++i) {
        if (i == sel) continue;
        const float cx = count > 1 ? trackL + span * (float)i / (float)(count - 1) : trackL;
        br->SetColor(ColorF(i < sel ? 0x9EB1FF : 0xC7D0DE, 1.0f));
        rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx, trackY}, 2.4f, 2.4f}, br);
    }
    if (hover || dragging) {
        br->SetColor(ColorF(kAccent, dragging ? 0.20f : 0.13f));
        rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{tx, trackY}, dragging ? 13.0f : 11.5f, dragging ? 13.0f : 11.5f}, br);
    }
    const float thumbR = dragging ? 8.4f : 7.8f;
    br->SetColor(ColorF(kWhite, 1.0f));
    rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{tx, trackY}, thumbR, thumbR}, br);
    br->SetColor(ColorF(kAccent, 1.0f));
    rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{tx, trackY}, thumbR, thumbR}, br, 2.0f, nullptr);

    for (int i = 0; i < count; ++i) {
        const float cx = count > 1 ? trackL + span * (float)i / (float)(count - 1) : trackL;
        const bool active = i == sel;
        const std::wstring text(labels[i]);
        const float ly = r.t + 28.0f;
        if (i == 0) {
            DrawText(rt, br, text, UiRect{trackL, ly, trackL + 76.0f, r.b}, active ? fmtSmallBold_ : fmtSmall_,
                     active ? kAccent : kText2, 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else if (i == count - 1) {
            DrawText(rt, br, text, UiRect{trackR - 76.0f, ly, trackR, r.b}, active ? fmtSmallBold_ : fmtSmall_,
                     active ? kAccent : kText2, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else {
            DrawText(rt, br, text, UiRect{cx - 40.0f, ly, cx + 40.0f, r.b}, active ? fmtSmallBold_ : fmtSmall_,
                     active ? kAccent : kText2, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }
}

void SettingsUi::DrawChip(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, const std::wstring& text,
                          bool selected, bool hover, bool focus) {
    if (focus) DrawFocusRing(rt, br, r, 13.0f);
    br->SetColor(ColorF(selected ? kAccent : (hover ? 0xF2F6FF : kWhite), 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 13.0f, 13.0f}, br);
    br->SetColor(ColorF(selected ? kAccent : (hover ? kAccent : 0xDCE2EC), 1.0f));
    rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 13.0f, 13.0f}, br, 1.0f);
    DrawText(rt, br, text, UiRect{r.l + 2.0f, r.t, r.r - 2.0f, r.b}, fmtSmallBold_, selected ? kWhite : (hover ? kAccent : kText2),
             1.0f, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

void SettingsUi::DrawNavIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, int page, float cx, float cy,
                             uint32_t color) {
    br->SetColor(ColorF(color, 1.0f));
    if (page == 0) {
        rt->DrawLine(D2D1_POINT_2F{cx - 6, cy}, D2D1_POINT_2F{cx + 6, cy}, br, 1.4f, nullptr);
        rt->DrawLine(D2D1_POINT_2F{cx, cy - 7}, D2D1_POINT_2F{cx, cy + 7}, br, 1.4f, nullptr);
        rt->DrawLine(D2D1_POINT_2F{cx - 4, cy - 4}, D2D1_POINT_2F{cx + 4, cy + 4}, br, 1.1f, nullptr);
        rt->DrawLine(D2D1_POINT_2F{cx + 4, cy - 4}, D2D1_POINT_2F{cx - 4, cy + 4}, br, 1.1f, nullptr);
    } else if (page == 1) {
        rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx - 3, cy}, 5.5f, 5.5f}, br, 1.6f);
        rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx + 3, cy + 1}, 5.0f, 5.0f}, br, 1.4f);
    } else if (page == 2) {
        if (miniArrow_) {
            rt->SetTransform(D2D1::Matrix3x2F::Scale(11.5f, 11.5f) * D2D1::Matrix3x2F::Translation(cx - 6.0f, cy - 9.0f));
            rt->FillGeometry(miniArrow_.Get(), br);
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
        }
    } else {
        rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx, cy}, 5.2f, 5.2f}, br, 1.7f);
        for (int i = 0; i < 6; ++i) {
            const float a = i * 1.0471976f;
            rt->DrawLine(D2D1_POINT_2F{cx + cosf(a) * 6.6f, cy + sinf(a) * 6.6f},
                         D2D1_POINT_2F{cx + cosf(a) * 8.8f, cy + sinf(a) * 8.8f}, br, 1.6f, nullptr);
        }
    }
}

void SettingsUi::DrawFamilyIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, int family, float cx, float cy,
                                uint32_t color) {
    br->SetColor(ColorF(color, 1.0f));
    if (family == 0) {
        rt->DrawLine(D2D1_POINT_2F{cx - 8, cy + 3}, D2D1_POINT_2F{cx - 2, cy - 4}, br, 1.7f, nullptr);
        rt->DrawLine(D2D1_POINT_2F{cx - 2, cy - 4}, D2D1_POINT_2F{cx + 3, cy + 3}, br, 1.7f, nullptr);
        rt->DrawLine(D2D1_POINT_2F{cx + 3, cy + 3}, D2D1_POINT_2F{cx + 8, cy - 3}, br, 1.7f, nullptr);
    } else if (family == 1) {
        rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx, cy}, 8.0f, 8.0f}, br, 1.5f);
        rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx, cy}, 2.6f, 2.6f}, br);
    } else if (family == 2) {
        rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx, cy}, 4.0f, 4.0f}, br, 1.6f);
        for (int i = 0; i < 8; ++i) {
            const float a = i * 0.7853982f;
            const float r0 = 6.2f, r1 = (i % 2) ? 8.6f : 9.4f;
            rt->DrawLine(D2D1_POINT_2F{cx + cosf(a) * r0, cy + sinf(a) * r0},
                         D2D1_POINT_2F{cx + cosf(a) * r1, cy + sinf(a) * r1}, br, 1.4f, nullptr);
        }
    } else if (family == 3) {
        rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx, cy}, 6.8f, 6.8f}, br, 1.6f);
        rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx, cy}, 2.2f, 2.2f}, br, 1.3f);
        for (int i = 0; i < 4; ++i) {
            const float a = i * 1.5707963f;
            rt->DrawLine(D2D1_POINT_2F{cx + cosf(a) * 8.2f, cy + sinf(a) * 8.2f},
                         D2D1_POINT_2F{cx + cosf(a) * 9.8f, cy + sinf(a) * 9.8f}, br, 1.5f, nullptr);
        }
    } else if (family == 4) {
        rt->DrawLine(D2D1_POINT_2F{cx - 7, cy + 5}, D2D1_POINT_2F{cx + 4, cy - 4}, br, 1.8f, nullptr);
        rt->DrawLine(D2D1_POINT_2F{cx + 4, cy - 4}, D2D1_POINT_2F{cx + 1, cy - 5}, br, 1.8f, nullptr);
        rt->DrawLine(D2D1_POINT_2F{cx + 4, cy - 4}, D2D1_POINT_2F{cx + 5, cy - 1}, br, 1.8f, nullptr);
        rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{cx - 7, cy + 5}, 2.0f, 2.0f}, br);
    } else {
        D2D1_ROUNDED_RECT mouse{{cx - 5.5f, cy - 8.5f, cx + 5.5f, cy + 8.5f}, 5.5f, 5.5f};
        rt->DrawRoundedRectangle(mouse, br, 1.6f);
        rt->DrawLine(D2D1_POINT_2F{cx, cy - 8.0f}, D2D1_POINT_2F{cx, cy - 2.0f}, br, 1.5f, nullptr);
    }
}

void SettingsUi::Render(ID2D1RenderTarget* rt, Renderer& renderer) {
    if (!rt) return;
    BuildLayout();
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    ComPtr<ID2D1SolidColorBrush> br;
    if (FAILED(rt->CreateSolidColorBrush(ColorF(kWhite, 1.0f), br.Put()))) return;
    ID2D1SolidColorBrush* b = br.Get();

    b->SetColor(ColorF(kBg, 1.0f));
    rt->FillRectangle(D2D1_RECT_F{0, 0, wDip_, hDip_}, b);

    b->SetColor(ColorF(kWhite, 1.0f));
    rt->FillRectangle(D2D1_RECT_F{0, 0, layout_.sidebar.r, hDip_}, b);
    b->SetColor(ColorF(kBorder, 1.0f));
    rt->DrawLine(D2D1_POINT_2F{layout_.sidebar.r, 0}, D2D1_POINT_2F{layout_.sidebar.r, hDip_}, b, 1.0f);

    b->SetColor(ColorF(kAccent, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{20, 20, 48, 48}, 9.0f, 9.0f}, b);
    b->SetColor(ColorF(kWhite, 0.95f));
    rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{33, 31}, 3.0f, 3.0f}, b);
    rt->DrawLine(D2D1_POINT_2F{26, 42}, D2D1_POINT_2F{40, 28}, b, 2.0f, nullptr);
    rt->DrawLine(D2D1_POINT_2F{35, 41}, D2D1_POINT_2F{42, 34}, b, 1.6f, nullptr);
    DrawText(rt, b, L"CursorMotion", UiRect{56, 18, layout_.sidebar.r - 8, 40}, fmtBodyBold_, kText);
    DrawText(rt, b, L"灵动鼠标", UiRect{56, 37, layout_.sidebar.r - 8, 54}, fmtTiny_, kMuted);

    for (int i = 0; i < 4; ++i) {
        const UiRect r = layout_.nav[i];
        const bool active = page_ == static_cast<SettingsPage>(i);
        const bool hov = hoverId_ == UID_NAV + i;
        if (active) {
            b->SetColor(ColorF(kAccentSoft, 1.0f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 10.0f, 10.0f}, b);
            b->SetColor(ColorF(kAccent, 1.0f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t + 9, r.l + 3, r.b - 9}, 1.5f, 1.5f}, b);
        } else if (hov) {
            b->SetColor(ColorF(kHover, 1.0f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 10.0f, 10.0f}, b);
        }
        DrawNavIcon(rt, b, i, r.l + 22.0f, (r.t + r.b) * 0.5f, active ? kAccent : kText2);
        DrawText(rt, b, kPageTitles[i], UiRect{r.l + 40, r.t, r.r - 8, r.b}, active ? fmtBodyBold_ : fmtBody_,
                 active ? kAccent : kText, 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    DrawCard(rt, b, layout_.masterCard, 12.0f, false);
    DrawText(rt, b, L"启用灵动鼠标", UiRect{layout_.masterCard.l + 12, layout_.masterCard.t + 10, layout_.masterCard.r - 52,
                                        layout_.masterCard.t + 30}, fmtBodyBold_, kText);
    DrawText(rt, b, cfg_.enabled ? L"正在运行" : L"已暂停", UiRect{layout_.masterCard.l + 12, layout_.masterCard.t + 30,
                                                              layout_.masterCard.r - 12, layout_.masterCard.t + 48},
             fmtTiny_, cfg_.enabled ? kSuccess : kMuted);
    DrawSwitch(rt, b, layout_.masterSwitch, cfg_.enabled, hoverId_ == UID_MASTER, focusId_ == UID_MASTER);
    std::wstring ver = std::wstring(L"v") + kAppVersion;
    DrawText(rt, b, ver, UiRect{12, hDip_ - 34, layout_.sidebar.r - 12, hDip_ - 14}, fmtTiny_, kMuted, 1.0f,
             DWRITE_TEXT_ALIGNMENT_CENTER);

    DrawText(rt, b, kPageTitles[(int)page_], layout_.pageTitle, fmtPage_, kText);
    DrawText(rt, b, kPageSubs[(int)page_], layout_.pageSub, fmtSub_, kText2);

    rt->PushAxisAlignedClip(D2D1_RECT_F{layout_.content.l - 4, layout_.content.t, layout_.content.r + 8,
                                        layout_.content.b + 2},
                            D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    DrawPages(rt, b, renderer);
    rt->PopAxisAlignedClip();

    if (contentMaxScroll_ > 0.0f && layout_.scrollTrack.W() > 0.0f) {
        const UiRect tr = layout_.scrollTrack;
        const float trackCx = (tr.l + tr.r) * 0.5f;
        const bool trackHover = hoverId_ == UID_SCROLL_TRACK || hoverId_ == UID_SCROLL_UP || hoverId_ == UID_SCROLL_DOWN;
        const D2D1_ROUNDED_RECT track{{tr.l, tr.t, tr.r, tr.b}, 5.0f, 5.0f};
        b->SetColor(ColorF(trackHover ? 0xDCE4F1 : kScrollTrack, 1.0f));
        rt->FillRoundedRectangle(track, b);
        b->SetColor(ColorF(kScrollBorder, 1.0f));
        rt->DrawRoundedRectangle(track, b, 1.0f);

        auto drawChevron = [&](float cy, bool up, int id) {
            const float dir = up ? -1.0f : 1.0f;
            const float tipY = cy + 2.4f * dir;
            const float wingY = cy - 1.8f * dir;
            const bool hot = hoverId_ == id || activeId_ == id;
            b->SetColor(ColorF(hot ? kAccent : kScrollArrow, 1.0f));
            rt->DrawLine(D2D1_POINT_2F{trackCx - 2.6f, wingY}, D2D1_POINT_2F{trackCx, tipY}, b, 1.6f);
            rt->DrawLine(D2D1_POINT_2F{trackCx + 2.6f, wingY}, D2D1_POINT_2F{trackCx, tipY}, b, 1.6f);
        };
        drawChevron(tr.t + 7.0f, true, UID_SCROLL_UP);
        drawChevron(tr.b - 7.0f, false, UID_SCROLL_DOWN);

        const UiRect th = layout_.scrollThumb;
        const D2D1_ROUNDED_RECT thumb{{th.l, th.t, th.r, th.b}, 3.5f, 3.5f};
        const bool thumbActive = scrollDrag_ != 0 || hoverId_ == UID_SCROLL_THUMB || activeId_ == UID_SCROLL_THUMB;
        b->SetColor(ColorF(kAccent, thumbActive ? 1.0f : 0.86f));
        rt->FillRoundedRectangle(thumb, b);
    }

    DrawPreview(rt, b, renderer);

    b->SetColor(ColorF(kBorder, 1.0f));
    rt->DrawLine(D2D1_POINT_2F{layout_.content.l, layout_.footer.t},
                 D2D1_POINT_2F{wDip_ - 24.0f, layout_.footer.t}, b, 1.0f);
    std::wstring note = statusTimer_ > 0.0f && !statusNote_.empty() ? statusNote_ : L"修改会在点击「保存」后生效";
    DrawText(rt, b, note, UiRect{layout_.content.l, layout_.footer.t, layout_.btnSave.l - 12, layout_.footer.b},
             fmtSmall_, statusTimer_ > 0.0f && !statusNote_.empty() ? kAccent : kMuted, 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING,
             DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    DrawPillButton(rt, b, layout_.btnSave, L"保存", true, hoverId_ == UID_SAVE, activeId_ == UID_SAVE,
                   focusId_ == UID_SAVE);

    DrawDropdown(rt, b);
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
}
void SettingsUi::DrawPages(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, Renderer& renderer) {
    (void)renderer;
    if (page_ == SettingsPage::Effects) DrawEffectsPage(rt, br);
    else if (page_ == SettingsPage::Palette) DrawPalettePage(rt, br);
    else if (page_ == SettingsPage::Appearance) DrawAppearancePage(rt, br);
    else DrawSystemPage(rt, br);
}

void SettingsUi::DrawEffectsPage(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br) {
    for (int i = 0; i < 6; ++i) {
        const UiRect card = layout_.fxCards[i];
        const bool selected = previewMode_ == static_cast<PreviewMode>(i + 1);
        const bool active = !previewRunner_.Paused() && previewRunner_.ActiveFamily() == static_cast<PreviewMode>(i + 1);
        const bool hov = hoverId_ == UID_FX_CARD + i || hoverId_ == UID_FX_COMBO + i || hoverId_ == UID_FX_SWITCH + i;
        br->SetColor(ColorF(0x1B2440, 0.03f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{card.l, card.t + 2, card.r, card.b + 2}, 12.0f, 12.0f}, br);
        br->SetColor(ColorF(selected || hov ? 0xFCFDFF : kWhite, 1.0f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{card.l, card.t, card.r, card.b}, 12.0f, 12.0f}, br);
        br->SetColor(ColorF(selected ? kAccent : (active ? MixRgb(kAccent, kWhite, 0.55f) : kBorder), 1.0f));
        rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{card.l, card.t, card.r, card.b}, 12.0f, 12.0f}, br,
                                 selected ? 1.5f : 1.0f);
        if (hoverId_ == UID_FX_CARD + i && focusId_ == UID_FX_CARD + i) DrawFocusRing(rt, br, card, 12.0f);
        br->SetColor(ColorF(kAccentSoft, 1.0f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{card.l + 12, card.t + 10, card.l + 36, card.t + 34}, 7.0f, 7.0f}, br);
        DrawFamilyIcon(rt, br, i, card.l + 24.0f, card.t + 22.0f, kAccent);
        DrawText(rt, br, kFamilyNames[i], UiRect{card.l + 42, card.t + 8, card.r - 48, card.t + 32}, fmtCardTitle_, kText,
                 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DrawSwitch(rt, br, layout_.fxSwitch[i], FamilyEnabled(cfg_, i), hoverId_ == UID_FX_SWITCH + i,
                   focusId_ == UID_FX_SWITCH + i);
        const int style = FamilyStyle(cfg_, i);
        DrawCombo(rt, br, layout_.fxCombo[i], FamilyChoice(i, style)->name, hoverId_ == UID_FX_COMBO + i,
                  openDropdown_ == i + 1, focusId_ == UID_FX_COMBO + i);
        DrawText(rt, br, FamilyChoice(i, style)->desc, UiRect{card.l + 12, card.t + 71, card.r - 12, card.b - 6}, fmtSmall_, kText2);
    }
    if (layout_.sensRow.H() > 0.0f) {
        DrawCard(rt, br, layout_.sensRow, 10.0f, false);
        const UiRect sr = layout_.sensSlider;
        const bool stacked = sr.t > layout_.sensRow.t + 30.0f;
        const float textR = stacked ? layout_.sensRow.r - 12.0f : sr.l - 10.0f;
        DrawText(rt, br, L"聚光触发灵敏度",
                 UiRect{layout_.sensRow.l + 12, layout_.sensRow.t + 7, textR, layout_.sensRow.t + 25}, fmtBodyBold_, kText);
        DrawText(rt, br, SensitivityChoice(cfg_.focusSensitivity)->desc,
                 UiRect{layout_.sensRow.l + 12, layout_.sensRow.t + 25, textR, layout_.sensRow.b - 4}, fmtTiny_, kMuted);
        static const wchar_t* sl[3] = {L"低", L"标准", L"高"};
        DrawSlider(rt, br, sr, sl, 3, cfg_.focusSensitivity, UID_SENS,
                   hoverId_ == UID_SENS || sliderDrag_ == UID_SENS, focusId_ == UID_SENS, sliderDrag_ == UID_SENS);
        DrawCard(rt, br, layout_.arcRow, 10.0f, false);
        DrawText(rt, br, L"微弧拖尾", UiRect{layout_.arcRow.l + 12, layout_.arcRow.t, layout_.arcRow.l + 90, layout_.arcRow.b},
                 fmtBodyBold_, kText, 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DrawText(rt, br, L"让移动轨迹带一点柔和的弧度",
                 UiRect{layout_.arcRow.l + 92, layout_.arcRow.t, layout_.arcRow.r - 54, layout_.arcRow.b}, fmtSmall_, kText2,
                 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DrawSwitch(rt, br, layout_.arcSwitch, cfg_.arc, hoverId_ == UID_ARC_SWITCH, focusId_ == UID_ARC_SWITCH);
        DrawCard(rt, br, layout_.tiltRow, 10.0f, false);
        DrawText(rt, br, L"指针摆头", UiRect{layout_.tiltRow.l + 12, layout_.tiltRow.t, layout_.tiltRow.l + 90, layout_.tiltRow.b},
                 fmtBodyBold_, kText, 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DrawText(rt, br, L"移动时箭尾滞后甩动，停下后自然回弹",
                 UiRect{layout_.tiltRow.l + 92, layout_.tiltRow.t, layout_.tiltRow.r - 54, layout_.tiltRow.b}, fmtSmall_, kText2,
                 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DrawSwitch(rt, br, layout_.tiltSwitch, cfg_.pointerTilt, hoverId_ == UID_TILT_SWITCH, focusId_ == UID_TILT_SWITCH);
    }
}

void SettingsUi::DrawPalettePage(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br) {
    const bool custom = cfg_.customPalette;
    for (int i = 0; i < 2; ++i) {
        const UiRect r = layout_.palModes[i];
        const bool sel = (i == 1) == custom;
        const bool hov = hoverId_ == UID_PAL_MODE + i;
        DrawCard(rt, br, r, 11.0f, false);
        if (sel) {
            br->SetColor(ColorF(kAccentSoft, 0.72f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l + 1, r.t + 1, r.r - 1, r.b - 1}, 10.0f, 10.0f}, br);
            br->SetColor(ColorF(kAccent, 1.0f));
            rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 11.0f, 11.0f}, br, 1.4f);
        } else if (hov) {
            br->SetColor(ColorF(kHover, 0.8f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l + 1, r.t + 1, r.r - 1, r.b - 1}, 10.0f, 10.0f}, br);
        }
        DrawText(rt, br, i == 0 ? L"跟随当前主题" : L"自定义配色",
                 UiRect{r.l + 14, r.t + 10, r.r - 34, r.t + 30}, fmtBodyBold_, sel ? kAccent : kText);
        DrawText(rt, br, i == 0 ? L"使用主题自带的主色与点缀色" : L"自己选择主色和点缀色",
                 UiRect{r.l + 14, r.t + 30, r.r - 34, r.b - 8}, fmtTiny_, kText2);
        br->SetColor(ColorF(sel ? kAccent : kBorder, 1.0f));
        rt->DrawEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{r.r - 20, r.t + 24}, 7.0f, 7.0f}, br, 1.4f);
        if (sel) {
            br->SetColor(ColorF(kAccent, 1.0f));
            rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{r.r - 20, r.t + 24}, 3.6f, 3.6f}, br);
        }
        if (focusId_ == UID_PAL_MODE + i) DrawFocusRing(rt, br, r, 11.0f);
    }
    const float cardT = layout_.palModes[0].b + 12.0f;
    const UiRect colorCard{layout_.content.l, cardT, layout_.content.r, cardT + 176.0f};
    DrawCard(rt, br, colorCard, 12.0f);
    const wchar_t* labels[2] = {L"主色", L"点缀色"};
    for (int i = 0; i < 2; ++i) {
        const UiRect sw = layout_.palSwatch[i];
        const bool swHov = hoverId_ == UID_PAL_SWATCH + i;
        uint32_t rgb = i == 0 ? cfg_.effectPrimary : cfg_.effectSecondary;
        if (!custom) rgb = i == 0 ? Renderer::ThemeAccentColor(cfg_.theme) : Renderer::ThemeAccent2Color(cfg_.theme);
        br->SetColor(ColorF(0x1B2440, 0.08f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{sw.l, sw.t + 2, sw.r, sw.b + 2}, 10.0f, 10.0f}, br);
        br->SetColor(ColorF(rgb, 1.0f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{sw.l, sw.t, sw.r, sw.b}, 10.0f, 10.0f}, br);
        br->SetColor(ColorF(swHov ? kAccent : 0xD8DFEA, 1.0f));
        rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{sw.l, sw.t, sw.r, sw.b}, 10.0f, 10.0f}, br, swHov ? 1.8f : 1.0f);
        if (focusId_ == UID_PAL_SWATCH + i) DrawFocusRing(rt, br, sw, 10.0f);
        DrawText(rt, br, labels[i], UiRect{sw.r + 12, sw.t - 6, colorCard.r - 14, sw.t + 12}, fmtSmallBold_, kText2);
        const UiRect hx = layout_.palHex[i];
        const bool hov = hoverId_ == UID_PAL_HEX + i;
        const bool focus = focusId_ == UID_PAL_HEX + i;
        const bool bad = colorError_ && custom && editingColor_ == i;
        if (focus) DrawFocusRing(rt, br, hx, 8.0f);
        br->SetColor(ColorF(hov || focus ? 0xF8FAFF : kWhite, 1.0f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{hx.l, hx.t, hx.r, hx.b}, 8.0f, 8.0f}, br);
        br->SetColor(ColorF(bad ? kDanger : (focus ? kAccent : 0xDCE2EC), 1.0f));
        rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{hx.l, hx.t, hx.r, hx.b}, 8.0f, 8.0f}, br, bad || focus ? 1.4f : 1.0f);
        if (selectAll_ && editingColor_ == i) {
            br->SetColor(ColorF(kAccent, 0.18f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{hx.l + 6, hx.t + 5, hx.r - 6, hx.b - 5}, 4.0f, 4.0f}, br);
        }
        DrawText(rt, br, hexText_[i], UiRect{hx.l + 10, hx.t, hx.r - 8, hx.b}, fmtMono_, bad ? kDanger : kText, 1.0f,
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (editingColor_ == i && caretOn_ && !selectAll_) {
            const float tx = hx.l + 10.0f + (float)hexText_[i].size() * 7.6f;
            br->SetColor(ColorF(kAccent, 1.0f));
            rt->DrawLine(D2D1_POINT_2F{tx, hx.t + 7.0f}, D2D1_POINT_2F{tx, hx.b - 7.0f}, br, 1.4f, nullptr);
        }
        DrawText(rt, br, L"点击色块取色", UiRect{hx.r + 10, sw.t + 8, colorCard.r - 14, sw.t + 28}, fmtTiny_, kMuted, 1.0f,
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    DrawPillButton(rt, br, layout_.palSwap, L"交换主色与点缀色", false, hoverId_ == UID_PAL_SWAP, activeId_ == UID_PAL_SWAP,
                   focusId_ == UID_PAL_SWAP, false, !custom);
    DrawPillButton(rt, br, layout_.palReset, L"恢复主题配色", false, hoverId_ == UID_PAL_RESET, activeId_ == UID_PAL_RESET,
                   focusId_ == UID_PAL_RESET);
    const UiRect inten = layout_.intenRow;
    DrawCard(rt, br, inten, 12.0f, false);
    {
        const UiRect sr = layout_.intenSlider;
        const bool stacked = sr.t > inten.t + 30.0f;
        const float textR = stacked ? inten.r - 14.0f : sr.l - 12.0f;
        DrawText(rt, br, L"特效强度", UiRect{inten.l + 14, inten.t + 10, textR, inten.t + 28}, fmtBodyBold_, kText);
        DrawText(rt, br, IntensityChoice(cfg_.effectIntensity)->desc,
                 UiRect{inten.l + 14, inten.t + 28, textR, inten.b - 6}, fmtTiny_, kText2);
        static const wchar_t* il[3] = {L"轻", L"标准", L"强"};
        DrawSlider(rt, br, sr, il, 3, cfg_.effectIntensity, UID_INTEN,
                   hoverId_ == UID_INTEN || sliderDrag_ == UID_INTEN, focusId_ == UID_INTEN, sliderDrag_ == UID_INTEN);
    }
}

void SettingsUi::DrawAppearancePage(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br) {
    for (int i = 0; i < 5; ++i) {
        const UiRect r = layout_.themeCards[i];
        const bool sel = cfg_.theme == i;
        const bool hov = hoverId_ == UID_THEME + i;
        DrawCard(rt, br, r, 11.0f, false);
        if (sel) {
            br->SetColor(ColorF(kAccentSoft, 0.62f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l + 1, r.t + 1, r.r - 1, r.b - 1}, 10.0f, 10.0f}, br);
            br->SetColor(ColorF(kAccent, 1.0f));
            rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 11.0f, 11.0f}, br, 1.4f);
        } else if (hov) {
            br->SetColor(ColorF(kHover, 0.75f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l + 1, r.t + 1, r.r - 1, r.b - 1}, 10.0f, 10.0f}, br);
        }
        br->SetColor(ColorF(0xF2F5FB, 1.0f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l + 10, r.t + 10, r.l + 50, r.t + 56}, 10.0f, 10.0f}, br);
        if (miniArrow_) {
            const uint32_t accentA = Renderer::ThemeAccentColor(i);
            const uint32_t accentB = Renderer::ThemeAccent2Color(i);
            rt->SetTransform(D2D1::Matrix3x2F::Scale(19.0f, 19.0f) * D2D1::Matrix3x2F::Translation(r.l + 20.0f, r.t + 19.0f));
            br->SetColor(ColorF(kWhite, 1.0f));
            rt->DrawGeometry(miniArrow_.Get(), br, 3.2f / 19.0f, nullptr);
            br->SetColor(ColorF(accentA, 1.0f));
            rt->FillGeometry(miniArrow_.Get(), br);
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
            br->SetColor(ColorF(accentB, 1.0f));
            rt->FillEllipse(D2D1_ELLIPSE{D2D1_POINT_2F{r.l + 44, r.t + 48}, 3.2f, 3.2f}, br);
        }
        DrawText(rt, br, Renderer::ThemeName(i), UiRect{r.l + 60, r.t + 14, r.r - 12, r.t + 36}, fmtBodyBold_, sel ? kAccent : kText);
        DrawText(rt, br, sel ? L"当前使用" : L"点击选择", UiRect{r.l + 60, r.t + 36, r.r - 12, r.t + 54}, fmtTiny_,
                 sel ? kAccent : kMuted);
        if (focusId_ == UID_THEME + i) DrawFocusRing(rt, br, r, 11.0f);
    }
    const UiRect fps = layout_.intenRow;
    DrawCard(rt, br, fps, 12.0f, false);
    DrawText(rt, br, L"动画流畅度", UiRect{fps.l + 14, fps.t + 10, fps.r - 14, fps.t + 28}, fmtBodyBold_, kText);
    DrawText(rt, br, L"自动会匹配屏幕刷新率；固定为 60 / 120 / 144 / 240 帧可让动画更平稳，不会影响鼠标移动和点击反应。",
             UiRect{fps.l + 14, fps.t + 28, fps.r - 14, fps.t + 58}, fmtTiny_, kText2);
    int sel = 0;
    for (int i = 0; i < 5; ++i)
        if (kFpsValues[i] == cfg_.fps) sel = i;
    DrawSlider(rt, br, layout_.fpsSlider, kFpsLabels, 5, sel, UID_FPS, hoverId_ == UID_FPS || sliderDrag_ == UID_FPS,
               focusId_ == UID_FPS, sliderDrag_ == UID_FPS);

    const UiRect dim = layout_.dimCard;
    DrawCard(rt, br, dim, 12.0f, false);
    DrawText(rt, br, L"指针避让", UiRect{dim.l + 14, dim.t + 4, dim.l + 90, dim.t + 22}, fmtBodyBold_, kText);
    DrawText(rt, br, L"需要精确操作时自动淡出其它特效",
             UiRect{dim.l + 94, dim.t + 5, dim.r - 14, dim.t + 22}, fmtTiny_, kMuted, 1.0f,
             DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    br->SetColor(ColorF(0xE8ECF4, 1.0f));
    rt->DrawLine(D2D1_POINT_2F{dim.l + 14, dim.t + 24}, D2D1_POINT_2F{dim.r - 14, dim.t + 24}, br, 1.0f);
    rt->DrawLine(D2D1_POINT_2F{dim.l + 14, dim.t + 60}, D2D1_POINT_2F{dim.r - 14, dim.t + 60}, br, 1.0f);
    auto drawDimRow = [&](const UiRect& row, const UiRect& sw, bool on, bool hov, bool focus, const wchar_t* title,
                          const wchar_t* desc) {
        if (hov) {
            br->SetColor(ColorF(kHover, 0.55f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{row.l + 4, row.t + 2, row.r - 4, row.b - 2}, 8.0f, 8.0f}, br);
        }
        if (focus) DrawFocusRing(rt, br, row, 8.0f);
        DrawText(rt, br, title, UiRect{row.l + 14, row.t + 1, row.r - 58, row.t + 18}, fmtSmallBold_, kText);
        DrawText(rt, br, desc, UiRect{row.l + 14, row.t + 17, row.r - 58, row.b - 1}, fmtTiny_, kText2);
        DrawSwitch(rt, br, sw, on, hov, focus);
    };
    drawDimRow(layout_.dimTextRow, layout_.dimTextSwitch, cfg_.dimOnText, hoverId_ == UID_DIM_TEXT, focusId_ == UID_DIM_TEXT,
               L"文本选择时淡化特效", L"I 形指针时弱化光晕、拖尾和粒子");
    drawDimRow(layout_.dimHandRow, layout_.dimHandSwitch, cfg_.dimOnHand, hoverId_ == UID_DIM_HAND, focusId_ == UID_DIM_HAND,
               L"可交互控件时淡化特效", L"手形指针时弱化其它特效，避免遮挡");
}

void SettingsUi::DrawSystemPage(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br) {
    DrawCard(rt, br, layout_.sysAutoRow, 11.0f, false);
    DrawText(rt, br, L"开机自动启动", UiRect{layout_.sysAutoRow.l + 14, layout_.sysAutoRow.t + 8, layout_.sysAutoRow.r - 56, layout_.sysAutoRow.t + 28},
             fmtBodyBold_, kText);
    DrawText(rt, br, L"登录 Windows 后自动运行", UiRect{layout_.sysAutoRow.l + 14, layout_.sysAutoRow.t + 26, layout_.sysAutoRow.r - 56, layout_.sysAutoRow.t + 44},
             fmtSmall_, kText2);
    DrawSwitch(rt, br, layout_.sysAutoSwitch, autoStart_, hoverId_ == UID_SYS_AUTO, focusId_ == UID_SYS_AUTO);
    if (focusId_ == UID_SYS_AUTO) DrawFocusRing(rt, br, layout_.sysAutoRow, 11.0f);

    const UiRect uia = layout_.sysUiaRow;
    DrawCard(rt, br, uia, 12.0f, false);
    const bool uiaOn = uiaccess::IsInstalled();
    DrawText(rt, br, L"系统界面显示", UiRect{uia.l + 14, uia.t + 10, uia.r - 110, uia.t + 30}, fmtBodyBold_, kText);
    DrawText(rt, br, uiaOn ? L"已开启" : L"未开启", UiRect{uia.l + 14, uia.t + 28, uia.r - 110, uia.t + 46}, fmtSmallBold_,
             uiaOn ? kSuccess : kMuted);
    DrawText(rt, br, L"在开始菜单、搜索和切换窗口时也显示灵动鼠标；首次开启需要管理员确认。",
             UiRect{uia.l + 14, uia.t + 46, uia.r - 110, uia.b - 6}, fmtTiny_, kText2);
    DrawPillButton(rt, br, layout_.sysUiaBtn, uiaOn ? L"关闭" : L"开启", false, hoverId_ == UID_SYS_UIA,
                   activeId_ == UID_SYS_UIA, focusId_ == UID_SYS_UIA);

    if (hasUpdateSource_ && layout_.sysUpdateRow.W() > 0.0f) {
        const UiRect ur = layout_.sysUpdateRow;
        DrawCard(rt, br, ur, 12.0f, false);
        DrawText(rt, br, L"软件更新", UiRect{ur.l + 14, ur.t + 10, ur.r - 124, ur.t + 30}, fmtBodyBold_, kText);
        std::wstring cur = std::wstring(L"当前版本 v") + kAppVersion;
        DrawText(rt, br, cur, UiRect{ur.l + 14, ur.t + 29, ur.r - 124, ur.t + 48}, fmtSmall_, kText2);
        DrawPillButton(rt, br, layout_.sysUpdateBtn, L"检查更新", false, hoverId_ == UID_SYS_UPDATE,
                       activeId_ == UID_SYS_UPDATE, focusId_ == UID_SYS_UPDATE);
        DrawText(rt, br, L"自动更新", UiRect{ur.l + 14, ur.t + 60, ur.r - 56, ur.t + 80}, fmtBodyBold_, kText);
        DrawText(rt, br, L"每次启动及每周检测一次，发现新版本时通知",
                 UiRect{ur.l + 14, ur.t + 80, ur.r - 56, ur.b - 6}, fmtSmall_, kText2);
        DrawSwitch(rt, br, layout_.sysUpdateAutoSwitch, cfg_.autoUpdate, hoverId_ == UID_SYS_AUTO_UPDATE,
                   focusId_ == UID_SYS_AUTO_UPDATE);
        if (focusId_ == UID_SYS_AUTO_UPDATE) DrawFocusRing(rt, br, layout_.sysUpdateAutoRow, 10.0f);
    }

    const UiRect m = layout_.sysMaintRow;
    DrawCard(rt, br, m, 12.0f, false);
    DrawText(rt, br, L"维护", UiRect{m.l + 14, m.t + 10, m.r - 14, m.t + 30}, fmtBodyBold_, kText);
    DrawPillButton(rt, br, layout_.sysResetBtn, L"恢复默认设置", false, hoverId_ == UID_SYS_RESET,
                   activeId_ == UID_SYS_RESET, focusId_ == UID_SYS_RESET);
    DrawPillButton(rt, br, layout_.sysRestoreBtn, L"暂停并还原系统光标", false, hoverId_ == UID_SYS_RESTORE,
                   activeId_ == UID_SYS_RESTORE, focusId_ == UID_SYS_RESTORE, true);
    DrawText(rt, br, L"恢复默认只重置效果、配色与外观，保存后生效；暂停会立即还原系统光标。",
             UiRect{m.l + 14, m.t + 72, m.r - 14, m.b - 6}, fmtTiny_, kMuted);
}
void SettingsUi::DrawPreview(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, Renderer& renderer) {
    if (layout_.previewCard.W() <= 0.5f || layout_.previewCanvas.W() <= 0.5f) return;
    const UiRect card = layout_.previewCard;
    DrawCard(rt, br, card, 14.0f);
    DrawText(rt, br, L"实时预览", UiRect{card.l + 14, card.t + 12, card.r - 14, card.t + 36}, fmtCardTitle_, kText);
    DrawText(rt, br, L"左浅 · 右深", UiRect{card.l + 14, card.t + 16, card.r - 14, card.t + 34}, fmtTiny_, kMuted, 1.0f,
             DWRITE_TEXT_ALIGNMENT_TRAILING);

    const UiRect cv = layout_.previewCanvas;
    br->SetColor(ColorF(0xEEF2F8, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{cv.l, cv.t, cv.r, cv.b}, 12.0f, 12.0f}, br);
    rt->PushAxisAlignedClip(D2D1_RECT_F{(cv.l + cv.r) * 0.5f, cv.t, cv.r, cv.b}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    br->SetColor(ColorF(0x1C2029, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{cv.l, cv.t, cv.r, cv.b}, 12.0f, 12.0f}, br);
    rt->PopAxisAlignedClip();

    if (previewCfgValid_) {
        rt->PushAxisAlignedClip(ToD2D(cv), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        DrawCtx dc;
        dc.winX = 0.0f;
        dc.winY = 0.0f;
        dc.originX = cv.l;
        dc.originY = cv.t;
        dc.scale = scale_;
        dc.kind = CursorKind::Arrow;
        dc.timeSec = previewEngine_.AnimTime();
        dc.nativeMode = false;
        dc.kindAppear = 1.0f;
        dc.monL = 0.0f;
        dc.monT = 0.0f;
        dc.monR = previewCanvasW_ * scale_;
        dc.monB = previewCanvasH_ * scale_;
        renderer.DrawScene(previewEngine_, previewRunner_.Input(), dc);
        rt->PopAxisAlignedClip();
    }

    if (previewRunner_.Paused()) {
        br->SetColor(ColorF(0xF7F9FC, 0.90f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{cv.l, cv.t, cv.r, cv.b}, 12.0f, 12.0f}, br);
        const float midX = (cv.l + cv.r) * 0.5f, midY = (cv.t + cv.b) * 0.5f - 8.0f;
        br->SetColor(ColorF(kAccent, 0.85f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{midX - 13, midY - 16, midX - 4, midY + 16}, 3.0f, 3.0f}, br);
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{midX + 4, midY - 16, midX + 13, midY + 16}, 3.0f, 3.0f}, br);
        const bool masterOff = !cfg_.enabled;
        DrawText(rt, br, masterOff ? L"灵动鼠标已暂停" : L"没有启用中的特效",
                 UiRect{cv.l + 12, midY + 26, cv.r - 12, midY + 48}, fmtBodyBold_, kText, 1.0f,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DrawText(rt, br, masterOff ? L"开启左侧开关后即可预览" : L"打开任意特效开关，或在上方选择单项预览",
                 UiRect{cv.l + 12, midY + 48, cv.r - 12, midY + 70}, fmtSmall_, kText2, 1.0f,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    } else if (previewRunner_.PreviewOnly()) {
        br->SetColor(ColorF(0x151A24, 0.62f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{cv.l + 10, cv.t + 10, cv.l + 124, cv.t + 34}, 12.0f, 12.0f}, br);
        DrawText(rt, br, L"已关闭 · 仅预览", UiRect{cv.l + 14, cv.t + 10, cv.l + 122, cv.t + 34}, fmtTiny_, kWhite, 1.0f,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    br->SetColor(ColorF(0xDDE3EE, 1.0f));
    rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{cv.l, cv.t, cv.r, cv.b}, 12.0f, 12.0f}, br, 1.0f);

    for (int i = 0; i < 7; ++i) {
        DrawChip(rt, br, layout_.chips[i], kChipLabels[i], previewMode_ == static_cast<PreviewMode>(i),
                 hoverId_ == UID_CHIP + i, focusId_ == UID_CHIP + i);
    }
    DrawText(rt, br, PreviewCaption(), layout_.caption, fmtSmall_, kText2);
    if (!previewRunner_.Paused() && previewRunner_.ActiveFamily() != PreviewMode::All) {
        const PreviewMode act = previewRunner_.ActiveFamily();
        const int idx = (int)act - 1;
        std::wstring detail;
        if (idx >= 0 && idx < 6) {
            if (previewRunner_.Mode() == PreviewMode::All)
                detail = std::wstring(L"正在演示：") + kFamilyNames[idx] + L" · " + FamilyChoice(idx, FamilyStyle(cfg_, idx))->name;
            else
                detail = L"单类循环预览";
        }
        if (!detail.empty()) {
            DrawText(rt, br, detail, UiRect{layout_.caption.l, layout_.caption.t + 20, layout_.caption.r, layout_.caption.b + 14},
                     fmtTiny_, kMuted);
        }
    }
    br->SetColor(ColorF(0xE8ECF4, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{layout_.progress.l, layout_.progress.t, layout_.progress.r, layout_.progress.b}, 2.0f, 2.0f}, br);
    float p = 0.0f;
    if (!previewRunner_.Paused())
        p = previewMode_ == PreviewMode::All ? previewRunner_.LoopProgress() : previewRunner_.SegmentProgress();
    if (p > 0.001f) {
        const float pr = layout_.progress.l + layout_.progress.W() * Clampf(p, 0.0f, 1.0f);
        br->SetColor(ColorF(kAccent, 0.9f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{layout_.progress.l, layout_.progress.t, pr, layout_.progress.b}, 2.0f, 2.0f}, br);
    }
}

void SettingsUi::DrawDropdown(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br) {
    if (openDropdown_ <= 0 || layout_.dropFamily < 0) return;
    const UiRect r = layout_.dropRect;
    br->SetColor(ColorF(0x1B2440, 0.10f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l + 1, r.t + 5, r.r + 1, r.b + 5}, 12.0f, 12.0f}, br);
    br->SetColor(ColorF(0x1B2440, 0.06f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t + 2, r.r, r.b + 2}, 11.0f, 11.0f}, br);
    br->SetColor(ColorF(kWhite, 1.0f));
    rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 11.0f, 11.0f}, br);
    br->SetColor(ColorF(0xDFE5EF, 1.0f));
    rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{{r.l, r.t, r.r, r.b}, 11.0f, 11.0f}, br, 1.0f);
    const int family = layout_.dropFamily;
    const int selected = FamilyStyle(cfg_, family);
    for (int i = layout_.dropFirst; i < layout_.dropLast; ++i) {
        const UiRect item = layout_.dropItems[i];
        const bool hov = i == dropHover_;
        const bool sel = i == selected;
        if (sel || hov) {
            br->SetColor(ColorF(sel ? kAccentSoft : kHover, 1.0f));
            rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{item.l, item.t, item.r, item.b}, 7.0f, 7.0f}, br);
        }
        const EffectChoice* choice = FamilyChoice(family, i);
        DrawText(rt, br, choice->name, UiRect{item.l + 10, item.t, item.r - 24, item.b}, sel ? fmtBodyBold_ : fmtBody_,
                 sel ? kAccent : kText, 1.0f, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (sel) {
            br->SetColor(ColorF(kAccent, 1.0f));
            const float tx = item.r - 12.0f, ty = (item.t + item.b) * 0.5f;
            rt->DrawLine(D2D1_POINT_2F{tx - 4.5f, ty}, D2D1_POINT_2F{tx - 1.0f, ty + 3.5f}, br, 1.7f, nullptr);
            rt->DrawLine(D2D1_POINT_2F{tx - 1.0f, ty + 3.5f}, D2D1_POINT_2F{tx + 4.5f, ty - 3.5f}, br, 1.7f, nullptr);
        }
    }
    if (layout_.dropCount > layout_.dropVisible) {
        const float trackH = r.H() - 8.0f;
        const float thumbH = fmaxf(18.0f, trackH * layout_.dropVisible / layout_.dropCount);
        const float maxY = trackH - thumbH;
        const float maxScroll = (float)(layout_.dropCount - layout_.dropVisible);
        const float ty = r.t + 4.0f + (maxScroll > 0 ? (dropScroll_ / maxScroll) * maxY : 0.0f);
        br->SetColor(ColorF(0xDCE2EC, 0.9f));
        rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{{r.r - 5.0f, ty, r.r - 2.0f, ty + thumbH}, 1.5f, 1.5f}, br);
    }
}
namespace {

static const GUID kSnapIID_IDWriteFactory = {
    0xb859ee5a, 0xd838, 0x4b5b, {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};

struct SnapCanvas {
    ComPtr<IWICBitmap> bmp;
    ComPtr<ID2D1RenderTarget> rt;
};

bool MakeSnapCanvas(IWICImagingFactory* wic, ID2D1Factory1* d2f, int w, int h, float dpi, SnapCanvas& out) {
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

bool SaveSnapPng(IWICImagingFactory* wic, IWICBitmap* bmp, const std::wstring& path) {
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

bool RenderSettingsSnapshot(SettingsUi& ui, Renderer& r, IWICImagingFactory* wic, ID2D1Factory1* d2f, int wDip, int hDip,
                            float scale, float advanceSec, const std::wstring& path) {
    for (float t = 0.0f; t < advanceSec; t += 1.0f / 60.0f) ui.AdvancePreview(1.0f / 60.0f);
    SnapCanvas cv;
    const int pw = (int)ceilf((float)wDip * scale);
    const int ph = (int)ceilf((float)hDip * scale);
    if (!MakeSnapCanvas(wic, d2f, pw, ph, 96.0f * scale, cv)) return false;
    r.AttachTarget(cv.rt.Get());
    cv.rt->BeginDraw();
    cv.rt->SetTransform(D2D1::Matrix3x2F::Identity());
    cv.rt->Clear(ColorF(kBg, 1.0f));
    ui.Render(cv.rt.Get(), r);
    const HRESULT hr = cv.rt->EndDraw();
    r.AttachTarget(nullptr);
    if (FAILED(hr)) return false;
    return SaveSnapPng(wic, cv.bmp.Get(), path);
}

}  // namespace

int RunRenderSettings(const std::wstring& outPngPath) {
    if (outPngPath.empty()) {
        WriteTextStdout("render-settings: output path required\r\n");
        return 1;
    }
    struct CoScope {
        bool ok = false;
        CoScope() { ok = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); }
        ~CoScope() {
            if (ok) CoUninitialize();
        }
    } comScope;

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                (void**)wic.Put()))) {
        WriteTextStdout("render-settings: WIC factory failed\r\n");
        return 1;
    }
    ComPtr<ID2D1Factory1> d2f;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_ID2D1Factory1, nullptr, (void**)d2f.Put()))) {
        WriteTextStdout("render-settings: D2D factory failed\r\n");
        return 1;
    }
    ComPtr<IDWriteFactory> dw;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, kSnapIID_IDWriteFactory, (IUnknown**)dw.Put()))) {
        WriteTextStdout("render-settings: DWrite factory failed\r\n");
        return 1;
    }
    Renderer renderer;
    if (!renderer.Init(d2f.Get(), dw.Get())) {
        WriteTextStdout("render-settings: renderer init failed\r\n");
        return 1;
    }
    SettingsUi ui;
    if (!ui.Init(d2f.Get(), dw.Get())) {
        WriteTextStdout("render-settings: settings UI init failed\r\n");
        return 1;
    }

    std::wstring base = outPngPath;
    const size_t slash = base.find_last_of(L"\\/");
    const size_t dot = base.find_last_of(L'.');
    if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)) base = base.substr(0, dot);

    Config def;
    struct Snapshot {
        const wchar_t* suffix;
        bool ok;
    };
    Snapshot results[8] = {};
    auto pathFor = [&](const wchar_t* suffix) { return base + suffix; };

    // Effects page at 100% DPI.
    ui.SetSize(980.0f, 620.0f, 1.0f);
    ui.SetState(def, true, true);
    ui.SetPage(SettingsPage::Effects);
    results[0] = {L"_effects.png",
                  RenderSettingsSnapshot(ui, renderer, wic.Get(), d2f.Get(), 980, 620, 1.0f, 0.48f, pathFor(L"_effects.png"))};

    // Palette page with custom colors.
    Config pc = def;
    pc.customPalette = true;
    pc.effectPrimary = 0x4FC3F7;
    pc.effectSecondary = 0xFF7AB6;
    pc.effectIntensity = (int)EffectIntensity::Bold;
    ui.SetState(pc, true, true);
    ui.SetPage(SettingsPage::Palette);
    results[1] = {L"_palette.png",
                  RenderSettingsSnapshot(ui, renderer, wic.Get(), d2f.Get(), 980, 620, 1.0f, 0.55f, pathFor(L"_palette.png"))};

    // Appearance page with emerald theme and 144 fps selected.
    Config ac = def;
    ac.theme = 2;
    ac.fps = 144;
    ui.SetState(ac, true, true);
    ui.SetPage(SettingsPage::Appearance);
    results[2] = {L"_appearance.png",
                  RenderSettingsSnapshot(ui, renderer, wic.Get(), d2f.Get(), 980, 620, 1.0f, 0.40f, pathFor(L"_appearance.png"))};

    // System page.
    ui.SetState(def, true, true);
    ui.SetPage(SettingsPage::System);
    results[3] = {L"_system.png",
                  RenderSettingsSnapshot(ui, renderer, wic.Get(), d2f.Get(), 980, 620, 1.0f, 0.30f, pathFor(L"_system.png"))};

    // Dropdown open on click effects.
    ui.SetState(def, true, true);
    ui.SetPage(SettingsPage::Effects);
    ui.SnapshotOpenFamilyDropdown(2);
    results[4] = {L"_dropdown.png",
                  RenderSettingsSnapshot(ui, renderer, wic.Get(), d2f.Get(), 980, 620, 1.0f, 0.35f, pathFor(L"_dropdown.png"))};

    // Single-family preview with family disabled -> preview-only badge.
    Config dc = def;
    dc.dragStyle = (int)DragStyle::Stardust;
    dc.dragInertia = false;
    ui.SetState(dc, true, true);
    ui.SetPreviewMode(PreviewMode::Drag, true);
    results[5] = {L"_preview_closed.png",
                  RenderSettingsSnapshot(ui, renderer, wic.Get(), d2f.Get(), 980, 620, 1.0f, 0.95f, pathFor(L"_preview_closed.png"))};

    // 150% DPI.
    ui.SetSize(980.0f, 620.0f, 1.5f);
    ui.SetState(def, true, true);
    ui.SetPage(SettingsPage::Effects);
    results[6] = {L"_scale150.png",
                  RenderSettingsSnapshot(ui, renderer, wic.Get(), d2f.Get(), 980, 620, 1.5f, 0.40f, pathFor(L"_scale150.png"))};

    // Narrow window.
    ui.SetSize(820.0f, 540.0f, 1.0f);
    ui.SetState(def, true, true);
    ui.SetPage(SettingsPage::Effects);
    results[7] = {L"_narrow.png",
                  RenderSettingsSnapshot(ui, renderer, wic.Get(), d2f.Get(), 820, 540, 1.0f, 0.40f, pathFor(L"_narrow.png"))};

    ui.SetSize(980.0f, 620.0f, 1.0f);
    bool downNone = false;
    bool saveOnUp = false;
    bool escIgnored = false;
    bool sliderDragOk = false;
    bool dimToggleOk = false;
    bool tiltToggleOk = false;
    bool autoUpdateToggleOk = false;
    {
        ui.SetState(def, true, true);
        const UiRect sb = ui.SnapshotSaveButtonRect();
        const float sx = (sb.l + sb.r) * 0.5f, sy = (sb.t + sb.b) * 0.5f;
        ui.OnMouseDown(sx, sy);
        downNone = ui.ConsumeAction() == UiAction::None;
        ui.OnMouseUp(sx, sy);
        saveOnUp = ui.ConsumeAction() == UiAction::Save;
        ui.SetState(def, true, true);
        ui.OnKeyDown(VK_ESCAPE, false);
        escIgnored = ui.ConsumeAction() == UiAction::None;
        ui.SetState(def, true, true);
        const UiRect sr = ui.SnapshotSensitivitySliderRect();
        const float sy2 = (sr.t + sr.b) * 0.5f;
        ui.OnMouseDown(sr.r - 10.0f, sy2);
        sliderDragOk = ui.GetConfig().focusSensitivity == 2 && ui.ConsumeAction() == UiAction::None;
        ui.OnMouseUp(sr.r - 10.0f, sy2);
        sliderDragOk = sliderDragOk && ui.GetConfig().focusSensitivity == 2;
        ui.SetState(def, true, true);
        ui.SetPage(SettingsPage::Palette);
        const UiRect ir = ui.SnapshotIntensitySliderRect();
        ui.OnMouseDown(ir.l + 10.0f, (ir.t + ir.b) * 0.5f);
        ui.OnMouseUp(ir.l + 10.0f, (ir.t + ir.b) * 0.5f);
        sliderDragOk = sliderDragOk && ui.GetConfig().effectIntensity == 0;
        ui.SetState(def, true, true);
        ui.SetPage(SettingsPage::Appearance);
        const UiRect fr = ui.SnapshotFpsSliderRect();
        ui.OnMouseDown(fr.l + 10.0f + (fr.W() - 20.0f) * 0.75f, (fr.t + fr.b) * 0.5f);
        ui.OnMouseUp(fr.l + 10.0f + (fr.W() - 20.0f) * 0.75f, (fr.t + fr.b) * 0.5f);
        sliderDragOk = sliderDragOk && ui.GetConfig().fps == 144;
        ui.SetState(def, true, true);
        ui.SetPage(SettingsPage::Appearance);
        const UiRect dt = ui.SnapshotDimTextRowRect();
        ui.OnMouseDown((dt.l + dt.r) * 0.5f, (dt.t + dt.b) * 0.5f);
        ui.OnMouseUp((dt.l + dt.r) * 0.5f, (dt.t + dt.b) * 0.5f);
        const bool textDims = !ui.GetConfig().dimOnText;
        const UiRect dh = ui.SnapshotDimHandRowRect();
        ui.OnMouseDown((dh.l + dh.r) * 0.5f, (dh.t + dh.b) * 0.5f);
        ui.OnMouseUp((dh.l + dh.r) * 0.5f, (dh.t + dh.b) * 0.5f);
        dimToggleOk = textDims && !ui.GetConfig().dimOnHand;
        ui.SetState(def, true, true);
        ui.SetPage(SettingsPage::Effects);
        ui.SetPreviewMode(PreviewMode::Click, true);
        ui.OnWheel(300.0f, 300.0f, -120);
        const UiRect tr = ui.SnapshotTiltRowRect();
        const bool rowVisible = tr.t >= 84.0f && tr.b <= 540.5f;
        ui.OnMouseDown((tr.l + tr.r) * 0.5f, (tr.t + tr.b) * 0.5f);
        ui.OnMouseUp((tr.l + tr.r) * 0.5f, (tr.t + tr.b) * 0.5f);
        tiltToggleOk = rowVisible && !ui.GetConfig().pointerTilt && ui.GetPreviewMode() == PreviewMode::All;
        ui.ConsumeAction();
        ui.SetState(def, true, true);
        ui.SetPage(SettingsPage::System);
        const UiRect au = ui.SnapshotAutoUpdateSwitchRect();
        autoUpdateToggleOk = au.W() > 0.0f && au.H() > 0.0f;
        if (autoUpdateToggleOk) {
            ui.OnMouseDown((au.l + au.r) * 0.5f, (au.t + au.b) * 0.5f);
            ui.OnMouseUp((au.l + au.r) * 0.5f, (au.t + au.b) * 0.5f);
            autoUpdateToggleOk = !ui.GetConfig().autoUpdate;
        }
    }

    bool allOk = true;
    static const char* kSuffixNames[8] = {"_effects.png", "_palette.png", "_appearance.png", "_system.png",
                                           "_dropdown.png", "_preview_closed.png", "_scale150.png", "_narrow.png"};
    std::string report = "render-settings";
    for (int i = 0; i < 8; ++i) {
        if (!results[i].ok) allOk = false;
        report += results[i].ok ? " OK " : " FAIL ";
        report += kSuffixNames[i];
    }
    const bool clickOk = downNone && saveOnUp && escIgnored;
    if (!clickOk) allOk = false;
    if (!sliderDragOk) allOk = false;
    report += clickOk ? " click-save=OK" : " click-save=FAIL";
    report += sliderDragOk ? " sliders=OK" : " sliders=FAIL";
    if (!dimToggleOk) allOk = false;
    report += dimToggleOk ? " pointer-dim=OK" : " pointer-dim=FAIL";
    if (!tiltToggleOk) allOk = false;
    report += tiltToggleOk ? " pointer-tilt=OK" : " pointer-tilt=FAIL";
    if (!autoUpdateToggleOk) allOk = false;
    report += autoUpdateToggleOk ? " auto-update=OK" : " auto-update=FAIL";
    report += "\r\n";
    WriteTextStdout(report.c_str());
    return allOk ? 0 : 1;
}