// ztpp — src/ui.cpp: холодные функции меню/настроек (отрисовка меню, клики, сохранение/загрузка).
// Мелкие хелперы (drawText/drawChar/синглтоны презентации) — inline в ui.hpp.
#include "ui.hpp"
#include "custom_view.hpp"
#include "language.hpp"
#include <vector>
#include "audio_settings.hpp"
#include "profile.hpp"   // контур данных: описания сейв-слотов читаются из профиля билда
#include "version.hpp"   // ztppVersion() — экран ABOUT

// BeginScreenTransition ($1C24) publishes before StepPaletteFade ($1CC04).
// Green, blue and red advance on successive alternate VBlanks.
void fbFadeGameplayIn(FB& fb, int vblank, bool expanded) {
    const int updates = vblank / 2;
    const int steps[] = {updates / 3, (updates + 2) / 3, (updates + 1) / 3};
    if (steps[0] >= 7) return;
    uint32_t channels[3][256];
    for (int value = 0, level = 0; value < 256; ++value) {
        if (level < 7 && 2 * value > MD_DAC[level] + MD_DAC[level + 1]) ++level;
        // The expanded renderer also produces colours between DAC levels.
        // Cap these at the same VBlank thresholds without rounding the target.
        const int target = expanded ? value : MD_DAC[level];
        for (int ch = 0; ch < 3; ++ch)
            channels[ch][value] = uint32_t(std::min(target, MD_DAC[steps[ch]])) << (16 - 8 * ch);
    }
    for (auto& pixel : fb.px)
        pixel = 0xff000000u | channels[0][(pixel >> 16) & 255] |
                channels[1][(pixel >> 8) & 255] | channels[2][pixel & 255];
}


const char* presentAspectName() {
    constexpr const char* names[] = {"4:3 (CRT)", "1:1 (square)", "Stretch", "16:10", "16:9"};
    static_assert(std::size(names)==AspectCount);
    return names[presentAspect()];
}

void cycleAspect(int direction) {
    presentAspect() = (presentAspect() + (direction<0 ? AspectCount-1 : 1)) % AspectCount;
}

GameView& gameView() {
    static GameView selected = GameView::Classic;
    return selected;
}

static constexpr struct { GameView mode; const char* name; const char* option; } views[] = {
    {GameView::Classic, "CLASSIC", "classic"},
    {GameView::RealGecko, "REALGECKO", "realgecko"},
    {GameView::Customizable, "CUSTOMIZABLE", "customizable"}
};

bool selectGameView(const char* option) {
    for (const auto& view : views) if (!std::strcmp(option,view.option)) {
        gameView() = view.mode;
        return true;
    }
    return false;
}

void cycleGameView(int direction) {
    const int count = int(std::size(views));
    for (int i = 0; i < count; ++i) if (gameView() == views[i].mode) {
        gameView() = views[(i + (direction < 0 ? count-1 : 1)) % count].mode;
        return;
    }
}

const char* gameViewName() {
    for (auto view : views) if (view.mode == gameView()) return view.name;
    return views[0].name;
}

namespace {
gameview::Style style;
struct Choice { const char* key; const char* label; };
constexpr Choice shadingOptions[] = {
    {"realgecko","REALGECKO"},
    {"original","ORIGINAL"}, {"smooth","SMOOTH"}, {"distance","DISTANCE"}, {"off","OFF"}
};
constexpr Choice gradientOptions[] = {
    {"smooth","SMOOTH"}, {"dither","DITHER"}, {"extended","EXTENDED"}, {"flat","FLAT"}
};

template<typename T, size_t N>
bool selectStyle(T& value, const Choice (&options)[N], const char* key) {
    for (size_t i=0; i<N; ++i) {
        if (std::strcmp(key,options[i].key)) continue;
        value = T(i);
        return true;
    }
    return false;
}

template<typename T, size_t N>
void cycleStyle(T& value, const Choice (&)[N], int direction) {
    value = T((int(value) + int(N) + (direction < 0 ? -1 : 1)) % int(N));
}
}

const gameview::Style& gameViewStyle() { return style; }
bool selectShading(const char* option) { return selectStyle(style.shading,shadingOptions,option); }
bool selectGradient(const char* option) { return selectStyle(style.background,gradientOptions,option); }
void cycleShading(int direction) { cycleStyle(style.shading,shadingOptions,direction); }
void cycleGradient(int direction) { cycleStyle(style.background,gradientOptions,direction); }

namespace menu {
namespace {
// PrintMenuString advances one 8x16 cell. The sprite sits 24 pixels
// to the left of the text, four pixels below the top of the cell.
constexpr int height = 32;
constexpr int valueX = 352;
Rect area(int x, int y, int width) {
    return {FBW/2 + (x-320)*K(), RY(y), width*K(), height*K()};
}
Rect pauseBox() { return {FBW/2 - 130*K(), RY(50), 260*K(), 356*K()}; }
Rect line(int y) { return area(112, y, 480); }
int sliderY(int i) { return 64 + i*height; }
Rect minus(int i) { return area(valueX, sliderY(i), 32); }
Rect plus(int i) { return area(valueX+160, sliderY(i), 32); }

struct Row {
    Rect bounds;
    MenuAction action;
    const char* text;
    int slider = -1;
};

MenuAction cursors[] = {MA_RESUME, MA_PAGE, MA_PAGE, MA_BACK, MA_BACK, MA_BACK};
MenuAction& cursor() { return cursors[menuMode()]; }

std::vector<Row> rows(int page, bool bzt) {
    std::vector<Row> list;
    list.reserve(20);
    auto entry = [&](int y, MenuAction action, const char* label) {
        list.push_back({line(y), action, label});
    };
    auto command = [&](int y, MenuAction action, const char* label, int x=112) {
        // Empty space to the right of a command must not activate it.
        list.push_back({area(x, y, menuTextWidth(uiLang::tr(label), 2) + 16), action, label});
    };
    auto slider = [&](int i, MenuAction dec, const char* label) {
        list.push_back({line(sliderY(i)), dec, label, i});
    };
    if (menuMode() == 0) {
        static constexpr MenuAction actions[NROOT] = {
            MA_RESUME, MA_NEWGAME, MA_SAVEGAME, MA_LOADGAME, MA_OPTIONS, MA_ABOUT, MA_QUIT, MA_DEBUG};
        static const char* names[NROOT] = {
            "CONTINUE", "NEW GAME", "SAVE GAME", "LOAD GAME", "OPTIONS", "ABOUT", "EXIT", "*DEBUG*"};
        const auto box = pauseBox();
        for (int i = 0; i < NROOT; ++i) {
            const Rect bounds{box.x + 20*K(), box.y + (44 + i*38)*K(), 220*K(), 34*K()};
            list.push_back({bounds, actions[i], names[i]});
        }
        return list;
    }
    if (menuMode() >= 3) {
        if (menuMode() != 5)
            for (int i = 0; i < 6; ++i)
                list.push_back({area(80, 80 + i*48, 528), MenuAction(MA_SLOT+i), ""});
        command(384, MA_BACK, "BACK");
        return list;
    }

    const bool debug = menuMode() == 2;
    const bool expanded = !debug && page == 0 && !bzt && gameView() != GameView::Classic;
    const int step = expanded ? 28 : height;
    int footer = (debug || !menuPreGame()) ? 304 : 336;
    entry(16, MA_PAGE, debug ? "DEBUG:" : "OPTIONS:");
    if (debug) {
        if (page == 0) {
            slider(0, MA_ES_DEC, "ENEMY SPEED:");
            slider(1, MA_ET_DEC, "ENEMY TIMERS:");
            slider(2, MA_WA_DEC, "WALL DELAY:");
            entry(192, MA_NOCLIP, "NOCLIP:");
            entry(224, MA_ENEMIES, "ENEMIES:");
        } else {
            entry(128, MA_MAPIDS, "MAP CELL IDS:");
            entry(160, MA_CAMERA_INTERP, "CAMERA INTERP:");
        }
    } else if (page == 0) {
        if (!bzt) { entry(64, MA_VIEW, "GAME VIEW:"); list.back().bounds.w = 520*K(); }
        slider(1, MA_FL_DEC, "FRAME LIMIT:");
        int y = 128;
        auto videoRow = [&](MenuAction action, const char* text) {
            entry(y,action,text);
            list.back().bounds.h = step*K();
            if (action == MA_SHADING || action == MA_GRADIENT)
                list.back().bounds.w = 512*K(); // include the right arrow for long localized choices
            y += step;
        };
        videoRow(MA_FULLSCREEN, "FULLSCREEN:");
        videoRow(MA_ASPECT, "ASPECT:");
        videoRow(MA_FILTER, "FILTER:");
        videoRow(MA_LANGUAGE, "LANGUAGE:");
        if (!bzt) videoRow(MA_MEGA_SCALING, "MEGA SCALING:");
        if (expanded) {
            if (gameView()==GameView::Customizable) {
                videoRow(MA_CUSTOM, "CUSTOMIZE VIEW");
            } else {
                videoRow(MA_SHADING, "SHADING:");
                videoRow(MA_GRADIENT, "GRADIENT:");
            }
            footer = y + (menuPreGame() ? step : 8);
        }
    } else if (page == 1) {
        slider(0, MA_SV_DEC, "VOLUME:");
        if (pcmMusic()) slider(1, MA_PCM_VOL_DEC, "PCM VOLUME:");
        const MenuAction actions[] = {MA_SND, MA_MUSIC, MA_PCM_MUSIC, MA_SOUND_HARDWARE, MA_VOICE};
        const char* labels[] = {"SOUND:", "MUSIC:", "PCM MUSIC:", "YM2612:", "VOICE:"};
        for (int i = 0; i < 5; ++i) list.push_back({audioTog(i), actions[i], labels[i]});
    } else if (page == 2) {
        slider(0, MA_MV_DEC, "MOVE SPEED:");
        slider(1, MA_TN_DEC, "TURN SPEED:");
        slider(2, MA_MS_DEC, "MOUSE SENS:");
        slider(3, MA_SB_DEC, "GAME SPEED:");
        entry(224, MA_INVUNLIM, "INVENTORY:");
        if (bzt) entry(256, MA_BZT_REVEALMAP, "BZT MAPS:");
        else entry(256, MA_ENEMY_COUNT, "ENEMY COUNT:");
    } else {
        entry(64, MA_PRESET, "PRESET:");
        static const char* labels[GA_COUNT] = {
            "FORWARD", "BACK", "STRAFE L", "STRAFE R", "TURN L", "TURN R",
            "FIRE", "JUMP", "CROUCH", "PREV WPN", "NEXT WPN", "MAP"};
        for (int i = 0; i < GA_COUNT; ++i)
            list.push_back({area(56 + (i/6)*304, 96 + (i%6)*height, 256), MenuAction(MA_KEYBIND+i), labels[i]});
    }
    auto footerRow = [&](int y, MenuAction action, const char* text, int x=112) {
        command(y,action,text,x);
        list.back().bounds.h = step*K();
    };
    if (!debug && menuPreGame()) {
        const int y = expanded ? footer-step : 288;
        footerRow(y, MA_PASSWORD, "ENTER PASSWORD");
        footerRow(y, MA_LOADGAME, "LOAD GAME", 400);
    }
    footerRow(footer, MA_SAVE, "SAVE SETTINGS");
    footerRow(footer+step, MA_QUIT, "QUIT GAME");
    footerRow(footer+2*step, MA_BACK, "BACK");
    return list;
}

MenuAction actionFor(const Row& row, int direction) {
    if (row.slider >= 0)
        return direction ? MenuAction(row.action + (direction > 0)) : MA_NONE;
    if (row.action == MA_PAGE) return direction < 0 ? MA_PREV_PAGE : MA_PAGE;
    if (row.action == MA_CUSTOM) return MA_CUSTOM;
    if (row.action == MA_VIEW) return direction < 0 ? MA_PREV_VIEW : MA_VIEW;
    if (row.action == MA_SHADING) return direction < 0 ? MA_PREV_SHADING : MA_SHADING;
    if (row.action == MA_GRADIENT) return direction < 0 ? MA_PREV_GRADIENT : MA_GRADIENT;
    if (row.action == MA_ASPECT) return direction < 0 ? MA_PREV_ASPECT : MA_ASPECT;
    if (row.action == MA_PRESET)
        return MenuAction(MA_PRESET + (curPreset() + (direction < 0 ? -1 : 1) + NUM_PRESETS) % NUM_PRESETS);
    if (direction && row.action >= MA_KEYBIND && row.action < MA_KEYBIND+GA_COUNT) {
        cursor() = MenuAction(MA_KEYBIND + (row.action-MA_KEYBIND+6) % GA_COUNT);
        return MA_NONE;
    }
    if (direction && menuMode()==1 && menuPreGame() &&
        (row.action==MA_PASSWORD || row.action==MA_LOADGAME)) {
        cursor() = direction<0 ? MA_PASSWORD : MA_LOADGAME;
        return MA_NONE;
    }
    // Left/right must never trigger one-shot commands such as save or quit.
    if (!direction) return row.action;
    switch (row.action) {
        case MA_LANGUAGE: case MA_FULLSCREEN: case MA_FILTER: case MA_MEGA_SCALING: case MA_SND: case MA_MUSIC:
        case MA_PCM_MUSIC: case MA_SOUND_HARDWARE: case MA_VOICE:
        case MA_INVUNLIM: case MA_ENEMY_COUNT: case MA_BZT_REVEALMAP: case MA_NOCLIP:
        case MA_ENEMIES: case MA_MAPIDS: case MA_CAMERA_INTERP:
            return row.action;
        default: return MA_NONE;
    }
}
} // namespace

Rect bar(int i) { return area(valueX + 32, sliderY(i), 128); }
Rect audioTog(int j) { return line(128 + j*height); }
void resetCursor() {
    cursor() = menuMode() == 0 ? MA_RESUME : menuMode() <= 2 ? MA_PAGE : MA_BACK;
}
bool hover(int x, int y, int page, bool bzt) {
    for (const auto& row : rows(page, bzt)) {
        if (!row.bounds.has(x,y) || row.action == cursor()) continue;
        cursor() = row.action;
        return true;
    }
    return false;
}
void move(int direction, int page, bool bzt) {
    const auto list = rows(page, bzt);
    const int count = int(list.size());
    for (int i = 0; i < count; ++i) {
        if (cursor() != list[i].action) continue;
        cursor() = list[(i + direction + count) % count].action;
        return;
    }
    cursor() = list.front().action;
}
MenuAction activate(int direction, int page, bool bzt) {
    for (const auto& row : rows(page, bzt))
        if (row.action == cursor()) return actionFor(row, direction);
    return MA_NONE;
}
} // namespace menu

MenuAction menuHit(int x, int y, int page, bool bzt, double& frac) {
    using namespace menu;
    for (const auto& row : rows(page, bzt)) {
        if (!row.bounds.has(x,y)) continue;
        cursor() = row.action;
        if (row.slider >= 0) {
            const Rect b = bar(row.slider);
            if (minus(row.slider).has(x,y)) return row.action;
            if (plus(row.slider).has(x,y)) return MenuAction(row.action + 1);
            if (!b.has(x,y)) return MA_NONE;
            frac = x == b.x + b.w - 1 ? 1.0 : double(x - b.x) / b.w;
            return MenuAction(row.action + 2);
        }
        if (row.action == MA_PAGE || row.action == MA_VIEW || row.action == MA_SHADING ||
            row.action == MA_GRADIENT || row.action == MA_ASPECT || row.action == MA_LANGUAGE || row.action == MA_PRESET) {
            const auto left = area(valueX - 8, 0, 40);
            if (x >= left.x && x < left.x + left.w) return actionFor(row, -1);
        }
        return actionFor(row, 0);
    }
    return MA_NONE;
}

void drawMenu(FB& fb, double mv, double tn, int fps, double espd, int page,
              bool noclip, bool enemiesOn, bool bztBuild, const char* status) {
    using namespace menu;
    const int k = K(), sc = 2*k;
    const bool debug = menuMode() == 2;
    auto print = [&](int x, int y, const char* text, int scale) {
        drawMenuText(fb, x, y, text, scale);
    };
    auto center = [&](int y, const char* text, int scale) {
        text = uiLang::tr(text);
        print((FBW - menuTextWidth(text, scale))/2, RY(y), text, scale);
    };
    if (menuMode() == 0) {
        const auto box = pauseBox();
        fbBox(fb, box, 0xff000000u, 0xff7e92aau);
        center(60, "PAUSED", sc);
        for (const auto& row : rows(page, bztBuild)) {
            const auto& r = row.bounds;
            const int x = FBW/2 - menuTextWidth(uiLang::tr(row.text), sc)/2;
            const int y = r.y + (r.h - 16*sc)/2 + 4*k;
            print(x, y, uiLang::tr(row.text), sc);
            if (row.action == cursor())
                drawMenuArrow(fb, x - 16*sc - 4*k, y + 8*k, sc);
        }
        return;
    }
    fb.clear(0xff000000u);
    if (menuMode() == 3 || menuMode() == 4)
        center(24, menuMode() == 3 ? "SAVE GAME" : "LOAD GAME", sc);
    if (menuMode() == 5) {
        char ver[48];
        std::snprintf(ver, sizeof ver, "ZTPP  V%s", ztppVersion());
        center(40, ver, sc);
        static const char* L[] = {
            "FAITHFUL PORT OF ZERO TOLERANCE",
            "TECHNOPOP / ACCOLADE, 1994, SEGA MEGA DRIVE",
            "",
            "REIMPLEMENTATION IN C++ / SDL2",
            "ALL GAME DATA IS READ FROM YOUR ORIGINAL ROM",
            "MECHANICS RECONSTRUCTED FROM THE DISASSEMBLY",
            "",
            "PROJECT LEAD: WILLY WODKA",
            "REVERSE ENGINEERING AND CODE: CLAUDE (ANTHROPIC)",
            "LICENSE: LGPL-2.1   YM2612: NUKED-OPN2 (LGPL-2.1)",
            "",
            "ZERO TOLERANCE IS A TRADEMARK OF ITS OWNERS",
            "THIS PROJECT IS NOT AFFILIATED WITH THEM",
        };
        int y = 96;
        for (auto line : L) { center(y, line, k); y += 20; }
    }

    for (const auto& row : rows(page, bztBuild)) {
        const auto& r = row.bounds;
        const int x = r.x, y = r.y;
        if (row.action == cursor())
            drawMenuArrow(fb, x - 48*k, y + 8*k, sc);

        if (row.action >= MA_SLOT) {
            const int slot = row.action - MA_SLOT;
            char name[32], label[32];
            std::snprintf(name, sizeof name, slot ? "ztpp_save%d.sav" : "ztpp_quick.sav", slot);
            std::snprintf(label, sizeof label, slot ? "#%02d" : "QUICK", slot);
            print(x, y, uiLang::tr(label), sc);
            std::string desc = "EMPTY";
            std::ifstream file(profilePath(name));
            for (std::string line; std::getline(file, line); )
                if (line.compare(0, 5, "desc=") == 0) { desc = line.substr(5, 52); break; }
            if (!slot) print(x, y + 28*k, "F5 / F9", k);
            // The save descriptor remains portable across interface languages.
            if (uiLang::russian() && desc.rfind("EP ", 0) == 0) {
                auto replace = [&](const char* from, const char* to) {
                    const auto pos = desc.find(from);
                    if (pos != std::string::npos) desc.replace(pos, std::strlen(from), to);
                };
                replace("EP ", "ЭП. ");
                replace(" FLOOR ", " ЭТАЖ ");
                replace(" HP ", " ОЗ ");
            }
            const int scale = menuTextWidth(desc.c_str(), sc) <= 416*k ? sc : k;
            print(x + 96*k, y + (sc-scale)*8, uiLang::tr(desc.c_str()), scale);
            continue;
        }
        print(x, y, uiLang::tr(row.text), sc);
        if (row.action >= MA_KEYBIND) {
            const int index = row.action - MA_KEYBIND;
            std::string key = rebindAction() == index ? "..." : keyBindNames()[index];
            if (key.empty()) key = "?";
            if (key.size() > 10) key = key.substr(0, 7) + "...";
            key = "[" + key + "]";
            const int available = r.w - menuTextWidth(uiLang::tr(row.text), sc) - 8*k;
            const int scale = key.size() <= 7 && menuTextWidth(key.c_str(), sc) <= available ? sc : k;
            print(x + r.w - menuTextWidth(key.c_str(), scale), y + (sc-scale)*8, key.c_str(), scale);
            continue;
        }

        char value[80] = {};
        const char* text = value;
        auto toggle = [](bool on) { return on ? "ON" : "OFF"; };
        auto choice = [&](const char* name) { std::snprintf(value, sizeof value, "< %s >", uiLang::tr(name)); };
        double level = 0;
        auto number = [&](double v, double lo, double hi, const char* format) {
            format = uiLang::tr(format);
            level = std::clamp((v-lo)/(hi-lo), 0.0, 1.0);
            std::snprintf(value, sizeof value, format, v);
        };
        switch (row.action) {
            case MA_PAGE: {
                static const char* names[] = {"VIDEO", "AUDIO", "GAME", "CONTROLS", "GAMEPAD"};
                choice(debug ? (page ? "DISPLAY" : "WORLD") : names[std::clamp(page, 0, NPAGE_OPT-1)]);
                break;
            }
            case MA_LANGUAGE: choice(uiLang::russian() ? "РУССКИЙ" : "ENGLISH"); break;
            case MA_FL_DEC: number(fps, 5, 60, "%.0f FPS"); break;
            case MA_FULLSCREEN: text = toggle(presentFullscreen()); break;
            case MA_VIEW: choice(gameViewName()); break;
            case MA_CUSTOM: text="F6"; break;
            case MA_SHADING: choice(shadingOptions[int(style.shading)].label); break;
            case MA_GRADIENT: choice(gradientOptions[int(style.background)].label); break;
            case MA_ASPECT: choice(presentAspectName()); break;
            case MA_FILTER: text = presentLinear() ? "LINEAR" : "NEAREST"; break;
            case MA_MEGA_SCALING: text = toggle(megaScaling()); break;
            case MA_SV_DEC: number(soundVolume().load()*100, 0, 100, "%.0f%%"); break;
            case MA_PCM_VOL_DEC: number(pcmMusicVolume().load()*100, 0, 100, "%.0f%%"); break;
            case MA_SND: text = toggle(soundOn()); break;
            case MA_MUSIC: text = toggle(musicOn()); break;
            case MA_PCM_MUSIC: text = toggle(pcmMusic()); break;
            case MA_SOUND_HARDWARE: text = dualYm2612() ? "DUAL" : "ORIGINAL"; break;
            case MA_VOICE: text = toggle(voiceOn()); break;
            case MA_MV_DEC: number(mv, 0.015, 0.30, "%.3f"); break;
            case MA_TN_DEC: number(tn, 0.008, 0.15, "%.3f"); break;
            case MA_MS_DEC: number(mouseSensitivity(), 0, 2, "%.2f"); if (!mouseSensitivity()) text = "OFF"; break;
            case MA_SB_DEC: number(simBaseFps(), 10, 60, "%.0f HZ"); break;
            case MA_INVUNLIM: text = inventoryUnlimited() ? "UNLIMITED" : "5 SLOTS"; break;
            case MA_ENEMY_COUNT: text = hudCurrentFloor() ? "CURRENT FLOOR" : "ORIGINAL"; break;
            case MA_BZT_REVEALMAP: text = bztRevealAllMaps() ? "REVEAL ALL" : "EXPLORE"; break;
            case MA_PRESET: std::snprintf(value, sizeof value, "< #%d >", curPreset()+1); break;
            case MA_ES_DEC: number(espd, 0.2, 2.5, "X%.1f"); break;
            case MA_ET_DEC: number(enemyTimerScale(), 0.3, 4.0, "X%.1f"); break;
            case MA_WA_DEC: number(wallAnimSlow(), 1, 4, "X%.2f"); break;
            case MA_NOCLIP: text = toggle(noclip); break;
            case MA_ENEMIES: text = toggle(enemiesOn); break;
            case MA_MAPIDS: text = toggle(mapShowIds()); break;
            case MA_CAMERA_INTERP: text = toggle(interpolateCamera()); break;
            default: continue;
        }
        if (row.slider < 0) {
            print(x + (valueX - 112)*k, y, uiLang::tr(text), sc);
        } else {
            const Rect b = bar(row.slider);
            print(minus(row.slider).x + 8*k, y, "-", sc);
            print(plus(row.slider).x + 8*k, y, "+", sc);
            text = uiLang::tr(text);
            print(b.x + (b.w - menuTextWidth(text, sc))/2, y, text, sc);
            fb.rect(b.x, y + 29*k, b.w, k, 0xff505050u);
            fb.rect(b.x, y + 29*k, int(level*b.w), k, 0xffffffffu);
        }
    }
    if (menuMode() && status && *status) center(432, status, k);
}

void saveSettings(const char* path, double mv, double tn, double st, int fps, double es, bool fa, bool nc, bool ref, bool en, bool gm) {
    std::ofstream f(path);
    if (!f) return;
    f << "move_speed=" << mv << "\n"
      << "turn_speed=" << tn << "\n"
      << "hstretch="   << st << "\n"
      << "frame_limit=" << fps << "\n"
      << "enemy_speed=" << es << "\n"
      << "faithful="   << (fa ? 1 : 0) << "\n"
      << "noclip="     << (nc ? 1 : 0) << "\n"
      << "reference="  << (ref ? 1 : 0) << "\n"
      << "enemies="    << (en ? 1 : 0) << "\n"
      << "game_map="   << (gm ? 1 : 0) << "\n"
      << "bzt_reveal_all_maps=" << (bztRevealAllMaps() ? 1 : 0) << "\n"
      << "game_view=" << int(gameView()) << "\n"
      << "view_shading=" << shadingOptions[int(style.shading)].key << "\n"
      << "view_gradient=" << gradientOptions[int(style.background)].key << "\n"
      << "aspect_mode=" << presentAspect() << "\n"
      << "filter_linear=" << (presentLinear() ? 1 : 0) << "\n"
      << "mega_scaling=" << int(megaScaling()) << "\n"
      << "fullscreen=" << (presentFullscreen() ? 1 : 0) << "\n"
      << "map_cell_ids=" << (mapShowIds() ? 1 : 0) << "\n"
      << "player_physics=" << (playerPhysics() ? 1 : 0) << "\n"
      << "dist_octagonal=" << (gameDistOctagonal() ? 1 : 0) << "\n"
      << "inv_unlimited=" << (inventoryUnlimited() ? 1 : 0) << "\n"
      << "hud_current_floor=" << int(hudCurrentFloor()) << "\n"
      << "wall_anim_slow=" << wallAnimSlow() << "\n"
      << "stair_skew=" << faStairK() << "\n"
      << "stair_descend=" << faStairUni() << "\n"
      << "mouse_sens=" << mouseSensitivity() << "\n"
      << "sound_on=" << (soundOn() ? 1 : 0) << "\n"
      << "dual_ym2612=" << (dualYm2612() ? 1 : 0) << "\n"
      << "sound_vol=" << soundVolume() << "\n"
      << "sprite_size_k=" << faSpriteSizeK() << "\n"
      << "enemy_timer_scale=" << enemyTimerScale() << "\n"
      << "voice_on=" << voiceOn() << "\n"
      << "pcm_music=" << (pcmMusic() ? 1 : 0) << "\n"
      << "pcm_music_vol=" << pcmMusicVolume().load() << "\n"
      << "music_on=" << (musicOn() ? 1 : 0) << "\n"
      << "camera_interpolation=" << (interpolateCamera() ? 1 : 0) << "\n"
      << "sim_base_fps=" << simBaseFps() << "\n"
      << "internal_res=" << faIntRes() << "\n";
    custom::write(f);
    f << "control_preset=" << curPreset() << "\n";                                       // активный пресет управления
    for (int p = 0; p < NUM_PRESETS; ++p) for (int a = 0; a < GA_COUNT; ++a)             // 4 пресета × 12 биндингов
        f << gaIniKey(a) << "_p" << p << "=" << keyBindP(p, a) << "\n";
}

bool loadSettings(const char* path, double& mv, double& tn, double& st, int& fps, double& es, bool& fa, bool& nc, bool& ref, bool& en, bool& gm) {
    std::ifstream f(path);
    if (!f) return false;
    custom::reset();
    auto audio = AudioSettings::current();
    std::string line;
    while (std::getline(f, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k.rfind("custom.",0)==0) { if (!v.empty() && v.back()=='\r') v.pop_back(); custom::read(k,v); continue; }
        double d = std::atof(v.c_str());
        if (audio.parse(k, d)) continue;
        if      (k == "move_speed")  mv = d;
        else if (k == "turn_speed")  tn = d;
        else if (k == "hstretch")    st = d;
        else if (k == "frame_limit") fps = (int)d;
        else if (k == "enemy_speed") es = d;
        else if (k == "faithful")    fa = (d != 0);
        else if (k == "noclip")      nc = (d != 0);
        else if (k == "reference")   ref = (d != 0);
        else if (k == "enemies")     en = (d != 0);
        else if (k == "game_map")    gm = (d != 0);
        else if (k == "bzt_reveal_all_maps") bztRevealAllMaps() = (d != 0);
        else if (k == "game_view") {
            gameView() = GameView::Classic;
            for (auto view : views) if (d == int(view.mode)) gameView() = view.mode;
        }
        else if (k == "view_shading") selectShading(v.c_str());
        else if (k == "view_gradient") selectGradient(v.c_str());
        else if (k == "aspect_mode") presentAspect() = d>=0 && d<AspectCount ? int(d) : AspectCRT;
        else if (k == "filter_linear") presentLinear() = (d != 0);
        else if (k == "mega_scaling" || k == "sega_cd_mode") megaScaling() = (d != 0);
        else if (k == "fullscreen")  presentFullscreen() = (d != 0);
        else if (k == "map_cell_ids") mapShowIds() = (d != 0);
        else if (k == "player_physics") playerPhysics() = (d != 0);
        else if (k == "dist_octagonal") gameDistOctagonal() = (d != 0);
        else if (k == "inv_unlimited")  inventoryUnlimited() = (d != 0);
        else if (k == "hud_current_floor") hudCurrentFloor() = (d != 0);
        else if (k == "wall_anim_slow") wallAnimSlow() = (d < 1.0 ? 1.0 : (d > 4.0 ? 4.0 : d));
        else if (k == "stair_skew")     faStairK()   = (d < 0.0 ? 0.0 : (d > 3.0 ? 3.0 : d));
        else if (k == "stair_descend")  faStairUni() = (d < 0.0 ? 0.0 : (d > 1.0 ? 1.0 : d));
        else if (k == "mouse_sens")     mouseSensitivity() = (d < 0.0 ? 0.0 : (d > 2.0 ? 2.0 : d));
        else if (k == "sprite_size_k")  faSpriteSizeK() = (d < 0.3 ? 0.3 : (d > 3.5 ? 3.5 : d));
        else if (k == "enemy_timer_scale") enemyTimerScale() = (d < 0.3 ? 0.3 : (d > 4.0 ? 4.0 : d));
        else if (k == "camera_interpolation" || k == "fps_invariant") interpolateCamera() = (d != 0.0);
        else if (k == "sim_base_fps") simBaseFps() = (d < 10.0 ? 10.0 : (d > 60.0 ? 60.0 : d));
        else if (k == "internal_res") faIntRes() = ((int)d < 1 ? 1 : ((int)d > 4 ? 4 : (int)d));
        else if (parseKeyBind(k, (int)d)) {}                 // переназначаемые клавиши (4 пресета + control_preset)
    }
    audio.apply();
    return true;
}
