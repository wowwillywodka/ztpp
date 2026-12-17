// ztpp — src/render/background_fx.hpp: РАНТАЙМ-хелперы фона (скролл по камере, градиент пол/потолок,
// активная панорама). Декод панорам — в src/rom/background.hpp. Функции горячие (на колонку кадра)
// либо синглтоны → остаются inline в заголовке.
#pragma once
#include "background.hpp"   // Panorama (декодер-слой)
#include <cstdint>
#include <cmath>

// ── ГРАДИЕНТ ПОЛА/ПОТОЛКА (скайбокс-иллюзия) ────────────────────────────────
// ZT рендерит пол/потолок ПО-КОЛОНОЧНО как градиент-backdrop за стенами (дизасм d2d6/d40a:
// потолок над спаном стены, пол под, из буфера-градиента). Имитируем вертикальным градиентом:
// тёмный потолок (верх) → светлая «дымка» к горизонту (середина) → тёмный пол (низ).
// Модуляция яркости по env (0 Bright..4 Black). y∈[0,H), horizon обычно H/2.
inline uint32_t bgGradient(int envMode, int y, int horizon, int H) {
    double t = (double)y / (H > 0 ? H : 1);            // 0 верх .. 1 низ
    double hz = (H > 0) ? (double)horizon / H : 0.5;   // позиция горизонта
    auto mix = [](double a, double b, double k) { return a + (b - a) * k; };
    double topR = 6,  topG = 16, topB = 44;            // потолок (тёмно-синий)
    double horR = 92, horG = 124, horB = 170;          // горизонт (светлая дымка)
    double botR = 26, botG = 20, botB = 14;            // пол (тёмный тёплый)
    double r, g, b;
    if (t < hz) { double k = (hz > 0) ? t / hz : 0;          r = mix(topR, horR, k); g = mix(topG, horG, k); b = mix(topB, horB, k); }
    else        { double k = (hz < 1) ? (t - hz) / (1 - hz) : 0; r = mix(horR, botR, k); g = mix(horG, botG, k); b = mix(horB, botB, k); }
    double m = 1.0; bool gray = false;
    switch (envMode) {
        case 0: m = 1.00; break;          // Bright
        case 1: m = 0.60; break;          // Dim
        case 2: m = 0.85; gray = true; break; // Haze (к серому)
        case 4: m = 0.16; break;          // Black
        default: m = 1.00; break;
    }
    if (gray) { double avg = (r + g + b) / 3.0; r = mix(r, avg, 0.5); g = mix(g, avg, 0.5); b = mix(b, avg, 0.5); }
    r *= m; g *= m; b *= m;
    return 0xFF000000u | ((int)r << 16) | ((int)g << 8) | (int)b;
}

// Активный фон для рендера (null = нет). Ставит main по уровню.
inline const Panorama*& activeBg() { static const Panorama* p = nullptr; return p; }
// Прозрачность тексель-0 → фон активна (env3 + есть фон). Ставит renderFaithful для faDrawSeg.
inline bool& bgSkyTransp() { static bool v = false; return v; }

// BZT June keeps the visual state loaded by 1D12 separately from the logical
// map floor.  BA8A2 (the episode-3 train transfer) only swaps map/window
// state: it never calls 1D12, so the old gradient/CLUT state remains active.
// Plan A's vertical offset is similarly written only from the hscroll-change
// branch at 145E..1526.  Keeping both latches here avoids making either
// behaviour depend on how often the host redraws a frame.
struct JuneVisualState {
    bool active = false;
    int envMode = 0;          // last environment passed to 1D12
    int planAFloor = 0;       // floor used by the last Plan-A scroll write
    int hscrollStamp = -1;    // exact word compared with -$71D6
    int planAXOffset = 0;     // compensates a train-induced camera turn
    bool trainFloorLocked = false;
};

inline JuneVisualState& juneVisualState() { static JuneVisualState s; return s; }

inline void resetJuneVisualState(bool active, int envMode, int floor, int hscrollStamp) {
    JuneVisualState& s = juneVisualState();
    s.active = active;
    s.envMode = envMode;
    s.planAFloor = floor;
    s.hscrollStamp = hscrollStamp;
    s.planAXOffset = 0;
    s.trainFloorLocked = false;
}

// Used by ordinary level changes, whose AB00 path does call 1D12.
inline void setJuneVisualEnv(int envMode) {
    JuneVisualState& s = juneVisualState();
    if (s.active) s.envMode = envMode;
}

inline int juneVisualEnv(int fallback) {
    const JuneVisualState& s = juneVisualState();
    return s.active ? s.envMode : fallback;
}

// 145E derives a horizontal scroll word and only then enters 14C2/1526,
// where it also writes floor*4 + cabin/32 - 0x20.  `stamp` is calculated in
// the game-tick loop, never while rendering.
inline void tickJunePlanAScroll(int floor, int hscrollStamp) {
    JuneVisualState& s = juneVisualState();
    if (!s.active) return;
    if (s.hscrollStamp == hscrollStamp) return;
    s.hscrollStamp = hscrollStamp;
    if (s.trainFloorLocked) return;
    s.planAFloor = floor;
}

// BA8A2 is a special transfer path.  It changes the player/map coordinates,
// but Plan A deliberately stays fixed during the train ride.  BAA3E can turn
// the player; compensate that new hscroll word in source space as well, so
// the panorama does not visibly jump horizontally or vertically.  Its height
// stays locked until a full level load resets this state.
inline void holdJunePlanAScroll(int hscrollStamp) {
    JuneVisualState& s = juneVisualState();
    if (!s.active) return;
    if (s.hscrollStamp >= 0)
        s.planAXOffset = (s.planAXOffset + hscrollStamp - s.hscrollStamp) & 0x3FF;
    s.hscrollStamp = hscrollStamp;
    s.trainFloorLocked = true;
}

inline int junePlanAFloor(int fallback) {
    const JuneVisualState& s = juneVisualState();
    return s.active ? s.planAFloor : fallback;
}

inline int junePlanAXOffset() { return juneVisualState().active ? juneVisualState().planAXOffset : 0; }

// BZT June, episode 1 only (sub_1040 13CE..1484): its Plan A receives a
// separate slow horizontal drift and a VSRAM bob.  These are game-tick state,
// not render-frame state: advancing them while rendering would make their
// speed depend on the presentation frame rate.
struct JuneBgMotion {
    bool active = false;
    int divider = 0;          // $542E, update once per three game ticks
    int drift = 0;            // $5434, hscroll addition (0..1023)
    int nextVScroll = -31;    // $5432, value used by the next VSRAM update
    int shownVScroll = -31;   // value last written to VSRAM
    int vStep = 1;            // $5430, reverses at -30 / -34
};

inline JuneBgMotion& juneBgMotion() { static JuneBgMotion s; return s; }

inline void resetJuneBgMotion(bool active) {
    JuneBgMotion& s = juneBgMotion();
    s = {};
    s.active = active;
    s.nextVScroll = s.shownVScroll = -31;  // initialization at 0x1110: $FFE1
    s.vStep = 1;
}

inline void tickJuneBgMotion() {
    JuneBgMotion& s = juneBgMotion();
    if (!s.active || ++s.divider != 3) return;
    s.divider = 0;
    s.drift = (s.drift + 1) & 0x3FF;
    s.shownVScroll = s.nextVScroll;       // VDP receives $5432 before it is changed
    s.nextVScroll += s.vStep;
    if (s.nextVScroll == -30 || s.nextVScroll == -34) s.vStep = -s.vStep;
}

struct Camera;

// Plane A coordinates at the top left of the 256 x 80 viewport.
struct PanoramaView {
    double left, top;
    bool night = false;
    PanoramaView(const Camera& camera);
    uint32_t sample(const Panorama& image, int x, int width, int y, int halfHeight) const {
        const double u = left + x * 256.0 / width;
        const double v = top + (halfHeight > 0 ? y * 40.0 / halfHeight : 0.0);
        return image.sample(int(std::floor(u)), int(v), night);
    }
};
