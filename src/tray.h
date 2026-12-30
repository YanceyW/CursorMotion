#pragma once
#include "common.h"
#include "config.h"

constexpr UINT kMenuEnable = 2001;
constexpr UINT kMenuArc = 2010;
constexpr UINT kMenuClick = 2011;
constexpr UINT kMenuDrag = 2012;
constexpr UINT kMenuPointerTilt = 2013;
constexpr UINT kMenuTrail = 2014;
constexpr UINT kMenuGlow = 2015;
constexpr UINT kMenuScroll = 2016;
constexpr UINT kMenuFocus = 2017;
constexpr UINT kMenuThemeBase = 2030;
constexpr UINT kMenuSettings = 2040;
constexpr UINT kMenuExit = 2041;
constexpr UINT kMenuUpdate = 2042;

// Style submenus: each family occupies kMenuFxStride contiguous command IDs.
// base + 0 = off, base + 1 + style = style id (enabled).
constexpr UINT kMenuFxBase = 2100;
constexpr UINT kMenuFxStride = 16;
enum MenuFxFamily : int {
    kFxTrail = 0,
    kFxGlow = 1,
    kFxClick = 2,
    kFxFocus = 3,
    kFxDrag = 4,
    kFxScroll = 5,
    kFxFamilyCount = 6,
};
inline UINT MenuFxCommand(int family, int style) {
    return kMenuFxBase + (UINT)family * kMenuFxStride + (UINT)(style + 1);
}

bool TrayAdd(HWND hwnd, HINSTANCE hInst, UINT callbackMsg);
void TrayRemove();
void TrayUpdateTip(bool running);
void TrayBalloon(const wchar_t* title, const wchar_t* text, DWORD flags);
HMENU TrayBuildMenu(const Config& cfg);
UINT TrayShowMenu(HWND hwnd, HMENU menu, POINT pt);
