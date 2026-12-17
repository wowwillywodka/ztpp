// Compare both layouts without writing profiles or modifying the input files.
#undef NDEBUG
#include "launcher_data.hpp"
#include "profile.hpp"
#include "weapons.hpp"
#include <algorithm>
#include <cassert>

static void assets(GameData& us, GameData& de, const Rom& original, const Rom& german) {
    assert(de.episodes() == 3 && de.levelNames == us.levelNames);
    for (int i = 0; i < 3; ++i) {
        assert(de.levels[i].ok && de.levels[i].mapT == us.levels[i].mapT);
        for (int id = 0; id < 256; ++id)
            assert(de.levels[i].celltypesT[id] == us.levels[i].celltypesT[id]);
    }
    assert(de.wall.data == us.wall.data && de.hud == us.hud);
    assert(de.heldGfx == us.heldGfx && de.hudIcons == us.hudIcons);
    assert(std::equal(de.heldBlockForId, de.heldBlockForId + 15, us.heldBlockForId));
    assert(de.pauseMap.collision == us.pauseMap.collision && de.pauseMap.labels == us.pauseMap.labels);
    assert(de.pauseMap.cells == us.pauseMap.cells && de.pauseMap.captions == us.pauseMap.captions);
    assert(de.levelNames[44].empty() && de.pauseMap.captions[44].empty());
    assert(de.pauseMap.marker == us.pauseMap.marker && de.idCards == us.idCards);
    assert(de.titleFighter == us.titleFighter && de.titleMenu == us.titleMenu);
    assert(de.accoladeFrames == us.accoladeFrames && de.introFrames == us.introFrames);
    assert(de.copyrightScreen == us.copyrightScreen && de.selArrow == us.selArrow);
    assert(de.briefings.size() == 10);
    for (int i = 0; i < 10; ++i) {
        assert(de.briefings[i].bg == us.briefings[i].bg);
        assert(de.briefings[i].lines == us.briefings[i].lines);
    }
    auto animate = [](const Rom& rom, Panorama& city) {
        CityPanoramaAnimation anim;
        seedZtRandom(123);
        anim.reset(rom, city);
        for (int i = 0; i < 48; ++i) anim.tick(rom, city);
    };
    animate(original, us.bgCity);
    animate(german, de.bgCity);
    assert(de.bgCity.px == us.bgCity.px && de.bgSpace.px == us.bgSpace.px);
    assert(de.obj.data.size() == 66 * 512);
    for (int i = 0; i < 66; ++i) {
        const auto tile = de.obj.data.begin() + i * 512;
        bool same = std::equal(tile, tile + 512, us.obj.data.begin() + i * 512);
        assert(same == (i != 61 && i != 62));
    }
    for (int i = 0; i < 10; ++i) assert(g_enemyAnim[i].ok);
    for (int marker : {0x29, 0x2a}) {
        const int i = enemyGfxSlot(enemySpawnType(marker));
        assert(i == 7);
        assert(!g_enemyWalk[i].empty());
    }
}

static const EnemySprite& mapCorpse(int cellType) {
    const int slot = decorCorpseSlot(cellType);
    assert(slot >= 0);
    const auto& frames = g_enemyAnim[slot].frames(ZT_CORPSE_ANIMATION[slot]);
    assert(!frames.empty() && frames.front().ok);
    return frames.front();
}

static void enemies(Level level) {
    clearActors();
    clearFloorState();
    player() = PlayerState{};
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    level.envT[0] = 0;
    Camera c;
    c.px = c.py = 16.5;
    c.pxI = c.pyI = 4224;
    for (int marker : {0x29, 0x2a, 0x69}) {
        clearActors();
        Actor* a = spawnOneEnemy(level, 0, 18, 16, marker);
        assert(a && a->srcType == 0x69 && a->hp == (marker == 0x2a ? 4 : 6));
        assert(!a->xformT && !a->variant && snd::enemyAppearSfx(a->srcType) == 0x20);
        a->state = a->timer = 1;
        a->aimX = a->x;
        a->aimY = a->y;
        seedZtRandom(0); // first roll passes the Sentry grenade mask
        updateActors(level, c);
        assert(a->state == 2 && a->atkPose == (level.area == 1));
        a->hp = 0;
        a->hitT = 1;
        a->vx = a->vy = 0;
        updateActors(level, c);
        assert(a->think == AT_CORPSE);
        c.px = a->x;
        c.py = a->y;
        Inventory inv{};
        seedZtRandom(0);
        const int item = level.area == 1 ? 7 : 10;
        assert(rcTryCorpsePickup(inv, c) == item);
        assert(inv.ammo[item] == (item == 7 ? 1 : 2));
        assert(rcTryCorpsePickup(inv, c) == -1);
        c.px = c.py = 16.5;
    }
    // A live Sentry must survive eviction even on maps without a $69 tile.
    clearActors();
    c.px = 5.5;
    spawnEnemyByType(0, 16.5, 16.5, 0x29);
    auto& a = actors()[0];
    a.state = 1;
    a.timer = 20;
    a.aimX = a.x;
    a.aimY = a.y;
    updateActors(level, c);
    assert(!a.active && pendingOnFloor(0) == 1 && pendingSpawns().back().ct == 0x69);
    c.px = 15.5;
    updateEnemySpawns(level, c);
    assert(pendingOnFloor(0) == 0 && actors()[0].active && actors()[0].srcType == 0x69);
}

int main(int argc, char** argv) {
    Rom original, german;
    assert(argc == 3 && original.load(argv[1]) && german.load(argv[2]));
    launcher::Entry entry;
    assert(launcher::probeRom(argv[2], entry, false) && entry.canPlay(false));
    assert(entry.kind == RomKind::Original && entry.build == Build::ZT_German);
    assert(profileDirectory(entry).generic_string() == "profiles/zt_german");
    GameData us, de;
    assert(loadGameDataFromRom(us, original));
    const auto fallenFighter = mapCorpse(0x2c).argb;
    const auto soldier = mapCorpse(0x6c).argb;
    assert(loadGameDataFromRom(de, german));
    // Map corpses keep their human banks even where living soldiers become Sentries.
    assert(mapCorpse(0x2c).argb == fallenFighter);
    assert(mapCorpse(0x6c).argb == soldier);
    const auto& throwing = g_enemyAnim[7].frames(11);
    assert(!throwing.empty() && mapCorpse(0x2c).argb != throwing.front().argb);
    assert(de.sndPatch == german.u32(0xc5b10) && de.sndSeq == german.u32(0xc5b04));
    assert(de.sndSamp == german.u32(0xc5afe));
    assert(ztReleaseEffects() && germanEnemies() && de.build == Build::ZT_German);
    assets(us, de, original, german);
    for (const auto& level : de.levels) enemies(level);
    assert(SDL_Init(SDL_INIT_AUDIO) == 0);
    snd::load(german, de.sndSamp, de.sndPatch, de.sndSeq, de.sndSfx, de.sndSfxCount);
    assert(snd::dev() && snd::usingRomDriver() && snd::sfxCount() == 162);
    SDL_CloseAudioDevice(snd::dev());
    SDL_Quit();
    german.data[0x200] ^= 1;
    assert(!identifyRom(german).supported());
    GameData again;
    assert(loadGameDataFromRom(again, original) && !germanEnemies());
    assert(enemySpawnType(0x29) == 0x29 && enemyHp(0x29) == 4);
}
