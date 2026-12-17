#pragma once
#ifndef ZTPP_NO_SDL
#include "gamepad.hpp"

namespace input {
enum class Screen { Game, Map, Menu, PadMenu, Password, Fighter, Briefing, Other };
struct Controls {
    std::array<double, GA_COUNT> action{};
    bool stickMove = false;
    double operator[](GameAction a) const { return action[a]; }
};
class Router {
public:
    pad::Gamepad pad;
    // Menu commands share the keyboard handlers. Gameplay uses logical actions
    // directly so remapping one input device cannot affect the other.
    int action = -1, control = pad::Unbound;
    bool poll(SDL_Event& event, Screen screen, Uint32 now);
    bool direction(SDL_Scancode key) const;
    Controls sample(bool blocked, const Uint8* keys, bool mouseFire);
    void cancel();
private:
    int repeat = pad::Unbound;
    Uint32 nextRepeat = 0;
    Screen repeatScreen = Screen::Other;
    bool tappedFire = false;
    bool lastMoveWasStick = false;
};
}
#endif
