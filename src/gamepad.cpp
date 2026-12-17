#include "gamepad.hpp"
#ifndef ZTPP_NO_SDL
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace pad {
namespace {
constexpr int buttons = SDL_CONTROLLER_BUTTON_MAX;
static_assert(buttons <= LeftXMinus);
bool valid(int code) {
    return (code >= 0 && code < buttons) || (code >= LeftXMinus && code < ControlCount);
}
int swapped(int code) {
    return code >= LeftXMinus && code < LT ? code ^ 4 : code;
}
Layout detect(SDL_GameController* handle) {
#if SDL_VERSION_ATLEAST(2,0,12)
    switch (SDL_GameControllerGetType(handle)) {
        case SDL_CONTROLLER_TYPE_PS3: case SDL_CONTROLLER_TYPE_PS4:
#if SDL_VERSION_ATLEAST(2,0,14)
        case SDL_CONTROLLER_TYPE_PS5:
#endif
            return Layout::Playstation;
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
#if SDL_VERSION_ATLEAST(2,24,0)
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
#endif
            return Layout::Nintendo;
        default: break;
    }
#endif
    return Layout::Xbox;
}
}

std::string label(int code, Layout layout) {
    static const char* labels[] = {"A","B","X","Y","BACK","GUIDE","START","L3","R3",
        "LB","RB","D UP","D DOWN","D LEFT","D RIGHT","MISC","P1","P2","P3","P4","TOUCH"};
    static const char* ps[] = {"CROSS","CIRCLE","SQUARE","TRIANGLE","SHARE","PS","OPTIONS","L3","R3","L1","R1"};
    static const char* ns[] = {"B","A","Y","X","-","HOME","+","L3","R3","L","R"};
    static const char* axes[] = {"LS LEFT","LS RIGHT","LS UP","LS DOWN","RS LEFT","RS RIGHT","RS UP","RS DOWN","LT","RT"};
    if (!valid(code)) return "-";
    if (code == LT || code == RT) {
        if (layout == Layout::Playstation) return code == LT ? "L2" : "R2";
        if (layout == Layout::Nintendo) return code == LT ? "ZL" : "ZR";
    }
    if (code >= LeftXMinus) return axes[code-LeftXMinus];
    if (code <= 10 && layout == Layout::Playstation) return ps[code];
    if (code <= 10 && layout == Layout::Nintendo) return ns[code];
    return code < int(std::size(labels)) ? labels[code] : std::to_string(code);
}

Preset defaults(int index) {
    Preset p;
    p.classic = index == 1;
    p.binding = {LeftYMinus, LeftYPlus, LeftXMinus, LeftXPlus, RightXMinus, RightXPlus,
        RT, SDL_CONTROLLER_BUTTON_A, LT, SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
        SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_BACK,
        SDL_CONTROLLER_BUTTON_START, Unbound, Unbound};
    if (p.classic) {
        p.binding[GA_FORWARD] = SDL_CONTROLLER_BUTTON_DPAD_UP;
        p.binding[GA_BACK] = SDL_CONTROLLER_BUTTON_DPAD_DOWN;
        p.binding[GA_TURN_L] = SDL_CONTROLLER_BUTTON_DPAD_LEFT;
        p.binding[GA_TURN_R] = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
        p.binding[GA_STRAFE_L] = LT;
        p.binding[GA_STRAFE_R] = RT;
        p.binding[GA_FIRE] = SDL_CONTROLLER_BUTTON_B;
        p.binding[GA_CROUCH] = SDL_CONTROLLER_BUTTON_X;
    }
    return p;
}
int Preset::action(int code) const {
    if (valid(code))
        for (int i = 0; i < ActionCount; ++i)
            if (binding[i] == code) return i;
    return -1;
}
void Preset::assign(int a, int code) {
    if (a < 0 || a >= ActionCount || (!valid(code) && code != Unbound)) return;
    int other = action(code);
    if (other >= 0) binding[other] = binding[a];
    binding[a] = code;
}
void Preset::swapSticks() {
    swap = !swap;
    for (int& code : binding) code = swapped(code);
}

void Settings::load(const std::string& path) {
    *this = {};
    std::ifstream file(path);
    for (std::string line; std::getline(file, line); ) {
        auto sep = line.find('=');
        if (sep == std::string::npos) continue;
        auto key = line.substr(0, sep);
        std::istringstream input(line.substr(sep+1));
        if (key == "device") { input >> device; continue; }
        int v;
        if (!(input >> v)) continue;
        if (key == "enabled") enabled = v != 0;
        else if (key == "vibration") vibration = v != 0;
        else if (key == "strength") strength = std::clamp(v, 0, 100);
        else if (key == "preset") index = std::clamp(v, 0, 3);
        else if (key.size() > 2 && key[0] >= '0' && key[0] <= '3' && key[1] == '.') {
            Preset& p = presets[key[0]-'0'];
            key.erase(0, 2);
            if (key == "left_deadzone") p.leftDead = std::clamp(v, 0, 80);
            if (key == "right_deadzone") p.rightDead = std::clamp(v, 0, 80);
            if (key == "sensitivity") p.sensitivity = std::clamp(v, 5, 100);
            if (key == "classic") p.classic = v != 0;
            if (key == "quadratic") p.quadratic = v != 0;
            if (key == "swap") p.swap = v != 0;
            for (int i = 0; i < ActionCount; ++i)
                if (key == "bind" + std::to_string(i)) p.assign(i, v);
        }
    }
}
bool Settings::save(const std::string& path) const {
    std::ofstream out(path);
    out << "enabled=" << enabled << "\ndevice=" << device << "\npreset=" << index
        << "\nvibration=" << vibration << "\nstrength=" << strength << '\n';
    for (int n = 0; n < 4; ++n) {
        const auto& p = presets[n];
        out << n << ".classic=" << p.classic << '\n' << n << ".swap=" << p.swap << '\n'
            << n << ".quadratic=" << p.quadratic << '\n' << n << ".sensitivity=" << p.sensitivity << '\n'
            << n << ".left_deadzone=" << p.leftDead << '\n' << n << ".right_deadzone=" << p.rightDead << '\n';
        for (int i = 0; i < ActionCount; ++i) out << n << ".bind" << i << '=' << p.binding[i] << '\n';
    }
    out.close();
    return bool(out);
}

void Gamepad::start(const std::string& directory) {
    path = directory + "/ztpp_gamepad.ini";
    settings.load(path);
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) < 0) {
        SDL_Log("Gamepad: %s", SDL_GetError());
        return;
    }
    const std::string db = directory + "/gamecontrollerdb.txt";
    if (std::ifstream(db)) SDL_GameControllerAddMappingsFromFile(db.c_str());
    for (int i = 0; i < SDL_NumJoysticks(); ++i) add(i);
}
bool Gamepad::save() { return settings.save(path); }
void Gamepad::stop() {
    silence();
    for (auto& d : devices) SDL_GameControllerClose(d.handle);
    devices.clear();
    active = -1;
    clear();
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
}
void Gamepad::add(int index) {
    if (!SDL_IsGameController(index)) return;
    auto* handle = SDL_GameControllerOpen(index);
    if (!handle) return;
    auto* stick = SDL_GameControllerGetJoystick(handle);
    auto id = SDL_JoystickInstanceID(stick);
    for (const auto& d : devices) if (d.id == id) {
        SDL_GameControllerClose(handle);
        return;
    }
    char guid[33];
    SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(stick), guid, sizeof guid);
    std::string key = guid;
    for (int i = 2; std::any_of(devices.begin(), devices.end(),
            [&](const Device& d) { return d.key == key; }); ++i) key = std::string(guid) + "-" + std::to_string(i);
    const char* name = SDL_GameControllerName(handle);
    devices.push_back({handle, id, key, name ? name : "GAMEPAD"});
    select();
}
const Gamepad::Device* Gamepad::selected() const {
    for (const auto& d : devices) if (d.id == active) return &d;
    return nullptr;
}
bool Gamepad::connected() const { return selected() != nullptr; }
void Gamepad::clear() {
    levels.fill(0);
    pressed.fill(false);
}
void Gamepad::select() {
    const Device* next = nullptr;
    for (const auto& d : devices)
        if (settings.device.empty() || settings.device == d.key) { next = &d; break; }
    if (next && active == next->id) return;
    silence();
    clear();
    active = next ? next->id : -1;
    layout = next ? detect(next->handle) : Layout::Xbox;
}
void Gamepad::cycleDevice(int dir) {
    int pos = 0;
    for (int i = 0; i < int(devices.size()); ++i) if (devices[i].key == settings.device) pos = i + 1;
    const int count = int(devices.size()) + 1;
    pos = (pos + dir + count) % count;
    settings.device = pos ? devices[pos-1].key : "";
    select();
}
std::string Gamepad::deviceName() const {
    const Device* d = selected();
    if (!d) return {};
    return std::to_string(d - devices.data() + 1) + " " + d->name;
}
std::string Gamepad::name(int code) const { return label(code, layout); }

int Gamepad::event(const SDL_Event& ev) {
    disconnected = false;
    if (ev.type == SDL_CONTROLLERDEVICEADDED) add(ev.cdevice.which);
    if (ev.type == SDL_CONTROLLERDEVICEREMOVED) {
        for (auto it = devices.begin(); it != devices.end(); ++it) {
            if (it->id != ev.cdevice.which) continue;
            disconnected = settings.enabled && active == it->id;
            SDL_GameControllerClose(it->handle);
            devices.erase(it);
            select();
            break;
        }
    }
    if (ev.type == SDL_WINDOWEVENT) {
        if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) { focused = false; silence(); clear(); }
        if (ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) focused = true;
    }
    if (!focused || active < 0) return Unbound;
    if ((ev.type == SDL_CONTROLLERBUTTONDOWN || ev.type == SDL_CONTROLLERBUTTONUP) &&
        ev.cbutton.which == active && ev.cbutton.button < buttons) {
        int c = ev.cbutton.button;
        bool down = ev.type == SDL_CONTROLLERBUTTONDOWN;
        bool fresh = down && !pressed[c];
        levels[c] = pressed[c] = down;
        if (fresh) return c;
    }
    if (ev.type == SDL_CONTROLLERAXISMOTION && ev.caxis.which == active && ev.caxis.axis < 6) {
        const int axis = ev.caxis.axis;
        const double v = ev.caxis.value / (ev.caxis.value < 0 ? 32768.0 : 32767.0);
        const int first = axis < 4 ? LeftXMinus + axis * 2 : LT + axis - 4;
        int fresh = Unbound;
        for (int i = 0; i < (axis < 4 ? 2 : 1); ++i) {
            const int c = first + i;
            levels[c] = std::max(0., axis < 4 && !i ? -v : v);
            double threshold = axis >= 4 ? .35 : std::max(.55,
                .01 * (axis < 2 ? settings.current().leftDead : settings.current().rightDead) + .05);
            if (levels[c] >= threshold && !pressed[c]) { pressed[c] = true; fresh = c; }
            if (levels[c] < threshold - .15) pressed[c] = false;
        }
        return fresh;
    }
    return Unbound;
}
bool Gamepad::held(int c) const { return settings.enabled && valid(c) && pressed[c]; }
double Gamepad::raw(int c) const { return valid(c) ? levels[c] : 0; }
double Gamepad::value(int a) const {
    if (!settings.enabled || a < 0 || a >= ActionCount) return 0;
    const Preset& p = settings.current();
    int c = p.binding[a];
    if (c < LeftXMinus || c >= LT || p.classic || a > GA_TURN_R) return held(c) ? 1 : 0;
    const double dead = .01 * (c < RightXMinus ? p.leftDead : p.rightDead);
    double v = raw(c);
    if (v > 0 && a <= GA_STRAFE_R) {
        // Each stick is laid out as X-, X+, Y-, Y+. Pair only walking and
        // strafing on that stick, even if the player has remapped its axes.
        const int otherAxis = (c ^ 2) & ~1;
        const int other = raw(otherAxis) > 0 ? otherAxis : otherAxis + 1;
        const int action = p.action(other);
        const bool paired = a == GA_FORWARD || a == GA_BACK
            ? action == GA_STRAFE_L || action == GA_STRAFE_R
            : action == GA_FORWARD || action == GA_BACK;
        const double side = paired ? raw(other) : 0.;
        const double radius = std::hypot(v, side);
        // Leave fine movement untouched. Ramp from 80% to full speed at
        // 90% travel so a slightly uneven stick rim doesn't break stride.
        const double travel = std::min(1., radius + std::max(0., radius - .8));
        // Map the circular gate to the game's independent movement axes.
        v = travel * (v / std::max(v, side));
    }
    v = std::max(0., (v - dead) / (1. - dead));
    if (p.quadratic) v *= v;
    if (a == GA_TURN_L || a == GA_TURN_R) v *= p.sensitivity / 50.;
    return v;
}
bool Gamepad::rumble(int strength, unsigned ms) {
#if SDL_VERSION_ATLEAST(2,0,9)
    auto d = selected();
    if (d && settings.enabled && settings.vibration && settings.strength && focused) {
        Uint16 power = Uint16(65535 * std::clamp(strength, 0, 100) * settings.strength / 10000);
        return SDL_GameControllerRumble(d->handle, power, power, ms) == 0;
    }
#endif
    return false;
}
void Gamepad::silence() {
#if SDL_VERSION_ATLEAST(2,0,9)
    if (auto d = selected()) SDL_GameControllerRumble(d->handle, 0, 0, 0);
#endif
}
}
#endif
