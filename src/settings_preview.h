#pragma once
#include "common.h"
#include "engine.h"
#include <vector>

enum class PreviewMode : int {
    All = 0,
    Trail,
    Glow,
    Click,
    Focus,
    Drag,
    Scroll,
    Count
};

class PreviewRunner {
public:
    void Configure(const Config& cfg, PreviewMode mode, float canvasWDip, float canvasHDip, float scale);
    void Restart(CursorEngine& engine);
    void Advance(float dt, CursorEngine& engine);

    bool Paused() const { return paused_; }
    bool PreviewOnly() const { return previewOnly_; }
    PreviewMode Mode() const { return mode_; }
    PreviewMode ActiveFamily() const { return activeFamily_; }
    float SegmentProgress() const { return progress_; }
    float LoopProgress() const { return loopProgress_; }
    const EngineInput& Input() const { return input_; }
    float CanvasW() const { return wDip_; }
    float CanvasH() const { return hDip_; }

private:
    struct Segment {
        PreviewMode family;
        float start;
        float dur;
    };
    static float DurationFor(PreviewMode family, bool all);
    static bool FamilyEnabled(const Config& cfg, PreviewMode family);
    void BuildSegments();
    void RebuildInput();
    void AdvanceCore(float dt, CursorEngine& engine);

    Config cfg_;
    PreviewMode mode_ = PreviewMode::All;
    std::vector<Segment> segs_;
    float total_ = 0.0f;
    float time_ = 0.0f;
    float wDip_ = 300.0f;
    float hDip_ = 280.0f;
    float scale_ = 1.0f;
    float prevTime_ = 0.0f;
    bool paused_ = true;
    bool previewOnly_ = false;
    int loopIndex_ = 0;
    PreviewMode activeFamily_ = PreviewMode::Trail;
    float progress_ = 0.0f;
    float loopProgress_ = 0.0f;
    EngineInput input_;
};
