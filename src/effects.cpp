#include "effects.h"
#include <cwctype>

const EffectChoice* TrailChoice(int id) {
    return (id >= 0 && id < kTrailStyleCount) ? &kTrailChoices[id] : &kTrailChoices[0];
}

const EffectChoice* GlowChoice(int id) {
    return (id >= 0 && id < kGlowStyleCount) ? &kGlowChoices[id] : &kGlowChoices[0];
}

const EffectChoice* ClickChoice(int id) {
    return (id >= 0 && id < kClickStyleCount) ? &kClickChoices[id] : &kClickChoices[0];
}

const EffectChoice* FocusChoice(int id) {
    return (id >= 0 && id < kFocusStyleCount) ? &kFocusChoices[id] : &kFocusChoices[0];
}

const EffectChoice* DragChoice(int id) {
    return (id >= 0 && id < kDragStyleCount) ? &kDragChoices[id] : &kDragChoices[0];
}

const EffectChoice* ScrollChoice(int id) {
    return (id >= 0 && id < kScrollStyleCount) ? &kScrollChoices[id] : &kScrollChoices[0];
}

const EffectChoice* SensitivityChoice(int id) {
    return (id >= 0 && id < kSensitivityCount) ? &kSensitivityChoices[id] : &kSensitivityChoices[0];
}

const EffectChoice* IntensityChoice(int id) {
    return (id >= 0 && id < kIntensityCount) ? &kIntensityChoices[id] : &kIntensityChoices[0];
}

namespace {

int HexVal(wchar_t c) {
    if (c >= L'0' && c <= L'9') return (int)(c - L'0');
    if (c >= L'a' && c <= L'f') return (int)(c - L'a' + 10);
    if (c >= L'A' && c <= L'F') return (int)(c - L'A' + 10);
    return -1;
}

}  // namespace

bool ParseHexColor(const std::wstring& text, uint32_t* out) {
    if (!out) return false;
    size_t i = 0;
    while (i < text.size() && iswspace(text[i])) ++i;
    size_t end = text.size();
    while (end > i && iswspace(text[end - 1])) --end;
    if (i < end && text[i] == L'#') ++i;
    if (end - i != 6) return false;
    uint32_t rgb = 0;
    for (; i < end; ++i) {
        const int v = HexVal(text[i]);
        if (v < 0) return false;
        rgb = (rgb << 4) | (uint32_t)v;
    }
    *out = rgb;
    return true;
}

std::wstring FormatHexColor(uint32_t rgb) {
    wchar_t buf[16] = {};
    swprintf(buf, 16, L"#%06X", rgb & 0xFFFFFFu);
    return buf;
}
