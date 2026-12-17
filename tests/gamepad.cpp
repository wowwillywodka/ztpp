#undef NDEBUG
#define SDL_MAIN_HANDLED
#include "input.hpp"
#include "gamepad_menu.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cmath>

using namespace pad;
using input::Screen;

static void settingsTest(const std::string& path) {
    Settings s;
    assert(s.enabled && s.vibration && s.index == 0 && s.strength == 70);
    assert(s.presets[1].classic && !s.current().classic);
    assert(s.current().action(Unbound) == -1);
    s.current().assign(GA_FIRE, SDL_CONTROLLER_BUTTON_A);
    assert(s.current().binding[GA_JUMP] == RT);
    s.current().assign(GA_FIRE, Unbound);
    s.current().assign(QuickSave, RightYMinus);
    s.current().swapSticks();
    assert(s.current().binding[GA_FORWARD] == RightYMinus);
    assert(s.current().binding[QuickSave] == LeftYMinus);
    assert(s.presets[2].binding[GA_FIRE] == RT);
    s.current().quadratic = true;
    s.index = 3;
    s.device = "test-2";
    assert(s.save(path));
    Settings t;
    t.load(path);
    assert(t.index == 3 && t.device == s.device);
    assert(t.presets[0].swap && t.presets[0].quadratic);
    for (int i = 0; i < 4; ++i) assert(s.presets[i].binding == t.presets[i].binding);
    std::ofstream(path) << "preset=999\n3.bind1=-55\n3.left_deadzone=101\n3.sensitivity=-1\n";
    t.load(path);
    assert(t.index == 3 && t.current().binding[1] == LeftYPlus);
    assert(t.current().leftDead == 80 && t.current().sensitivity == 5);
    assert(label(RT, Layout::Playstation) == "R2" && label(RT, Layout::Nintendo) == "ZR");
    assert(label(SDL_CONTROLLER_BUTTON_A, Layout::Nintendo) == "B");
    std::filesystem::remove(path);
}

#if SDL_VERSION_ATLEAST(2,0,14)
static Uint16 rumblePower;
static int SDLCALL rumble(void*, Uint16 low, Uint16 high) {
    assert(low == high);
    rumblePower = low;
    // sdl2-compat forwards the virtual device callback to SDL3 (boolean success).
#if SDL_VERSION_ATLEAST(2,32,50)
    return 1;
#else
    return 0;
#endif
}
static int attach() {
#if SDL_VERSION_ATLEAST(2,24,0)
    SDL_VirtualJoystickDesc desc{};
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = SDL_CONTROLLER_AXIS_MAX;
    desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
    desc.name = "ZT test controller";
    desc.Rumble = rumble;
    return SDL_JoystickAttachVirtualEx(&desc);
#else
    return SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 0);
#endif
}
static void virtualTest(const std::string& directory) {
    input::Router input;
    auto& gp = input.pad;
    gp.start(directory);
    const int first = attach();
    assert(first >= 0);
    auto* joy = SDL_JoystickOpen(first);
    assert(joy);
    int actions = 0, last = -1, presses = 0;
    SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
    bool lost = false;
    auto poll = [&](Screen screen = Screen::Game, Uint32 now = 0) {
        SDL_JoystickUpdate();
        SDL_Event e;
        while (input.poll(e, screen, now)) {
            if (input.action >= 0) { ++actions; last = input.action; }
            if (e.type == SDL_KEYDOWN) { ++presses; key = e.key.keysym.scancode; }
            if (gp.disconnected) lost = true;
        }
    };
    poll();
    // Explicitly target the virtual controller even if physical pads are present.
    for (int i = 0; i <= SDL_NumJoysticks(); ++i) {
        gp.cycleDevice(1);
        if (!gp.settings.device.empty() && gp.deviceName().find("ZT test") != std::string::npos) break;
    }
    assert(gp.connected());
    auto axis = [&](int id, int value) {
        assert(SDL_JoystickSetVirtualAxis(joy, id, value) == 0);
        poll();
    };
    auto button = [&](int id, int value, Screen screen = Screen::Game) {
        assert(SDL_JoystickSetVirtualButton(joy, id, value) == 0);
        poll(screen);
    };
    axis(SDL_CONTROLLER_AXIS_LEFTY, -3000);
    assert(gp.value(GA_FORWARD) == 0);
    axis(SDL_CONTROLLER_AXIS_LEFTY, -16384);
    double half = gp.value(GA_FORWARD);
    assert(half > .40 && half < .42);
    gp.settings.current().quadratic = true;
    assert(std::abs(gp.value(GA_FORWARD) - half*half) < .001);
    gp.settings.current().quadratic = false;
    // Sweep a round stick gate. Forward+strafe should match the digital
    // controls at 45 degrees, without losing fine control near the centre.
    auto& preset = gp.settings.current();
    for (bool swap : {false, true}) {
        if (swap) preset.swapSticks();
        const int x = swap ? SDL_CONTROLLER_AXIS_RIGHTX : SDL_CONTROLLER_AXIS_LEFTX;
        const int y = swap ? SDL_CONTROLLER_AXIS_RIGHTY : SDL_CONTROLLER_AXIS_LEFTY;
        for (bool quadratic : {false, true}) {
            preset.quadratic = quadratic;
            for (int sign : {-1, 1}) {
                const auto side = sign < 0 ? GA_STRAFE_L : GA_STRAFE_R;
                for (int degrees = 0; degrees <= 90; degrees += 5) {
                    const double angle = degrees * std::acos(-1.) / 180.;
                    axis(x, sign * int(std::lround(32767 * std::sin(angle))));
                    axis(y, -int(std::lround(32767 * std::cos(angle))));
                    const auto held = input.sample(false, nullptr, false);
                    assert(held.stickMove);
                    assert(held[GA_FORWARD] <= 1 && held[side] <= 1);
                    if (degrees <= 45) assert(held[GA_FORWARD] > .999);
                    if (degrees >= 45) assert(held[side] > .999);
                }
                // The physical rim can fall short of SDL's maximum axis values.
                axis(x, sign * 21000);
                axis(y, -21000);
                const auto rim = input.sample(false, nullptr, false);
                assert(rim[GA_FORWARD] > .999 && rim[side] > .999);
                axis(x, sign * 11585);
                axis(y, 11585);
                const auto slow = input.sample(false, nullptr, false);
                assert(std::abs(slow[GA_BACK] - (quadratic ? half*half : half)) < .001);
                assert(std::abs(slow[side] - slow[GA_BACK]) < .001);
            }
        }
        preset.quadratic = false;
        axis(x, 0);
        axis(y, 0);
        assert(input.sample(false, nullptr, false).stickMove);
        if (swap) preset.swapSticks();
    }
    // A turn assigned to the other axis must not accelerate walking.
    preset.assign(GA_TURN_R, LeftXPlus);
    axis(SDL_CONTROLLER_AXIS_LEFTX, 16384);
    axis(SDL_CONTROLLER_AXIS_LEFTY, -16384);
    assert(std::abs(gp.value(GA_FORWARD) - half) < .001);
    assert(std::abs(gp.value(GA_TURN_R) - half) < .001);
    preset.assign(GA_STRAFE_R, LeftXPlus);
    axis(SDL_CONTROLLER_AXIS_LEFTX, 0);
    axis(SDL_CONTROLLER_AXIS_LEFTY, -32768);
    assert(gp.value(GA_FORWARD) == 1);
    keyBind(GA_BACK) = SDL_SCANCODE_S;
    Uint8 keys[SDL_NUM_SCANCODES]{};
    keys[SDL_SCANCODE_S] = 1;
    auto sample = input.sample(false, keys, true);
    assert(sample[GA_BACK] && sample[GA_FORWARD] && sample[GA_FIRE]);
    assert(!sample.stickMove);
    assert(!input.sample(true, keys, true)[GA_FORWARD]);
    axis(SDL_CONTROLLER_AXIS_LEFTY, 0);
    assert(!input.sample(false, nullptr, false).stickMove);
    preset.classic = true;
    axis(SDL_CONTROLLER_AXIS_LEFTX, 32767);
    const auto classic = input.sample(false, nullptr, false);
    assert(classic[GA_STRAFE_R] && !classic.stickMove);
    axis(SDL_CONTROLLER_AXIS_LEFTX, 0);
    preset.classic = false;
    axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
    axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 32767);
    assert(gp.held(RT));
    axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
    assert(!gp.held(RT) && input.sample(false, nullptr, false)[GA_FIRE]);
    assert(!input.sample(false, nullptr, false)[GA_FIRE]);
    for (int fps : {12, 15, 30, 60}) {
        actions = 0;
        button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 1);
        for (int n = 0; n < fps; ++n) poll(Screen::Game, 1000*n/fps);
        button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 0);
        assert(actions == 1 && last == GA_WEAP_NEXT);
    }
    button(SDL_CONTROLLER_BUTTON_DPAD_DOWN, 1, Screen::Menu);
    assert(presses == 1 && key == SDL_SCANCODE_DOWN);
    poll(Screen::Menu, 349); assert(presses == 1);
    poll(Screen::Menu, 350); assert(presses == 2);
    poll(Screen::Menu, 451); assert(presses == 3);
    button(SDL_CONTROLLER_BUTTON_DPAD_DOWN, 0, Screen::Menu);
    button(SDL_CONTROLLER_BUTTON_A, 1, Screen::Password);
    assert(key == SDL_SCANCODE_SPACE);
    button(SDL_CONTROLLER_BUTTON_A, 0);
    button(SDL_CONTROLLER_BUTTON_START, 1);
    assert(last == Pause);
    button(SDL_CONTROLLER_BUTTON_START, 0);
    button(SDL_CONTROLLER_BUTTON_BACK, 1, Screen::Map);
    assert(last == GA_MAP);
    button(SDL_CONTROLLER_BUTTON_BACK, 0);
    gp.settings.enabled = false;
    actions = 0;
    button(SDL_CONTROLLER_BUTTON_A, 1);
    assert(!actions && !gp.value(GA_JUMP));
    button(SDL_CONTROLLER_BUTTON_A, 0);
    gp.settings.enabled = true;
#if SDL_VERSION_ATLEAST(2,24,0)
    assert(gp.rumble(100, 100) && rumblePower == 45874);
    gp.silence();
    assert(!rumblePower);
#endif
    Menu menu(gp);
    FB fb;
    auto press = [&](SDL_Scancode key, int code = -1) { return menu.key(key, code, false, false, 0); };
    assert(press(SDL_SCANCODE_LEFT) == MA_PREV_PAGE);
    for (int i = 0; i < 5; ++i) press(SDL_SCANCODE_DOWN);
    press(SDL_SCANCODE_RETURN);
    menu.draw(fb, 0);
    press(SDL_SCANCODE_RETURN);
    assert(menu.capturing());
    press(SDL_SCANCODE_UNKNOWN, RT);
    assert(menu.capturing() && gp.settings.current().binding[GA_FIRE] == RT);
    press(SDL_SCANCODE_UNKNOWN, RT);
    assert(!menu.capturing() && gp.settings.current().binding[GA_FIRE] == LeftYMinus);
    press(SDL_SCANCODE_RETURN);
    menu.draw(fb, 11000);
    assert(!menu.capturing());
    press(SDL_SCANCODE_ESCAPE);
    press(SDL_SCANCODE_DOWN);
    press(SDL_SCANCODE_RETURN);
    press(SDL_SCANCODE_LEFT);
    assert(gp.settings.current().leftDead == 14);
    menu.draw(fb, 0);
    press(SDL_SCANCODE_ESCAPE);
    for (int i = 0; i < 3; ++i) press(SDL_SCANCODE_DOWN);
    press(SDL_SCANCODE_RETURN);
    menu.draw(fb, 0);
    const int second = attach();
    assert(second >= 0);
    poll();
    assert(!lost && gp.connected());
    assert(SDL_JoystickDetachVirtual(second) == 0);
    poll();
    assert(!lost && gp.connected());
    button(SDL_CONTROLLER_BUTTON_A, 1);
    assert(gp.held(SDL_CONTROLLER_BUTTON_A));
    SDL_JoystickClose(joy);
    assert(SDL_JoystickDetachVirtual(first) == 0);
    poll();
    assert(lost && !gp.held(SDL_CONTROLLER_BUTTON_A) && !gp.connected());
    gp.stop();
}
#endif

int main() {
    SDL_SetMainReady();
    assert(SDL_Init(SDL_INIT_EVENTS) == 0);
    const auto dir = std::filesystem::temp_directory_path() / ("ztpp-pad-" + std::to_string(SDL_GetPerformanceCounter()));
    assert(std::filesystem::create_directory(dir));
    auto path = (dir / "ztpp_gamepad.ini").string();
    settingsTest(path);
#if SDL_VERSION_ATLEAST(2,0,14)
    virtualTest(dir.string());
#endif
    std::filesystem::remove(path);
    std::filesystem::remove(dir);
    SDL_Quit();
}
