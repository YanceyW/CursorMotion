#pragma once
#include <cstdint>
#include <string>

enum class TrailStyle : int {
    Flow = 0,
    Ribbon,
    Stardust,
    Firework,
    Bubble,
    Afterimage,
    Arc,
    Firefly,
    Petal,
    Confetti,
    Frost,
    Count
};

enum class GlowStyle : int {
    Soft = 0,
    Pulse,
    Starlight,
    Aurora,
    Corona,
    Orbit,
    Wave,
    Hex,
    Count
};

enum class ClickStyle : int {
    Classic = 0,
    Starlight,
    Firework,
    Bubble,
    Sonar,
    Petal,
    Confetti,
    Frost,
    Heart,
    Count
};

enum class FocusStyle : int {
    DoubleRing = 0,
    Starlight,
    Crosshair,
    Radar,
    Starburst,
    Ripple,
    Count
};

enum class DragStyle : int {
    Ghost = 0,
    Stardust,
    Spark,
    Bubble,
    Ribbon,
    Tether,
    Count
};

enum class ScrollStyle : int {
    Capsule = 0,
    Dial,
    Arrows,
    MiniWheel,
    SegBar,
    Count
};

inline constexpr int kDefaultTrailStyle = 0;
inline constexpr int kDefaultGlowStyle = (int)GlowStyle::Orbit;
inline constexpr int kDefaultClickStyle = (int)ClickStyle::Firework;
inline constexpr int kDefaultFocusStyle = (int)FocusStyle::Starlight;
inline constexpr int kDefaultDragStyle = (int)DragStyle::Tether;
inline constexpr int kDefaultScrollStyle = (int)ScrollStyle::Dial;

enum class FocusSensitivity : int {
    Low = 0,
    Normal,
    High,
    Count
};

enum class EffectIntensity : int {
    Gentle = 0,
    Standard,
    Bold,
    Count
};

struct EffectChoice {
    const wchar_t* name;
    const wchar_t* desc;
};

inline constexpr EffectChoice kTrailChoices[] = {
    {L"流光", L"沿指针划出柔和的双色光轨"},
    {L"丝带", L"宽窄交叠的渐变柔带"},
    {L"星屑", L"一路洒下会闪烁的小星星"},
    {L"烟花", L"越飘越慢的细碎火花"},
    {L"气泡", L"轻轻上浮后破裂的小气泡"},
    {L"残影", L"依次淡出的光标轮廓"},
    {L"电弧", L"带闪烁光晕的跳跃电弧"},
    {L"萤火", L"缓缓游走的柔光小点"},
    {L"花瓣", L"旋转飘落的小花瓣"},
    {L"彩屑", L"飞舞散落的彩色纸屑"},
    {L"冰晶", L"旋转轻飘的六角雪花"},
};
inline constexpr int kTrailStyleCount = (int)(sizeof(kTrailChoices) / sizeof(kTrailChoices[0]));

inline constexpr EffectChoice kGlowChoices[] = {
    {L"柔光", L"跟着鼠标的柔和光晕，移动越快越亮"},
    {L"脉冲", L"一圈圈轻轻扩散的光环"},
    {L"星环", L"光晕周围环绕闪烁的小星星"},
    {L"极光", L"两种颜色的柔光缓慢交替"},
    {L"日冕", L"像小太阳一样散开的柔和光芒"},
    {L"星轨", L"发光星点沿椭圆轨道缓缓绕行"},
    {L"光波", L"水波般向外扩散的几圈柔光"},
    {L"六边环", L"缓缓旋转的六边形光环与光点"},
};
inline constexpr int kGlowStyleCount = (int)(sizeof(kGlowChoices) / sizeof(kGlowChoices[0]));

inline constexpr EffectChoice kClickChoices[] = {
    {L"经典", L"按压回弹、涟漪与按住光环"},
    {L"星光", L"闪亮的小星星向四周散开"},
    {L"烟花", L"点击时绽放的迷你烟花"},
    {L"气泡", L"点击时散开的小气泡"},
    {L"声波", L"一圈圈快速扩散的声波"},
    {L"花瓣", L"旋转飘散的小花瓣"},
    {L"彩屑", L"喷出后落下的小彩屑"},
    {L"冰晶", L"四散飞舞的六角雪花"},
    {L"爱心", L"轻轻上浮的小爱心"},
};
inline constexpr int kClickStyleCount = (int)(sizeof(kClickChoices) / sizeof(kClickChoices[0]));

inline constexpr EffectChoice kFocusChoices[] = {
    {L"双环", L"双环、刻度与中心柔光"},
    {L"星环", L"主环与内环上闪烁的小星星"},
    {L"准星", L"四角括弧与中心小圆环"},
    {L"雷达", L"旋转扫描的雷达扇区"},
    {L"星芒", L"中心大星芒与环绕小星"},
    {L"涟漪", L"循环扩散的聚焦光环"},
};
inline constexpr int kFocusStyleCount = (int)(sizeof(kFocusChoices) / sizeof(kFocusChoices[0]));

inline constexpr EffectChoice kDragChoices[] = {
    {L"残影", L"延迟跟随并淡出的光标残影"},
    {L"星屑", L"拖动时洒落闪烁的小星星"},
    {L"火花", L"拖动时甩出的细小火花"},
    {L"气泡", L"拖动时冒出并上浮的小气泡"},
    {L"丝带", L"跟在光标后的双色柔带"},
    {L"牵引线", L"连接真实与延迟光标的柔光细线"},
};
inline constexpr int kDragStyleCount = (int)(sizeof(kDragChoices) / sizeof(kDragChoices[0]));

inline constexpr EffectChoice kScrollChoices[] = {
    {L"胶囊", L"圆角胶囊内显示方向与档数"},
    {L"圆环", L"圆环内箭头指示滚动方向"},
    {L"纯箭头", L"直接显示带柔光的独立箭头"},
    {L"迷你滚轮", L"小滚轮图标与点亮刻度"},
    {L"分段条", L"分段条填充显示档数与方向"},
};
inline constexpr int kScrollStyleCount = (int)(sizeof(kScrollChoices) / sizeof(kScrollChoices[0]));

inline constexpr EffectChoice kSensitivityChoices[] = {
    {L"低（推荐）", L"需要更明显、更完整的晃动才会触发"},
    {L"标准", L"平衡触发难度与速度"},
    {L"高", L"较短、较轻的晃动即可触发"},
};
inline constexpr int kSensitivityCount = (int)(sizeof(kSensitivityChoices) / sizeof(kSensitivityChoices[0]));

inline constexpr EffectChoice kIntensityChoices[] = {
    {L"轻", L"更克制的透明度与粒子数量"},
    {L"标准", L"默认观感"},
    {L"强", L"更醒目的透明度与少量额外粒子"},
};
inline constexpr int kIntensityCount = (int)(sizeof(kIntensityChoices) / sizeof(kIntensityChoices[0]));

const EffectChoice* TrailChoice(int id);
const EffectChoice* GlowChoice(int id);
const EffectChoice* ClickChoice(int id);
const EffectChoice* FocusChoice(int id);
const EffectChoice* DragChoice(int id);
const EffectChoice* ScrollChoice(int id);
const EffectChoice* SensitivityChoice(int id);
const EffectChoice* IntensityChoice(int id);

bool ParseHexColor(const std::wstring& text, uint32_t* out);
std::wstring FormatHexColor(uint32_t rgb);

inline int ClampStyle(int v, int count, int fallback = 0) {
    return (v >= 0 && v < count) ? v : fallback;
}
