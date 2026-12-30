#include "engine.h"
#include "util.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr float kTiltSpring = 80.0f;
constexpr float kTiltDamping = 12.88f;            // 2 * 0.72 * sqrt(80)
constexpr float kTiltInput = 0.056f;
constexpr float kTiltTeleportDip = 320.0f;        // ignore single-frame cursor warps, not an angle cap
// Unit direction from the arrow tip to the arrow.svg silhouette centroid (6.80, 10.14 DIP).
constexpr float kTiltLeverX = 0.557f;
constexpr float kTiltLeverY = 0.830f;
}  // namespace

float CursorEngine::Rand01() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return (float)(rng_ & 0xFFFFFFu) / (float)0x1000000u;
}

void CursorEngine::Reset(float x, float y) {
    target_ = {x, y};
    pos_ = {x, y};
    vel_ = {0, 0};
    bow_ = {0, 0};
    prevTarget_ = {x, y};
    prevEcho_ = {x, y};
    pressScale_ = 1;
    pressVel_ = 0;
    dragStretch_ = 0;
    dragStretchVel_ = 0;
    stretchAngle_ = 0;
    tiltRaw_ = 0;
    tiltVel_ = 0;
    speed_ = 0;
    snapBoost_ = 0;
    animTime_ = 0;
    leftDown_ = rightDown_ = middleDown_ = false;
    x1Down_ = x2Down_ = false;
    dragging_ = dragArmed_ = false;
    downPos_ = {x, y};
    ghostTimer_ = 0;
    trailEmitAcc_ = 0;
    dragEmitAcc_ = 0;
    idleTime_ = 0;
    glowPulse_ = 0.72f;
    glowLevel_ = 1.0f;
    scrollDir_ = 0;
    scrollAxis_ = 0;
    scrollAcc_ = 0;
    scrollAge_ = 0;
    scrollShownAge_ = 0;
    scrollActive_ = false;
    lastClickAge_ = 10.0f;
    continuous_ = false;
    styleSeen_ = false;
    lastTrailStyle_ = TrailStyle::Flow;
    lastClickStyle_ = ClickStyle::Classic;
    lastDragStyle_ = DragStyle::Ghost;
    lastScrollStyle_ = ScrollStyle::Capsule;
    shakeLastDir_ = {0, 0};
    shakeAnchor_ = {x, y};
    shakeIdleAge_ = 10.0f;
    shakeWindowAge_ = 0.0f;
    shakePath_ = 0.0f;
    shakeStroke_ = 0.0f;
    shakeMaxRadius_ = 0.0f;
    shakeTurnSigned_ = 0.0f;
    shakeTurnAbs_ = 0.0f;
    shakeLastHeading_ = 0.0f;
    shakeReversals_ = 0;
    shakeHasDir_ = false;
    inputQuietAge_ = 10.0f;
    focusCooldown_ = 0.0f;
    focusOn_ = false;
    focusOpen_ = 0.0f;
    focusOpacity_ = 0.0f;
    effectDim_ = 0.0f;
    effectDimTarget_ = false;
    pending_.clear();
    ripples_.clear();
    sparks_.clear();
    particles_.clear();
    ghosts_.clear();
    trail_.clear();
    arcTrail_.clear();
    dragTrail_.clear();
}

void CursorEngine::SetTarget(float x, float y) {
    target_ = {x, y};
}

float CursorEngine::TiltAngle() const {
    return tiltRaw_;
}

void CursorEngine::PushEvent(const MouseEvent& ev) {
    pending_.push_back(ev);
}

void CursorEngine::ResetShake() {
    shakeHasDir_ = false;
    shakeLastDir_ = {0, 0};
    shakeWindowAge_ = 0.0f;
    shakePath_ = 0.0f;
    shakeStroke_ = 0.0f;
    shakeMaxRadius_ = 0.0f;
    shakeTurnSigned_ = 0.0f;
    shakeTurnAbs_ = 0.0f;
    shakeLastHeading_ = 0.0f;
    shakeReversals_ = 0;
    shakeIdleAge_ = 10.0f;
}

void CursorEngine::EraseParticles(uint8_t origin) {
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(),
                                    [&](const FxParticle& p) { return p.origin == origin; }),
                     particles_.end());
}

void CursorEngine::EraseGhosts(uint8_t origin) {
    ghosts_.erase(std::remove_if(ghosts_.begin(), ghosts_.end(),
                                 [&](const Ghost& g) { return g.origin == origin; }),
                  ghosts_.end());
}

void CursorEngine::ClearTrailFx() {
    EraseParticles(0);
    EraseGhosts(1);
    trail_.clear();
    arcTrail_.clear();
    trailEmitAcc_ = 0.0f;
}

void CursorEngine::ClearClickFx() {
    EraseParticles(1);
    ripples_.clear();
    sparks_.clear();
}

void CursorEngine::ClearDragFx() {
    EraseParticles(2);
    EraseGhosts(0);
    dragTrail_.clear();
    dragEmitAcc_ = 0.0f;
    ghostTimer_ = 0.0f;
}

void CursorEngine::ClearTransient(bool keepFocus) {
    ClearTrailFx();
    ClearClickFx();
    ClearDragFx();
    if (!keepFocus) {
        focusOn_ = false;
        focusOpen_ = 0.0f;
        focusOpacity_ = 0.0f;
        focusCooldown_ = 0.0f;
        ResetShake();
    }
    tiltRaw_ = 0.0f;
    tiltVel_ = 0.0f;
    scrollActive_ = false;
}

int CursorEngine::ActiveTrailParticles() const {
    int n = 0;
    for (const auto& p : particles_)
        if (p.origin == 0) ++n;
    return n;
}

int CursorEngine::ActiveTrailGhosts() const {
    int n = 0;
    for (const auto& g : ghosts_)
        if (g.origin == 1) ++n;
    return n;
}

int CursorEngine::ActiveDragParticles() const {
    int n = 0;
    for (const auto& p : particles_)
        if (p.origin == 2) ++n;
    return n;
}

int CursorEngine::ActiveDragGhosts() const {
    int n = 0;
    for (const auto& g : ghosts_)
        if (g.origin == 0) ++n;
    return n;
}

void CursorEngine::SpawnRipple(Vec2f p, int kind, float delay, float scale) {
    Ripple r;
    r.pos = p;
    r.kind = kind;
    r.age = 0;
    r.delay = delay;
    r.scale = scale;
    r.life = kind == 0 ? 0.45f : (kind == 1 ? 0.50f : (kind == 2 ? 0.40f : 0.50f));
    ripples_.push_back(r);
    if (ripples_.size() > 24) ripples_.erase(ripples_.begin());
}

int CursorEngine::ScrollCount() const {
    int n = (int)ceilf(fabsf(scrollAcc_));
    if (n < 1) n = 1;
    if (n > 3) n = 3;
    return n;
}

void CursorEngine::SpawnSparks(Vec2f p, int kind, float scale) {
    for (int i = 0; i < 6; ++i) {
        float ang = Rand01() * 6.2831853f;
        float sp = (60.0f + Rand01() * 110.0f) * scale;
        Spark s;
        s.pos = p;
        s.vel = {cosf(ang) * sp, sinf(ang) * sp};
        s.life = 0.28f + Rand01() * 0.14f;
        s.size = 1.6f + Rand01() * 1.4f;
        s.kind = kind;
        sparks_.push_back(s);
    }
    if (sparks_.size() > 96) sparks_.erase(sparks_.begin(), sparks_.begin() + (sparks_.size() - 96));
}

void CursorEngine::SpawnParticle(Vec2f p, Vec2f vel, float size, float life, FxShape shape, uint8_t colorSlot,
                                 uint8_t origin, float drag, float gravity, float fadeIn, float spin) {
    FxParticle fx;
    fx.pos = p;
    fx.vel = vel;
    fx.size = size;
    fx.life = life;
    fx.shape = shape;
    fx.colorSlot = colorSlot;
    fx.origin = origin;
    fx.drag = drag;
    fx.gravity = gravity;
    fx.fadeIn = fadeIn;
    fx.rotation = Rand01() * 6.2831853f;
    fx.spin = spin;
    fx.phase = Rand01() * 6.2831853f;
    if ((int)particles_.size() >= kMaxParticles) particles_.erase(particles_.begin());
    particles_.push_back(fx);
}

void CursorEngine::SpawnStar(Vec2f p, Vec2f vel, float radius, float life, uint8_t colorSlot, uint8_t origin,
                             float drag, float gravity, float spin, int forceShape) {
    FxShape shape = FxShape::Star4;
    if (forceShape == 5) {
        shape = FxShape::Star5;
    } else if (forceShape == 8) {
        shape = FxShape::Star8;
    } else if (forceShape == 4) {
        shape = FxShape::Star4;
    } else if (Rand01() < 0.35f) {
        shape = FxShape::Star5;
    }
    SpawnParticle(p, vel, radius, life, shape, colorSlot, origin, drag, gravity, 0.025f, spin);
}

void CursorEngine::SpawnClickFx(Vec2f p, int kind, float scale, bool dbl, const EngineInput& in) {
    if (in.clickStyle == ClickStyle::Classic) return;
    const float sizeK = in.intensity == EffectIntensity::Gentle ? 0.90f : (in.intensity == EffectIntensity::Bold ? 1.12f : 1.0f);
    const int countMulPct = in.intensity == EffectIntensity::Gentle ? 80 : (in.intensity == EffectIntensity::Bold ? 120 : 100);
    const int baseSlot = (kind == 1 || kind == 4) ? 1 : ((kind == 2) ? 2 : 0);
    auto slotFor = [&](int i) -> uint8_t {
        static const uint8_t combo[3][3] = {{0, 1, 2}, {1, 0, 2}, {2, 0, 1}};
        return combo[baseSlot][i % 3];
    };
    auto countFor = [&](int base) -> int {
        int n = (base * countMulPct + 50) / 100;
        return n < 1 ? 1 : n;
    };
    const float tau = 6.2831853f;

    if (in.clickStyle == ClickStyle::Starlight) {
        const int burstSlot = (baseSlot == 2) ? 0 : baseSlot;
        SpawnParticle(p, {0, 0}, (11.5f + Rand01() * 2.5f) * sizeK, 0.34f, FxShape::Star8, burstSlot, 1, 1.2f, 0.0f,
                      0.015f, (Rand01() < 0.5f ? -1.0f : 1.0f) * 1.5f);
        const int n = countFor(dbl ? 14 : 9);
        for (int i = 0; i < n; ++i) {
            const float ang = tau * (float)i / (float)n + (Rand01() - 0.5f) * 0.42f;
            const float sp = (48.0f + Rand01() * 108.0f) * scale;
            const float radius = (4.4f + Rand01() * 4.4f) * sizeK;
            const int shape = (i % 3 == 2) ? 5 : 4;
            SpawnStar(p, {cosf(ang) * sp, sinf(ang) * sp}, radius, 0.44f + Rand01() * 0.36f, slotFor(i), 1, 2.6f,
                      -8.0f * scale, (Rand01() - 0.5f) * 3.0f, shape);
        }
        const int dust = countFor(dbl ? 5 : 3);
        for (int i = 0; i < dust; ++i) {
            const float ang = Rand01() * tau;
            const float sp = (30.0f + Rand01() * 60.0f) * scale;
            SpawnParticle(p, {cosf(ang) * sp, sinf(ang) * sp}, (1.0f + Rand01() * 1.2f) * sizeK,
                          0.30f + Rand01() * 0.25f, FxShape::Dot, 2, 1, 3.2f, 0.0f, 0.02f, 0.0f);
        }
        return;
    }

    if (in.clickStyle == ClickStyle::Firework) {
        const int n = countFor(dbl ? 26 : 18);
        SpawnParticle(p, {0, 0}, 6.0f * sizeK, 0.14f, FxShape::Dot, 2, 1, 0.0f, 0.0f, 0.015f, 0.0f);
        for (int i = 0; i < n; ++i) {
            const float ang = tau * (float)i / (float)n + (Rand01() - 0.5f) * 0.35f;
            const float sp = (78.0f + Rand01() * 165.0f) * scale;
            const bool crackle = (i % 4) == 0;
            SpawnParticle(p, {cosf(ang) * sp, sinf(ang) * sp}, (1.9f + Rand01() * 1.8f) * sizeK,
                          0.44f + Rand01() * 0.38f, crackle ? FxShape::Star8 : FxShape::Streak, slotFor(i), 1, 2.2f,
                          92.0f * scale, 0.02f, (Rand01() - 0.5f) * 5.0f);
        }
        return;
    }

    if (in.clickStyle == ClickStyle::Bubble) {
        const int n = countFor(dbl ? 12 : 8);
        for (int i = 0; i < n; ++i) {
            const float ang = -1.5707963f + (Rand01() - 0.5f) * 2.6f;
            const float sp = (30.0f + Rand01() * 62.0f) * scale;
            SpawnParticle(p, {cosf(ang) * sp, sinf(ang) * sp}, (4.4f + Rand01() * 4.2f) * sizeK,
                          0.55f + Rand01() * 0.38f, FxShape::Bubble, slotFor(i), 1, 2.3f, -34.0f * scale, 0.04f,
                          (Rand01() - 0.5f) * 2.4f);
        }
        return;
    }

    if (in.clickStyle == ClickStyle::Sonar) {
        const int rings = dbl ? 5 : 4;
        const float baseScale = (kind == 2) ? 0.80f : (kind == 1 ? 0.92f : 1.0f);
        for (int i = 0; i < rings; ++i) {
            SpawnRipple(p, kind, 0.065f * (float)i, baseScale * (1.0f + 0.34f * (float)i));
        }
        SpawnParticle(p, {0, 0}, 4.4f * sizeK, 0.12f, FxShape::Dot, 2, 1, 0.0f, 0.0f, 0.01f, 0.0f);
        return;
    }

    if (in.clickStyle == ClickStyle::Petal) {
        const int n = countFor(dbl ? 18 : 12);
        for (int i = 0; i < n; ++i) {
            const float ang = tau * (float)i / (float)n + (Rand01() - 0.5f) * 0.55f;
            const float sp = (42.0f + Rand01() * 92.0f) * scale;
            SpawnParticle(p, {cosf(ang) * sp, sinf(ang) * sp}, (3.6f + Rand01() * 3.4f) * sizeK,
                          0.80f + Rand01() * 0.42f, FxShape::Petal, slotFor(i), 1, 2.0f, 52.0f * scale, 0.035f,
                          (Rand01() - 0.5f) * 4.8f);
        }
        return;
    }

    if (in.clickStyle == ClickStyle::Confetti) {
        const int n = countFor(dbl ? 26 : 18);
        for (int i = 0; i < n; ++i) {
            const float ang = tau * (float)i / (float)n + (Rand01() - 0.5f) * 0.5f;
            const float sp = (68.0f + Rand01() * 128.0f) * scale;
            SpawnParticle(p, {cosf(ang) * sp, sinf(ang) * sp}, (2.3f + Rand01() * 2.0f) * sizeK,
                          0.62f + Rand01() * 0.42f, FxShape::Confetti, (uint8_t)(i % 3), 1, 1.8f, 105.0f * scale,
                          0.025f, (Rand01() - 0.5f) * 16.0f);
        }
        return;
    }

    if (in.clickStyle == ClickStyle::Frost) {
        const int n = countFor(dbl ? 13 : 9);
        for (int i = 0; i < n; ++i) {
            const float ang = tau * (float)i / (float)n + (Rand01() - 0.5f) * 0.45f;
            const float sp = (40.0f + Rand01() * 86.0f) * scale;
            SpawnParticle(p, {cosf(ang) * sp, sinf(ang) * sp}, (3.8f + Rand01() * 3.2f) * sizeK,
                          0.72f + Rand01() * 0.42f, FxShape::Snowflake, slotFor(i), 1, 2.1f, 28.0f * scale, 0.03f,
                          (Rand01() - 0.5f) * 4.0f);
        }
        const int dust = countFor(5);
        for (int i = 0; i < dust; ++i) {
            const float ang = Rand01() * tau;
            const float sp = (28.0f + Rand01() * 55.0f) * scale;
            SpawnStar(p, {cosf(ang) * sp, sinf(ang) * sp}, (1.6f + Rand01() * 1.4f) * sizeK, 0.36f + Rand01() * 0.28f, 2, 1,
                      2.8f, -4.0f * scale, 0.0f, 4);
        }
        return;
    }

    if (in.clickStyle == ClickStyle::Heart) {
        const int n = countFor(dbl ? 13 : 8);
        for (int i = 0; i < n; ++i) {
            const float ang = tau * (float)i / (float)n + (Rand01() - 0.5f) * 0.5f;
            const float sp = (32.0f + Rand01() * 62.0f) * scale;
            const float vx = cosf(ang) * sp * 0.75f;
            const float vy = sinf(ang) * sp * 0.65f - 24.0f * scale;
            SpawnParticle(p, {vx, vy}, (3.8f + Rand01() * 3.2f) * sizeK, 0.85f + Rand01() * 0.42f, FxShape::Heart,
                          slotFor(i), 1, 2.2f, -12.0f * scale, 0.04f, (Rand01() - 0.5f) * 1.6f);
        }
        return;
    }
}

void CursorEngine::UpdateParticles(float dt) {
    for (size_t i = 0; i < particles_.size();) {
        FxParticle& p = particles_[i];
        p.age += dt;
        if (p.age >= p.life) {
            p = particles_.back();
            particles_.pop_back();
            continue;
        }
        const float damp = expf(-p.drag * dt);
        p.vel.x *= damp;
        p.vel.y = p.vel.y * damp + p.gravity * dt;
        p.pos.x += p.vel.x * dt;
        p.pos.y += p.vel.y * dt;
        p.rotation += p.spin * dt;
        ++i;
    }
}

void CursorEngine::Update(float dtRaw, const ScreenCtx& sc, const EngineInput& in) {
    const float dtAnim = Clampf(dtRaw, 0.0005f, 0.1f);
    const float scale = sc.scale > 0.1f ? sc.scale : 1.0f;
    const bool anyEvent = !pending_.empty();

    animTime_ += dtAnim;
    inputQuietAge_ += dtAnim;
    effectDimTarget_ = (in.dimOnText && in.kind == CursorKind::IBeam) ||
                       (in.dimOnHand && in.kind == CursorKind::Hand);
    if (effectDimTarget_) {
        effectDim_ = fminf(1.0f, effectDim_ + dtAnim / 0.10f);
    } else {
        effectDim_ = fmaxf(0.0f, effectDim_ - dtAnim / 0.10f);
    }
    const float glowTarget = in.glow ? 1.0f : 0.0f;
    glowLevel_ += (glowTarget - glowLevel_) * (1.0f - expf(-dtAnim / 0.09f));
    if (fabsf(glowLevel_ - glowTarget) < 0.006f) glowLevel_ = glowTarget;
    const bool focusAnimates = focusOn_ && (in.focusStyle == FocusStyle::Starlight || in.focusStyle == FocusStyle::Radar ||
                                            in.focusStyle == FocusStyle::Starburst || in.focusStyle == FocusStyle::Ripple);
    continuous_ = in.glow || glowLevel_ > 0.006f || focusAnimates;

    if (styleSeen_) {
        if (in.trailStyle != lastTrailStyle_) {
            ClearTrailFx();
            lastTrailStyle_ = in.trailStyle;
        }
        if (in.clickStyle != lastClickStyle_) {
            ClearClickFx();
            lastClickStyle_ = in.clickStyle;
        }
        if (in.dragStyle != lastDragStyle_) {
            ClearDragFx();
            lastDragStyle_ = in.dragStyle;
        }
        if (in.scrollStyle != lastScrollStyle_) {
            scrollActive_ = false;
            scrollAge_ = 0.0f;
            scrollAcc_ = 0.0f;
            lastScrollStyle_ = in.scrollStyle;
        }
    } else {
        styleSeen_ = true;
        lastTrailStyle_ = in.trailStyle;
        lastClickStyle_ = in.clickStyle;
        lastDragStyle_ = in.dragStyle;
        lastScrollStyle_ = in.scrollStyle;
    }

    auto dismissFocus = [&](bool cooldown) {
        if (focusOn_) {
            focusOn_ = false;
            if (cooldown) focusCooldown_ = 0.6f;
            ResetShake();
        }
    };

    bool inputActivity = false;
    for (const MouseEvent& ev : pending_) {
        switch (ev.type) {
            case MouseEventType::Move:
                target_ = {ev.x, ev.y};
                if (leftDown_ && dragArmed_) {
                    float dx = ev.x - downPos_.x;
                    float dy = ev.y - downPos_.y;
                    if (dx * dx + dy * dy > (5.0f * scale) * (5.0f * scale)) dragging_ = true;
                }
                break;
            case MouseEventType::LDown:
                inputActivity = true;
                dismissFocus(true);
                leftDown_ = true;
                dragArmed_ = true;
                dragging_ = false;
                downPos_ = {ev.x, ev.y};
                target_ = downPos_;
                snapBoost_ = 0.12f;
                break;
            case MouseEventType::LUp: {
                inputActivity = true;
                if (in.clickBounce && !dragging_) {
                    const bool dbl = lastClickAge_ < 0.30f;
                    if (in.clickStyle == ClickStyle::Classic) {
                        SpawnRipple({ev.x, ev.y}, 0);
                        if (dbl) SpawnRipple({ev.x, ev.y}, 0, 0.07f, 1.25f);
                        SpawnSparks({ev.x, ev.y}, 0, scale);
                    } else {
                        if (in.clickStyle == ClickStyle::Starlight) {
                            SpawnRipple({ev.x, ev.y}, 0, 0.0f, 0.72f);
                            if (dbl) SpawnRipple({ev.x, ev.y}, 0, 0.07f, 0.92f);
                        }
                        SpawnClickFx({ev.x, ev.y}, 0, scale, dbl, in);
                    }
                    lastClickAge_ = dbl ? 10.0f : 0.0f;
                } else {
                    lastClickAge_ = 10.0f;
                }
                if (in.clickBounce) pressVel_ += 2.8f;
                leftDown_ = false;
                dragging_ = false;
                dragArmed_ = false;
                break;
            }
            case MouseEventType::RDown:
                inputActivity = true;
                dismissFocus(true);
                rightDown_ = true;
                target_ = {ev.x, ev.y};
                snapBoost_ = 0.08f;
                if (in.clickBounce) {
                    if (in.clickStyle == ClickStyle::Classic) {
                        SpawnRipple({ev.x, ev.y}, 1);
                        SpawnSparks({ev.x, ev.y}, 1, scale);
                    } else {
                        if (in.clickStyle == ClickStyle::Starlight) SpawnRipple({ev.x, ev.y}, 1, 0.0f, 0.80f);
                        SpawnClickFx({ev.x, ev.y}, 1, scale, false, in);
                    }
                }
                break;
            case MouseEventType::RUp:
                inputActivity = true;
                rightDown_ = false;
                if (in.clickBounce) pressVel_ += 2.2f;
                break;
            case MouseEventType::MDown:
                inputActivity = true;
                dismissFocus(true);
                middleDown_ = true;
                if (in.clickBounce) {
                    if (in.clickStyle == ClickStyle::Classic) {
                        SpawnRipple({ev.x, ev.y}, 2);
                    } else {
                        if (in.clickStyle == ClickStyle::Starlight) SpawnRipple({ev.x, ev.y}, 2, 0.0f, 0.70f);
                        SpawnClickFx({ev.x, ev.y}, 2, scale, false, in);
                    }
                }
                break;
            case MouseEventType::MUp:
                inputActivity = true;
                middleDown_ = false;
                break;
            case MouseEventType::Wheel:
            case MouseEventType::WheelH: {
                inputActivity = true;
                if (in.scroll && ev.data != 0) {
                    const int axis = (ev.type == MouseEventType::WheelH) ? 1 : 0;
                    const int dir = ev.data > 0 ? 1 : -1;
                    constexpr float kComboGap = 0.55f;
                    if (!scrollActive_ || axis != scrollAxis_ || dir != scrollDir_ || scrollAge_ > kComboGap) {
                        scrollAcc_ = 0.0f;
                        scrollAxis_ = axis;
                        scrollDir_ = dir;
                        scrollShownAge_ = 0.0f;
                    }
                    scrollAcc_ = Clampf(scrollAcc_ + (float)ev.data / 120.0f, -3.0f, 3.0f);
                    scrollAge_ = 0.0f;
                    scrollActive_ = true;
                }
                break;
            }
            case MouseEventType::XDown: {
                inputActivity = true;
                dismissFocus(true);
                const bool second = ev.data == 2;
                if (second)
                    x2Down_ = true;
                else
                    x1Down_ = true;
                target_ = {ev.x, ev.y};
                snapBoost_ = 0.08f;
                if (in.clickBounce) {
                    const int k = second ? 4 : 3;
                    if (in.clickStyle == ClickStyle::Classic) {
                        SpawnRipple({ev.x, ev.y}, k);
                        SpawnSparks({ev.x, ev.y}, k, scale);
                    } else {
                        if (in.clickStyle == ClickStyle::Starlight) SpawnRipple({ev.x, ev.y}, k, 0.0f, 0.80f);
                        SpawnClickFx({ev.x, ev.y}, k, scale, false, in);
                    }
                }
                break;
            }
            case MouseEventType::XUp:
                inputActivity = true;
                if (ev.data == 2)
                    x2Down_ = false;
                else
                    x1Down_ = false;
                if (in.clickBounce) pressVel_ += 2.2f;
                break;
            default:
                break;
        }
    }
    pending_.clear();
    if (inputActivity) inputQuietAge_ = 0.0f;

    const bool down = leftDown_ || rightDown_ || middleDown_ || x1Down_ || x2Down_;

    const float rawDx = target_.x - prevTarget_.x;
    const float rawDy = target_.y - prevTarget_.y;
    const float rawDist = sqrtf(rawDx * rawDx + rawDy * rawDy);
    const Vec2f moveDir = rawDist > 0.001f ? Vec2f{rawDx / rawDist, rawDy / rawDist} : Vec2f{0, 0};
    const float intensityDensity = in.intensity == EffectIntensity::Gentle ? 0.82f
                                   : (in.intensity == EffectIntensity::Bold ? 1.20f : 1.0f);
    const float intensitySize = in.intensity == EffectIntensity::Gentle ? 0.90f
                                : (in.intensity == EffectIntensity::Bold ? 1.12f : 1.0f);

    // Pointer tilt: movement pulls the tip while the arrow body lags behind. The equivalent
    // inertial force on the centroid opposes the displacement, so the tail swings behind the tip
    // (opposite to travel) and the arrow turns toward the direction of movement.
    const bool tiltKindOk = (in.kind == CursorKind::Arrow);
    if (!tiltKindOk) {
        tiltRaw_ = 0.0f;
        tiltVel_ = 0.0f;
    } else {
        if (in.pointerTilt) {
            const float dxDip = rawDx / scale;
            const float dyDip = rawDy / scale;
            if (dxDip * dxDip + dyDip * dyDip <= kTiltTeleportDip * kTiltTeleportDip) {
                const float torque = kTiltLeverY * dxDip - kTiltLeverX * dyDip;
                tiltVel_ += kTiltInput * intensityDensity * torque;
            }
        }
    }

    // The visible pointer itself is drawn exactly at target_ (zero lag / zero offset).
    // The spring below only drives the delayed follower used for the arc trail and drag ghosts.
    const bool needFollow = in.arc || (in.dragInertia && leftDown_);

    float om = 22.0f, ze = 0.78f;
    if (snapBoost_ > 0) {
        om = 44.0f;
        ze = 0.90f;
    }
    if (dragging_ && in.dragInertia) {
        om = in.dragStyle == DragStyle::Tether ? 12.5f : 17.0f;
        ze = 0.62f;
    }
    float kFollow = om * om;
    float cFollow = 2.0f * ze * om;

    float pressTarget = 1.0f;
    if (in.clickBounce && down) pressTarget = leftDown_ ? 0.84f : 0.89f;
    float pOm = 36.0f;
    float pZe = down ? 0.55f : 0.30f;
    float kPress = pOm * pOm;
    float cPress = 2.0f * pZe * pOm;

    float dsTarget = (in.dragInertia && dragging_) ? Clampf(speed_ / 1100.0f, 0.0f, 1.0f) : 0.0f;
    float kDrag = 13.0f * 13.0f;
    float cDrag = 2.0f * 0.75f * 13.0f;

    int n = (int)ceilf(dtAnim / (1.0f / 240.0f));
    if (n < 1) n = 1;
    if (n > 24) n = 24;
    float h = dtAnim / (float)n;

    for (int i = 0; i < n; ++i) {
        if (needFollow) {
            float axf = kFollow * (target_.x - pos_.x) - cFollow * vel_.x;
            float ayf = kFollow * (target_.y - pos_.y) - cFollow * vel_.y;
            vel_.x += axf * h;
            vel_.y += ayf * h;
            pos_.x += vel_.x * h;
            pos_.y += vel_.y * h;
        }
        if (in.clickBounce) {
            float pacc = kPress * (pressTarget - pressScale_) - cPress * pressVel_;
            pressVel_ += pacc * h;
            pressScale_ += pressVel_ * h;
        }
        {
            float dacc = kDrag * (dsTarget - dragStretch_) - cDrag * dragStretchVel_;
            dragStretchVel_ += dacc * h;
            dragStretch_ += dragStretchVel_ * h;
        }
        if (tiltKindOk) {
            const float tacc = -kTiltSpring * tiltRaw_ - kTiltDamping * tiltVel_;
            tiltVel_ += tacc * h;
            tiltRaw_ += tiltVel_ * h;
        }
    }
    if (tiltKindOk && fabsf(tiltRaw_) < 0.0003f && fabsf(tiltVel_) < 0.003f) {
        tiltRaw_ = 0.0f;
        tiltVel_ = 0.0f;
    }
    snapBoost_ -= dtAnim;
    if (!needFollow) {
        pos_ = target_;
        vel_ = {0, 0};
    }
    if (!in.clickBounce) {
        pressScale_ = 1;
        pressVel_ = 0;
    }

    float sp = sqrtf(vel_.x * vel_.x + vel_.y * vel_.y);
    speed_ += (sp - speed_) * (1.0f - expf(-dtAnim / 0.05f));
    if (sp > 30.0f) stretchAngle_ = atan2f(vel_.y, vel_.x);

    if (in.arc) {
        Vec2f lag{target_.x - pos_.x, target_.y - pos_.y};
        float lagLen = sqrtf(lag.x * lag.x + lag.y * lag.y);
        Vec2f desired{0, 0};
        if (lagLen > 0.5f) {
            float bowLen = fminf(lagLen * 0.30f, 6.0f * scale);
            desired.x = -lag.y / lagLen * bowLen;
            desired.y = lag.x / lagLen * bowLen;
        }
        float a = 1.0f - expf(-dtAnim / 0.035f);
        bow_.x += (desired.x - bow_.x) * a;
        bow_.y += (desired.y - bow_.y) * a;
    } else {
        bow_ = {0, 0};
    }

    if (lastClickAge_ < 5.0f) lastClickAge_ += dtAnim;

    for (auto& r : ripples_) r.age += dtAnim;
    ripples_.erase(std::remove_if(ripples_.begin(), ripples_.end(),
                                  [](const Ripple& r) { return r.age >= r.life + r.delay; }),
                   ripples_.end());

    for (size_t i = 0; i < sparks_.size();) {
        Spark& s = sparks_[i];
        s.age += dtAnim;
        if (s.age >= s.life) {
            s = sparks_.back();
            sparks_.pop_back();
            continue;
        }
        float damp = expf(-2.5f * dtAnim);
        s.vel.x *= damp;
        s.vel.y *= damp;
        s.pos.x += s.vel.x * dtAnim;
        s.pos.y += s.vel.y * dtAnim;
        ++i;
    }

    UpdateParticles(dtAnim);

    for (auto& g : ghosts_) g.age += dtAnim;
    ghosts_.erase(std::remove_if(ghosts_.begin(), ghosts_.end(),
                                 [](const Ghost& g) { return g.age >= g.life; }),
                  ghosts_.end());

    const bool rawMoving = rawDist > 30.0f * scale * dtAnim;

    const float echoX = pos_.x + bow_.x;
    const float echoY = pos_.y + bow_.y;

    const float echoDx = echoX - prevEcho_.x;
    const float echoDy = echoY - prevEcho_.y;
    const float echoDist = sqrtf(echoDx * echoDx + echoDy * echoDy);
    const bool echoMoving = echoDist > 30.0f * scale * dtAnim;
    const float echoDirX = echoDist > 0.001f ? echoDx / echoDist : 0.0f;
    const float echoDirY = echoDist > 0.001f ? echoDy / echoDist : 0.0f;

    // With micro-arc on, the selected trail style follows the delayed arc path; otherwise it follows
    // the exact pointer path.
    const bool emitFromArc = in.arc;
    const float emitX = emitFromArc ? echoX : target_.x;
    const float emitY = emitFromArc ? echoY : target_.y;
    const float emitPrevX = emitFromArc ? prevEcho_.x : prevTarget_.x;
    const float emitPrevY = emitFromArc ? prevEcho_.y : prevTarget_.y;
    const float emitDx = emitFromArc ? echoDx : rawDx;
    const float emitDy = emitFromArc ? echoDy : rawDy;
    const float emitDist = emitFromArc ? echoDist : rawDist;
    const bool emitMoving = emitFromArc ? echoMoving : rawMoving;
    const Vec2f emitDir = emitFromArc ? Vec2f{echoDirX, echoDirY} : moveDir;

    const bool dragActive = in.dragInertia && dragging_;
    ghostTimer_ -= dtAnim;
    if (dragActive && in.dragStyle == DragStyle::Ghost && speed_ > 220.0f * scale && ghostTimer_ <= 0.0f) {
        Ghost g;
        g.pos = {echoX, echoY};
        g.press = pressScale_;
        g.rotation = TiltAngle();
        g.age = 0;
        g.life = 0.24f;
        g.alpha = 0.28f;
        g.kind = CursorKind::Arrow;
        g.origin = 0;
        ghosts_.push_back(g);
        if ((int)ghosts_.size() > kMaxGhosts) ghosts_.erase(ghosts_.begin());
        ghostTimer_ = 0.024f;
    }

    for (auto& tp : dragTrail_) tp.age += dtAnim;
    while (!dragTrail_.empty() && dragTrail_.front().age > 0.32f) dragTrail_.erase(dragTrail_.begin());
    if (dragActive && in.dragStyle == DragStyle::Ribbon && echoMoving) {
        const float minStep = 2.0f * scale;
        float backDx = echoX - (dragTrail_.empty() ? echoX : dragTrail_.back().pos.x);
        float backDy = echoY - (dragTrail_.empty() ? echoY : dragTrail_.back().pos.y);
        const bool farEnough = dragTrail_.empty() || (backDx * backDx + backDy * backDy) > minStep * minStep;
        if (farEnough) dragTrail_.push_back({{echoX, echoY}, 0});
        if ((int)dragTrail_.size() > kMaxTrailPoints)
            dragTrail_.erase(dragTrail_.begin(), dragTrail_.begin() + ((int)dragTrail_.size() - kMaxTrailPoints));
    }

    if (dragActive && in.dragStyle != DragStyle::Ghost) {
        float stepDip = 0.0f;
        if (in.dragStyle == DragStyle::Stardust) stepDip = 12.0f;
        else if (in.dragStyle == DragStyle::Spark) stepDip = 6.0f;
        else if (in.dragStyle == DragStyle::Bubble) stepDip = 17.0f;
        if (stepDip > 0.0f && echoDist > 0.5f * scale) {
            const float stepPx = stepDip * scale / intensityDensity;
            dragEmitAcc_ += echoDist / stepPx;
            int emit = (int)dragEmitAcc_;
            if (emit > 6) emit = 6;
            dragEmitAcc_ -= (float)emit;
            if (dragEmitAcc_ > 3.0f) dragEmitAcc_ = 0.0f;
            const float nx = -echoDirY, ny = echoDirX;
            for (int k = 0; k < emit; ++k) {
                const float back = ((float)k + 0.5f) * stepPx;
                const float t = Clampf(1.0f - back / (echoDist + 0.001f), 0.0f, 1.0f);
                const Vec2f pos{prevEcho_.x + echoDx * t, prevEcho_.y + echoDy * t};
                if (in.dragStyle == DragStyle::Stardust) {
                    const float lateral = (Rand01() - 0.5f) * 34.0f * scale;
                    const int shape = Rand01() < 0.35f ? 5 : 4;
                    const float radius = (shape == 5 ? (3.8f + Rand01() * 2.2f) : (3.8f + Rand01() * 2.8f)) * intensitySize;
                    const uint8_t slot = Rand01() < 0.15f ? 2 : (Rand01() < 0.5f ? 1 : 0);
                    SpawnStar(pos, {nx * lateral + echoDirX * 8.0f * scale, ny * lateral + echoDirY * 8.0f * scale}, radius,
                              0.45f + Rand01() * 0.28f, slot, 2, 2.6f, -4.0f * scale,
                              shape == 4 ? (Rand01() - 0.5f) * 2.4f : 0.0f, shape);
                    if (Rand01() < 0.28f) {
                        SpawnParticle(pos, {nx * lateral * 1.2f, ny * lateral * 1.2f}, (0.9f + Rand01() * 0.8f) * intensitySize,
                                      0.28f + Rand01() * 0.20f, FxShape::Dot, 2, 2, 3.0f, 0.0f, 0.02f, 0.0f);
                    }
                } else if (in.dragStyle == DragStyle::Spark) {
                    const float lateral = (Rand01() - 0.5f) * 90.0f * scale;
                    const float backSpeed = -(55.0f + Rand01() * 95.0f) * scale;
                    const uint8_t slot = Rand01() < 0.35f ? 2 : (Rand01() < 0.5f ? 0 : 1);
                    SpawnParticle(pos, {echoDirX * backSpeed + nx * lateral, echoDirY * backSpeed + ny * lateral},
                                  (2.8f + Rand01() * 2.4f) * intensitySize, 0.30f + Rand01() * 0.20f, FxShape::Streak, slot, 2,
                                  2.6f, 25.0f * scale, 0.015f, (Rand01() - 0.5f) * 5.0f);
                    if (Rand01() < 0.34f) {
                        SpawnStar(pos, {echoDirX * backSpeed * 0.55f + nx * lateral * 0.7f,
                                        echoDirY * backSpeed * 0.55f + ny * lateral * 0.7f},
                                  (2.2f + Rand01() * 1.5f) * intensitySize, 0.26f + Rand01() * 0.16f, 2, 2, 2.2f,
                                  30.0f * scale, (Rand01() - 0.5f) * 4.0f, 4);
                    }
                } else if (in.dragStyle == DragStyle::Bubble) {
                    const float lateral = (Rand01() - 0.5f) * 18.0f * scale;
                    const uint8_t slot = Rand01() < 0.5f ? 0 : 1;
                    SpawnParticle(pos, {nx * lateral, ny * lateral - (12.0f + Rand01() * 16.0f) * scale},
                                  (3.4f + Rand01() * 2.7f) * intensitySize, 0.52f + Rand01() * 0.30f, FxShape::Bubble, slot, 2,
                                  1.8f, -28.0f * scale, 0.04f, (Rand01() - 0.5f) * 2.0f);
                }
            }
        }
    } else {
        dragEmitAcc_ = 0.0f;
    }

    // Crisp/silk trail: exact pointer path over a style-specific lifetime (drains naturally when off).
    const float pathLife = in.trailStyle == TrailStyle::Ribbon ? 0.28f : (in.trailStyle == TrailStyle::Arc ? 0.16f : 0.20f);
    for (auto& tp : trail_) tp.age += dtAnim;
    while (!trail_.empty() && trail_.front().age > pathLife) trail_.erase(trail_.begin());
    if (in.trail && (in.trailStyle == TrailStyle::Flow || in.trailStyle == TrailStyle::Ribbon ||
                     in.trailStyle == TrailStyle::Arc)) {
        const float minStep = 1.5f * scale;
        float backDx = emitX - (trail_.empty() ? emitX : trail_.back().pos.x);
        float backDy = emitY - (trail_.empty() ? emitY : trail_.back().pos.y);
        bool farEnough = trail_.empty() || (backDx * backDx + backDy * backDy) > minStep * minStep;
        if (emitMoving && farEnough) trail_.push_back({{emitX, emitY}, 0});
        if ((int)trail_.size() > kMaxTrailPoints) trail_.erase(trail_.begin(), trail_.begin() + ((int)trail_.size() - kMaxTrailPoints));
    }

    // Particle / afterimage trails emit by distance, never per frame, so fast flicks cannot flood the pool.
    if (in.trail && emitMoving && emitDist > 0.5f * scale) {
        float stepDip = 0.0f;
        if (in.trailStyle == TrailStyle::Stardust) stepDip = 9.0f;
        else if (in.trailStyle == TrailStyle::Firework) stepDip = 8.0f;
        else if (in.trailStyle == TrailStyle::Bubble) stepDip = 17.0f;
        else if (in.trailStyle == TrailStyle::Afterimage) stepDip = 16.0f;
        else if (in.trailStyle == TrailStyle::Firefly) stepDip = 17.0f;
        else if (in.trailStyle == TrailStyle::Petal) stepDip = 13.0f;
        else if (in.trailStyle == TrailStyle::Confetti) stepDip = 10.0f;
        else if (in.trailStyle == TrailStyle::Frost) stepDip = 14.0f;

        if (stepDip > 0.0f) {
            const float stepPx = stepDip * scale / intensityDensity;
            trailEmitAcc_ += emitDist / stepPx;
            int emit = (int)trailEmitAcc_;
            if (emit > 8) emit = 8;
            trailEmitAcc_ -= (float)emit;
            if (trailEmitAcc_ > 3.0f) trailEmitAcc_ = 0.0f;
            const float nx = -emitDir.y, ny = emitDir.x;
            for (int k = 0; k < emit; ++k) {
                const float back = ((float)k + 0.5f) * stepPx;
                const float t = Clampf(1.0f - back / (emitDist + 0.001f), 0.0f, 1.0f);
                const Vec2f pos{emitPrevX + emitDx * t, emitPrevY + emitDy * t};
                if (in.trailStyle == TrailStyle::Stardust) {
                    const float lateral = (Rand01() - 0.5f) * 46.0f * scale;
                    const float along = (Rand01() - 0.5f) * 18.0f * scale;
                    const int shape = Rand01() < 0.35f ? 5 : 4;
                    const float radius = (shape == 5 ? (4.2f + Rand01() * 2.6f) : (4.5f + Rand01() * 4.0f)) * intensitySize;
                    const uint8_t slot = Rand01() < 0.15f ? 2 : (Rand01() < 0.45f ? 1 : 0);
                    const float spin = shape == 4 ? (Rand01() - 0.5f) * 2.8f : 0.0f;
                    SpawnStar(pos, {emitDir.x * along + nx * lateral, emitDir.y * along + ny * lateral}, radius,
                              0.45f + Rand01() * 0.35f, slot, 0, 2.6f, -4.0f * scale, spin, shape);
                    if (Rand01() < 0.35f) {
                        SpawnParticle(pos, {nx * lateral * 1.4f + emitDir.x * along, ny * lateral * 1.4f + emitDir.y * along},
                                      (1.0f + Rand01() * 0.9f) * intensitySize, 0.30f + Rand01() * 0.22f, FxShape::Dot, 2, 0,
                                      3.0f, 0.0f, 0.02f, 0.0f);
                    }
                } else if (in.trailStyle == TrailStyle::Firework) {
                    const float lateral = (Rand01() - 0.5f) * 92.0f * scale;
                    const float along = -(32.0f + Rand01() * 72.0f) * scale;
                    const uint8_t slot = (Rand01() < 0.30f) ? 2 : ((Rand01() < 0.5f) ? 0 : 1);
                    const bool crackle = Rand01() < 0.16f;
                    SpawnParticle(pos, {emitDir.x * along + nx * lateral, emitDir.y * along + ny * lateral},
                                  (1.8f + Rand01() * 1.5f) * intensitySize, 0.30f + Rand01() * 0.28f,
                                  crackle ? FxShape::Star8 : FxShape::Streak, slot, 0, 2.6f, 72.0f * scale, 0.02f,
                                  (Rand01() - 0.5f) * 5.0f);
                } else if (in.trailStyle == TrailStyle::Bubble) {
                    const float lateral = (Rand01() - 0.5f) * 20.0f * scale;
                    const float along = (Rand01() - 0.5f) * 12.0f * scale;
                    const uint8_t slot = (Rand01() < 0.5f) ? 0 : 1;
                    SpawnParticle(pos, {emitDir.x * along + nx * lateral, emitDir.y * along + ny * lateral - 16.0f * scale},
                                  (3.8f + Rand01() * 3.0f) * intensitySize, 0.52f + Rand01() * 0.34f, FxShape::Bubble, slot, 0,
                                  1.7f, -20.0f * scale, 0.04f, (Rand01() - 0.5f) * 2.2f);
                } else if (in.trailStyle == TrailStyle::Afterimage) {
                    Ghost g;
                    g.pos = pos;
                    g.press = 1.0f;
                    g.rotation = TiltAngle();
                    g.age = 0;
                    g.life = 0.30f;
                    g.alpha = 0.22f * intensitySize;
                    g.kind = in.kind;
                    g.origin = 1;
                    ghosts_.push_back(g);
                    if ((int)ghosts_.size() > kMaxGhosts) ghosts_.erase(ghosts_.begin());
                } else if (in.trailStyle == TrailStyle::Firefly) {
                    const float lateral = (Rand01() - 0.5f) * 30.0f * scale;
                    const uint8_t slot = Rand01() < 0.20f ? 2 : (Rand01() < 0.5f ? 0 : 1);
                    SpawnParticle(pos, {nx * lateral + emitDir.x * 8.0f * scale, ny * lateral - (6.0f + Rand01() * 14.0f) * scale},
                                  (3.1f + Rand01() * 2.0f) * intensitySize, 0.95f + Rand01() * 0.45f, FxShape::Glow, slot, 0,
                                  1.1f, -10.0f * scale, 0.08f, 0.0f);
                } else if (in.trailStyle == TrailStyle::Petal) {
                    const float lateral = (Rand01() - 0.5f) * 42.0f * scale;
                    const uint8_t slot = Rand01() < 0.15f ? 2 : (Rand01() < 0.5f ? 0 : 1);
                    SpawnParticle(pos, {nx * lateral + emitDir.x * 14.0f * scale, ny * lateral - 6.0f * scale},
                                  (3.2f + Rand01() * 2.4f) * intensitySize, 0.70f + Rand01() * 0.40f, FxShape::Petal, slot, 0,
                                  1.8f, 35.0f * scale, 0.04f, (Rand01() - 0.5f) * 4.8f);
                } else if (in.trailStyle == TrailStyle::Confetti) {
                    const float lateral = (Rand01() - 0.5f) * 46.0f * scale;
                    const uint8_t slot = (uint8_t)(k % 3);
                    SpawnParticle(pos, {nx * lateral + emitDir.x * 12.0f * scale, ny * lateral - 12.0f * scale},
                                  (2.0f + Rand01() * 1.6f) * intensitySize, 0.55f + Rand01() * 0.40f, FxShape::Confetti, slot,
                                  0, 1.6f, 105.0f * scale, 0.025f, (Rand01() - 0.5f) * 16.0f);
                } else if (in.trailStyle == TrailStyle::Frost) {
                    const float lateral = (Rand01() - 0.5f) * 32.0f * scale;
                    const uint8_t slot = Rand01() < 0.18f ? 2 : (Rand01() < 0.5f ? 0 : 1);
                    SpawnParticle(pos, {nx * lateral + emitDir.x * 8.0f * scale, ny * lateral - 4.0f * scale},
                                  (3.4f + Rand01() * 2.4f) * intensitySize, 0.72f + Rand01() * 0.38f, FxShape::Snowflake, slot,
                                  0, 1.8f, 10.0f * scale, 0.04f, (Rand01() - 0.5f) * 3.6f);
                    if (Rand01() < 0.22f) {
                        SpawnParticle(pos, {nx * lateral * 0.6f, ny * lateral * 0.6f - 6.0f * scale},
                                      (1.0f + Rand01() * 0.9f) * intensitySize, 0.34f + Rand01() * 0.24f, FxShape::Dot, 2, 0,
                                      2.8f, 0.0f, 0.02f, 0.0f);
                    }
                }
            }
        }
    } else if (!in.trail) {
        trailEmitAcc_ = 0.0f;
    }

    // Elastic arc trail: path of the delayed follower (standalone comet when the trail switch is off).
    for (auto& tp : arcTrail_) tp.age += dtAnim;
    while (!arcTrail_.empty() && arcTrail_.front().age > 0.30f) arcTrail_.erase(arcTrail_.begin());
    if (in.arc) {
        const float minStep = 1.2f * scale;
        float backDx = echoX - (arcTrail_.empty() ? echoX : arcTrail_.back().pos.x);
        float backDy = echoY - (arcTrail_.empty() ? echoY : arcTrail_.back().pos.y);
        bool farEnough = arcTrail_.empty() || (backDx * backDx + backDy * backDy) > minStep * minStep;
        if (echoMoving && farEnough) arcTrail_.push_back({{echoX, echoY}, 0});
        if ((int)arcTrail_.size() > kMaxTrailPoints) arcTrail_.erase(arcTrail_.begin(), arcTrail_.begin() + ((int)arcTrail_.size() - kMaxTrailPoints));
    }

    // ---------- Focus: screen-relative shake tracker ----------
    if (focusCooldown_ > 0.0f) focusCooldown_ = fmaxf(0.0f, focusCooldown_ - dtAnim);
    if (!in.focus) {
        if (focusOn_) focusOn_ = false;
        ResetShake();
    } else if (!focusOn_ && !down && inputQuietAge_ > 0.25f && focusCooldown_ <= 0.0f) {
        float pathMul = 1.25f, strokeMul = 1.15f, turnMul = 1.15f;
        int requiredRevs = 4;
        if (in.focusSensitivity == FocusSensitivity::Normal) {
            pathMul = 1.0f;
            strokeMul = 1.0f;
            turnMul = 1.0f;
            requiredRevs = 3;
        } else if (in.focusSensitivity == FocusSensitivity::High) {
            pathMul = 0.75f;
            strokeMul = 0.80f;
            turnMul = 0.80f;
            requiredRevs = 3;
        }
        const float monW = sc.monR - sc.monL;
        const float monH = sc.monB - sc.monT;
        const float diagDip = (monW > 10.0f && monH > 10.0f) ? sqrtf(monW * monW + monH * monH) / scale : 2203.0f;
        const float minPathPx = fmaxf(480.0f, 0.24f * diagDip) * scale * pathMul;
        const float minStrokePx = fmaxf(56.0f, 0.03f * diagDip) * scale * strokeMul;
        const float maxRadiusPx = 0.22f * diagDip * scale;
        const float turnTarget = 6.2831853f * turnMul;
        const float mdist = rawDist;

        shakeIdleAge_ += dtAnim;
        if (mdist > 0.8f * scale) {
            if (shakeWindowAge_ <= 0.0f) {
                shakeWindowAge_ = 0.0f;
                shakePath_ = 0.0f;
                shakeStroke_ = 0.0f;
                shakeMaxRadius_ = 0.0f;
                shakeTurnSigned_ = 0.0f;
                shakeTurnAbs_ = 0.0f;
                shakeReversals_ = 0;
                shakeHasDir_ = false;
                shakeLastDir_ = {0, 0};
                shakeAnchor_ = prevTarget_;
            }
            shakeIdleAge_ = 0.0f;
            shakeWindowAge_ += dtAnim;
            shakePath_ += mdist;
            shakeStroke_ += mdist;
            const float rdx = target_.x - shakeAnchor_.x;
            const float rdy = target_.y - shakeAnchor_.y;
            const float rad = sqrtf(rdx * rdx + rdy * rdy);
            if (rad > shakeMaxRadius_) shakeMaxRadius_ = rad;
            const Vec2f dir{rawDx / mdist, rawDy / mdist};
            const float heading = atan2f(dir.y, dir.x);
            bool reversed = false;
            if (!shakeHasDir_) {
                shakeHasDir_ = true;
                shakeLastDir_ = dir;
                shakeLastHeading_ = heading;
            } else {
                const float dot = dir.x * shakeLastDir_.x + dir.y * shakeLastDir_.y;
                if (dot < -0.5f) {
                    if (shakeStroke_ >= minStrokePx) {
                        ++shakeReversals_;
                        shakeStroke_ = 0.0f;
                        reversed = true;
                    }
                }
                float dh = heading - shakeLastHeading_;
                while (dh > 3.14159265f) dh -= 6.2831853f;
                while (dh < -3.14159265f) dh += 6.2831853f;
                if (fabsf(dh) < 1.5f) {
                    shakeTurnSigned_ += dh;
                    shakeTurnAbs_ += fabsf(dh);
                }
                shakeLastDir_ = dir;
                shakeLastHeading_ = heading;
            }

            auto tryTrigger = [&]() -> bool {
                if (shakePath_ < minPathPx) return false;
                const float ndx = target_.x - shakeAnchor_.x;
                const float ndy = target_.y - shakeAnchor_.y;
                const float net = sqrtf(ndx * ndx + ndy * ndy);
                if (net > shakePath_ * 0.35f) return false;
                if (shakeMaxRadius_ > maxRadiusPx) return false;
                const bool revOk = shakeReversals_ >= requiredRevs;
                const bool circleOk = fabsf(shakeTurnSigned_) >= turnTarget && shakeTurnAbs_ > 0.0001f &&
                                      fabsf(shakeTurnSigned_) / shakeTurnAbs_ >= 0.85f;
                return revOk || circleOk;
            };

            if ((reversed || shakeReversals_ >= requiredRevs || fabsf(shakeTurnSigned_) >= turnTarget) && tryTrigger()) {
                focusOn_ = true;
                focusOpen_ = 0.0f;
                focusOpacity_ = 0.0f;
                focusCooldown_ = 0.0f;
                ResetShake();
            } else if (shakeWindowAge_ > 0.9f) {
                ResetShake();
            }
        } else if (shakeIdleAge_ > 0.25f && shakeWindowAge_ > 0.0f) {
            ResetShake();
        }
    } else if (focusOn_ || down || inputQuietAge_ <= 0.25f) {
        ResetShake();
    }

    // ---------- Focus timeline: linear open, linear fade without radius reset ----------
    if (!in.focus && focusOn_) focusOn_ = false;
    if (focusOn_) {
        focusOpen_ = fminf(1.0f, focusOpen_ + dtAnim / 0.24f);
        focusOpacity_ = fminf(1.0f, focusOpacity_ + dtAnim / 0.10f);
    } else if (focusOpacity_ > 0.0f || focusOpen_ > 0.0f) {
        focusOpacity_ = fmaxf(0.0f, focusOpacity_ - dtAnim / 0.16f);
        if (focusOpacity_ <= 0.0f) {
            focusOpacity_ = 0.0f;
            focusOpen_ = 0.0f;
        }
    }

    prevTarget_ = target_;
    prevEcho_ = {echoX, echoY};

    if (scrollActive_) {
        scrollAge_ += dtAnim;
        scrollShownAge_ += dtAnim;
        if (scrollAge_ >= scrollLife_) scrollActive_ = false;
    }

    const bool moving = rawDist > 0.25f * scale || anyEvent || fabsf(vel_.x) + fabsf(vel_.y) > 8.0f ||
                        !ripples_.empty() || !sparks_.empty() || !particles_.empty() || !ghosts_.empty() ||
                        !trail_.empty() || !arcTrail_.empty() || !dragTrail_.empty();
    if (moving)
        idleTime_ = 0.0f;
    else
        idleTime_ += dtAnim;
    float breath = 0.0f;
    if (idleTime_ > 1.2f) {
        breath = 0.5f - 0.5f * cosf((idleTime_ - 1.2f) * 6.2831853f / 2.4f);
    }
    const float pulseTarget = 0.72f + 0.28f * breath;
    glowPulse_ += (pulseTarget - glowPulse_) * (1.0f - expf(-dtAnim / 0.20f));
}

bool CursorEngine::Busy() const {
    if (fabsf(effectDim_ - (effectDimTarget_ ? 1.0f : 0.0f)) > 0.002f) return true;
    if (fabsf(vel_.x) > 2.0f || fabsf(vel_.y) > 2.0f) return true;
    if (fabsf(target_.x - pos_.x) > 0.5f || fabsf(target_.y - pos_.y) > 0.5f) return true;
    if (fabsf(pressScale_ - 1.0f) > 0.004f || fabsf(pressVel_) > 0.02f) return true;
    if (dragStretch_ > 0.01f || fabsf(dragStretchVel_) > 0.01f) return true;
    if (fabsf(tiltRaw_) > 0.00001f || fabsf(tiltVel_) > 0.00001f) return true;
    if (!ripples_.empty() || !sparks_.empty() || !particles_.empty() || !ghosts_.empty() || !trail_.empty() ||
        !arcTrail_.empty() || !dragTrail_.empty())
        return true;
    if (fabsf(bow_.x) + fabsf(bow_.y) > 0.15f) return true;
    if (scrollActive_) return true;
    if (focusOn_) return focusOpen_ < 0.999f || focusOpacity_ < 0.999f;
    if (focusOpacity_ > 0.001f || focusOpen_ > 0.001f) return true;
    return false;
}
