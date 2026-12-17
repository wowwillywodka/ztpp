// Rev A. Coordinates from the move_return_rule events in BlastEm enemy-movement.json.
#undef NDEBUG
#include <array>
#include <cassert>
#include "actors.hpp"

static Camera eye(int x = 3712, int y = 4224) {
    Camera c;
    c.px = x / 256.;
    c.py = y / 256.;
    return c;
}

static void reset(Level& level) {
    clearActors();
    clearFloorState();
    alarmCams().clear();
    doorMap().clear();
    doorHoldSet().clear();
    destructQueue().clear();
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    level.envT[0] = 0;
    for (int type : {0, 1, 2, 6, 7, 0x2b, 0x83}) level.celltypesT[type] = type;
}

static Actor& start(Level& level, int type, int x, int y, int dx, int dy) {
    reset(level);
    spawnEnemyByType(0, 16.5, 16.5, type);
    Actor& a = actors()[0];
    assert(a.active && a.think == AT_ENEMY);
    a.x = x / 256.;
    a.y = y / 256.;
    a.aimX = (x + dx) / 256.;
    a.aimY = (y + dy) / 256.;
    a.state = 1;
    a.timer = 40;
    a.frameT = 1;
    return a;
}

static void position(const Actor& a, int x, int y) {
    if (a.x * 256 != x || a.y * 256 != y)
        std::fprintf(stderr, "type %02x: got (%g,%g), expected (%d,%d)\n", a.srcType,
                     a.x * 256, a.y * 256, x, y);
    assert(a.active && a.x * 256 == x && a.y * 256 == y);
}

static void movement(Level& level) {
    const auto cam = eye();
    // free, slide Y, slide X, blocked corner, diagonal gap
    for (auto [mask, x, y] : {std::array{0,4366,4366}, {1,4319,4366}, {3,4366,4319},
                              {7,4319,4319}, {6,4384,4384}}) {
        Actor& a = start(level, 0x2b, 4336, 4336, 120, 120);
        if (mask & 1) level.setCell(0, 17, 17, 1);
        if (mask & 2) level.setCell(0, 16, 17, 1);
        if (mask & 4) level.setCell(0, 17, 16, 1);
        updateActors(level, cam);
        position(a, x, y);
    }
    for (int type : {1, 2, 6}) {
        Actor& a = start(level, 0x2b, type == 1 ? 4319 : 4336, 4224, 120, 0);
        level.setCell(0, 17, 16, type);
        for (int i = 0; i < 10; ++i) {
            updateActors(level, cam);
            position(a, 4319, 4224);
        }
    }
    Actor& crawler = start(level, 0x65, 4336, 4336, 240, 240);
    level.setCell(0, 17, 17, 1);
    updateActors(level, cam);
    position(crawler, 4319, 4366);
    Actor& west = start(level, 0x2b, 4110, 4224, 0, 0);
    level.setCell(0, 15, 16, 1);
    updateActors(level, cam);
    position(west, 4128, 4224);
    for (auto [x, px, expected] : {std::array{4234,4224,4253}, {4224,4224,4224},
                                  {4255,4224,4255}, {4128,4138,4109}}) {
        Actor& a = start(level, 0x2b, x, 4224, 0, 0);
        level.setCell(0, 15, 16, 1);
        updateActors(level, eye(px, 4224));
        position(a, expected, 4224);
    }
    for (int x : {4300, 4287}) {
        Actor& dog = start(level, 0x68, x, 4224, x == 4300 ? 60 : 144, 0);
        level.setCell(0, 17, 16, 1);
        updateActors(level, cam);
        position(dog, 4287, 4224);
        if (x == 4287) assert(dog.state == 2);
    }
    for (int door : {6, 7, 0x83}) {
        const bool horizontal = door == 7;
        Actor& a = start(level, 0x29, horizontal ? 4224 : 4350, horizontal ? 4350 : 4224,
                         horizontal ? 0 : 360, horizontal ? 360 : 0);
        level.setCell(0, horizontal ? 16 : 17, horizontal ? 17 : 16, door);
        updateActors(level, cam);
        position(a, horizontal ? 4224 : door == 6 ? 4440 : 4319, horizontal ? 4440 : 4224);
    }
    Actor& bot = start(level, 0x66, 4224, 4224, 512, 0);
    bot.state = 8;
    updateActors(level, cam);
    position(bot, 4256, 4224);
    assert(bot.vx * 256 == 64);
    Actor& patrol = start(level, 0x66, 4224, 4224, 0, 0);
    patrol.state = 0;
    patrol.patrolDir = 6;
    level.setCell(0, 17, 16, 1);
    updateActors(level, cam);
    position(patrol, 4224, 4224);
    assert(patrol.patrolDir == 7);
    Actor& recoil = start(level, 0x2b, 4224, 4224, 0, 0);
    recoil.hitT = 1;
    recoil.vx = 600 / 256.;
    level.setCell(0, 17, 16, 1);
    updateActors(level, cam);
    position(recoil, 4824, 4224);
    Actor& asym = start(level, 0x2b, 4224, 4224, -5, 5);
    updateActors(level, cam);
    position(asym, 4222, 4225);
    Actor& boss = start(level, 0x67, 4224, 4224, -8, 8);
    updateActors(level, cam);
    position(boss, 4224, 4225);
}

static void visibility(Level& level) {
    auto cam = eye(2176, 2176);
    auto check = [&](int x, int y, bool wake, int wall = 0, int env = 0) {
        reset(level);
        level.envT[0] = env;
        if (wall) level.setCell(0, 9, 8, wall);
        level.setCell(0, x, y, 0x2b);
        collectEnemyMarkers(level, 0);
        assert(pendingOnFloor(0) == 1);
        updateEnemySpawns(level, cam);
        assert(aliveEnemies(0) == int(wake) && pendingOnFloor(0) == int(!wake));
    };
    check(16, 8, false);
    cam.px += 1 / 256.;
    check(16, 8, true);
    cam.px -= 1 / 256.;
    check(14, 12, false);
    check(14, 11, true);
    check(14, 8, false, 0, 1);
    check(11, 8, false, 1);
    check(11, 8, false, 6);
    check(5, 8, false);
    cam.dirX = -1;
    updateEnemySpawns(level, cam);
    assert(aliveEnemies(0) == 1 && pendingOnFloor(0) == 0);
    assert(actors()[0].timer == 20 && actors()[0].aimX == cam.px && actors()[0].aimY == cam.py);
    updateActors(level, cam);
    position(actors()[0], 1438, 2176);
}

static void fillPool() {
    static_assert(MAX_ACTORS == 256);
    for (int i = 0; i < MAX_ACTORS; ++i) {
        auto* a = allocActorPtr();
        assert(a && a == &actors()[i]);
        a->think = AT_ENEMY;
        a->srcType = 0x2b;
        a->hp = 500 + i;
        a->floor = 2;
    }
    assert(!allocActorPtr());
}

static void checkPopulation(GameData& gd) {
    // All unvisited maps, then their collected markers with every slot occupied.
    // Moving the camera must not consume any marker, even temporarily.
    for (int ep = 0; ep < gd.episodes(); ++ep) {
        auto& level = gd.levels[ep];
        clearFloorState();
        clearActors();
        for (int f = 0; f < level.floors; ++f) {
            int before = ztEnemiesRemaining(level, f, 0, true);
            collectEnemyMarkers(level, f);
            assert(ztEnemiesRemaining(level, f, 1u << f, true) == before);
        }
        fillPool();
        const auto initial = pendingSpawns();
        for (int pass = 0; pass < 2; ++pass) {
            for (const auto& m : initial) {
                Camera c;
                c.floor = m.floor;
                c.px = m.x + 0.5;
                c.py = m.y + 0.5;
                updateEnemySpawns(level, c);
            }
        }
        assert(initial.size() == pendingSpawns().size());
        for (size_t i = 0; i < initial.size(); ++i) {
            const auto& a = initial[i];
            const auto& b = pendingSpawns()[i];
            assert(a.x == b.x && a.y == b.y && a.floor == b.floor && a.ct == b.ct && !b.alarmPending);
        }
        for (int i = 0; i < MAX_ACTORS; ++i) assert(actors()[i].hp == 500 + i);
        // Release one slot at a time. Every marker must eventually become a
        // real actor of the right type, without overwriting any of the others.
        auto& slot = actors().back();
        for (size_t left = initial.size(); left > 0; --left) {
            slot.active = false;
            const auto m = pendingSpawns().front();
            Camera cam;
            cam.floor = m.floor;
            cam.px = m.x + 0.5;
            cam.py = m.y + 0.5;
            updateEnemySpawns(level, cam);
            assert(slot.active && slot.think == AT_ENEMY && slot.srcType == m.ct && slot.floor == m.floor);
            position(slot, 256 * m.x + 128, 256 * m.y + 128);
            assert(pendingSpawns().size() == left - 1);
        }
        std::printf("episode %d: %zu dormant markers preserved and recovered\n", ep + 1, initial.size());
    }
}

static void capacity(Level& level) {
    reset(level);
    fillPool();
    auto cam = eye(2176, 2176);
    level.setCell(0, 11, 8, 0x2b);
    level.setCell(0, 5, 8, 0x2b);
    collectEnemyMarkers(level, 0);
    updateEnemySpawns(level, cam);
    wakeBlastMarkers(level, 0, cam.px, cam.py, cam);
    assert(ztEnemiesRemaining(level, 0, 1, true) == 2);
    cam.floor = 1;
    actors()[0].active = false;
    updateEnemySpawns(level, cam);
    assert(pendingOnFloor(0) == 2 && !actors()[0].active);
    cam.floor = 0;
    updateEnemySpawns(level, cam);
    position(actors()[0], 2944, 2176);
    assert(pendingOnFloor(0) == 1 && pendingSpawns()[0].x == 5);
    actors()[0].active = false;
    assert(ztEnemiesRemaining(level, 0, 1, true) == 1);
    cam.dirX = -1;
    updateEnemySpawns(level, cam);
    position(actors()[0], 1408, 2176);
    assert(pendingOnFloor(0) == 0);
    clearActors();
    assert(ztEnemiesRemaining(level, 0, 1, true) == 0);
}

static void revisit(Level& level) {
    reset(level);
    // One Bug is visible on each floor. The other is behind a wall throughout.
    for (int f : {0, 1}) {
        level.setCell(f, 11, 8, 0x2b);
        level.setCell(f, 12, 8, 1);
        level.setCell(f, 13, 8, 0x2b);
        collectEnemyMarkers(level, f);
    }
    for (int pass = 0; pass < 16; ++pass) {
        auto cam = eye(2176, 2176);
        cam.floor = pass & 1;
        updateEnemySpawns(level, cam);
        assert(aliveEnemies(cam.floor) == 1 && pendingOnFloor(cam.floor) == 1);
        cam = eye(7040, 7040);
        cam.floor = 1 - (pass & 1);
        for (int t = 0; t < 8; ++t) {
            updateEnemySpawns(level, cam);
            updateActors(level, cam);
            for (int f : {0, 1}) {
                assert(ztEnemiesRemaining(level, f, 3, true) == 2);
                assert(std::count_if(pendingSpawns().begin(), pendingSpawns().end(), [f](const PendingSpawn& m) {
                    return m.floor == f && m.x == 13 && m.y == 8 && m.ct == 0x2b;
                }) == 1);
            }
        }
        assert(pendingSpawns().size() == 4);
    }
}

static void alarm(Level& level) {
    reset(level);
    fillPool();
    auto cam = eye();
    cam.floor = 1;
    level.setCell(0, 15, 16, 6);
    level.setCell(1, 15, 16, 6);
    for (int f : {0, 1}) {
        level.setCell(f, 11, 11, 0x2b);
        level.setCell(f, 22, 16, 0x2b);
        collectEnemyMarkers(level, f);
    }
    alarmCams().push_back({16, 16, 0, 1, 1, false});
    updateAlarmCams(level, 1, cam.px, cam.py);
    assert(alarmCams()[0].state == 2 && alarmCams()[0].timer == 0);
    assert(destructQueue().size() == 1 && destructQueue()[0].floor == 0);
    assert(pendingOnFloor(0) == 2 && pendingOnFloor(1) == 2);
    actors()[7].active = false;
    updateEnemySpawns(level, cam);
    assert(actors()[7].floor == 0 && actors()[7].state == 0);
    position(actors()[7], 2944, 2944);
    assert(pendingOnFloor(0) == 1 && pendingOnFloor(1) == 2);
    updateAlarmCams(level, 1, cam.px, cam.py);
    assert(destructQueue().size() == 1);
    alarmCams().push_back({14, 16, 0, 0, 0, false});
    alarmCams().push_back({14, 15, 0, 1, 1, true});
    updateAlarmCams(level, 1, cam.px, cam.py);
    assert(alarmCams()[1].state == 0 && destructQueue().size() == 1);
}

static void cadence(Level& level, int fps) {
    Actor& a = start(level, 0x2b, 4224, 4224, 1000, 0);
    Camera c = eye();
    int credit = 0, ticks = 0;
    for (int frame = 1; frame <= fps; ++frame) {
        credit += (frame * 1000 / fps - (frame - 1) * 1000 / fps) * 15;
        while (credit >= 1000) {
            credit -= 1000;
            updateEnemySpawns(level, c);
            updateActors(level, c);
            position(a, 4224 + 30 * ++ticks, 4224);
        }
    }
    assert(ticks == 15);
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    player().godmode = true;
    checkPopulation(gd);
    auto& level = gd.levels[0];
    movement(level);
    visibility(level);
    capacity(level);
    revisit(level);
    alarm(level);
    cadence(level, 15);
    cadence(level, 60);
}
