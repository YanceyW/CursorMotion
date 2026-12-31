#include "config.h"
#include "effects.h"
#include "util.h"
#include <atomic>
#include <mutex>

static std::mutex g_cfgMutex;
static Config g_cfg;
static std::atomic<uint64_t> g_cfgVersion{1};
static bool g_createdOnLoad = false;

static std::wstring ConfigPath() {
    return GetAppDataDir() + L"\\config.ini";
}

static void NormalizeConfig(Config& c) {
    if (c.theme < 0 || c.theme > 4) c.theme = 0;
    if (c.fps != 0 && c.fps != 60 && c.fps != 120 && c.fps != 144 && c.fps != 240) c.fps = 0;
    c.trailStyle = ClampStyle(c.trailStyle, kTrailStyleCount, kDefaultTrailStyle);
    c.glowStyle = ClampStyle(c.glowStyle, kGlowStyleCount, kDefaultGlowStyle);
    c.clickStyle = ClampStyle(c.clickStyle, kClickStyleCount, kDefaultClickStyle);
    c.focusStyle = ClampStyle(c.focusStyle, kFocusStyleCount, kDefaultFocusStyle);
    c.dragStyle = ClampStyle(c.dragStyle, kDragStyleCount, kDefaultDragStyle);
    c.scrollStyle = ClampStyle(c.scrollStyle, kScrollStyleCount, kDefaultScrollStyle);
    if (c.focusSensitivity < 0 || c.focusSensitivity >= kSensitivityCount) c.focusSensitivity = 0;
    if (c.effectIntensity < 0 || c.effectIntensity >= kIntensityCount) c.effectIntensity = (int)EffectIntensity::Bold;
    c.effectPrimary &= 0xFFFFFFu;
    c.effectSecondary &= 0xFFFFFFu;
}

static std::wstring ReadIniString(const wchar_t* sec, const wchar_t* key, const wchar_t* def, const std::wstring& path) {
    wchar_t buf[128] = {};
    GetPrivateProfileStringW(sec, key, def, buf, 128, path.c_str());
    return buf;
}

void LoadConfig() {
    std::wstring path = ConfigPath();
    EnsureDir(GetAppDataDir());
    g_createdOnLoad = !FileExists(path);

    Config c;
    c.enabled = GetPrivateProfileIntW(L"General", L"Enabled", 1, path.c_str()) != 0;
    c.autoUpdate = GetPrivateProfileIntW(L"Update", L"AutoUpdate", 1, path.c_str()) != 0;
    c.arc = GetPrivateProfileIntW(L"Effects", L"Arc", 0, path.c_str()) != 0;
    c.pointerTilt = GetPrivateProfileIntW(L"Effects", L"PointerTilt", 1, path.c_str()) != 0;
    c.clickBounce = GetPrivateProfileIntW(L"Effects", L"ClickBounce", 1, path.c_str()) != 0;
    c.dragInertia = GetPrivateProfileIntW(L"Effects", L"DragInertia", 1, path.c_str()) != 0;
    c.trail = GetPrivateProfileIntW(L"Effects", L"Trail", 1, path.c_str()) != 0;
    c.glow = GetPrivateProfileIntW(L"Effects", L"Glow", 1, path.c_str()) != 0;
    c.scroll = GetPrivateProfileIntW(L"Effects", L"Scroll", 1, path.c_str()) != 0;
    c.focus = GetPrivateProfileIntW(L"Effects", L"Focus", 1, path.c_str()) != 0;
    c.dimOnText = GetPrivateProfileIntW(L"Effects", L"DimOnText", 1, path.c_str()) != 0;
    c.dimOnHand = GetPrivateProfileIntW(L"Effects", L"DimOnHand", 1, path.c_str()) != 0;
    c.trailStyle = GetPrivateProfileIntW(L"Effects", L"TrailStyle", kDefaultTrailStyle, path.c_str());
    c.glowStyle = GetPrivateProfileIntW(L"Effects", L"GlowStyle", kDefaultGlowStyle, path.c_str());
    c.clickStyle = GetPrivateProfileIntW(L"Effects", L"ClickStyle", kDefaultClickStyle, path.c_str());
    c.focusStyle = GetPrivateProfileIntW(L"Effects", L"FocusStyle", kDefaultFocusStyle, path.c_str());
    c.dragStyle = GetPrivateProfileIntW(L"Effects", L"DragStyle", kDefaultDragStyle, path.c_str());
    c.scrollStyle = GetPrivateProfileIntW(L"Effects", L"ScrollStyle", kDefaultScrollStyle, path.c_str());
    c.focusSensitivity = GetPrivateProfileIntW(L"Effects", L"FocusSensitivity", 0, path.c_str());
    c.effectIntensity = GetPrivateProfileIntW(L"Effects", L"EffectIntensity", (int)EffectIntensity::Bold, path.c_str());
    c.customPalette = GetPrivateProfileIntW(L"Effects", L"PaletteMode", 0, path.c_str()) != 0;
    uint32_t color = 0;
    if (ParseHexColor(ReadIniString(L"Effects", L"PrimaryColor", L"#4FC3F7", path), &color)) c.effectPrimary = color;
    if (ParseHexColor(ReadIniString(L"Effects", L"SecondaryColor", L"#FF7AB6", path), &color)) c.effectSecondary = color;
    c.theme = GetPrivateProfileIntW(L"Appearance", L"Theme", 0, path.c_str());
    c.fps = GetPrivateProfileIntW(L"Appearance", L"Fps", 0, path.c_str());
    NormalizeConfig(c);

    {
        std::lock_guard<std::mutex> lk(g_cfgMutex);
        g_cfg = c;
        g_cfgVersion.fetch_add(1);
    }
    if (g_createdOnLoad) SetConfigAndSave(c);
}

bool ConfigFileCreatedOnLoad() {
    return g_createdOnLoad;
}

Config GetConfig() {
    std::lock_guard<std::mutex> lk(g_cfgMutex);
    return g_cfg;
}

uint64_t GetConfigVersion() {
    return g_cfgVersion.load();
}

bool SaveConfigFileAtomic(const Config& in, const std::wstring& path) {
    if (path.empty()) return false;
    Config c = in;
    NormalizeConfig(c);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) EnsureDir(path.substr(0, slash));

    const std::wstring tmp = path + L".tmp." + std::to_wstring(GetCurrentProcessId());
    DeleteFileW(tmp.c_str());
    if (FileExists(path) && !CopyFileW(path.c_str(), tmp.c_str(), FALSE)) return false;

    bool ok = true;
    auto W = [&](const wchar_t* sec, const wchar_t* key, const std::wstring& val) {
        if (ok && !WritePrivateProfileStringW(sec, key, val.c_str(), tmp.c_str())) ok = false;
    };
    W(L"General", L"Enabled", c.enabled ? L"1" : L"0");
    W(L"Update", L"AutoUpdate", c.autoUpdate ? L"1" : L"0");
    W(L"Effects", L"Arc", c.arc ? L"1" : L"0");
    W(L"Effects", L"PointerTilt", c.pointerTilt ? L"1" : L"0");
    W(L"Effects", L"ClickBounce", c.clickBounce ? L"1" : L"0");
    W(L"Effects", L"DragInertia", c.dragInertia ? L"1" : L"0");
    W(L"Effects", L"Trail", c.trail ? L"1" : L"0");
    W(L"Effects", L"Glow", c.glow ? L"1" : L"0");
    W(L"Effects", L"Scroll", c.scroll ? L"1" : L"0");
    W(L"Effects", L"Focus", c.focus ? L"1" : L"0");
    W(L"Effects", L"DimOnText", c.dimOnText ? L"1" : L"0");
    W(L"Effects", L"DimOnHand", c.dimOnHand ? L"1" : L"0");
    W(L"Effects", L"TrailStyle", std::to_wstring(c.trailStyle));
    W(L"Effects", L"GlowStyle", std::to_wstring(c.glowStyle));
    W(L"Effects", L"ClickStyle", std::to_wstring(c.clickStyle));
    W(L"Effects", L"FocusStyle", std::to_wstring(c.focusStyle));
    W(L"Effects", L"DragStyle", std::to_wstring(c.dragStyle));
    W(L"Effects", L"ScrollStyle", std::to_wstring(c.scrollStyle));
    W(L"Effects", L"FocusSensitivity", std::to_wstring(c.focusSensitivity));
    W(L"Effects", L"EffectIntensity", std::to_wstring(c.effectIntensity));
    W(L"Effects", L"PaletteMode", c.customPalette ? L"1" : L"0");
    W(L"Effects", L"PrimaryColor", FormatHexColor(c.effectPrimary));
    W(L"Effects", L"SecondaryColor", FormatHexColor(c.effectSecondary));
    W(L"Appearance", L"Theme", std::to_wstring(c.theme));
    W(L"Appearance", L"Fps", std::to_wstring(c.fps));
    if (!ok) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool SetConfigAndSave(const Config& in) {
    Config c = in;
    NormalizeConfig(c);
    {
        std::lock_guard<std::mutex> lk(g_cfgMutex);
        g_cfg = c;
        g_cfgVersion.fetch_add(1);
    }
    EnsureDir(GetAppDataDir());
    return SaveConfigFileAtomic(c, ConfigPath());
}
