#undef NDEBUG
#include <cassert>
#include "gamedata.hpp"
#include "ui.hpp"

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    const auto font = makeMenuFont(gd.fontBig);
    g_uiFontBig = &font;
    g_uiOptPal = gd.pauseTextPal.c.data();
    g_uiOptArrow = gd.optArrowHave ? gd.optArrow : nullptr;

    int page = 0;
    auto press = [&](int direction = 0) { return menu::activate(direction, page, false); };
    auto down = [&] { menu::move(1, page, false); };
    double fraction = 0;
    auto click = [&](int x, int y) { return menuHit(x, menu::RY(y), page, false, fraction); };
    for (int h : {448, 640}) {
        FBH = h;
        FB fb;
        menuMode() = 0;
        menu::resetCursor();
        assert(press() == MA_RESUME);
        menu::move(-1, page, false);
        assert(press() == MA_DEBUG);
        down();
        assert(press() == MA_RESUME);

        // The pause panel leaves the game visible around its 260x356 frame.
        constexpr uint32_t scene = 0xff345678u;
        fb.clear(scene);
        drawMenu(fb, .07, .04, 60, 1, page, false, true, false, "");
        for (int y = 0; y < FBH; ++y)
            for (int x = 0; x < FBW; ++x) {
                const bool inside = x >= 190 && x < 450 && y >= menu::RY(50) && y < menu::RY(406);
                assert((fb.px[y*FBW+x] != scene) == inside);
            }
        assert(click(320, 111) == MA_RESUME);
        assert(click(320, 111 + 38*4) == MA_OPTIONS);
        assert(click(320, 111 + 38*7) == MA_DEBUG);
        assert(click(320, 399) == MA_NONE);

        menuMode() = 1;
        menu::resetCursor();
        menuPreGame() = true;
        page = 0;
        assert(press(-1) == MA_PREV_PAGE && press(1) == MA_PAGE);
        assert(click(360, 32) == MA_PREV_PAGE && click(485, 32) == MA_PAGE);
        down();
        assert(press(-1) == MA_FL_DEC && press(1) == MA_FL_INC);
        assert(click(368, 112) == MA_FL_DEC && click(528, 112) == MA_FL_INC);
        assert(click(448, 112) == MA_FL_BAR && fraction == 0.5);
        assert(click(511, 112) == MA_FL_BAR && fraction == 1);
        assert(menu::hover(130, menu::RY(170), page, false));
        assert(press(-1) == MA_PREV_ASPECT && press(1) == MA_ASPECT);
        assert(click(130, 300) == MA_PASSWORD);
        assert(click(405, 240) == MA_LANGUAGE);
        assert(press(-1) == MA_LANGUAGE && press(1) == MA_LANGUAGE);
        assert(click(130, 268) == MA_MEGA_SCALING);
        assert(press(-1) == MA_MEGA_SCALING && press(1) == MA_MEGA_SCALING);
        menuPreGame() = false;
        assert(click(130, 300) == MA_NONE);

        page = 1;
        for (bool enabled : {false, true}) {
            pcmMusic() = enabled;
            menu::resetCursor();
            down();
            assert(press(1) == MA_SV_INC);
            down();
            if (enabled) {
                assert(press(1) == MA_PCM_VOL_INC);
                down();
            }
            assert(press() == MA_SND);
            drawMenu(fb, .07, .04, 60, 1, page, false, true, false, "");
            // Match the native cursor and label at the same row as the hit test.
            const auto r = menu::audioTog(0);
            FB expected;
            drawMenuArrow(expected, r.x-48, r.y+8, 2);
            drawTextBig(expected, r.x, r.y, "SOUND:", 0, 2, false, g_uiOptPal);
            for (int y = r.y; y < r.y+r.h; ++y)
                for (int x = r.x-48; x < r.x+96; ++x)
                    assert(fb.px[y*FBW+x] == expected.px[y*FBW+x]);
        }

        page = 2;
        assert(click(130, 268) == MA_ENEMY_COUNT);
        assert(press() == MA_ENEMY_COUNT && press(-1) == MA_ENEMY_COUNT && press(1) == MA_ENEMY_COUNT);
        assert(menuHit(130, menu::RY(268), page, true, fraction) == MA_BZT_REVEALMAP);

        page = menu::CTRL_PAGE;
        menu::resetCursor();
        down();
        curPreset() = 0;
        assert(press(-1) == MA_PRESET + NUM_PRESETS-1);
        down();
        assert(press() == MA_KEYBIND);
        assert(press(1) == MA_NONE && press() == MA_KEYBIND + GA_FIRE);
        assert(press(-1) == MA_NONE && press() == MA_KEYBIND);
        for (int i = 0; i < GA_COUNT; ++i) {
            assert(press() == MA_KEYBIND+i);
            down();
        }
        assert(press() == MA_SAVE && press(-1) == MA_NONE);
        down();
        assert(press() == MA_QUIT && press(1) == MA_NONE);
        assert(click(510, 350) == MA_NONE);
        down();
        assert(press() == MA_BACK);
        for (int mode : {3, 4}) {
            menuMode() = mode;
            menu::resetCursor();
            assert(press() == MA_BACK);
            for (int i = 0; i < 6; ++i) {
                down();
                assert(press() == MA_SLOT+i && press(1) == MA_NONE);
            }
        }
    }
}
