// Rev A, BlastEm player-weapons fixtures. Positions in 8.8 cells, Z relative to eye level.
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"

static Inventory start(int fuel) {
    Inventory inv;
    inv.carried = {13};
    inv.current = 13;
    inv.ammo[13] = (fuel + 255) / 256;
    inv.flameUsed = inv.ammo[13] * 256 - fuel;
    assert(beginZtFlame(inv));
    return inv;
}

static int fuel(const Inventory& inv) {
    return inv.ammo[13] * 256 - inv.flameUsed;
}

static void tick(Inventory& inv, Level& level, const Camera& cam, bool held) {
    updateActors(level, cam, &inv);
    updateHeld(inv);
    updateZtFlame(inv, level, cam, held);
}

static Actor& target(const Camera& cam, int distance, int hp) {
    Actor& a = allocActor();
    a.think = AT_ENEMY;
    a.srcType = 0x2b;
    a.hp = hp;
    a.x = cam.px + distance / 256.0;
    a.y = cam.py;
    return a;
}

static void checkHeld(Level& level, const Camera& cam) {
    // Recorded jitter sequence for seed $12345678, two stationary targets.
    seedZtRandom(0x12345678);
    Actor& near = target(cam, 400, 50);
    Actor& far = target(cam, 440, 50);
    auto inv = start(2048);
    const int velocity[][2] = {{55,2}, {51,12}, {62,8}, {55,-5}, {53,7}};
    const int charge[] = {1792,1792,1728,1664,1600};
    for (int i = 0; i < 5; ++i) {
        tick(inv, level, cam, true);
        const Actor& a = actors()[i + 2];
        assert(a.active && a.think == AT_FLAME && a.timer == 4);
        assert(a.x * 256 == 3776 && a.y * 256 == 4224);
        assert(a.vx * 256 == velocity[i][0] && a.vy * 256 == velocity[i][1]);
        assert(a.z * 64 == 20 && a.vz * 64 == 2);
        assert(fuel(inv) == charge[i] && inv.fire == (i ? 3 : 2));
        if (i == 0) {
            for (const auto& fx : worldFx()) assert(!fx.flameParticle);
        }
    }
    const Actor& first = actors()[2];
    assert(first.think == AT_FIRE && first.timer == 16);
    assert(first.x * 256 == 3941 && first.y * 256 == 4230 && first.z == 0);
    assert(near.hp * 100 - near.meleeDamageRemainder == 4150);
    assert(far.hp * 100 - far.meleeDamageRemainder == 4190);
    assert(!near.vx && !near.vy && !far.vx && !far.vy);
    tick(inv, level, cam, false);
    assert(inv.fire == 4 && fuel(inv) == 1600 && actors()[7].think == AT_FLAME);
    tick(inv, level, cam, false);
    assert(!inv.fire && !actors()[8].active);
}

static void checkRandomStream(Level& level, const Camera& cam) {
    clearActors();
    seedZtRandom(0x12345679);
    auto inv = start(2048);
    tick(inv, level, cam, true);
    assert(actors()[0].vx * 256 == 62 && actors()[0].vy * 256 == 3);
    enemyRng(); // Consume the second sample on another actor.
    tick(inv, level, cam, true);
    assert(actors()[1].vx * 256 == 53 && actors()[1].vy * 256 == 1);
}

static void checkTrace(Level& level, const Camera& cam, int doorId) {
    // BlastEm at $1441C. The wall grazes the ray to (4100,4070) between samples.
    struct Case { bool corner; double door; int impactX, hp1, hp2; };
    const Case cases[] = {
        {true, 0, 3941, 4215, 4190},
        {false, 0, 3831, 5000, 5000},
        {false, 0.25, 3941, 4150, 4190},
    };
    for (const auto& c : cases) {
        clearActors();
        seedZtRandom(0x12345678);
        level.setCell(0, 15, 15, c.corner ? 1 : 0);
        level.setCell(0, 15, 16, c.corner ? 0 : doorId);
        doorMap()[doorKey(0, 15, 16)] = c.door;
        auto& first = target(cam, c.corner ? 388 : 400, 50);
        if (c.corner) first.y = 4070.0 / 256;
        auto& second = target(cam, 440, 50);
        auto inv = start(2048);
        tick(inv, level, cam, true);
        const auto& flame = actors()[2];
        for (int i = 0; i < 5 && flame.think == AT_FLAME; ++i) tick(inv, level, cam, false);
        assert(flame.think == AT_FIRE && flame.x * 256 == c.impactX);
        assert(first.hp * 100 - first.meleeDamageRemainder == c.hp1);
        assert(second.hp * 100 - second.meleeDamageRemainder == c.hp2);
    }
    doorMap().clear();
    level.setCell(0, 15, 16, 0);
}

static void checkSelfDamage(Level& level, const Camera& cam) {
    auto impact = [&](int distance) {
        Actor& a = allocActor();
        a.think = AT_FLAME;
        a.timer = 1;
        a.x = cam.px + distance / 256.0;
        a.y = cam.py;
    };
    for (int d : {42, 43, 47, 48}) {
        clearActors();
        resetPlayerHP();
        player().crouchY = -16;
        player().armor = 50;
        impact(d);
        updateActors(level, cam);
        assert(player().hp == (d == 48 ? 100 : d < 43 ? 84 : 85));
        assert(player().armor == 50);
    }
    clearActors();
    resetPlayerHP();
    Inventory inv;
    inv.carried = {13, 5};
    inv.ammo[5] = 1;
    impact(32);
    impact(32);
    updateActors(level, cam, &inv);
    assert(!inv.has(5) && inv.ammo[5] == 0);
    assert(player().hp == 84 && player().armor == 50);
    player() = {};
}

static void checkCharge(Level& level, const Camera& cam) {
    for (int left : {0, 511, 512, 513, 767, 768, 1280})
        assert(ztFlameFuelLow(start(256 + left)) == (left >= 512 && left < 768));
    struct Case { int initial, pulses, left; bool held; };
    const Case cases[] = {{2048,3,1792,false}, {256,3,0,true}, {320,3,0,true}, {321,4,0,true}};
    for (const auto& c : cases) {
        clearActors();
        auto inv = start(c.initial);
        for (int i = 0; i <= c.pulses; ++i) tick(inv, level, cam, c.held);
        assert(inv.fire == 0 && fuel(inv) == c.left);
        assert(inv.has(13) == (c.left != 0));
        assert(inv.switching == (c.left == 0));
        for (int i = 0; i < c.pulses; ++i) assert(actors()[i].think == AT_FLAME);
        assert(!actors()[c.pulses].active);
    }
    clearActors();
    auto inv = start(2048);
    for (auto& a : actors()) { a = {}; a.active = true; }
    for (int i = 0; i < 3; ++i) tick(inv, level, cam, true);
    assert(fuel(inv) == 1728);
    for (auto& a : actors()) assert(a.think != AT_FLAME);
}

static void checkFlight(Level& level, const Camera& cam) {
    clearActors();
    auto inv = start(2048);
    tick(inv, level, cam, false);
    Actor& a = actors()[0];
    assert(a.timer == 255);
    const int z[] = {-10,-9,-9,-10,-12,-15,-19,-24};
    for (int height : z) {
        updateActors(level, cam);
        assert(a.think == AT_FLAME && a.z * 64 - 32 == height);
    }
    const double x = a.x, y = a.y;
    for (int phase = 0; phase < 16; ++phase) {
        updateActors(level, cam);
        assert(a.active && a.think == AT_FIRE && a.x == x && a.y == y);
        const auto& fx = worldFx().front();
        assert(fx.effect == EffectSprite::FadingFire && fx.phase == phase);
        assert(fx.tile == 0 && fx.variant == (decorFrame() & 1));
    }
    updateActors(level, cam);
    assert(!a.active);

    clearActors();
    level.setCell(0, 15, 16, 1);
    Actor& behind = target(cam, 400, 50);
    fireSpawn(inv, level, cam);
    Actor& blocked = actors()[1];
    assert(blocked.timer == 255);
    while (blocked.think == AT_FLAME) {
        const double oldX = blocked.x;
        updateActors(level, cam);
        if (blocked.think == AT_FIRE) assert(blocked.x == oldX && oldX < 15);
    }
    assert(behind.hp == 50);
}

static void checkImpactSound(const Rom& rom, const GameData& gd, Level& level, Camera cam) {
    assert(SDL_AudioInit("dummy") == 0);
    soundOn() = true;
    snd::load(rom, gd.sndSamp, gd.sndPatch, gd.sndSeq, gd.sndSfx, gd.sndSfxCount);
    assert(snd::dev());
    SDL_PauseAudioDevice(snd::dev(), 1); // Keep each new FM voice observable.
    const auto& sound = snd::sfxTable().at(0x6d);
    assert(sound.type == 1 && rom.u8(0x32) < level.floors);
    auto voices = [&]() -> int {
        if (snd::usingRomDriver()) {
            int l, r;
            for (int i = 0; i < 2500; ++i) snd::genNative(l, r);
            auto state = snd::channelMonitor();
            return std::count(state.begin(), state.end(), 2);
        }
        return std::count_if(snd::fmv(), snd::fmv() + snd::FM_VOICES,
            [&](const auto& v) { return v.active && v.patch == sound.p1; });
    };
    for (bool dual : {false, true}) {
        snd::setDual(dual);
        for (int f = 0; f < level.floors; ++f) {
            clearActors();
            cam.floor = f;
            level.setCell(f, 15, 16, 1);
            Actor& a = allocActor();
            a.think = AT_FLAME;
            a.floor = f;
            a.timer = 255;
            a.x = 14.875;
            a.y = cam.py;
            a.z = a.vx = 0.25;
            const auto before = voices();
            updateActors(level, cam);
            assert(a.think == AT_FIRE && a.x == 14.875);
            assert(voices() - before == (f == rom.u8(0x32)));
        }
    }
    SDL_CloseAudioDevice(snd::dev());
    snd::dev() = 0;
    SDL_AudioQuit();
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    enemiesFrozen() = true;
    auto& level = gd.levels[0];
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    Camera cam;
    cam.px = 3712.0 / 256;
    cam.py = 4224.0 / 256;
    cam.angI = 128;
    checkHeld(level, cam);
    checkRandomStream(level, cam);
    checkTrace(level, cam, gd.build == Build::ZTU ? 3 : 11);
    checkSelfDamage(level, cam);
    checkCharge(level, cam);
    checkFlight(level, cam);
    checkImpactSound(rom, gd, level, cam);
}
