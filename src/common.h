#pragma once
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#include <windows.h>
#include <cstdint>
#include <string>
#include "effects.h"

constexpr wchar_t kWndClassTray[] = L"CursorMotionTrayWnd";
constexpr wchar_t kWndClassOverlay[] = L"CursorMotionOverlayWnd";
constexpr wchar_t kMutexName[] = L"Local\\CursorMotion_SingleInstance";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"CursorMotion";
constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CursorMotion";
constexpr wchar_t kAppTitle[] = L"CursorMotion 灵动鼠标";
constexpr wchar_t kAppVersion[] = L"1.0.3";

constexpr UINT kMsgTray = WM_APP + 1;
constexpr UINT kMsgShowSettings = WM_APP + 2;
constexpr UINT kMsgExit = WM_APP + 3;

constexpr int kHotkeyId = 1;

// Overlay surface geometry, in DIP at 96 DPI.
constexpr float kBaseW = 600.0f;
constexpr float kBaseH = 420.0f;
constexpr float kAnchorX = 170.0f;
constexpr float kAnchorY = 150.0f;

// Bigger working surface: the visual stays put while the cursor moves inside a central
// "live" rect, and only recenters (one DComp commit) when the cursor leaves it.
constexpr float kSurfaceW = 760.0f;
constexpr float kSurfaceH = 560.0f;
constexpr float kMarginL = 170.0f;
constexpr float kMarginT = 150.0f;
constexpr float kMarginR = 190.0f;
constexpr float kMarginB = 120.0f;

struct Config {
    bool enabled = true;
    bool autoUpdate = true;  // automatic update check on startup / weekly (notify only)
    bool arc = false;
    bool pointerTilt = true;
    bool clickBounce = true;
    bool dragInertia = true;
    bool trail = true;
    bool glow = true;
    bool scroll = true;
    bool focus = true;  // shake-to-locate spotlight ring
    bool dimOnText = true;  // fade other effects while the I-beam text cursor is active
    bool dimOnHand = true;  // fade other effects while the hand/interactive cursor is active
    int theme = 0;
    int fps = 0;        // 0 = follow the monitor refresh rate; otherwise 60/120/144/240

    // Selectable effect styles. Booleans above stay authoritative for enabling each family.
    int trailStyle = kDefaultTrailStyle;
    int glowStyle = kDefaultGlowStyle;
    int clickStyle = kDefaultClickStyle;
    int focusStyle = kDefaultFocusStyle;
    int dragStyle = kDefaultDragStyle;
    int scrollStyle = kDefaultScrollStyle;
    int focusSensitivity = 0;  // low (default) / standard / high
    int effectIntensity = (int)EffectIntensity::Bold;  // gentle / standard / bold (default)

    // Effect palette. false = follow the active cursor theme; true = use the two custom colors below.
    bool customPalette = false;
    uint32_t effectPrimary = 0x4FC3F7;
    uint32_t effectSecondary = 0xFF7AB6;

    bool operator==(const Config&) const = default;
};

enum class CursorKind : int {
    None = -1,
    Arrow = 0,
    IBeam,
    Hand,
    Wait,
    AppStarting,
    Cross,
    Up,
    SizeNS,
    SizeWE,
    SizeNWSE,
    SizeNESW,
    SizeAll,
    No,
    Help,
    Pin,
    Person,
    Count
};

struct CursorSysSlot {
    CursorKind kind;
    int ocr;  // SetSystemCursor id
    int idc;  // LoadCursor id
};

// Order matters: most frequent first (per-frame detection stops at the first handle match).
inline constexpr CursorSysSlot kCursorSlots[] = {
    {CursorKind::Arrow, 32512, 32512},        // OCR_NORMAL / IDC_ARROW
    {CursorKind::IBeam, 32513, 32513},        // OCR_IBEAM / IDC_IBEAM
    {CursorKind::Hand, 32649, 32649},         // OCR_HAND / IDC_HAND
    {CursorKind::SizeWE, 32644, 32644},       // OCR_SIZEWE / IDC_SIZEWE
    {CursorKind::SizeNS, 32645, 32645},       // OCR_SIZENS / IDC_SIZENS
    {CursorKind::SizeNWSE, 32642, 32642},     // OCR_SIZENWSE / IDC_SIZENWSE
    {CursorKind::SizeNESW, 32643, 32643},     // OCR_SIZENESW / IDC_SIZENESW
    {CursorKind::SizeAll, 32646, 32646},      // OCR_SIZEALL / IDC_SIZEALL
    {CursorKind::Wait, 32514, 32514},         // OCR_WAIT / IDC_WAIT
    {CursorKind::AppStarting, 32650, 32650},  // OCR_APPSTARTING / IDC_APPSTARTING
    {CursorKind::Cross, 32515, 32515},        // OCR_CROSS / IDC_CROSS
    {CursorKind::Up, 32516, 32516},           // OCR_UP / IDC_UPARROW
    {CursorKind::No, 32648, 32648},           // OCR_NO / IDC_NO
    {CursorKind::Help, 32651, 32651},         // OCR_HELP / IDC_HELP
    {CursorKind::Pin, 32671, 32671},          // IDC_PIN (no OCR_ constant; tested accepted by SetSystemCursor)
    {CursorKind::Person, 32672, 32672},       // IDC_PERSON
};
inline constexpr int kCursorSlotCount = (int)(sizeof(kCursorSlots) / sizeof(kCursorSlots[0]));

enum class MouseEventType : int16_t {
    Move = 0,
    LDown,
    LUp,
    RDown,
    RUp,
    MDown,
    MUp,
    Wheel,
    WheelH,
    XDown,
    XUp,
};

struct MouseEvent {
    MouseEventType type = MouseEventType::Move;
    float x = 0;
    float y = 0;
    int32_t data = 0;
};

const wchar_t* CursorKindName(CursorKind k);
