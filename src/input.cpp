#include "input.hpp"
#ifndef ZTPP_NO_SDL
#include <algorithm>
namespace input {
namespace {
SDL_Scancode arrow(int c) {
    switch (c) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: case pad::LeftYMinus: return SDL_SCANCODE_UP;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: case pad::LeftYPlus: return SDL_SCANCODE_DOWN;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: case pad::LeftXMinus: return SDL_SCANCODE_LEFT;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: case pad::LeftXPlus: return SDL_SCANCODE_RIGHT;
        default: return SDL_SCANCODE_UNKNOWN;
    }
}
SDL_Scancode navigation(int c, Screen screen) {
    if (auto key = arrow(c)) return key;
    switch (c) {
        case SDL_CONTROLLER_BUTTON_A: return screen == Screen::Password ? SDL_SCANCODE_SPACE : SDL_SCANCODE_RETURN;
        case SDL_CONTROLLER_BUTTON_START: return screen == Screen::Menu ? SDL_SCANCODE_ESCAPE : SDL_SCANCODE_RETURN;
        case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: return SDL_SCANCODE_ESCAPE;
        case SDL_CONTROLLER_BUTTON_X:
            if (screen == Screen::Password) return SDL_SCANCODE_BACKSPACE;
            if (screen == Screen::Fighter) return SDL_SCANCODE_P;
            if (screen == Screen::PadMenu) return SDL_SCANCODE_DELETE;
            break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
            if (screen == Screen::Menu || screen == Screen::PadMenu) return SDL_SCANCODE_TAB;
            break;
    }
    return SDL_SCANCODE_UNKNOWN;
}
}
bool Router::direction(SDL_Scancode key) const {
    for (int c : {int(SDL_CONTROLLER_BUTTON_DPAD_UP), int(SDL_CONTROLLER_BUTTON_DPAD_DOWN),
                  int(SDL_CONTROLLER_BUTTON_DPAD_LEFT), int(SDL_CONTROLLER_BUTTON_DPAD_RIGHT),
                  int(pad::LeftYMinus), int(pad::LeftYPlus), int(pad::LeftXMinus), int(pad::LeftXPlus)})
        if (arrow(c) == key && pad.held(c)) return true;
    return false;
}
void Router::cancel() {
    tappedFire = false;
    repeat = pad::Unbound;
}
bool Router::poll(SDL_Event& event, Screen screen, Uint32 now) {
    action = -1;
    control = pad::Unbound;
    bool repeated = false;
    if (repeatScreen != screen) repeat = pad::Unbound;
    if (SDL_PollEvent(&event)) {
        control = pad.event(event);
        if (!pad.focused || pad.disconnected) cancel();
        if (!pad.held(repeat)) repeat = pad::Unbound;
        if (control < 0 || (!pad.settings.enabled && screen != Screen::PadMenu)) {
            control = pad::Unbound;
            return true;
        }
        const int mapped = pad.settings.current().action(control);
        if (screen == Screen::Game) {
            action = mapped;
            if (action == GA_FIRE) tappedFire = true;
            return true;
        }
        if (screen == Screen::Map && (mapped == GA_MAP || mapped == pad::Pause)) {
            action = mapped;
            return true;
        }
        if (arrow(control) && (screen == Screen::Menu || screen == Screen::PadMenu || screen == Screen::Password)) {
            repeat = control;
            repeatScreen = screen;
            nextRepeat = now + 350;
        }
    } else {
        if (repeat < 0 || !pad.held(repeat) || Sint32(now - nextRepeat) < 0) return false;
        control = repeat;
        repeated = true;
        nextRepeat = now + 100;
    }
    const auto key = navigation(control, screen);
    // Local dispatch only. Never inject events into SDL or its keyboard state.
    event = {};
    event.type = SDL_KEYDOWN;
    event.key.keysym.scancode = key;
    event.key.repeat = repeated;
    if (control == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) event.key.keysym.mod = KMOD_SHIFT;
    return true;
}
Controls Router::sample(bool blocked, const Uint8* keys, bool mouseFire) {
    Controls result;
    if (!blocked) {
        const auto& preset = pad.settings.current();
        bool stick = false, digital = false;
        for (int i = 0; i < GA_COUNT; ++i) {
            const int key = keyBind(i);
            const bool down = keys && key > 0 && key < SDL_NUM_SCANCODES && keys[key];
            result.action[i] = down ? 1. : pad.value(i);
            if (i <= GA_STRAFE_R && result.action[i] > 0) {
                const int code = preset.binding[i];
                if (!down && !preset.classic && code >= pad::LeftXMinus && code < pad::LT) stick = true;
                else digital = true;
            }
        }
        // Keep the last movement source through neutral for braking and landing.
        if (stick || digital) lastMoveWasStick = stick && !digital;
        if (mouseFire || tappedFire) result.action[GA_FIRE] = 1;
    }
    result.stickMove = lastMoveWasStick;
    tappedFire = false;
    return result;
}
}
#endif
