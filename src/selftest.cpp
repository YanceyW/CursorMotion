#include "selftest.h"
#include "config.h"
#include "engine.h"
#include "settings_preview.h"
#include "settings_ui.h"
#include "update.h"
#include "overlay.h"
#include "util.h"
#include <cmath>
#include <cstdio>
#include <string>

namespace {

struct Sw {
    int fails = 0;
    std::string text;
    void Check(bool cond, const char* name) {
        text += cond ? "PASS " : "FAIL ";
        text += name;
        text += "\r\n";
        if (!cond) ++fails;
    }
};

ScreenCtx MakeScreen(float scale = 1.0f) {
    ScreenCtx sc;
    sc.monL = 0;
    sc.monT = 0;
    sc.monR = 1000.0f * scale;
    sc.monB = 800.0f * scale;
    sc.workL = 0;
    sc.workT = 0;
    sc.workR = 1000.0f * scale;
    sc.workB = 800.0f * scale;
    sc.scale = scale;
    return sc;
}

void Step(CursorEngine& e, int frames, float dt, const ScreenCtx& sc, const EngineInput& in) {
    for (int i = 0; i < frames; ++i) e.Update(dt, sc, in);
}

MouseEvent Ev(MouseEventType t, float x, float y, int data = 0) {
    MouseEvent e;
    e.type = t;
    e.x = x;
    e.y = y;
    e.data = data;
    return e;
}

}  // namespace

int RunSelfTest(const std::wstring& outPath) {
    Sw sw;
    EngineInput in;
    ScreenCtx sc = MakeScreen(1.0f);
    const float dt60 = 1.0f / 60.0f;

    {
        CursorEngine e;
        e.Reset(100, 100);
        e.SetTarget(600, 140);
        e.Update(dt60, sc, in);
        bool ok = fabsf(e.RenderPos().x - 600.0f) < 0.01f && fabsf(e.RenderPos().y - 140.0f) < 0.01f;
        sw.Check(ok, "pointer is exact target on first frame (zero lag)");
    }
    {
        CursorEngine e;
        e.Reset(100, 100);
        e.SetTarget(600, 100);
        Step(e, 90, dt60, sc, in);
        bool ok = fabsf(e.VisualPos().x - 600.0f) < 1.0f && fabsf(e.VisualPos().y - 100.0f) < 0.5f;
        sw.Check(ok, "arc follower converges to target (<1px after 1.5s)");
    }
    {
        CursorEngine e;
        e.Reset(100, 100);
        e.SetTarget(500, 100);
        e.Update(dt60, sc, in);
        float bowLen = sqrtf(e.BowOffset().x * e.BowOffset().x + e.BowOffset().y * e.BowOffset().y);
        sw.Check(bowLen > 0.1f && bowLen <= 6.01f, "arc bow within (0, 6] DIP");
        sw.Check(e.VisualPos().x < 495.0f && fabsf(e.RenderPos().x - 500.0f) < 0.01f,
                 "follower lags behind while pointer stays exact");
        Step(e, 90, dt60, sc, in);
        float settleBow = fabsf(e.BowOffset().x) + fabsf(e.BowOffset().y);
        sw.Check(fabsf(e.VisualPos().x - 500.0f) < 1.0f && settleBow < 0.2f, "arc settles after motion stops");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        e.PushEvent(Ev(MouseEventType::LDown, 300, 300));
        Step(e, 5, dt60, sc, in);
        float pressed = e.PressScale();
        sw.Check(pressed < 0.92f, "press squash under 0.92");
        e.PushEvent(Ev(MouseEventType::LUp, 300, 300));
        float peak = 0.0f;
        for (int i = 0; i < 40; ++i) {
            e.Update(dt60, sc, in);
            peak = fmaxf(peak, e.PressScale());
        }
        sw.Check(peak > 1.02f, "release bounce overshoots > 1.02");
        Step(e, 60, dt60, sc, in);
        sw.Check(fabsf(e.PressScale() - 1.0f) < 0.02f, "press scale returns to ~1");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        e.PushEvent(Ev(MouseEventType::LDown, 300, 300));
        e.Update(dt60, sc, in);
        e.PushEvent(Ev(MouseEventType::LUp, 300, 300));
        e.Update(dt60, sc, in);
        sw.Check(e.ActiveRipples() == 1 && e.ActiveSparks() > 0, "click-release spawns ripple + sparks");
        Step(e, 45, dt60, sc, in);
        sw.Check(e.ActiveRipples() == 0 && e.ActiveSparks() == 0, "ripple/sparks expire within 0.8s");
    }
    {
        CursorEngine e;
        e.Reset(200, 200);
        e.PushEvent(Ev(MouseEventType::LDown, 200, 200));
        e.Update(dt60, sc, in);
        float x = 200;
        for (int i = 0; i < 20; ++i) {
            x += 28.0f;
            e.PushEvent(Ev(MouseEventType::Move, x, 200));
            e.Update(dt60, sc, in);
        }
        bool dragging = e.Dragging();
        float lag = x - e.VisualPos().x;
        sw.Check(dragging && lag > 15.0f, "drag follower lags behind pointer");
        sw.Check(fabsf(e.RenderPos().x - x) < 0.01f, "pointer stays exact while dragging");
        sw.Check(e.DragStretch() > 0.15f, "drag stretch active");
        sw.Check(e.ActiveGhosts() > 0, "drag ghosts spawned");
        e.PushEvent(Ev(MouseEventType::LUp, x, 200));
        Step(e, 60, dt60, sc, in);
        sw.Check(fabsf(e.VisualPos().x - x) < 2.0f && e.DragStretch() < 0.05f, "drag recovers after release");
    }
    {
        CursorEngine e;
        e.Reset(100, 200);
        float x = 100;
        for (int i = 0; i < 12; ++i) {
            x += 30.0f;
            e.PushEvent(Ev(MouseEventType::Move, x, 200));
            e.Update(dt60, sc, in);
        }
        sw.Check(e.TrailCount() > 3, "trail accumulates while moving");
        sw.Check(e.ArcTrailCount() > 3, "arc trail accumulates while moving");
        Step(e, 40, dt60, sc, in);
        sw.Check(e.TrailCount() == 0 && e.ArcTrailCount() == 0, "trail and arc trail fade after stopping");
    }
    {
        CursorEngine a, b;
        a.Reset(100, 100);
        b.Reset(100, 100);
        a.SetTarget(500, 300);
        b.SetTarget(500, 300);
        Step(a, 30, 1.0f / 60.0f, sc, in);
        Step(b, 60, 1.0f / 120.0f, sc, in);
        float d = fabsf(a.VisualPos().x - b.VisualPos().x) + fabsf(a.VisualPos().y - b.VisualPos().y);
        sw.Check(d < 2.0f, "60Hz vs 120Hz integration equivalent");
    }
    {
        EngineInput off = in;
        off.arc = false;
        off.clickBounce = false;
        off.trail = false;
        off.dragInertia = false;
        CursorEngine e;
        e.Reset(100, 100);
        e.SetTarget(400, 250);
        e.PushEvent(Ev(MouseEventType::LDown, 400, 250));
        e.Update(dt60, sc, off);
        sw.Check(fabsf(e.RenderPos().x - 400.0f) < 0.01f && e.PressScale() == 1.0f && e.ActiveRipples() == 0,
                 "toggles disable arc/bounce");
        for (int i = 0; i < 10; ++i) {
            e.SetTarget(400 + i * 20.0f, 250);
            e.Update(dt60, sc, off);
        }
        sw.Check(e.TrailCount() == 0 && e.ArcTrailCount() == 0, "trail toggle off yields no trail");
    }
    {
        ScreenCtx sc15 = MakeScreen(1.5f);
        CursorEngine e;
        e.Reset(100, 100);
        e.SetTarget(700, 100);
        Step(e, 4, dt60, sc15, in);
        float bowLen = sqrtf(e.BowOffset().x * e.BowOffset().x + e.BowOffset().y * e.BowOffset().y);
        sw.Check(bowLen > 6.3f && bowLen <= 9.02f, "bow cap scales with DPI (>6.3, <=9 at 150%)");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        for (int i = 0; i < 3; ++i) e.PushEvent(Ev(MouseEventType::Wheel, 300, 300, -120));
        e.Update(dt60, sc, in);
        sw.Check(e.ScrollAxis() == 0 && e.ScrollDir() == -1 && e.ScrollCount() == 3,
                 "scroll down x3 -> 3 down chevrons");
        e.PushEvent(Ev(MouseEventType::Wheel, 300, 300, 120));
        e.Update(dt60, sc, in);
        sw.Check(e.ScrollDir() == 1 && e.ScrollCount() == 1, "scroll down x3 then up x1 -> one up chevron");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        for (int i = 0; i < 3; ++i) e.PushEvent(Ev(MouseEventType::Wheel, 300, 300, -120));
        e.Update(dt60, sc, in);
        Step(e, 36, dt60, sc, in);  // 0.6s: still active (<0.75s) but beyond the 0.55s combo gap
        e.PushEvent(Ev(MouseEventType::Wheel, 300, 300, -120));
        e.Update(dt60, sc, in);
        sw.Check(e.ScrollDir() == -1 && e.ScrollCount() == 1, "scroll after >0.55s gap restarts count");
        Step(e, 50, dt60, sc, in);
        sw.Check(!e.ScrollActive(), "scroll indicator expires after 0.75s");
        e.PushEvent(Ev(MouseEventType::Wheel, 300, 300, -120));
        e.Update(dt60, sc, in);
        sw.Check(e.ScrollCount() == 1, "scroll after expiry starts at 1");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        for (int i = 0; i < 3; ++i) e.PushEvent(Ev(MouseEventType::WheelH, 300, 300, 120));
        e.Update(dt60, sc, in);
        sw.Check(e.ScrollAxis() == 1 && e.ScrollDir() == 1 && e.ScrollCount() == 3,
                 "horizontal wheel right x3 -> 3 right chevrons");
        for (int i = 0; i < 2; ++i) e.PushEvent(Ev(MouseEventType::WheelH, 300, 300, -120));
        e.Update(dt60, sc, in);
        sw.Check(e.ScrollAxis() == 1 && e.ScrollDir() == -1 && e.ScrollCount() == 2,
                 "horizontal wheel left x2 -> 2 left chevrons");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        e.PushEvent(Ev(MouseEventType::Wheel, 300, 300, 120));
        Step(e, 12, dt60, sc, in);
        const float shownBefore = e.ScrollShownAge();
        e.PushEvent(Ev(MouseEventType::Wheel, 300, 300, 120));
        e.Update(dt60, sc, in);
        sw.Check(shownBefore > 0.15f && e.ScrollShownAge() > 0.15f, "fade-in age survives repeated wheel events");
        e.PushEvent(Ev(MouseEventType::Wheel, 300, 300, -120));
        e.Update(dt60, sc, in);
        sw.Check(e.ScrollShownAge() < 0.05f, "direction flip restarts the pop-in animation");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        e.PushEvent(Ev(MouseEventType::LDown, 300, 300));
        e.Update(dt60, sc, in);
        e.PushEvent(Ev(MouseEventType::LUp, 300, 300));
        Step(e, 5, dt60, sc, in);
        sw.Check(e.ActiveRipples() == 1, "single click spawns one ripple");
        e.PushEvent(Ev(MouseEventType::LDown, 300, 300));
        e.Update(dt60, sc, in);
        e.PushEvent(Ev(MouseEventType::LUp, 300, 300));
        e.Update(dt60, sc, in);
        sw.Check(e.ActiveRipples() >= 2, "double click adds an echo ripple");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        e.PushEvent(Ev(MouseEventType::XDown, 300, 300, 1));
        e.Update(dt60, sc, in);
        sw.Check(e.AnyButtonDown() && e.ActiveRipples() == 1 && e.ActiveSparks() > 0,
                 "X1 button spawns ripple + sparks");
        e.PushEvent(Ev(MouseEventType::XDown, 300, 300, 2));
        e.Update(dt60, sc, in);
        sw.Check(e.ActiveRipples() == 2, "X2 button spawns its own ripple");
        e.PushEvent(Ev(MouseEventType::XUp, 300, 300, 1));
        e.PushEvent(Ev(MouseEventType::XUp, 300, 300, 2));
        e.Update(dt60, sc, in);
        sw.Check(!e.AnyButtonDown(), "X buttons release clears held state");
    }
    {
        CursorEngine e;
        e.Reset(300, 300);
        for (int i = 0; i < 60; ++i) {
            e.SetTarget(300.0f + (float)i * 6.0f, 300);
            e.Update(dt60, sc, in);
        }
        sw.Check(!e.FocusActive(), "straight slow movement does not trigger focus");

        e.Reset(300, 300);
        e.SetTarget(700, 300);  // one fast straight jump: net == path, not a shake
        e.Update(dt60, sc, in);
        sw.Check(!e.FocusActive(), "single fast straight move does not trigger focus");

        e.Reset(300, 300);
        for (int i = 0; i < 10; ++i) {
            e.SetTarget(300.0f + ((i % 2) ? -20.0f : 20.0f), 300);
            e.Update(dt60, sc, in);
        }
        sw.Check(!e.FocusActive(), "small back-and-forth jitter does not trigger focus");

        e.Reset(300, 300);
        for (int i = 0; i < 10; ++i) {
            e.SetTarget(300.0f, 300.0f + ((i % 2) ? -55.0f : 55.0f));
            e.Update(dt60, sc, in);
        }
        sw.Check(e.FocusActive(), "deliberate vertical shake triggers focus (any direction)");

        e.Reset(300, 300);
        for (int i = 0; i <= 48; ++i) {
            const float a = (float)i * 0.30f;
            e.SetTarget(300.0f + 80.0f * cosf(a), 300.0f + 80.0f * sinf(a));
            e.Update(dt60, sc, in);
        }
        sw.Check(e.FocusActive(), "deliberate circular shake triggers focus");

        // Drag/button-held motion must never trigger the focus tracker.
        e.Reset(300, 300);
        e.PushEvent(Ev(MouseEventType::LDown, 300, 300));
        e.Update(dt60, sc, in);
        bool dragTriggered = false;
        for (int i = 0; i < 12; ++i) {
            e.SetTarget(300.0f + ((i % 2) ? -70.0f : 70.0f), 300);
            e.Update(dt60, sc, in);
            dragTriggered = dragTriggered || e.FocusActive();
        }
        e.PushEvent(Ev(MouseEventType::LUp, 360, 300));
        for (int i = 0; i < 8; ++i) {
            e.SetTarget(300.0f + ((i % 2) ? -55.0f : 55.0f), 300);
            e.Update(dt60, sc, in);
            dragTriggered = dragTriggered || e.FocusActive();
        }
        sw.Check(!dragTriggered, "drag and immediate post-release movement do not trigger focus");

        // Screen-relative scaling: the same gesture family works at 4K and 150%.
        ScreenCtx sc4k = MakeScreen(1.0f);
        sc4k.monR = 3840.0f;
        sc4k.monB = 2160.0f;
        CursorEngine e4k;
        e4k.Reset(1200, 1000);
        for (int i = 0; i < 12; ++i) {
            e4k.SetTarget(1200.0f + ((i % 2) ? -110.0f : 110.0f), 1000);
            e4k.Update(dt60, sc4k, in);
        }
        sw.Check(e4k.FocusActive(), "4K screen: deliberate shake triggers focus");

        ScreenCtx sc15 = MakeScreen(1.5f);
        CursorEngine e15;
        e15.Reset(400, 400);
        for (int i = 0; i < 12; ++i) {
            e15.SetTarget(400.0f + ((i % 2) ? -150.0f : 150.0f), 400);
            e15.Update(dt60, sc15, in);
        }
        sw.Check(e15.FocusActive(), "150% DPI: deliberate shake triggers focus");

        // Sensitivity ordering: this moderate gesture triggers High but not Low.
        ScreenCtx sm = MakeScreen(1.0f);
        sm.monR = 1000.0f;
        sm.monB = 800.0f;
        EngineInput highSens = in;
        highSens.focusSensitivity = FocusSensitivity::High;
        CursorEngine eLow, eHigh;
        eLow.Reset(300, 300);
        eHigh.Reset(300, 300);
        for (int i = 0; i < 6; ++i) {
            const float tx = 300.0f + ((i % 2) ? -40.0f : 40.0f);
            eLow.SetTarget(tx, 300);
            eHigh.SetTarget(tx, 300);
            eLow.Update(dt60, sm, in);
            eHigh.Update(dt60, sm, highSens);
        }
        sw.Check(!eLow.FocusActive() && eHigh.FocusActive(), "focus sensitivity threshold ordering (high vs low)");

        // Linear entry / frozen-radius exit.
        CursorEngine ef;
        ef.Reset(300, 300);
        bool triggered = false;
        float firstOpen = 0.0f;
        for (int i = 0; i < 10; ++i) {
            ef.SetTarget(300.0f + ((i % 2) ? -55.0f : 55.0f), 300);
            ef.Update(dt60, sc, in);
            if (ef.FocusOn()) {
                triggered = true;
                firstOpen = ef.FocusOpen();
                break;
            }
        }
        float prevOpen = firstOpen;
        bool mono = true;
        float maxStep = 0.0f, minStep = 10.0f;
        for (int i = 0; i < 14; ++i) {
            ef.Update(dt60, sc, in);
            const float o = ef.FocusOpen();
            if (o + 0.0001f < prevOpen) mono = false;
            if (o < 0.999f) {
                const float step = o - prevOpen;
                if (step > maxStep) maxStep = step;
                if (step < minStep) minStep = step;
            }
            prevOpen = o;
        }
        sw.Check(triggered && firstOpen > 0.02f && firstOpen < 0.25f,
                 "focus entry starts small instead of appearing at final radius");
        sw.Check(mono && fabsf(ef.FocusOpen() - 1.0f) < 0.001f && (maxStep - minStep) < 0.01f,
                 "focus entry radius progress is linear and monotonic");
        Step(ef, 150, dt60, sc, in);
        sw.Check(ef.FocusOn() && ef.FocusActive() && ef.FocusOpacity() > 0.99f,
                 "focus mode stays on until a click (no auto expiry)");
        const float openBeforeDismiss = ef.FocusOpen();
        ef.PushEvent(Ev(MouseEventType::LDown, 300, 300));
        ef.Update(dt60, sc, in);
        sw.Check(!ef.FocusOn() && ef.FocusOpen() >= openBeforeDismiss - 0.001f && ef.FocusOpacity() > 0.0f &&
                     ef.FocusOpacity() < 0.999f,
                 "focus dismiss freezes radius while opacity starts fading");
        const float openEarly = ef.FocusOpen();
        const float opEarly = ef.FocusOpacity();
        Step(ef, 2, dt60, sc, in);
        sw.Check(!ef.FocusActive() || (ef.FocusOpen() >= openEarly - 0.001f && ef.FocusOpacity() < opEarly - 0.1f),
                 "focus exit fades in place without outward radius jump");
        ef.PushEvent(Ev(MouseEventType::LUp, 300, 300));
        Step(ef, 20, dt60, sc, in);
        sw.Check(!ef.FocusActive(), "focus ring fades out completely after click");

        Step(ef, 30, dt60, sc, in);  // past the 0.6 s cooldown
        for (int i = 0; i < 10; ++i) {
            ef.SetTarget(300.0f + ((i % 2) ? -55.0f : 55.0f), 300);
            ef.Update(dt60, sc, in);
        }
        sw.Check(ef.FocusOn(), "focus can trigger again after dismissal");

        EngineInput off = in;
        off.focus = false;
        CursorEngine e2;
        e2.Reset(300, 300);
        for (int i = 0; i < 10; ++i) {
            e2.SetTarget(300.0f + ((i % 2) ? -55.0f : 55.0f), 300);
            e2.Update(dt60, sc, off);
        }
        sw.Check(!e2.FocusActive(), "focus toggle off disables shake trigger");

        CursorEngine e3;
        e3.Reset(300, 300);
        for (int i = 0; i < 10; ++i) {
            e3.SetTarget(300.0f + ((i % 2) ? -55.0f : 55.0f), 300);
            e3.Update(dt60, sc, in);
        }
        const bool on3 = e3.FocusOn();
        const float open3 = e3.FocusOpen();
        e3.Update(dt60, sc, off);
        const bool frozen3 = e3.FocusOpen() >= open3 - 0.001f;
        Step(e3, 30, dt60, sc, off);
        sw.Check(on3 && frozen3 && !e3.FocusActive(), "turning focus off dismisses active focus with frozen radius");
    }
    {
        // Trail styles emit bounded particles / ghosts and drain instead of hard-clearing.
        EngineInput stin;
        stin.arc = false;
        stin.glow = false;
        stin.clickBounce = false;
        stin.dragInertia = false;
        stin.scroll = false;
        stin.focus = false;
        stin.trail = true;
        stin.trailStyle = TrailStyle::Stardust;
        CursorEngine e;
        e.Reset(80, 300);
        float x = 80;
        for (int i = 0; i < 48; ++i) {
            x += 14.0f;
            e.SetTarget(x, 300 + sinf((float)i * 0.4f) * 40.0f);
            e.Update(dt60, sc, stin);
        }
        const int starCount = e.ActiveTrailParticles();
        sw.Check(starCount > 3 && e.ActiveParticles() <= CursorEngine::kMaxParticles,
                 "stardust trail emits particles within the fixed cap");
        stin.trail = false;
        e.Update(dt60, sc, stin);
        sw.Check(e.ActiveTrailParticles() <= starCount, "turning trail off stops emission");
        Step(e, 90, dt60, sc, stin);
        sw.Check(e.ActiveTrailParticles() == 0, "trail particles drain naturally after trail is turned off");

        stin.trail = true;
        stin.trailStyle = TrailStyle::Afterimage;
        e.Reset(80, 300);
        for (int i = 0; i < 24; ++i) {
            x = 80 + (float)i * 20.0f;
            e.SetTarget(x, 300);
            e.Update(dt60, sc, stin);
        }
        sw.Check(e.ActiveTrailGhosts() > 0, "afterimage trail emits cursor ghosts");

        stin.arc = false;
        stin.glow = false;
        stin.clickBounce = true;
        stin.clickStyle = ClickStyle::Firework;
        e.Reset(300, 300);
        e.PushEvent(Ev(MouseEventType::LDown, 300, 300));
        e.Update(dt60, sc, stin);
        e.PushEvent(Ev(MouseEventType::LUp, 300, 300));
        e.Update(dt60, sc, stin);
        sw.Check(e.ActiveParticles() > 5 && e.ActiveSparks() == 0, "firework click bursts into particles");
        Step(e, 80, dt60, sc, stin);
        sw.Check(e.ActiveParticles() == 0 && e.ActiveSparks() == 0, "click particles expire after one burst");

        // Flood test: a very fast sweep must still respect the pool cap.
        EngineInput fi = stin;
        fi.trail = true;
        fi.trailStyle = TrailStyle::Firework;
        CursorEngine flood;
        flood.Reset(0, 0);
        for (int i = 0; i < 280; ++i) {
            flood.SetTarget((float)((i * 137) % 900), (float)((i * 73) % 500));
            flood.Update(dt60, sc, fi);
        }
        sw.Check(flood.ActiveParticles() <= CursorEngine::kMaxParticles, "particle pool never exceeds cap under flood");
        Step(flood, 90, dt60, sc, fi);
        sw.Check(flood.ActiveTrailParticles() == 0, "flood particles all expire after movement stops");
    }
    {
        EngineInput off;
        off.arc = off.clickBounce = off.dragInertia = off.trail = off.glow = off.scroll = off.focus = false;

        // Every selectable style should produce visible feedback.
        for (int s = 0; s < kTrailStyleCount; ++s) {
            EngineInput ti = off;
            ti.trail = true;
            ti.trailStyle = (TrailStyle)s;
            CursorEngine e;
            e.Reset(80, 300);
            float x = 80;
            for (int i = 0; i < 30; ++i) {
                x += 14.0f;
                e.SetTarget(x, 300 + sinf((float)i * 0.35f) * 30.0f);
                e.Update(dt60, sc, ti);
            }
            const int visual = e.TrailCount() + e.ArcTrailCount() + e.ActiveTrailParticles() + e.ActiveTrailGhosts();
            sw.Check(visual > 0, "trail style emits visible trail feedback");
        }
        for (int s = 0; s < kGlowStyleCount; ++s) {
            EngineInput gi = off;
            gi.glow = true;
            gi.glowStyle = (GlowStyle)s;
            CursorEngine e;
            e.Reset(400, 300);
            Step(e, 4, dt60, sc, gi);
            sw.Check(e.ContinuousAnimation(), "glow style runs continuous ambient animation");
        }
        for (int s = 0; s < kClickStyleCount; ++s) {
            EngineInput ci = off;
            ci.clickBounce = true;
            ci.clickStyle = (ClickStyle)s;
            CursorEngine e;
            e.Reset(400, 300);
            Step(e, 4, dt60, sc, ci);
            e.PushEvent(Ev(MouseEventType::LDown, 400, 300));
            e.Update(dt60, sc, ci);
            e.PushEvent(Ev(MouseEventType::LUp, 400, 300));
            e.Update(dt60, sc, ci);
            const int visual = e.ActiveParticles() + e.ActiveRipples() + e.ActiveSparks();
            sw.Check(visual > 0, "click style spawns visible feedback");
        }
        for (int s = 0; s < kFocusStyleCount; ++s) {
            EngineInput fi = off;
            fi.focus = true;
            fi.focusStyle = (FocusStyle)s;
            fi.focusSensitivity = FocusSensitivity::Low;
            CursorEngine e;
            e.Reset(500, 400);
            bool on = false;
            for (int i = 0; i < 14; ++i) {
                e.SetTarget(500 + ((i % 2) ? -55.0f : 55.0f), 400);
                e.Update(dt60, sc, fi);
                if (e.FocusOn()) {
                    on = true;
                    break;
                }
            }
            sw.Check(on && e.FocusActive(), "focus style triggers and stays active");
        }
        for (int s = 0; s < kDragStyleCount; ++s) {
            EngineInput di = off;
            di.dragInertia = true;
            di.dragStyle = (DragStyle)s;
            CursorEngine e;
            e.Reset(100, 300);
            e.PushEvent(Ev(MouseEventType::Move, 100, 300));
            e.PushEvent(Ev(MouseEventType::LDown, 100, 300));
            e.Update(dt60, sc, di);
            float x = 100;
            for (int i = 0; i < 26; ++i) {
                x += 12.0f;
                e.PushEvent(Ev(MouseEventType::Move, x, 300 - (float)i * 2.0f));
                e.Update(dt60, sc, di);
            }
            bool ok = e.Dragging();
            if (s == (int)DragStyle::Ghost) ok = ok && e.ActiveDragGhosts() > 0;
            else if (s == (int)DragStyle::Ribbon) ok = ok && e.DragTrail().size() > 2;
            else if (s == (int)DragStyle::Tether) ok = ok && e.VisualPos().x < x - 10.0f;
            else ok = ok && e.ActiveDragParticles() > 0;
            sw.Check(ok, "drag style emits visible feedback while dragging");
        }
        for (int s = 0; s < kScrollStyleCount; ++s) {
            EngineInput si = off;
            si.scroll = true;
            si.scrollStyle = (ScrollStyle)s;
            CursorEngine e;
            e.Reset(500, 400);
            Step(e, 4, dt60, sc, si);
            for (int k = 0; k < 3; ++k) {
                e.PushEvent(Ev(MouseEventType::Wheel, 500, 400, 120));
                Step(e, 2, dt60, sc, si);
            }
            sw.Check(e.ScrollActive() && e.ScrollCount() == 3, "scroll style shows indicator and count");
        }
        sw.Check(kTrailStyleCount == 11 && kGlowStyleCount == 8 && kClickStyleCount == 9 && kFocusStyleCount == 6 &&
                     kDragStyleCount == 6 && kScrollStyleCount == 5 && ClampStyle(99, kClickStyleCount, 3) == 3 &&
                     ClampStyle(-1, kDragStyleCount) == 0,
                 "style catalogs and clamping match v1.0");
    }
    {
        EngineInput di;
        di.glow = di.trail = di.clickBounce = di.dragInertia = di.arc = di.scroll = di.focus = false;
        di.dimOnText = true;
        di.dimOnHand = true;
        CursorEngine e;
        e.Reset(300, 200);
        Step(e, 20, dt60, sc, di);
        const float baseDim = e.EffectDim();
        di.kind = CursorKind::IBeam;
        e.Update(0.05f, sc, di);
        const float midDim = e.EffectDim();
        Step(e, 10, dt60, sc, di);
        const float textDim = e.EffectDim();
        di.kind = CursorKind::Hand;
        Step(e, 2, dt60, sc, di);
        const float handStillDim = e.EffectDim();
        di.kind = CursorKind::Arrow;
        e.Update(0.05f, sc, di);
        const float fadeMid = e.EffectDim();
        Step(e, 10, dt60, sc, di);
        const float restDim = e.EffectDim();
        di.kind = CursorKind::IBeam;
        di.dimOnText = false;
        Step(e, 12, dt60, sc, di);
        const float disabledTextDim = e.EffectDim();
        di.dimOnText = true;
        di.kind = CursorKind::Hand;
        di.dimOnHand = false;
        Step(e, 12, dt60, sc, di);
        const float disabledHandDim = e.EffectDim();
        sw.Check(baseDim < 0.001f && midDim > 0.35f && midDim < 0.65f && textDim > 0.999f,
                 "text I-beam fades other effects linearly when enabled");
        sw.Check(fabsf(handStillDim - 1.0f) < 0.001f && fadeMid > 0.35f && fadeMid < 0.65f && restDim < 0.001f,
                 "hand cursor fade is continuous and reverses smoothly");
        sw.Check(disabledTextDim < 0.001f && disabledHandDim < 0.001f,
                 "text and hand fade options can be disabled independently");
        CursorEngine eb;
        eb.Reset(300, 200);
        di.dimOnHand = true;
        di.kind = CursorKind::Hand;
        eb.Update(dt60, sc, di);
        const bool busyDuringDim = eb.Busy();
        Step(eb, 10, dt60, sc, di);
        sw.Check(busyDuringDim && !eb.Busy(), "pointer fade transition keeps engine busy until settled");
    }
    {
        Config c;
        sw.Check(c.enabled && c.autoUpdate && !c.arc && c.pointerTilt && c.clickBounce && c.dragInertia && c.trail && c.glow && c.scroll && c.focus &&
                     c.dimOnText && c.dimOnHand &&
                     c.theme == 0 && c.fps == 0 && c.trailStyle == (int)TrailStyle::Flow &&
                     c.glowStyle == (int)GlowStyle::Orbit && c.clickStyle == (int)ClickStyle::Firework &&
                     c.focusStyle == (int)FocusStyle::Starlight && c.dragStyle == (int)DragStyle::Tether &&
                     c.scrollStyle == (int)ScrollStyle::Dial && c.focusSensitivity == (int)FocusSensitivity::Low &&
                     c.effectIntensity == (int)EffectIntensity::Bold && !c.customPalette &&
                     c.effectPrimary == 0x4FC3F7 && c.effectSecondary == 0xFF7AB6,
                 "default config matches recommended profile (auto update on, arc off, orbit glow, firework click, starlight focus, tether drag, dial scroll, bold intensity, pointer fade on)");
        uint32_t col = 0;
        sw.Check(ParseHexColor(L"#4fc3f7", &col) && col == 0x4FC3F7 && FormatHexColor(col) == L"#4FC3F7" &&
                     !ParseHexColor(L"#12345", &col) && ParseHexColor(L"  FF7AB6 ", &col) && col == 0xFF7AB6,
                 "hex color parser accepts #RRGGBB and rejects malformed values");
    }
    {
        Config c;
        PreviewRunner pr;
        CursorEngine pe;
        pr.Configure(c, PreviewMode::All, 300.0f, 220.0f, 1.0f);
        pr.Restart(pe);
        bool sawEvent = false;
        float maxLoop = 0.0f;
        for (int i = 0; i < 720; ++i) {
            pr.Advance(dt60, pe);
            maxLoop = fmaxf(maxLoop, pr.LoopProgress());
            if (pe.ActiveParticles() > 0 || pe.ActiveRipples() > 0 || pe.ScrollActive() || pe.FocusActive() ||
                pe.ActiveTrailParticles() > 0 || pe.ActiveTrailGhosts() > 0 || pe.ActiveDragParticles() > 0 ||
                pe.ActiveDragGhosts() > 0 || pe.TrailCount() > 0 || pe.ArcTrailCount() > 0)
                sawEvent = true;
        }
        sw.Check(!pr.Paused() && !pr.PreviewOnly() && sawEvent && maxLoop > 0.2f,
                 "all-effects preview timeline cycles through visible events");

        Config dc;
        dc.dragInertia = false;
        dc.dragStyle = (int)DragStyle::Stardust;
        pr.Configure(dc, PreviewMode::Drag, 300.0f, 220.0f, 1.0f);
        pr.Restart(pe);
        bool sawDrag = false;
        for (int i = 0; i < 130; ++i) {
            pr.Advance(dt60, pe);
            if (pe.ActiveDragParticles() > 0) sawDrag = true;
        }
        sw.Check(pr.PreviewOnly() && !pr.Paused() && sawDrag,
                 "disabled drag family still previews with stardust particles");

        Config scfg;
        pr.Configure(scfg, PreviewMode::Scroll, 300.0f, 220.0f, 1.0f);
        pr.Restart(pe);
        bool sawScroll = false;
        for (int i = 0; i < 100; ++i) {
            pr.Advance(dt60, pe);
            if (pe.ScrollActive()) sawScroll = true;
        }
        sw.Check(!pr.PreviewOnly() && sawScroll, "single scroll preview shows scroll indicator");

        Config offc;
        offc.enabled = false;
        pr.Configure(offc, PreviewMode::All, 300.0f, 220.0f, 1.0f);
        sw.Check(pr.Paused(), "master switch off pauses preview");
    }
    {
        EngineInput ai;
        ai.arc = true;
        ai.trail = true;
        ai.trailStyle = TrailStyle::Stardust;
        ai.clickBounce = ai.dragInertia = ai.glow = ai.scroll = ai.focus = false;
        CursorEngine e;
        e.Reset(100, 300);
        for (int i = 0; i < 36; ++i) {
            e.SetTarget(100.0f + (float)i * 18.0f, 300.0f + sinf((float)i * 0.4f) * 24.0f);
            e.Update(dt60, sc, ai);
        }
        bool hasStar = false;
        for (const FxParticle& p : e.Particles())
            if (p.origin == 0 && (p.shape == FxShape::Star4 || p.shape == FxShape::Star5)) hasStar = true;
        sw.Check(hasStar && e.ActiveTrailParticles() > 3 && e.ArcTrailCount() > 2,
                 "micro-arc keeps stardust trail shapes and curved path");

        EngineInput af = ai;
        af.trailStyle = TrailStyle::Flow;
        CursorEngine ef;
        ef.Reset(100, 300);
        for (int i = 1; i <= 20; ++i) {
            ef.SetTarget(100.0f + (float)i * 15.0f, 300.0f);
            ef.Update(dt60, sc, af);
        }
        const float lag = ef.TrailCount() > 0 ? ef.TargetPos().x - ef.Trail().back().pos.x : 0.0f;
        sw.Check(ef.TrailCount() > 2 && lag > 1.0f, "micro-arc Flow trail follows the delayed curved path");

        EngineInput ao = af;
        ao.trail = false;
        CursorEngine eo;
        eo.Reset(100, 300);
        for (int i = 1; i <= 20; ++i) {
            eo.SetTarget(100.0f + (float)i * 15.0f, 300.0f);
            eo.Update(dt60, sc, ao);
        }
        const bool standalone = eo.TrailCount() == 0 && eo.ArcTrailCount() > 2;
        ao.arc = false;
        Step(eo, 24, dt60, sc, ao);
        sw.Check(standalone && eo.ArcTrailCount() == 0, "micro-arc works standalone when trail off and drains after switching off");

        Config pc;
        pc.arc = true;
        PreviewRunner pr2;
        pr2.Configure(pc, PreviewMode::Trail, 300.0f, 220.0f, 1.0f);
        pr2.Restart(eo);
        const bool arcOn = pr2.Input().arc && pr2.Input().trail;
        pc.arc = false;
        pr2.Configure(pc, PreviewMode::Trail, 300.0f, 220.0f, 1.0f);
        pr2.Restart(eo);
        sw.Check(arcOn && !pr2.Input().arc, "single trail preview respects the micro-arc setting");

        sw.Check(SettingsUi::SliderIndexFromX(0.0f, 100.0f, -20.0f, 3) == 0 &&
                     SettingsUi::SliderIndexFromX(0.0f, 100.0f, 26.0f, 3) == 1 &&
                     SettingsUi::SliderIndexFromX(0.0f, 100.0f, 100.0f, 3) == 2 &&
                     SettingsUi::SliderIndexFromX(0.0f, 100.0f, 180.0f, 5) == 4 &&
                     SettingsUi::SliderIndexFromX(0.0f, 100.0f, 75.0f, 5) == 3,
                 "discrete slider snaps and clamps to option stops");
    }
    {
        EngineInput ti;
        ti.pointerTilt = true;
        ti.arc = ti.clickBounce = ti.dragInertia = ti.trail = ti.glow = ti.scroll = ti.focus = false;
        ti.intensity = EffectIntensity::Bold;

        CursorEngine e;
        e.Reset(100, 200);
        float x = 100;
        x += 20;
        e.SetTarget(x, 200);
        e.Update(dt60, sc, ti);
        const float firstAngle = e.TiltAngle();
        for (int i = 0; i < 24; ++i) {
            x += 20;
            e.SetTarget(x, 200);
            e.Update(dt60, sc, ti);
        }
        const float heldAngle = e.TiltAngle();
        sw.Check(firstAngle > 0.0005f && heldAngle > 0.18f && fabsf(heldAngle) > fabsf(firstAngle) * 3.0f,
                 "pointer tilt accumulates while moving right (positive = leans right)");
        bool crossed = false;
        float minRebound = 0.0f;
        for (int i = 0; i < 180; ++i) {
            e.Update(dt60, sc, ti);
            const float a = e.TiltAngle();
            if (a <= 0.0f) crossed = true;
            minRebound = fminf(minRebound, a);
        }
        sw.Check(crossed && minRebound < -0.001f, "pointer tilt rebounds slightly past neutral after stopping");
        sw.Check(fabsf(e.TiltAngle()) < 0.0005f && !e.Busy(), "pointer tilt settles to zero and releases busy state");

        auto angleAfter = [&](float dx, float dy) {
            CursorEngine k;
            k.Reset(300, 300);
            float px = 300, py = 300;
            for (int i = 0; i < 12; ++i) {
                px += dx;
                py += dy;
                k.SetTarget(px, py);
                k.Update(dt60, sc, ti);
            }
            return k.TiltAngle();
        };
        const float right = angleAfter(16, 0), left = angleAfter(-16, 0);
        const float up = angleAfter(0, -16), down = angleAfter(0, 16);
        const float upRight = angleAfter(12, -12), downRight = angleAfter(12, 12);
        sw.Check(right > 0.02f && left < -0.02f && up > 0.01f && down < -0.01f,
                 "pointer tilt follows inertial lag in all four cardinal directions (left move leans left)");
        sw.Check(upRight > 0.0f && downRight > 0.0f && fabsf(upRight) > fabsf(downRight) * 1.8f,
                 "diagonal pointer tilt reflects cross-product torque strength");

        {
            CursorEngine k;
            k.Reset(100, 200);
            float px = 100;
            for (int i = 0; i < 30; ++i) {
                px += 30;
                k.SetTarget(px, 200);
                k.Update(dt60, sc, ti);
            }
            sw.Check(k.TiltAngle() > 0.7f, "pointer tilt has no angle cap and grows with sustained speed");
        }

        auto simAt = [&](float fps) {
            CursorEngine k;
            k.Reset(100, 200);
            const float dt = 1.0f / fps;
            const int frames = (int)lroundf(fps * 0.5f);
            for (int i = 1; i <= frames; ++i) {
                k.SetTarget(100.0f + 450.0f * (float)i / (float)frames, 200.0f);
                k.Update(dt, sc, ti);
            }
            return k.TiltAngle();
        };
        const float a60 = simAt(60.0f), a240 = simAt(240.0f);
        sw.Check(fabsf(a60 - a240) < 0.015f && a60 > 0.1f, "pointer tilt is consistent at 60Hz and 240Hz");

        auto simDpi = [&](float scale) {
            ScreenCtx ssc = MakeScreen(scale);
            CursorEngine k;
            k.Reset(100.0f * scale, 200.0f * scale);
            float px = 100.0f * scale;
            for (int i = 0; i < 20; ++i) {
                px += 20.0f * scale;
                k.SetTarget(px, 200.0f * scale);
                k.Update(dt60, ssc, ti);
            }
            return k.TiltAngle();
        };
        sw.Check(fabsf(simDpi(1.0f) - simDpi(1.5f)) < 0.002f, "pointer tilt is DPI-independent in DIP movement");

        {
            CursorEngine k;
            k.Reset(0, 0);
            k.SetTarget(60000, 60000);
            k.Update(dt60, sc, ti);
            const float jump = k.TiltAngle();
            Step(k, 180, dt60, sc, ti);
            sw.Check(std::isfinite(jump) && fabsf(jump) < 0.0001f && !k.Busy(),
                     "single-frame cursor teleports are ignored by pointer tilt");
        }
        {
            CursorEngine k;
            k.Reset(100, 200);
            float px = 100;
            for (int i = 0; i < 16; ++i) {
                px += 20;
                k.SetTarget(px, 200);
                k.Update(dt60, sc, ti);
            }
            const float tilted = k.TiltAngle();
            EngineInput off = ti;
            off.pointerTilt = false;
            for (int i = 0; i < 120; ++i) {
                px += 20;
                k.SetTarget(px, 200);
                k.Update(dt60, sc, off);
            }
            CursorEngine still;
            still.Reset(100, 200);
            for (int i = 0; i < 12; ++i) {
                still.SetTarget(120.0f + (float)i * 20.0f, 200);
                still.Update(dt60, sc, off);
            }
            sw.Check(tilted > 0.05f && fabsf(k.TiltAngle()) == 0.0f && !k.Busy() && still.TiltAngle() == 0.0f,
                     "turning pointer tilt off stops force and springs back naturally");
        }
        {
            CursorEngine k;
            k.Reset(100, 200);
            float px = 100;
            for (int i = 0; i < 16; ++i) {
                px += 20;
                k.SetTarget(px, 200);
                k.Update(dt60, sc, ti);
            }
            EngineInput hand = ti;
            hand.kind = CursorKind::Hand;
            k.Update(dt60, sc, hand);
            const bool clearOnKind = k.TiltAngle() == 0.0f && !k.Busy();
            for (int i = 0; i < 16; ++i) {
                px += 20;
                k.SetTarget(px, 200);
                k.Update(dt60, sc, ti);
            }
            k.ClearTransient(false);
            sw.Check(clearOnKind && k.TiltAngle() == 0.0f && !k.Busy(), "non-arrow kind and ClearTransient clear pointer tilt");
        }
        auto simIntensity = [&](EffectIntensity intensity) {
            EngineInput kIn = ti;
            kIn.intensity = intensity;
            CursorEngine k;
            k.Reset(100, 100);
            float px = 100;
            for (int i = 0; i < 16; ++i) {
                px += 18;
                k.SetTarget(px, 100);
                k.Update(dt60, sc, kIn);
            }
            return fabsf(k.TiltAngle());
        };
        const float gA = simIntensity(EffectIntensity::Gentle);
        const float sA = simIntensity(EffectIntensity::Standard);
        const float bA = simIntensity(EffectIntensity::Bold);
        sw.Check(gA < sA && sA < bA, "pointer tilt amplitude follows effect intensity ordering");

        Config pc;
        PreviewRunner pr;
        CursorEngine pe;
        pc.pointerTilt = true;
        pr.Configure(pc, PreviewMode::All, 300.0f, 220.0f, 1.0f);
        pr.Restart(pe);
        const bool allOn = pr.Input().pointerTilt;
        pc.pointerTilt = false;
        pr.Configure(pc, PreviewMode::All, 300.0f, 220.0f, 1.0f);
        pr.Restart(pe);
        const bool allOff = !pr.Input().pointerTilt;
        pc.pointerTilt = true;
        pr.Configure(pc, PreviewMode::Click, 300.0f, 220.0f, 1.0f);
        pr.Restart(pe);
        sw.Check(allOn && allOff && !pr.Input().pointerTilt,
                 "pointer tilt is enabled in All preview and isolated from single-family previews");

        Config onlyTilt;
        onlyTilt.trail = onlyTilt.glow = onlyTilt.clickBounce = onlyTilt.focus = onlyTilt.dragInertia =
            onlyTilt.scroll = false;
        onlyTilt.pointerTilt = true;
        pr.Configure(onlyTilt, PreviewMode::All, 300.0f, 220.0f, 1.0f);
        pr.Restart(pe);
        bool sawTilt = false;
        for (int i = 0; i < 90; ++i) {
            pr.Advance(dt60, pe);
            if (fabsf(pe.TiltAngle()) > 0.01f) sawTilt = true;
        }
        sw.Check(!pr.Paused() && sawTilt, "All preview still demos pointer tilt when it is the only enabled effect");

        SettingsUi ui;
        ui.SetSize(980.0f, 620.0f, 1.0f);
        ui.SetState(Config{}, true, true);
        ui.SetPage(SettingsPage::Effects);
        ui.SetPreviewMode(PreviewMode::Click, true);
        ui.OnWheel(300.0f, 300.0f, -120);
        const UiRect tr = ui.SnapshotTiltRowRect();
        const bool rowVisible = tr.t >= 84.0f && tr.b <= 540.5f;
        ui.OnMouseDown((tr.l + tr.r) * 0.5f, (tr.t + tr.b) * 0.5f);
        ui.OnMouseUp((tr.l + tr.r) * 0.5f, (tr.t + tr.b) * 0.5f);
        sw.Check(rowVisible && !ui.GetConfig().pointerTilt && ui.GetPreviewMode() == PreviewMode::All,
                 "effects page tilt switch toggles config and switches preview to All");
    }
    {
        SettingsUi ui;
        ui.SetSize(820.0f, 540.0f, 1.0f);
        ui.SetState(Config{}, true, true);
        ui.SetPage(SettingsPage::Effects);

        UiRect track = ui.SnapshotScrollTrackRect();
        const float gx = (track.l + track.r) * 0.5f;
        ui.OnMouseDown(gx, track.b - 7.0f);
        ui.OnMouseUp(gx, track.b - 7.0f);
        const float afterArrow = ui.SnapshotContentScroll();
        const bool arrowOk = afterArrow > 40.0f && ui.GetConfig().pointerTilt;

        ui.SetState(Config{}, true, true);
        ui.SetPage(SettingsPage::Effects);
        track = ui.SnapshotScrollTrackRect();
        const UiRect thumb0 = ui.SnapshotScrollThumbRect();
        const float grabY = thumb0.t + fminf(12.0f, thumb0.H() * 0.5f);
        ui.OnMouseDown((track.l + track.r) * 0.5f, grabY);
        ui.OnMouseMove((track.l + track.r) * 0.5f, track.b + 30.0f);
        ui.OnMouseUp((track.l + track.r) * 0.5f, track.b + 30.0f);
        const float atBottom = ui.SnapshotContentScroll();
        const UiRect thumbBottom = ui.SnapshotScrollThumbRect();
        const UiRect tiltRow = ui.SnapshotTiltRowRect();
        const bool dragOk = atBottom > afterArrow + 100.0f && thumbBottom.b <= track.b - 14.5f &&
                            tiltRow.t >= 84.0f && tiltRow.b <= 460.5f;
        sw.Check(arrowOk && dragOk, "settings scrollbar arrow click and thumb drag scroll the effects page");
    }
    {
        SettingsUi ui;
        ui.SetState(Config{}, true, true);
        ui.SetSize(700.0f, 520.0f, 1.0f);
        ui.SetPage(SettingsPage::Effects);
        const UiRect content = ui.SnapshotContentRect();
        const UiRect preview = ui.SnapshotPreviewCardRect();
        const bool compactOk = preview.W() <= 0.5f && content.r <= 700.0f - 20.0f && content.W() > 400.0f;
        ui.SetSize(980.0f, 620.0f, 1.0f);
        const UiRect previewWide = ui.SnapshotPreviewCardRect();
        const bool restoreOk = previewWide.W() >= 270.0f && ui.SnapshotContentRect().r < previewWide.l;
        sw.Check(compactOk && restoreOk,
                 "settings compact layout hides preview below 820 DIP and restores it when widened");
    }
    {
        SettingsUi ui;
        ui.SetState(Config{}, true, true);
        ui.SetSize(980.0f, 620.0f, 1.0f);
        ui.SetPage(SettingsPage::System);
        const UiRect swr = ui.SnapshotAutoUpdateSwitchRect();
        const bool visible = swr.W() > 0.0f && swr.H() > 0.0f;
        ui.OnMouseDown((swr.l + swr.r) * 0.5f, (swr.t + swr.b) * 0.5f);
        ui.OnMouseUp((swr.l + swr.r) * 0.5f, (swr.t + swr.b) * 0.5f);
        sw.Check(visible && !ui.GetConfig().autoUpdate,
                 "settings system page auto-update switch toggles config");
    }
    {
        sw.Check(updater::FormatByteSize(0) == L"0 B" && updater::FormatByteSize(1536) == L"1.5 KB" &&
                     updater::FormatByteSize(3ULL * 1024 * 1024 + 512 * 1024) == L"3.5 MB",
                 "update download byte size formatting");
        sw.Check(updater::FormatSpeed(0.0) == L"0 KB/s" && updater::FormatSpeed(512.0) == L"512 B/s" &&
                     updater::FormatSpeed(680.0 * 1024.0) == L"680.0 KB/s" &&
                     updater::FormatSpeed(2.3 * 1024.0 * 1024.0) == L"2.3 MB/s",
                 "update download speed formatting");
        sw.Check(updater::FormatEta(0) == L"即将完成" && updater::FormatEta(8) == L"约 8 秒" &&
                     updater::FormatEta(80) == L"约 1 分 20 秒" && updater::FormatEta(3600) == L"约 1 小时 0 分" &&
                     updater::FormatEta(-1).empty(),
                 "update download ETA formatting");
        sw.Check(updater::SelfTestManifestValidation(), "update manifest validation rejects missing/bad metadata");
        sw.Check(updater::SelfTestManifestContract(), "update manifest URL contract preserves all legacy and mirror lines");
        sw.Check(updater::SelfTestAutoUpdateState(), "auto-update notify decision and state persistence");
    }
    {
        const bool bands = OverlayNeedsNativeFallback(2, 7) && OverlayNeedsNativeFallback(2, 16) &&
                           !OverlayNeedsNativeFallback(2, 2) && !OverlayNeedsNativeFallback(2, 1) &&
                           OverlayNeedsNativeFallback(1, 7) && !OverlayNeedsNativeFallback(1, 1);
        const bool classes = OverlayIsHighBandShellClass(L"XamlExplorerHostIslandWindow") &&
                             OverlayIsHighBandShellClass(L"Windows.UI.Core.CoreWindow") &&
                             !OverlayIsHighBandShellClass(L"Chrome_WidgetWin_1") &&
                             !OverlayIsHighBandShellClass(nullptr);
        sw.Check(bands && classes, "overlay band policy falls back above overlay band and expands shell class fallback");
    }

    {
        wchar_t tmpDir[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tmpDir);
        const std::wstring path =
            std::wstring(tmpDir) + L"CursorMotion_config_test_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
        const std::wstring tmpPath = path + L".tmp." + std::to_wstring(GetCurrentProcessId());
        DeleteFileW(path.c_str());
        DeleteFileW(tmpPath.c_str());
        Config c;
        c.pointerTilt = false;
        c.theme = 2;
        c.fps = 144;
        c.autoUpdate = false;
        c.effectPrimary = 0x123456;
        const bool saved = SaveConfigFileAtomic(c, path);
        c.pointerTilt = true;
        c.theme = 3;
        c.fps = 120;
        c.autoUpdate = true;
        const bool saved2 = SaveConfigFileAtomic(c, path);
        const bool readBack = saved && saved2 &&
                              GetPrivateProfileIntW(L"Effects", L"PointerTilt", 0, path.c_str()) == 1 &&
                              GetPrivateProfileIntW(L"Appearance", L"Theme", -1, path.c_str()) == 3 &&
                              GetPrivateProfileIntW(L"Appearance", L"Fps", -1, path.c_str()) == 120 &&
                              GetPrivateProfileIntW(L"Update", L"AutoUpdate", -1, path.c_str()) == 1;
        const bool noTemp = GetFileAttributesW(tmpPath.c_str()) == INVALID_FILE_ATTRIBUTES;
        DeleteFileW(path.c_str());
        DeleteFileW(tmpPath.c_str());
        sw.Check(readBack && noTemp, "config atomic save writes valid config without leftover temp file");
    }

    std::string finalText = sw.text + (sw.fails == 0 ? "ALL PASS\r\n" : "FAILURES\r\n");
    WriteTextStdout(finalText.c_str());
    if (!outPath.empty()) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, outPath.c_str(), L"wb") == 0) {
            fwrite(finalText.data(), 1, finalText.size(), f);
            fclose(f);
        }
    }
    return sw.fails == 0 ? 0 : 1;
}
