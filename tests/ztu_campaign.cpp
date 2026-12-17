// Underground 1.5. Exercise the actual cartridge tables and the subway-only paths.
#undef NDEBUG
#include <cassert>
#include "briefing.hpp"
#include "select_screen.hpp"
#include "train.hpp"
#include "weapons.hpp"

static void prologue(const GameData& gd) {
    for (int level : {0, 0x10, 0x20}) assert(ztStartingBriefing(gd.build, level) == BR_SUBBASE);
    for (int floor = 1; floor < 16; ++floor) assert(ztStartingBriefing(gd.build, floor) == -1);
    assert(ztStartingBriefing(Build::ZT, 0) == BR_INTRO);
    assert(ztStartingBriefing(Build::ZT, 0x10) == BR_DECOY);
    assert(gd.briefings.at(BR_SUBBASE).lines.at(0).find("Aliens ambushed") != std::string::npos);
    assert(gd.pwCursorHave && gd.fighters.size() == 5);
    for (int fps : {15, 60}) {
        BriefingState page{BR_SUBBASE};
        assert(page.usesZtReader(gd));
        for (int i = 1; i <= 2 * fps; ++i)
            assert(!page.advance(gd, i * 1000 / fps - (i - 1) * 1000 / fps, false, false));
        // $9BBA2: 28 VBlanks fading in, then one pixel per four VBlanks.
        assert(page.scroll == 23);
        assert(!page.advance(gd, 1000, false, true) && page.scroll == 23);
        page.fadeOut = 0;
        assert(!page.advance(gd, 450, false, false));
        assert(page.advance(gd, 17, false, false));
    }
    SelectState card{};
    card.move(-1, 5);
    card.tickSlide(gd.build, 500);
    assert(card.cursor == 4 && card.slideT == 2);
    card.tickSlide(gd.build, 34);
    assert(card.slideT == 0);
    FB fb;
    drawSelectScreen(fb, gd, card, 0, false);
    assert(std::all_of(fb.px.begin(), fb.px.begin() + FBW * 448, [](auto c){return c == 0xff000000u;}));
    drawSelectScreen(fb, gd, card, 7, false);
    assert(std::any_of(fb.px.begin(), fb.px.end(), [](auto c){return c != 0xff000000u;}));
    drawSelectScreen(fb, gd, card, 7, true);
    assert(std::all_of(fb.px.begin(), fb.px.begin() + FBW * 448, [](auto c){return c == 0xff000000u;}));
}

static void subway(GameData& gd, const Rom& rom) {
    Level& level = gd.levels[0];
    // Local EnemyDefinitions $AD4A and the documented floor catalog, before any spawns.
    for (int i = 0; i < 10; ++i) {
        const int addr = 0xad4a + 38 * i;
        assert(100 * enemyHp(rom.u8(addr + 24)) == rom.u16(addr + 18));
    }
    const int count[16] = {36,83,87,91,85,104,122,190,89};
    const int spawn[9][2] = {{16,16},{19,16},{18,16},{7,5},{7,4},{24,27},{7,3},{7,3},{7,4}};
    MetaCache meta;
    meta.reset(&level);
    for (int f = 0; f < 16; ++f) {
        assert(ztEnemiesRemaining(level, f, 0, true) == std::min(count[f],99));
        Camera eye;
        eye.floor = f;
        rcSpawn(eye, level);
        assert(eye.px == (f < 9 ? spawn[f][0] : 8) + .5);
        assert(eye.py == (f < 9 ? spawn[f][1] : 20) + .5);
        assert(eye.dirX == 0 && eye.dirY == -1);
        meta.setFloorSign(f);
        for (int i = 0, place = 100; i < 3; ++i, place /= 10)
            assert(meta.texdefAt(20, i * 2) == rom.u16(0xbbce + 2 * ((165 - f) / place % 10)));
    }
    SubwayTrain train;
    train.script = gd.trainScript;
    train.init(level);
    auto doors = [&](bool present) {
        for (int x : {11,16}) {
            assert(level.cellType(0,x,29) == (present ? 6 : 1));
            assert(projectileStepBlocked(level, 0, x+.5, 29.5));
            rcUpdateDoors(0, x+.5, 29.5, level);
            assert(projectileStepBlocked(level, 0, x+.5, 29.5) != present);
            doorMap().clear();
            doorHoldSet().clear();
        }
    };
    doors(true);
    for (int i = 0; i < 80; ++i) train.tick(level,11,29,0);
    assert(train.state == 2 && train.timer == 10);
    for (int i = 0; i < 11; ++i) train.tick(level,11,28,0);
    assert(train.state == 3);
    doors(false);
    auto script = [&](int base, int frames) {
        for (int i = 0; i < frames; ++i) {
            train.tick(level,11,28,0);
            for (int k = 0; k < 8; ++k)
                assert(level.texorder(0x67+k,0) == rom.u8(base + i*8+k));
        }
    };
    script(0xde6b0,38);
    assert(train.state == 4);
    for (int i = 0; i < 55; ++i) train.tick(level,11,28,0);
    assert(train.state == 1);
    script(0xde578,40);
    assert(train.state == 5);
    doors(true);
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(gd.build == Build::ZTU && ztReleaseEffects() && gd.episodes() == 1);
    static_assert(!usesZtGameplay(Build::BZT_June) && !usesZtGameplay(Build::BZT_July));
    prologue(gd);
    subway(gd, rom);
}
