#pragma once
#include "common.h"
#include "effects.h"
#include <vector>

struct Vec2f {
    float x = 0;
    float y = 0;
};

struct ScreenCtx {
    float monL = 0, monT = 0, monR = 1920, monB = 1080;
    float workL = 0, workT = 0, workR = 1920, workB = 1080;
    float scale = 1.0f;
};

struct EngineInput {
    bool arc = true;
    bool pointerTilt = true;
    bool clickBounce = true;
    bool dragInertia = true;
    bool trail = true;
    bool glow = true;
    bool scroll = true;
    bool focus = true;
    bool dimOnText = false;
    bool dimOnHand = false;
    int theme = 0;
    TrailStyle trailStyle = TrailStyle::Flow;
    GlowStyle glowStyle = GlowStyle::Soft;
    ClickStyle clickStyle = ClickStyle::Classic;
    FocusStyle focusStyle = FocusStyle::DoubleRing;
    DragStyle dragStyle = DragStyle::Ghost;
    ScrollStyle scrollStyle = ScrollStyle::Capsule;
    FocusSensitivity focusSensitivity = FocusSensitivity::Low;
    EffectIntensity intensity = EffectIntensity::Standard;
    CursorKind kind = CursorKind::Arrow;
    bool customPalette = false;
    uint32_t effectPrimary = 0x4FC3F7;
    uint32_t effectSecondary = 0xFF7AB6;
};

struct Ripple {
    Vec2f pos;
    float age = 0;
    float life = 0.45f;
    float delay = 0.0f;
    float scale = 1.0f;
    int kind = 0;  // 0 left, 1 right, 2 middle, 3 X1, 4 X2
};

struct Spark {
    Vec2f pos;
    Vec2f vel;
    float age = 0;
    float life = 0.35f;
    float size = 2.0f;  // DIP
    int kind = 0;
};

enum class FxShape : uint8_t {
    Dot = 0,
    Star4,
    Star5,
    Star8,
    Streak,
    Bubble,
    Petal,
    Confetti,
    Snowflake,
    Glow,
    Heart,
};

struct FxParticle {
    Vec2f pos;
    Vec2f vel;
    float age = 0;
    float life = 0.4f;
    float size = 2.0f;       // DIP (radius / half-length)
    float rotation = 0;
    float spin = 0;
    float drag = 2.4f;       // 1/s
    float gravity = 0;       // DIP/s^2, positive = down
    float fadeIn = 0.035f;   // s
    float phase = 0;         // twinkle phase for stars / glow
    FxShape shape = FxShape::Dot;
    uint8_t colorSlot = 0;   // 0 primary, 1 secondary, 2 white
    uint8_t origin = 0;      // 0 trail, 1 click, 2 drag
};

struct Ghost {
    Vec2f pos;
    float press = 1;
    float rotation = 0;
    float age = 0;
    float life = 0.24f;
    float alpha = 0.28f;
    CursorKind kind = CursorKind::Arrow;
    uint8_t origin = 0;  // 0 drag, 1 trail afterimage
};

struct TrailPoint {
    Vec2f pos;
    float age = 0;
};

class CursorEngine {
public:
    static constexpr int kMaxParticles = 256;
    static constexpr int kMaxTrailPoints = 48;
    static constexpr int kMaxGhosts = 32;

    void Reset(float x, float y);
    void PushEvent(const MouseEvent& ev);
    void SetTarget(float x, float y);
    void Update(float dt, const ScreenCtx& sc, const EngineInput& in);

    bool Busy() const;
    bool ContinuousAnimation() const { return continuous_; }
    void ClearTrailFx();
    void ClearClickFx();
    void ClearDragFx();
    void ClearTransient(bool keepFocus);

    int ActiveRipples() const { return (int)ripples_.size(); }
    int ActiveSparks() const { return (int)sparks_.size(); }
    int ActiveGhosts() const { return (int)ghosts_.size(); }
    int TrailCount() const { return (int)trail_.size(); }
    int ArcTrailCount() const { return (int)arcTrail_.size(); }
    int ActiveParticles() const { return (int)particles_.size(); }
    int ActiveTrailParticles() const;
    int ActiveTrailGhosts() const;
    int ActiveDragParticles() const;
    int ActiveDragGhosts() const;

    Vec2f TargetPos() const { return target_; }   // real pointer position (hotspot)
    Vec2f RenderPos() const { return target_; }   // pointer is drawn 1:1 on the real cursor
    Vec2f VisualPos() const { return pos_; }      // delayed follower position
    Vec2f LagPos() const { return {pos_.x + bow_.x, pos_.y + bow_.y}; }
    Vec2f BowOffset() const { return bow_; }
    float PressScale() const { return pressScale_; }
    float DragStretch() const { return dragStretch_; }
    float StretchAngle() const { return stretchAngle_; }
    float TiltAngle() const;
    float Speed() const { return speed_; }
    float GlowPulse() const { return glowPulse_; }
    float GlowLevel() const { return glowLevel_; }
    float EffectDim() const { return effectDim_; }
    float AnimTime() const { return animTime_; }
    bool LeftDown() const { return leftDown_; }
    bool Dragging() const { return dragging_; }

    const std::vector<Ripple>& Ripples() const { return ripples_; }
    const std::vector<Spark>& Sparks() const { return sparks_; }
    const std::vector<FxParticle>& Particles() const { return particles_; }
    const std::vector<Ghost>& Ghosts() const { return ghosts_; }
    const std::vector<TrailPoint>& Trail() const { return trail_; }
    const std::vector<TrailPoint>& ArcTrail() const { return arcTrail_; }
    const std::vector<TrailPoint>& DragTrail() const { return dragTrail_; }

    bool AnyButtonDown() const { return leftDown_ || rightDown_ || middleDown_ || x1Down_ || x2Down_; }

    int ScrollAxis() const { return scrollAxis_; }  // 0 vertical, 1 horizontal
    int ScrollDir() const { return scrollDir_; }    // vertical +1 up/-1 down; horizontal +1 right/-1 left
    float ScrollAcc() const { return scrollAcc_; }
    int ScrollCount() const;
    float ScrollAge() const { return scrollAge_; }
    float ScrollShownAge() const { return scrollShownAge_; }
    float ScrollLife() const { return scrollLife_; }
    bool ScrollActive() const { return scrollActive_; }

    bool FocusOn() const { return focusOn_; }
    bool FocusActive() const { return focusOn_ || focusOpacity_ > 0.001f || focusOpen_ > 0.001f; }
    float FocusOpen() const { return focusOpen_; }
    float FocusOpacity() const { return focusOpacity_; }
    float FocusEnv() const { return focusOpacity_; }
    float FocusAge() const { return focusOpen_ * 0.24f; }

private:
    void SpawnRipple(Vec2f p, int kind, float delay = 0.0f, float scale = 1.0f);
    void SpawnSparks(Vec2f p, int kind, float scale);
    void SpawnClickFx(Vec2f p, int kind, float scale, bool dbl, const EngineInput& in);
    void SpawnParticle(Vec2f p, Vec2f vel, float size, float life, FxShape shape, uint8_t colorSlot, uint8_t origin,
                       float drag, float gravity, float fadeIn = 0.035f, float spin = 0.0f);
    void SpawnStar(Vec2f p, Vec2f vel, float radius, float life, uint8_t colorSlot, uint8_t origin, float drag,
                   float gravity, float spin = 0.0f, int forceShape = 0);
    void UpdateParticles(float dt);
    void EraseParticles(uint8_t origin);
    void EraseGhosts(uint8_t origin);
    void ResetShake();
    float Rand01();

    Vec2f target_{}, pos_{}, vel_{}, bow_{};
    Vec2f prevTarget_{}, prevEcho_{};
    float pressScale_ = 1, pressVel_ = 0;
    float dragStretch_ = 0, dragStretchVel_ = 0;
    float stretchAngle_ = 0;
    float tiltRaw_ = 0, tiltVel_ = 0;
    float speed_ = 0;
    float snapBoost_ = 0;
    float animTime_ = 0;
    bool leftDown_ = false, rightDown_ = false, middleDown_ = false;
    bool x1Down_ = false, x2Down_ = false;
    bool dragging_ = false, dragArmed_ = false;
    Vec2f downPos_{};
    float ghostTimer_ = 0;
    float trailEmitAcc_ = 0;
    float dragEmitAcc_ = 0;
    float idleTime_ = 0;
    float glowPulse_ = 0.72f;
    float glowLevel_ = 1.0f;
    int scrollDir_ = 0;
    int scrollAxis_ = 0;
    float scrollAcc_ = 0, scrollAge_ = 0, scrollShownAge_ = 0, scrollLife_ = 0.75f;
    bool scrollActive_ = false;
    float lastClickAge_ = 10.0f;
    bool continuous_ = false;
    bool styleSeen_ = false;
    TrailStyle lastTrailStyle_ = TrailStyle::Flow;
    ClickStyle lastClickStyle_ = ClickStyle::Classic;
    DragStyle lastDragStyle_ = DragStyle::Ghost;
    ScrollStyle lastScrollStyle_ = ScrollStyle::Capsule;

    // Bounded shake tracker: screen-relative path, valid reversals, boundedness, input-quiet gate.
    Vec2f shakeLastDir_{}, shakeAnchor_{};
    float shakeIdleAge_ = 10.0f;
    float shakeWindowAge_ = 0.0f;
    float shakePath_ = 0.0f;
    float shakeStroke_ = 0.0f;
    float shakeMaxRadius_ = 0.0f;
    float shakeTurnSigned_ = 0.0f;
    float shakeTurnAbs_ = 0.0f;
    float shakeLastHeading_ = 0.0f;
    int shakeReversals_ = 0;
    bool shakeHasDir_ = false;
    float inputQuietAge_ = 10.0f;
    float focusCooldown_ = 0.0f;

    // Focus timeline: linear progress and independent linear fade. Open progress is frozen on exit.
    bool focusOn_ = false;
    float focusOpen_ = 0.0f;
    float focusOpacity_ = 0.0f;

    float effectDim_ = 0.0f;
    bool effectDimTarget_ = false;

    uint32_t rng_ = 0x12345678u;
    std::vector<MouseEvent> pending_;
    std::vector<Ripple> ripples_;
    std::vector<Spark> sparks_;
    std::vector<FxParticle> particles_;
    std::vector<Ghost> ghosts_;
    std::vector<TrailPoint> trail_;
    std::vector<TrailPoint> arcTrail_;
    std::vector<TrailPoint> dragTrail_;
};
