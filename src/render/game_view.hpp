#pragma once

#include "framebuffer.hpp"
#include "shading.hpp"

struct Camera;
struct Level;
struct MetaCache;
struct Palette;

// Stable IDs are stored in each ROM profile, independently of borderless fullscreen.
enum class GameView { Classic = 0, RealGecko = 1, Customizable = 2 };

namespace gameview {

// Presentation dimensions are independent of the ROM's projection and game ticks.
struct Radar {
    int x,y,size,opacity; // square including trim, opacity in 0..256
};
struct Layout {
    int width, height, panelTop;
    int sceneWidth, sceneHeight;
    double hudScale;
    int halfAngle;
    bool custom = false;
    double fx = 256, fy = 128;
    Radar radar() const;
};

Layout layoutFor(GameView view, int outputWidth, int outputHeight);

struct Output {
    Layout layout{};
    uint32_t cockpitFlash = 0; // Current ARGB colour of the ROM's cockpit background.
    FB scene{0,0}, frame{0,0};
    std::vector<double> depth;
    void resize(Layout next);
    void drawWorld(const Camera&, const Level&, const Palette&, MetaCache&, int env, Style style = {});
    void compose(const FB& hud, int left, int top);
};

} // namespace gameview
