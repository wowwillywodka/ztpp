#include "gamepad_menu.hpp"
#ifndef ZTPP_NO_SDL
#include "language.hpp"
#include <algorithm>
#include <cmath>

namespace pad {
namespace {
using uiLang::tr;
constexpr int backRow = 11;
const char* titles[] = {"GAMEPAD", "BUTTON MAPPING", "STICKS", "GAMEPAD TEST"};
const char* general[] = {"OPTIONS:", "GAMEPAD", "DEVICE", "PRESET", "MODE", "BUTTON MAPPING",
                         "STICKS", "VIBRATION", "STRENGTH", "GAMEPAD TEST", "RESET PRESET", "BACK"};
const char* sticks[] = {"LEFT DEADZONE", "RIGHT DEADZONE", "TURN SENS.", "RESPONSE", "SWAP STICKS", "BACK"};
const char* actions[] = {"FORWARD", "BACK", "STRAFE L", "STRAFE R", "TURN L", "TURN R", "FIRE", "JUMP",
                         "CROUCH", "PREV WPN", "NEXT WPN", "MAP", "PAUSE", "QUICK SAVE", "QUICK LOAD", "BACK"};
const char* presets[] = {"MODERN", "CLASSIC", "CUSTOM 1", "CUSTOM 2"};
std::string percent(int v) { return std::to_string(v) + "%"; }
std::string toggle(bool value) { return tr(value ? "ON" : "OFF"); }
std::string choice(const std::string& value) { return "< " + value + " >"; }
void center(FB& fb, int y, std::string text, int scale = 1) {
    const int k = menu::K();
    while (text.size() && menuTextWidth(text.c_str(), scale*k) > 608*k) {
        while (!text.empty() && (text.back() & 0xc0) == 0x80) text.pop_back();
        if (!text.empty()) text.pop_back();
    }
    drawMenuText(fb, (FBW-menuTextWidth(text.c_str(), scale*k))/2, menu::RY(y), text.c_str(), scale*k);
}
}

Menu::Menu(Gamepad& gamepad) : pad(gamepad) {}
void Menu::reset() {
    page = General;
    row = 0;
    binding = resetting = false;
    pending = Unbound;
    status.clear();
}
bool Menu::capturing() const { return binding; }
void Menu::change() {
    if (!pad.settings.enabled || !pad.settings.vibration) pad.silence();
    status = pad.save() ? "" : tr("SAVE FAILED");
}
void Menu::back() {
    row = page == Mapping ? 5 : page == Sticks ? 6 : 9;
    page = General;
    status.clear();
}
int Menu::count() const {
    return page == General ? backRow+1 : page == Mapping ? ActionCount+1 : page == Sticks ? 6 : 2;
}
MenuAction Menu::activate(int dir, Uint32 now) {
    auto& cfg = pad.settings;
    auto& p = cfg.current();
    status.clear();
    if (page == Mapping && dir) {
        row = (row+8)%16;
        return MA_NONE;
    }
    if (row == count()-1) {
        if (dir) return MA_NONE;
        if (page == General) return MA_BACK;
        back();
        return MA_NONE;
    }
    const int delta = dir < 0 ? -1 : 1;
    if (page == Mapping) {
        binding = true;
        pending = Unbound;
        deadline = now + 10000;
        return MA_NONE;
    }
    if (page == Test) {
        if (!dir) status = tr(pad.rumble(100, 400) ? "VIBRATING" : "VIBRATION UNAVAILABLE");
        return MA_NONE;
    }
    if (page == Sticks) {
        switch (row) {
            case 0: p.leftDead = std::clamp(p.leftDead + delta, 0, 80); break;
            case 1: p.rightDead = std::clamp(p.rightDead + delta, 0, 80); break;
            case 2: p.sensitivity = std::clamp(p.sensitivity + delta*5, 5, 100); break;
            case 3: p.quadratic = !p.quadratic; break;
            case 4: p.swapSticks(); break;
        }
    } else {
        switch (row) {
            case 0: return dir < 0 ? MA_PREV_PAGE : MA_PAGE;
            case 1: cfg.enabled = !cfg.enabled; break;
            case 2: pad.cycleDevice(delta); break;
            case 3: cfg.index = (cfg.index+4+delta)%4; break;
            case 4: p.classic = !p.classic; break;
            case 5: case 6: case 9:
                if (!dir) { page = row == 5 ? Mapping : row == 6 ? Sticks : Test; row = 0; }
                return MA_NONE;
            case 7: cfg.vibration = !cfg.vibration; break;
            case 8: cfg.strength = std::clamp(cfg.strength + delta*5, 0, 100); break;
            case 10:
                if (dir) return MA_NONE;
                if (!resetting) { resetting = true; return MA_NONE; }
                resetting = false;
                p = defaults(cfg.index);
                break;
        }
    }
    change();
    return MA_NONE;
}

MenuAction Menu::key(SDL_Scancode key, int control, bool repeat, bool shift, Uint32 now) {
    if (binding) {
        if (repeat) return MA_NONE;
        if (control >= 0) {
            auto& p = pad.settings.current();
            const int conflict = p.action(control);
            if (conflict >= 0 && conflict != row && pending != control) {
                pending = control;
                deadline = now + 10000;
                status = std::string(tr(actions[conflict])) + " - " + tr("PRESS AGAIN TO SWAP");
                return MA_NONE;
            }
            p.assign(row, control);
            binding = false;
            change();
        } else if (key == SDL_SCANCODE_ESCAPE) { binding = false; status.clear(); }
        return MA_NONE;
    }
    if (key == SDL_SCANCODE_ESCAPE) {
        if (resetting) { resetting = false; return MA_NONE; }
        if (page == General) return MA_BACK;
        back();
        return MA_NONE;
    }
    if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER || key == SDL_SCANCODE_SPACE)
        return repeat ? MA_NONE : activate(0, now);
    resetting = false;
    if (key == SDL_SCANCODE_TAB && !(control >= 0 && page == Test)) return shift ? MA_PREV_PAGE : MA_PAGE;
    if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN) {
        row = (row + count() + (key == SDL_SCANCODE_UP ? -1 : 1)) % count();
        status.clear();
    }
    if (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT) {
        if (repeat && !(page == Sticks && row < 3) && !(page == General && row == 8)) return MA_NONE;
        return activate(key == SDL_SCANCODE_LEFT ? -1 : 1, now);
    }
    if (key == SDL_SCANCODE_DELETE && page == Mapping && row < ActionCount) {
        pad.settings.current().assign(row, Unbound);
        change();
    }
    return MA_NONE;
}

Rect Menu::bounds(int i) const {
    const int k = menu::K();
    int x = 80, y = 12+i*32, w = 512;
    if (page == Mapping) { x = 48+304*(i/8); y = 64+(i%8)*40; w = 268; }
    if (page == Sticks) y = 80 + i*48;
    if (page == Test) y = 312 + i*40;
    return {FBW/2+(x-320)*k, menu::RY(y), w*k, 32*k};
}
MenuAction Menu::mouse(int x, int y, bool click, Uint32 now) {
    if (binding) {
        if (click) { binding = false; status.clear(); }
        return MA_NONE;
    }
    for (int i = 0; i < count(); ++i) {
        const auto r = bounds(i);
        if (!r.has(x,y)) continue;
        if (i != row) { resetting = false; status.clear(); }
        row = i;
        if (!click) break;
        bool choiceRow = (page == General && (row <= 4 || row == 7 || row == 8)) || (page == Sticks && row < 5);
        return activate(choiceRow && x >= r.x + 264*menu::K() && x < r.x + 352*menu::K() ? -1 : 0, now);
    }
    return MA_NONE;
}

std::string Menu::hints(bool pages) const {
    std::string text = pad.name(SDL_CONTROLLER_BUTTON_A) + " " + tr("SELECT") +
        "   " + pad.name(SDL_CONTROLLER_BUTTON_B) + " " + tr("BACK");
    if (pages) text += "   " + pad.name(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) + "/" +
                       pad.name(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) + " " + tr("PAGE");
    return text;
}

void Menu::draw(FB& fb, Uint32 now) {
    fb.clear(0xff000000);
    const int k = menu::K();
    const auto& cfg = pad.settings;
    const auto& p = cfg.current();
    if (binding && (Sint32(now-deadline) >= 0 || !pad.connected())) {
        binding = false;
        status = tr(pad.connected() ? "CANCELLED" : "NO GAMEPAD");
    }
    if (page != General) center(fb, 16, tr(titles[page]), 2);
    for (int i = 0; i < count(); ++i) {
        const Rect r = bounds(i);
        if (i == row) drawMenuArrow(fb, r.x-40*k, r.y+8*k, 2*k);
        const char* text = "";
        std::string value;
        if (page == General) {
            text = general[i];
            switch (i) {
                case 0: value = choice(tr(titles[0])); break;
                case 1: value = toggle(cfg.enabled); break;
                case 2: value = choice(cfg.device.empty() ? tr("AUTO") :
                    pad.connected() ? "#" + pad.deviceName().substr(0, pad.deviceName().find(' ')) : tr("OFFLINE")); break;
                case 3: value = choice(tr(presets[cfg.index])); break;
                case 4: value = choice(tr(p.classic ? "CLASSIC" : "MODERN")); break;
                case 7: value = toggle(cfg.vibration); break;
                case 8: value = choice(percent(cfg.strength)); break;
            }
        } else if (page == Mapping) {
            text = actions[i];
            if (i < ActionCount) value = "[" + (binding && row == i ? "..." : pad.name(p.binding[i])) + "]";
        } else if (page == Sticks) {
            text = sticks[i];
            switch (i) {
                case 0: value = choice(percent(p.leftDead)); break;
                case 1: value = choice(percent(p.rightDead)); break;
                case 2: value = choice(percent(p.sensitivity)); break;
                case 3: value = choice(tr(p.quadratic ? "QUADRATIC" : "LINEAR")); break;
                case 4: value = toggle(p.swap); break;
            }
        } else text = i == 0 ? "TEST VIBRATION" : "BACK";
        const int width = menuTextWidth(tr(text), 2*k);
        drawMenuText(fb, r.x, r.y, tr(text), 2*k);
        if (!value.empty()) {
            int space = page == Mapping ? r.w-width-4*k : r.w-272*k;
            int sc = menuTextWidth(value.c_str(), 2*k) > space ? k : 2*k;
            const int x = page == Mapping ? r.x+r.w-menuTextWidth(value.c_str(), sc) : r.x+272*k;
            drawMenuText(fb, x, r.y+8*(2*k-sc), value.c_str(), sc);
        }
    }
    if (page == Test) {
        std::string held;
        for (int c = 0; c < LeftXMinus; ++c) if (pad.raw(c)) held += pad.name(c) + " ";
        center(fb, 54, pad.connected() ? pad.deviceName() : tr("NO GAMEPAD"));
        for (int i = 0; i < 2; ++i) {
            int x = FBW/2+(i*256-128)*k, y = menu::RY(150);
            int start = LeftXMinus + i*4;
            double dx = pad.raw(start+1)-pad.raw(start), dy = pad.raw(start+3)-pad.raw(start+2);
            fbBox(fb, {x-65*k,y-65*k,130*k,130*k}, 0xff101820, 0xff7e92aa);
            int zone = int(.64*(i ? p.rightDead : p.leftDead))*k;
            fb.rect(x-zone, y-zone, zone*2, zone*2, 0xff304050);
            fb.rect(x+int(60*dx-3)*k,y+int(60*dy-3)*k,6*k,6*k,0xffffffff);
            drawMenuText(fb, x-100*k, menu::RY(229), pad.name(LT+i).c_str(), k);
            fb.rect(x-64*k,menu::RY(233),128*k,8*k,0xff304050);
            fb.rect(x-64*k,menu::RY(233),int(pad.raw(LT+i)*128)*k,8*k,0xffffffff);
        }
        center(fb, 266, held.empty() ? tr("PRESS A BUTTON") : held, 2);
    }
    if (page == General) center(fb, 400, pad.connected() ? pad.deviceName() : tr("NO GAMEPAD"));
    std::string hint = pad.connected() ? hints(page == General) : tr("ENTER SELECT   ESC BACK");
    if (page == Mapping) hint += "   " + (pad.connected() ? pad.name(SDL_CONTROLLER_BUTTON_X) : "DEL") + " " + tr("CLEAR");
    if (page == Sticks && p.classic) hint = tr("CLASSIC USES DIGITAL DIRECTIONS");
    if (binding) hint = tr("PRESS A CONTROL   ESC OR CLICK TO CANCEL");
    if (!status.empty()) hint = status;
    if (resetting) hint = tr("CONFIRM RESET OF THIS PRESET");
    center(fb, 424, hint);
}
}
#endif
