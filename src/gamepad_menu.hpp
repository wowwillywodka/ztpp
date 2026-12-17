#pragma once
#ifndef ZTPP_NO_SDL
#include "gamepad.hpp"
#include "ui.hpp"

namespace pad {
class Menu {
public:
    explicit Menu(Gamepad& gamepad);
    void reset();
    MenuAction key(SDL_Scancode key, int control, bool repeat, bool shift, Uint32 now);
    MenuAction mouse(int x, int y, bool click, Uint32 now);
    void draw(FB& fb, Uint32 now);
    std::string hints(bool pages) const;
    bool capturing() const;
private:
    enum Page { General, Mapping, Sticks, Test };
    Gamepad& pad;
    Page page = General;
    int row = 0, pending = Unbound;
    bool binding = false, resetting = false;
    Uint32 deadline = 0;
    std::string status;
    void change();
    void back();
    int count() const;
    MenuAction activate(int direction, Uint32 now);
    Rect bounds(int i) const;
};
}
#endif
