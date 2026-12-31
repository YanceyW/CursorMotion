#pragma once
#include "common.h"
#include "effects.h"
#include "engine.h"
#include "render.h"
#include "settings_preview.h"
#include <d2d1_1.h>
#include <dwrite.h>
#include <string>
#include <vector>

enum class SettingsPage : int {
    Effects = 0,
    Palette,
    Appearance,
    System,
    Count
};

enum class UiAction : int {
    None = 0,
    Save,
    PickPrimary,
    PickSecondary,
    ToggleUia,
    CheckUpdate,
    RestorePointer
};

struct UiRect {
    float l = 0, t = 0, r = 0, b = 0;
    bool Contains(float x, float y) const { return x >= l && x <= r && y >= t && y <= b; }
    float W() const { return r - l; }
    float H() const { return b - t; }
};

class SettingsUi {
public:
    SettingsUi();
    ~SettingsUi();

    bool Init(ID2D1Factory1* factory, IDWriteFactory* dwrite);
    void SetState(const Config& cfg, bool autostart, bool hasUpdateSource);
    void SetSize(float widthDip, float heightDip, float scale);
    void SetPage(SettingsPage page);
    void SetPreviewMode(PreviewMode mode, bool restart = true);
    void SetColor(int which, uint32_t rgb);
    void SetStatusNote(const std::wstring& text, float seconds = 2.6f);

    Config& MutableConfig() { return cfg_; }
    const Config& GetConfig() const { return cfg_; }
    bool AutoStart() const { return autoStart_; }
    bool ValidateColor(int* badWhich = nullptr) const;

    void AdvancePreview(float dt);
    void Render(ID2D1RenderTarget* rt, Renderer& renderer);

    void OnMouseMove(float x, float y);
    void OnMouseLeave();
    void OnMouseDown(float x, float y);
    void OnMouseUp(float x, float y);
    void OnWheel(float x, float y, int delta);
    void OnKeyDown(int vk, bool ctrl);
    void OnChar(wchar_t ch);
    UiAction ConsumeAction();
    bool IsHandCursor() const { return hoverHand_; }

    PreviewMode GetPreviewMode() const { return previewMode_; }
    bool PreviewPaused() const { return previewRunner_.Paused(); }
    bool PreviewOnlyFamily() const { return previewRunner_.PreviewOnly(); }
    PreviewMode ActivePreviewFamily() const { return previewRunner_.ActiveFamily(); }
    void OnCaptureLost();

    static int SliderIndexFromX(float left, float right, float x, int count);

    // Snapshot helpers (offline renderer / tests).
    void SnapshotOpenFamilyDropdown(int family);
    void SnapshotFocusColorField(int which);
    UiRect SnapshotSaveButtonRect() const { return layout_.btnSave; }
    UiRect SnapshotContentRect() const { return layout_.content; }
    UiRect SnapshotPreviewCardRect() const { return layout_.previewCard; }
    UiRect SnapshotSensitivitySliderRect() const { return layout_.sensSlider; }
    UiRect SnapshotIntensitySliderRect() const { return layout_.intenSlider; }
    UiRect SnapshotFpsSliderRect() const { return layout_.fpsSlider; }
    UiRect SnapshotDimTextRowRect() const { return layout_.dimTextRow; }
    UiRect SnapshotDimHandRowRect() const { return layout_.dimHandRow; }
    UiRect SnapshotTiltRowRect() const { return layout_.tiltRow; }
    UiRect SnapshotAutoUpdateSwitchRect() const { return layout_.sysUpdateAutoSwitch; }
    UiRect SnapshotScrollTrackRect() const { return layout_.scrollTrack; }
    UiRect SnapshotScrollThumbRect() const { return layout_.scrollThumb; }
    float SnapshotContentScroll() const { return contentScroll_; }

private:
    struct Layout {
        UiRect sidebar;
        UiRect brand;
        UiRect nav[4];
        UiRect masterCard;
        UiRect masterSwitch;
        UiRect pageTitle;
        UiRect pageSub;
        UiRect content;
        UiRect footer;
        UiRect btnSave;
        UiRect previewCard;
        UiRect previewCanvas;
        UiRect chips[7];
        UiRect caption;
        UiRect progress;
        // Effects
        UiRect fxCards[6];
        UiRect fxCombo[6];
        UiRect fxSwitch[6];
        UiRect sensRow;
        UiRect sensSlider;
        UiRect arcRow;
        UiRect arcSwitch;
        UiRect tiltRow;
        UiRect tiltSwitch;
        UiRect scrollTrack;
        UiRect scrollThumb;
        UiRect scrollUp;
        UiRect scrollDown;
        float scrollInnerTop = 0;
        float scrollInnerH = 0;
        // Palette
        UiRect palModes[2];
        UiRect palSwatch[2];
        UiRect palHex[2];
        UiRect palSwap;
        UiRect palReset;
        UiRect intenRow;
        UiRect intenSlider;
        // Appearance
        UiRect themeCards[5];
        UiRect fpsSlider;
        UiRect dimCard;
        UiRect dimTextRow;
        UiRect dimTextSwitch;
        UiRect dimHandRow;
        UiRect dimHandSwitch;
        // System
        UiRect sysAutoRow;
        UiRect sysAutoSwitch;
        UiRect sysUiaRow;
        UiRect sysUiaBtn;
        UiRect sysUpdateRow;
        UiRect sysUpdateBtn;
        UiRect sysUpdateAutoRow;
        UiRect sysUpdateAutoSwitch;
        UiRect sysMaintRow;
        UiRect sysResetBtn;
        UiRect sysRestoreBtn;
        // Dropdown overlay
        int dropFamily = -1;
        UiRect dropRect;
        UiRect dropItems[11];
        int dropCount = 0;
        int dropVisible = 0;
        int dropFirst = 0;
        int dropLast = 0;
        float dropRowH = 28.0f;
        float dropContentBottom = 0;
    };

    void BuildLayout();
    void UpdateScrollLayout();
    void ScrollContentTo(float scroll);
    void ScrollContentBy(float delta);
    void ScrollToThumbTop(float thumbTop);
    void RefreshPreview();
    void EnsurePreviewSize();
    void StopEditingColor();
    void UpdateColorEdit();
    void SetFamilyEnabled(int family, bool on);
    void SetFamilyStyle(int family, int style);
    void SelectPreviewForFamily(int family);
    bool FamilyEnabled(const Config& cfg, int family) const;
    int FamilyStyle(const Config& cfg, int family) const;
    int FamilyCount(int family) const;
    const EffectChoice* FamilyChoice(int family, int style) const;
    const EffectChoice* FamilyChoiceAt(int family, int index) const;
    void ApplyPaletteSwatchColor(int which, uint32_t rgb);
    void SyncHexFromMode();
    std::wstring HexText(int which) const;
    std::wstring PreviewCaption() const;
    std::wstring PreviewStyleName() const;

    UiRect ScrollRect(const UiRect& r) const;
    int HitTest(float x, float y) const;
    int DropdownHit(float x, float y) const;
    void Activate(int id);
    void FocusOrder(std::vector<int>& order) const;
    void CycleFocus(int dir);
    void OpenDropdown(int family);
    void CloseDropdown();
    void SelectDropdownIndex(int idx);
    void UpdateDropdownLayout();
    int SliderCount(int id) const;
    int SliderIndex(int id) const;
    UiRect SliderRect(int id) const;
    void SetSliderIndex(int id, int index);
    void UpdateSliderFromX(int id, float x);

    void DrawText(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const std::wstring& text, const UiRect& r,
                  IDWriteTextFormat* fmt, uint32_t color, float alpha = 1.0f,
                  DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                  DWRITE_PARAGRAPH_ALIGNMENT valign = DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    void DrawCard(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, float radius, bool elevated = true);
    void DrawSwitch(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, bool on, bool hover, bool focus);
    void DrawCombo(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, const std::wstring& text, bool hover,
                   bool open, bool focus);
    void DrawPillButton(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, const std::wstring& text,
                        bool primary, bool hover, bool pressed, bool focus, bool danger = false, bool disabled = false);
    void DrawSlider(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, const wchar_t* const* labels,
                    int count, int selected, int id, bool hover, bool focused, bool dragging);
    void DrawChip(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, const std::wstring& text,
                  bool selected, bool hover, bool focus);
    void DrawNavIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, int page, float cx, float cy, uint32_t color);
    void DrawFamilyIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, int family, float cx, float cy,
                        uint32_t color);
    void DrawFocusRing(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, const UiRect& r, float radius);
    void DrawPages(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, Renderer& renderer);
    void DrawEffectsPage(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br);
    void DrawPalettePage(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br);
    void DrawAppearancePage(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br);
    void DrawSystemPage(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br);
    void DrawPreview(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br, Renderer& renderer);
    void DrawDropdown(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br);

    ID2D1Factory1* factory_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    ComPtr<ID2D1PathGeometry> miniArrow_;

    IDWriteTextFormat* fmtTitle_ = nullptr;
    IDWriteTextFormat* fmtPage_ = nullptr;
    IDWriteTextFormat* fmtSub_ = nullptr;
    IDWriteTextFormat* fmtCardTitle_ = nullptr;
    IDWriteTextFormat* fmtBody_ = nullptr;
    IDWriteTextFormat* fmtBodyBold_ = nullptr;
    IDWriteTextFormat* fmtSmall_ = nullptr;
    IDWriteTextFormat* fmtSmallBold_ = nullptr;
    IDWriteTextFormat* fmtTiny_ = nullptr;
    IDWriteTextFormat* fmtButton_ = nullptr;
    IDWriteTextFormat* fmtMono_ = nullptr;

    Config cfg_;
    bool autoStart_ = false;
    bool hasUpdateSource_ = false;
    SettingsPage page_ = SettingsPage::Effects;
    PreviewMode previewMode_ = PreviewMode::All;
    SettingsPage lastPage_ = SettingsPage::Effects;
    Layout layout_;
    float wDip_ = 980.0f;
    float hDip_ = 620.0f;
    float scale_ = 1.0f;
    float contentScroll_ = 0.0f;
    float contentMaxScroll_ = 0.0f;
    float previewCanvasW_ = 300.0f;
    float previewCanvasH_ = 248.0f;
    float previewCfgW_ = 0.0f;
    float previewCfgH_ = 0.0f;
    float previewCfgScale_ = 0.0f;
    bool previewCfgValid_ = false;

    PreviewRunner previewRunner_;
    CursorEngine previewEngine_;
    EngineInput previewInput_;

    int hoverId_ = 0;
    int activeId_ = 0;
    int focusId_ = 0;
    int sliderDrag_ = 0;
    int scrollDrag_ = 0;
    float scrollDragOffset_ = 0.0f;
    bool hoverHand_ = false;
    int openDropdown_ = 0;  // family + 1, or 0
    int dropHover_ = -1;
    int dropScroll_ = 0;
    int editingColor_ = -1;
    bool colorError_ = false;
    bool selectAll_ = false;
    float caretTimer_ = 0.0f;
    bool caretOn_ = true;
    std::wstring hexText_[2];
    std::wstring statusNote_;
    float statusTimer_ = 0.0f;
    UiAction action_ = UiAction::None;
    int snapshotDropFamily_ = -1;
    int snapshotFocusColor_ = -1;
};

int RunRenderSettings(const std::wstring& outPngPath);
