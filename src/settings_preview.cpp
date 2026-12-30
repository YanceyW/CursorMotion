#include "settings_preview.h"
#include "util.h"
#include <cmath>

float PreviewRunner::DurationFor(PreviewMode family, bool all) {
    switch (family) {
        case PreviewMode::Trail: return all ? 1.15f : 1.6f;
        case PreviewMode::Glow: return all ? 1.00f : 1.8f;
        case PreviewMode::Click: return all ? 1.15f : 1.4f;
        case PreviewMode::Drag: return all ? 1.70f : 2.2f;
        case PreviewMode::Scroll: return all ? 2.10f : 2.8f;
        case PreviewMode::Focus: return all ? 2.30f : 2.8f;
        default: return 1.0f;
    }
}

bool PreviewRunner::FamilyEnabled(const Config& cfg, PreviewMode family) {
    switch (family) {
        case PreviewMode::Trail: return cfg.trail;
        case PreviewMode::Glow: return cfg.glow;
        case PreviewMode::Click: return cfg.clickBounce;
        case PreviewMode::Focus: return cfg.focus;
        case PreviewMode::Drag: return cfg.dragInertia;
        case PreviewMode::Scroll: return cfg.scroll;
        default: return false;
    }
}

void PreviewRunner::Configure(const Config& cfg, PreviewMode mode, float canvasWDip, float canvasHDip, float scale) {
    cfg_ = cfg;
    mode_ = mode;
    wDip_ = canvasWDip > 8.0f ? canvasWDip : 8.0f;
    hDip_ = canvasHDip > 8.0f ? canvasHDip : 8.0f;
    scale_ = scale > 0.1f ? scale : 1.0f;
    BuildSegments();
}

void PreviewRunner::BuildSegments() {
    segs_.clear();
    total_ = 0.0f;
    paused_ = !cfg_.enabled;
    previewOnly_ = false;
    if (mode_ == PreviewMode::All) {
        static const PreviewMode order[] = {PreviewMode::Trail, PreviewMode::Glow, PreviewMode::Click,
                                            PreviewMode::Drag, PreviewMode::Scroll, PreviewMode::Focus};
        float t = 0.0f;
        for (PreviewMode f : order) {
            if (!FamilyEnabled(cfg_, f)) continue;
            const float d = DurationFor(f, true);
            segs_.push_back({f, t, d});
            t += d;
        }
        // Pointer tilt is an always-on pointer modifier, not a style family. If it is the only
        // enabled effect, still drive the preview pointer so toggling it on shows visible motion.
        if (segs_.empty() && cfg_.enabled && cfg_.pointerTilt) {
            const float d = DurationFor(PreviewMode::Trail, false);
            segs_.push_back({PreviewMode::Trail, 0.0f, d});
            t = d;
        }
        total_ = t;
        if (segs_.empty()) paused_ = true;
    } else if (mode_ > PreviewMode::All && mode_ < PreviewMode::Count) {
        const float d = DurationFor(mode_, false);
        segs_.push_back({mode_, 0.0f, d});
        total_ = d;
        previewOnly_ = !FamilyEnabled(cfg_, mode_);
    } else {
        paused_ = true;
    }
    if (paused_ || segs_.empty()) {
        total_ = 0.0f;
        activeFamily_ = PreviewMode::Trail;
    } else {
        activeFamily_ = segs_.front().family;
    }
    RebuildInput();
}

void PreviewRunner::RebuildInput() {
    input_ = EngineInput{};
    input_.theme = cfg_.theme;
    input_.kind = CursorKind::Arrow;
    input_.focusSensitivity = static_cast<FocusSensitivity>(cfg_.focusSensitivity);
    input_.intensity = static_cast<EffectIntensity>(cfg_.effectIntensity);
    input_.dimOnText = cfg_.dimOnText;
    input_.dimOnHand = cfg_.dimOnHand;
    input_.customPalette = cfg_.customPalette;
    input_.effectPrimary = cfg_.effectPrimary;
    input_.effectSecondary = cfg_.effectSecondary;
    input_.trailStyle = static_cast<TrailStyle>(ClampStyle(cfg_.trailStyle, kTrailStyleCount, kDefaultTrailStyle));
    input_.glowStyle = static_cast<GlowStyle>(ClampStyle(cfg_.glowStyle, kGlowStyleCount, kDefaultGlowStyle));
    input_.clickStyle = static_cast<ClickStyle>(ClampStyle(cfg_.clickStyle, kClickStyleCount, kDefaultClickStyle));
    input_.focusStyle = static_cast<FocusStyle>(ClampStyle(cfg_.focusStyle, kFocusStyleCount, kDefaultFocusStyle));
    input_.dragStyle = static_cast<DragStyle>(ClampStyle(cfg_.dragStyle, kDragStyleCount, kDefaultDragStyle));
    input_.scrollStyle = static_cast<ScrollStyle>(ClampStyle(cfg_.scrollStyle, kScrollStyleCount, kDefaultScrollStyle));
    if (!cfg_.enabled || paused_ || segs_.empty()) {
        input_.arc = false;
        input_.pointerTilt = false;
        input_.trail = input_.glow = input_.clickBounce = input_.focus = input_.dragInertia = input_.scroll = false;
        input_.dimOnText = input_.dimOnHand = false;
        return;
    }
    if (mode_ == PreviewMode::All) {
        input_.arc = cfg_.arc;
        input_.pointerTilt = cfg_.pointerTilt;
        input_.trail = cfg_.trail;
        input_.glow = cfg_.glow;
        input_.clickBounce = cfg_.clickBounce;
        input_.focus = cfg_.focus;
        input_.dragInertia = cfg_.dragInertia;
        input_.scroll = cfg_.scroll;
        return;
    }
    input_.arc = activeFamily_ == PreviewMode::Trail && cfg_.arc;
    input_.pointerTilt = false;
    input_.trail = input_.glow = input_.clickBounce = input_.focus = input_.dragInertia = input_.scroll = false;
    switch (activeFamily_) {
        case PreviewMode::Trail: input_.trail = true; break;
        case PreviewMode::Glow: input_.glow = true; break;
        case PreviewMode::Click: input_.clickBounce = true; break;
        case PreviewMode::Focus: input_.focus = true; break;
        case PreviewMode::Drag: input_.dragInertia = true; break;
        case PreviewMode::Scroll: input_.scroll = true; break;
        default: break;
    }
}

void PreviewRunner::Restart(CursorEngine& engine) {
    time_ = 0.0f;
    prevTime_ = 0.0f;
    loopIndex_ = 0;
    progress_ = 0.0f;
    loopProgress_ = 0.0f;
    if (!segs_.empty()) activeFamily_ = segs_.front().family;
    const float W = wDip_ * scale_;
    const float H = hDip_ * scale_;
    engine.Reset(W * 0.5f, H * 0.5f);
    RebuildInput();
}

void PreviewRunner::Advance(float dt, CursorEngine& engine) {
    if (paused_ || total_ <= 0.0f) return;
    float remain = Clampf(dt, 0.0f, 0.05f);
    while (remain > 0.00001f) {
        const float step = fminf(remain, total_ - time_);
        AdvanceCore(step, engine);
        remain -= step;
        if (time_ >= total_ - 0.00001f) {
            time_ = 0.0f;
            prevTime_ = 0.0f;
            ++loopIndex_;
            engine.Reset(wDip_ * scale_ * 0.5f, hDip_ * scale_ * 0.5f);
        }
    }
    loopProgress_ = total_ > 0.0f ? Clampf(time_ / total_, 0.0f, 1.0f) : 0.0f;
}

void PreviewRunner::AdvanceCore(float dt, CursorEngine& engine) {
    const float prev = time_;
    time_ += dt;
    const float W = wDip_ * scale_;
    const float H = hDip_ * scale_;
    const float cx = W * 0.5f, cy = H * 0.5f;

    const Segment* seg = &segs_.back();
    for (const auto& s : segs_) {
        if (time_ >= s.start && time_ < s.start + s.dur) {
            seg = &s;
            break;
        }
    }
    activeFamily_ = seg->family;
    const float dur = seg->dur;
    const float local = Clampf(time_ - seg->start, 0.0f, dur);
    const float prevLocal = prev - seg->start;
    progress_ = dur > 0.0f ? Clampf(local / dur, 0.0f, 1.0f) : 0.0f;
    RebuildInput();

    ScreenCtx sctx;
    sctx.monL = 0.0f;
    sctx.monT = 0.0f;
    sctx.monR = W;
    sctx.monB = H;
    sctx.workL = 0.0f;
    sctx.workT = 0.0f;
    sctx.workR = W;
    sctx.workB = H;
    sctx.scale = scale_;

    float tx = cx, ty = cy;
    const float u = dur > 0.0f ? local / dur : 0.0f;
    auto crossing = [&](float frac) {
        const float trig = frac * dur;
        return prevLocal < trig && local >= trig;
    };
    auto send = [&](MouseEventType type, int data = 0) {
        MouseEvent ev;
        ev.type = type;
        ev.x = tx;
        ev.y = ty;
        ev.data = data;
        engine.PushEvent(ev);
    };

    switch (seg->family) {
        case PreviewMode::Trail:
            tx = cx + sinf(u * 6.2831853f) * W * 0.27f;
            ty = cy + sinf(u * 12.5663706f) * H * 0.055f;
            break;
        case PreviewMode::Glow:
            tx = cx + sinf(u * 3.1415927f) * W * 0.13f;
            ty = cy + sinf(u * 6.2831853f) * H * 0.045f;
            break;
        case PreviewMode::Click:
            tx = cx + sinf(u * 3.1415927f) * W * 0.025f;
            ty = cy;
            if (crossing(0.22f)) send(MouseEventType::LDown);
            if (crossing(0.30f)) send(MouseEventType::LUp);
            if (loopIndex_ & 1) {
                if (crossing(0.39f)) send(MouseEventType::LDown);
                if (crossing(0.47f)) send(MouseEventType::LUp);
            }
            break;
        case PreviewMode::Drag: {
            if (u >= 0.10f && u <= 0.64f) {
                const float p = (u - 0.10f) / 0.54f;
                const float e = p * p * (3.0f - 2.0f * p);
                tx = cx + e * W * 0.28f;
                ty = cy - e * H * 0.14f + sinf(p * 6.2831853f) * H * 0.045f;
            } else if (u > 0.64f) {
                const float p = Clampf((u - 0.64f) / 0.24f, 0.0f, 1.0f);
                const float e = p * p * (3.0f - 2.0f * p);
                tx = Lerpf(cx + W * 0.28f, cx, e);
                ty = Lerpf(cy - H * 0.14f, cy, e);
            }
            if (crossing(0.08f)) send(MouseEventType::LDown);
            if (crossing(0.64f)) send(MouseEventType::LUp);
            break;
        }
        case PreviewMode::Scroll:
            tx = cx;
            ty = cy;
            if (crossing(0.12f)) send(MouseEventType::Wheel, 120);
            if (crossing(0.17f)) send(MouseEventType::Wheel, 120);
            if (crossing(0.38f)) send(MouseEventType::Wheel, -120);
            if (crossing(0.43f)) send(MouseEventType::Wheel, -120);
            if (crossing(0.48f)) send(MouseEventType::Wheel, -120);
            if (crossing(0.62f)) send(MouseEventType::WheelH, 120);
            if (crossing(0.67f)) send(MouseEventType::WheelH, 120);
            if (crossing(0.80f)) send(MouseEventType::WheelH, -120);
            if (crossing(0.85f)) send(MouseEventType::WheelH, -120);
            break;
        case PreviewMode::Focus: {
            if (u >= 0.06f && u < 0.48f) {
                const float legT = (u - 0.06f) * dur;
                const int leg = (int)(legT / (0.065f * dur));
                tx = cx + ((leg & 1) ? 1.0f : -1.0f) * W * 0.22f;
                ty = cy;
            }
            if (crossing(0.70f)) send(MouseEventType::LDown);
            if (crossing(0.76f)) send(MouseEventType::LUp);
            break;
        }
        default:
            break;
    }

    MouseEvent mv;
    mv.type = MouseEventType::Move;
    mv.x = tx;
    mv.y = ty;
    engine.PushEvent(mv);
    engine.Update(dt, sctx, input_);
    prevTime_ = time_;
}
