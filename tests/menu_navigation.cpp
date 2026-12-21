#undef NDEBUG
#include <cassert>
#include "gamedata.hpp"
#include "ui.hpp"
#include "custom_view.hpp"
#include <sstream>
#include "profile.hpp"
#include <fstream>
#include <chrono>

static void checkViewPresets(FB& fb) {
    namespace fs=std::filesystem;
    using namespace custom;
    const auto temp=fs::temp_directory_path()/("ztpp-view-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(temp));
    const auto old=profileDirRef();
    profileDirRef()=temp.u8string();
    Settings preview;
    menu::editor::open();
    menu::editor::move(1);
    menu::editor::change(-1); // wrap to last slot
    menu::editor::move(1);
    current().radar_size=155;
    current().projection_x=1.45;
    menu::editor::change(0);
    assert(inspectPreset(presetCount,preview)==PresetState::Saved);
    assert(preview.radar_size==155 && preview.projection_x==1.45);
    assert(!savePreset(presetCount,false));
    menu::editor::draw(fb,"");
    reset();
    menu::editor::move(1);
    menu::editor::change(0);
    assert(current().radar_size==155 && current().projection_x==1.45);
    current().radar_size=85;
    menu::editor::move(-1);
    menu::editor::change(0);
    assert(inspectPreset(presetCount,preview)==PresetState::Saved && preview.radar_size==155);
    menu::editor::change(0);
    assert(inspectPreset(presetCount,preview)==PresetState::Saved && preview.radar_size==85);
    assert(savePreset(1,false));
    menu::editor::move(2);
    menu::editor::change(0);
    assert(inspectPreset(presetCount,preview)==PresetState::Saved);
    menu::editor::change(0);
    assert(inspectPreset(presetCount,preview)==PresetState::Empty);
    menu::editor::move(-3); // slot selector
    menu::editor::change(1);
    current().radar_size=200;
    menu::editor::move(2);
    menu::editor::change(0);
    assert(current().radar_size==85);
    // The built-in view is separate from all writable slots.
    menu::editor::mouse(72,menu::RY(238),true);
    const Settings defaults;
    for (const auto& field:fields) assert(current().*field.member==defaults.*field.member);
    assert(current().world_x==.8 && current().world_y==.8);
    assert(current().background==2 && current().flashlight==0 && current().radar_size==120);
    menu::editor::mouse(72,menu::RY(185),true);
    assert(current().radar_size==85);
    assert(!savePreset(0,false) && !loadPreset(presetCount+1));
    std::ofstream(temp/"view_presets"/"preset1.ini")<<"custom.radar_size=200\ncustom.width=nan\n";
    assert(!loadPreset(1) && current().radar_size==85);
    assert(deletePreset(1));
    assert(fs::remove(temp/"view_presets"));
    assert(fs::remove(temp));
    profileDirRef()=old;
}

static void checkEntryFade() {
    FB palette(256,1);
    for (int i=0;i<256;++i) palette.px[i]=0xff000000u|i*0x010101u;
    for (int tick=0;tick<=42;++tick) {
        FB expanded=palette,classic=palette;
        fbFadeGameplayIn(expanded,tick,true);
        fbFadeGameplayIn(classic,tick,false);
        // Match the original green, blue, red steps on every exact DAC value.
        for (int level:MD_DAC) assert(expanded.px[level]==classic.px[level]);
        for (int i=0;i<256;++i) {
            const auto color=expanded.px[i];
            for (int shift:{0,8,16}) {
                const auto cap=(expanded.px[255]>>shift)&255;
                assert(((color>>shift)&255)==std::min(unsigned(i),cap));
            }
        }
        if (!tick) assert(expanded.px.back()==0xff000000u);
        if (tick==41) assert(expanded.px[123]==palette.px[123] && classic.px[123]!=palette.px[123]);
        if (tick==42) assert(expanded.px==palette.px);
    }
}

int main(int argc, char** argv) {
    checkEntryFade();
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
        assert(press(-1) == MA_PREV_VIEW && press(1) == MA_VIEW);
        down();
        assert(press(-1) == MA_FL_DEC && press(1) == MA_FL_INC);
        assert(click(368, 112) == MA_FL_DEC && click(528, 112) == MA_FL_INC);
        assert(click(448, 112) == MA_FL_BAR && fraction == 0.5);
        assert(click(511, 112) == MA_FL_BAR && fraction == 1);
        assert(menu::hover(130, menu::RY(170), page, false));
        assert(press(-1) == MA_PREV_ASPECT && press(1) == MA_ASPECT);
        presentAspect()=3; // existing 16:10 profiles
        assert(std::string(presentAspectName())=="16:10");
        cycleAspect(1);
        assert(presentAspect()==4 && std::string(presentAspectName())=="16:9");
        cycleAspect(1);
        assert(presentAspect()==AspectCRT);
        cycleAspect(-1);
        assert(presentAspect()==Aspect16x9);
        cycleAspect(-1);
        assert(presentAspect()==Aspect16x10);
        presentAspect()=AspectCRT;
        for (page=0; page<menu::PAD_PAGE; ++page) {
            assert(click(130, 300) == MA_PASSWORD);
            assert(press(1)==MA_NONE && press()==MA_LOADGAME);
            assert(press(-1)==MA_NONE && press()==MA_PASSWORD);
            down();
            assert(press()==MA_LOADGAME);
            down();
            assert(press()==MA_SAVE);
            assert(click(410,300)==MA_LOADGAME);
        }
        page=0;
        assert(click(130, 76) == MA_VIEW);
        assert(press(-1) == MA_PREV_VIEW && press(1) == MA_VIEW);
        assert(click(360, 76) == MA_PREV_VIEW);
        assert(gameView() == GameView::Classic);
        cycleGameView(1);
        assert(gameView() == GameView::RealGecko);
        assert(click(130, 273) == MA_SHADING);
        assert(press(-1) == MA_PREV_SHADING && press(1) == MA_SHADING);
        assert(click(360, 301) == MA_PREV_GRADIENT);
        assert(press(-1) == MA_PREV_GRADIENT && press(1) == MA_GRADIENT);
        assert(click(130, 334) == MA_PASSWORD && click(410,334) == MA_LOADGAME);
        assert(click(130,360) == MA_SAVE);
        assert(click(130, 388) == MA_QUIT && click(130,416) == MA_BACK);
        cycleShading(-1);
        cycleGradient(-1);
        assert(gameViewStyle().shading == gameview::Shading::Off);
        assert(gameViewStyle().background == gameview::Background::Flat);
        cycleShading(1);
        cycleGradient(1);
        assert(gameViewStyle().shading == gameview::Shading::RealGecko);
        assert(selectShading("original"));
        assert(gameViewStyle().shading == gameview::Shading::Original);
        assert(selectShading("realgecko"));
        assert(gameViewStyle().shading == gameview::Shading::RealGecko);
        assert(gameViewStyle().background == gameview::Background::Smooth);
        cycleGameView(1);
        assert(gameView()==GameView::Customizable);
        assert(click(410,305)==MA_LOADGAME);
        assert(click(130,275)==MA_CUSTOM);
        menu::editor::open();
        menu::editor::move(1);
        menu::editor::change(1);
        assert(custom::current().width==128);
        menu::editor::change(-1);
        assert(custom::current().width==0);
        for (size_t i=0;i<std::size(custom::pages);++i) {
            menu::editor::draw(fb,"");
            menu::editor::page(1);
        }
        menu::editor::page(3);
        assert(custom::current().shade_mode==custom::originalSmooth);
        menu::editor::mouse(200,menu::RY(86),true);
        assert(custom::current().rom_smoothness==95);
        menu::editor::mouse(330,menu::RY(60),true);
        assert(custom::current().shade_mode==0);
        for (int expected : {1,2,3,4,9,10,11,0}) {
            menu::editor::change(1);
            assert(custom::current().shade_mode==expected);
        }
        for (int expected : {11,10,9,4,3,2,1,0}) {
            menu::editor::change(-1);
            assert(custom::current().shade_mode==expected);
        }
        for (int mode=5;mode<=8;++mode) {
            assert(custom::read("custom.shade_mode",std::to_string(mode)));
            assert(custom::current().shade_mode==custom::originalSmooth);
        }
        static_assert(std::size(custom::pages)==6);
        menu::editor::page(1); // HUD, centred to leave all four corners visible
        menu::editor::mouse(470,menu::RY(86),true);
        assert(custom::current().radar_corner==1);
        menu::editor::move(1);
        menu::editor::change(1);
        assert(custom::current().radar_size==125);
        menu::editor::move(1);
        menu::editor::change(1,10);
        assert(custom::current().radar_transparency==50);
        menu::editor::move(1);
        menu::editor::change(0);
        assert(custom::current().radar_corner==0 && custom::current().radar_transparency==0);
        assert(custom::current().radar_size==120);
        menu::editor::move(-2);
        assert(menu::editor::change(0)==MA_SAVE);
        menu::editor::page(1);
        checkViewPresets(fb);
        menu::editor::page(1);
        assert(custom::read("custom.projection_y","1.75"));
        assert(custom::read("custom.radar_corner","2"));
        assert(custom::read("custom.radar_transparency","35"));
        // Legacy profiles contribute only their shared settings.
        assert(custom::read("custom.2.projection_y","1.45"));
        assert(custom::read("custom.2.muzzle_light","1"));
        assert(custom::read("custom.separate","1"));
        assert(custom::current().projection_y==1.75);
        std::stringstream encoded;
        custom::write(encoded);
        assert(encoded.str().find("custom.2.")==std::string::npos);
        assert(encoded.str().find("custom.separate")==std::string::npos);
        custom::reset();
        for (std::string line;std::getline(encoded,line);) {
            auto pos=line.find('=');
            assert(custom::read(line.substr(0,pos),line.substr(pos+1)));
        }
        assert(custom::current().radar_corner==2 && custom::current().radar_transparency==35);
        assert(custom::current().projection_y==1.75 && custom::current().radar_size==85);
        assert(!custom::read("custom.2.width","nan"));
        assert(!custom::read("custom.radar_corner","nan"));
        assert(custom::read("custom.radar_transparency","145") && custom::current().radar_transparency==100);
        custom::reset();
        cycleGameView(-1);
        cycleGameView(-1);
        assert(gameView() == GameView::Classic);
        assert(click(405, 240) == MA_LANGUAGE);
        assert(press(-1) == MA_LANGUAGE && press(1) == MA_LANGUAGE);
        assert(click(130, 268) == MA_MEGA_SCALING);
        assert(press(-1) == MA_MEGA_SCALING && press(1) == MA_MEGA_SCALING);
        menuPreGame() = false;
        assert(click(410,300)==MA_NONE);
        assert(click(130,268)==MA_MEGA_SCALING);
        down();
        assert(press()==MA_SAVE);
        assert(click(130, 76) == MA_VIEW);
        assert(click(130, 312) == MA_SAVE);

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
