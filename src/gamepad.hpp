#pragma once
#ifndef ZTPP_NO_SDL
#include "keybind.hpp"
#include <SDL.h>
#include <array>
#include <string>
#include <vector>

namespace pad {
enum ExtraAction { Pause = GA_COUNT, QuickSave, QuickLoad, ActionCount };
// Button IDs match SDL2. Axis directions have stable IDs independent of SDL's button count.
enum Control {
    Unbound = -1, LeftXMinus = 32, LeftXPlus, LeftYMinus, LeftYPlus,
    RightXMinus, RightXPlus, RightYMinus, RightYPlus, LT, RT, ControlCount
};
enum class Layout { Xbox, Playstation, Nintendo };
struct Preset {
    std::array<int, ActionCount> binding;
    bool classic = false, quadratic = false, swap = false;
    int leftDead = 15, rightDead = 15, sensitivity = 50;
    int action(int code) const;
    void assign(int action, int code);
    void swapSticks();
};
Preset defaults(int index);
struct Settings {
    bool enabled = true, vibration = true;
    int strength = 70, index = 0;
    std::string device;
    std::array<Preset, 4> presets = {defaults(0), defaults(1), defaults(2), defaults(3)};
    Preset& current() { return presets[index]; }
    const Preset& current() const { return presets[index]; }
    void load(const std::string& path);
    bool save(const std::string& path) const;
};
std::string label(int code, Layout layout);

class Gamepad {
public:
    Settings settings;
    void start(const std::string& directory);
    void stop();
    bool save();
    bool connected() const;
    void cycleDevice(int direction);
    std::string deviceName() const;
    std::string name(int code) const;
    // Returns a control only on a fresh press, with hysteresis for axes.
    int event(const SDL_Event& ev);
    bool disconnected = false;
    bool focused = true;
    bool held(int control) const;
    double raw(int control) const;
    double value(int action) const;
    bool rumble(int strength, unsigned ms);
    void silence();
private:
    struct Device {
        SDL_GameController* handle;
        SDL_JoystickID id;
        std::string key, name;
    };
    std::vector<Device> devices;
    SDL_JoystickID active = -1;
    Layout layout = Layout::Xbox;
    std::string path;
    std::array<bool, ControlCount> pressed{};
    std::array<double, ControlCount> levels{};
    const Device* selected() const;
    void add(int index);
    void select();
    void clear();
};
}
#endif
