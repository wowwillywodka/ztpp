// Rev A door occupancy and enemy collision. Pass the ROM as argv[1].
#undef NDEBUG
#include <cassert>
#include "actors.hpp"
#include "faithful.hpp"

static void checkPassage(Level& level, bool horizontal) {
    Camera cam;
    cam.px = horizontal ? 16.5 : 18.5;
    cam.py = horizontal ? 18.5 : 16.5;
    const int key = doorKey(0, 16, 16);
    auto place = [&](Actor& a, double position) {
        a.x = horizontal ? 16.5 : position;
        a.y = horizontal ? position : 16.5;
    };
    auto position = [&](const Actor& a) { return horizontal ? a.y : a.x; };
    auto start = [&](int type, double phase, bool locked = false) -> Actor& {
        clearActors();
        doorMap().clear();
        doorHoldSet().clear();
        if (phase > 0) doorMap()[key] = phase;
        const int door = locked ? (horizontal ? 0x83 : 0x84) : (horizontal ? 6 : 7);
        level.celltypesT[240] = door;
        level.setCell(0, 16, 16, 240);
        spawnEnemyByType(0, 16.5, 16.5, type);
        Actor& a = actors()[0];
        place(a, 15.99);
        a.state = 1;
        a.timer = 40;
        a.aimX = cam.px;
        a.aimY = cam.py;
        return a;
    };
    auto tick = [&]() {
        updateActors(level, cam);
        rcUpdateDoors(0, cam.px, cam.py, level);
        return doorOpen(0, 16, 16);
    };

    for (int type : {0x29, 0x69, 0x67, 0x6a, 0x6b}) {
        Actor& a = start(type, 0);
        updateActors(level, cam);
        assert(position(a) >= 16 && doorOpen(0, 16, 16) == .25);
        rcUpdateDoors(0, cam.px, cam.py, level);
        assert(doorOpen(0, 16, 16) == .5);
        Actor& blocked = start(type, 0, true);
        assert(tick() == 0 && position(blocked) < 16);
    }

    for (int type : {0x2b, 0x68}) {
        Actor& blocked = start(type, 0);
        for (int i = 0; i < 8; ++i) assert(tick() == 0 && position(blocked) < 16);
        // A door in its last closing phase is still a moving $2D/$2E cell.
        for (double phase : {.25, .5, .75, 1.}) {
            Actor& a = start(type, phase);
            assert(tick() == std::min(1., phase + .25) && position(a) >= 16);
            for (int i = 0; i < 20 && position(a) < 17; ++i) {
                const double previous = doorOpen(0, 16, 16);
                const double next = tick();
                assert(next == (position(a) < 17 ? std::min(1., previous + .25) : previous - .25));
            }
            assert(position(a) >= 17);
            a.active = false;
            for (int i = 0; i < 4; ++i) tick();
            assert(!doorMap().count(key));
        }
        // Old saves can contain an enemy stranded inside a closed panel.
        Actor& stranded = start(type, 0);
        place(stranded, 16.49);
        assert(tick() == 0 && position(stranded) < 16.5);
    }

    // A follower processed later in this tick sees the moving door.
    Actor& leader = start(0x29, 0);
    spawnEnemyByType(0, 16.5, 16.5, 0x68);
    Actor& follower = actors()[1];
    place(follower, 15.90);
    follower.state = 1;
    follower.timer = 40;
    follower.aimX = cam.px;
    follower.aimY = cam.py;
    assert(tick() == .5 && position(leader) >= 16 && position(follower) >= 16);
    leader.active = false;
    assert(tick() == .75);

    enemiesFrozen() = true;
    for (int type : {0x2a, 0x2b, 0x65, 0x66, 0x68}) {
        Actor& a = start(type, .25);
        place(a, 16.5);
        assert(tick() == .5);
        a.think = AT_CORPSE;
        assert(tick() == .25 && tick() == 0);
    }
    enemiesFrozen() = false;
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    player().godmode = true;
    Level& level = gd.levels[0];
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    checkPassage(level, true);
    checkPassage(level, false);
}
