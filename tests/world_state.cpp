// World state across floor changes and squad replacement. Run on both ROMs.
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"

static Camera room(Level& level) {
    clearActors();
    clearFloorState();
    alarmCams().clear();
    doorMap().clear();
    doorHoldSet().clear();
    rcResetPickups();
    enemiesFrozen() = false;
    player() = PlayerState{};
    playerFighter() = 0;
    decorFrame() = 0;
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    for (int i = 0; i < 256; ++i) level.celltypesT[i] = i;
    level.envT[0] = 0;
    Camera c;
    c.px = c.py = 16.5;
    c.pxI = c.pyI = 4224;
    return c;
}

static Actor& spawn(int type, double x = 16.75) {
    spawnEnemyByType(0, x, 16.5, type);
    Actor& a = actors()[0];
    a.state = 1;
    a.timer = 20;
    a.aimX = a.x;
    a.aimY = a.y;
    return a;
}

static void crawler(Level& level) {
    for (int pitch : {-16, 0, 9}) {
        auto c = room(level);
        c.pitch = pitch;
        auto& a = spawn(0x65);
        a.z = 1;
        seedZtRandom(1);
        updateActors(level, c);
        if (pitch < 0) {
            assert(a.state == 2 && !a.vz && !a.fireCd && player().hp == 100);
            updateActors(level, c);
            assert(a.z == 1 && a.vz == -3 / 48.);
            for (int i = 0; i < 6; ++i) updateActors(level, c);
            assert(a.z == 0 && !a.vz);
        } else {
            assert(a.state == 1 && a.fireCd == 10 && player().hp == (pitch ? 92 : 94));
        }
    }
    auto c = room(level);
    auto& a = spawn(0x65);
    a.z = 1;
    a.timer = 1;
    c.pitch = -16;
    seedZtRandom(1);
    updateActors(level, c);
    assert(a.state == 1 && a.z == 1 && !a.fireCd); // replan cancels this fall
    seedZtRandom(0);
    updateActors(level, c);
    assert(a.state == 2 && !a.vz); // random drop returns before the countdown

    for (int d : {100, 101, 201, 202}) {
        for (bool diagonal : {false, true}) {
            c = room(level);
            c.px = 16 + 96 / 256.;
            auto& target = spawn(0x65, c.px + d / 256.);
            target.z = 0;
            target.fireCd = 2;
            if (diagonal) level.setCell(0, 16, 16, 2);
            updateActors(level, c);
            assert(player().hp == 100 && target.fireCd == 1);
            updateActors(level, c);
            assert(player().hp == (d <= (diagonal ? 201 : 100) ? 94 : 100));
        }
    }
    c = room(level);
    auto& wall = spawn(0x65, 16 + 223 / 256.);
    wall.aimY += 1;
    level.setCell(0, 17, 16, 1);
    seedZtRandom(0);
    updateActors(level, c);
    assert(wall.state == 8 && wall.vz == 2 / 48.);
    updateActors(level, c);
    assert(wall.z == 2 / 48. && wall.y == 16.5 + 40 / 256.);
    level.setCell(0, 17, 16, 0);
    updateActors(level, c);
    assert(wall.state == 2 && wall.vx == -40 / 256.);
}

static void markers(Level& level) {
    auto c = room(level);
    constexpr int delta[] = {0, -1, 1, -32, 32, 31, 33, -31, -33};
    const int center = level.cellIndex(0, 16, 16);
    for (int mask = 0; mask < 512; ++mask) {
        int first = -1;
        for (int i = 0; i < 9; ++i) {
            const bool used = mask & (1 << i);
            level.mapT[center + delta[i]] = used ? 1 : 0;
            if (!used && first < 0) first = i;
        }
        assert(placePlayerDeathMarker(level, c) == (first >= 0));
        for (int i = 0; i < 9; ++i) {
            const int expected = (mask & (1 << i)) ? 1 : i == first ? 0x2c : 0;
            assert(level.mapT[center + delta[i]] == expected);
        }
    }
    c = room(level);
    level.setCell(0, 16, 16, 0x2b);
    collectEnemyMarkers(level, 0);
    level.setCell(0, 15, 16, 6);
    doorMap()[doorKey(0, 15, 16)] = .75;
    auto& survivor = spawn(0x29, 19.5);
    survivor.hp = 2;
    assert(placePlayerDeathMarker(level, c));
    assert(level.cellType(0, 17, 16) == 0x2c && level.cellType(0, 16, 16) == 0x2b);
    assert(survivor.active && survivor.hp == 2 && pendingOnFloor(0) == 1);
    assert(doorOpen(0, 15, 16) == .75);
    level.celltypesT[0x2c] = 0;
    assert(!placePlayerDeathMarker(level, c));
}

static void persistence(Level& level) {
    auto c = room(level);
    auto& bug = spawn(0x2b);
    bug.state = 2;
    bug.timer = 5;
    c.floor = 1;
    for (int tick = 1; tick <= 7; ++tick) {
        assert(!updateActors(level, c));
        assert(player().hp == 100);
        assert(bug.active == (tick < 7));
    }
    assert(pendingOnFloor(0) == 1);
    c = room(level);
    c.px = 6.5;
    spawn(0x2b, 16.5);
    pendingSpawns().push_back({16,16,0,0x29});
    level.setCell(0, 15, 16, 1);
    updateActors(level, c);
    assert(!bug.active && pendingOnFloor(0) == 2);
    assert(pendingSpawns().back().x == 17 && pendingSpawns().back().y == 16);

    for (int type : {0x2b, 0x2a, 0x29, 0x69}) {
        c = room(level);
        c.px = 6.5;
        auto& walker = spawn(type, 16.5);
        walker.aimX = 15.5;
        updateActors(level, c);
        assert(walker.active && walker.x < 16.5 && !pendingOnFloor(0));
        walker.x = 16.5 - 1 / 256.;
        walker.aimX = 17.5;
        updateActors(level, c);
        assert(!walker.active && pendingOnFloor(0) == 1);
    }

    c = room(level);
    c.px = 5.5;
    auto& boss = spawn(0x6a, 16.5);
    boss.revived = true;
    boss.hp = 10;
    for (int i = 0; i < 8; ++i) updateActors(level, c);
    assert(boss.active && boss.hp == 10 && pendingOnFloor(0) == 0);
    c.floor = 1;
    for (int i = 0; i < 8; ++i) updateActors(level, c);
    assert(!boss.active && pendingOnFloor(0) == 1);
    c.floor = 0;
    c.px = 14.5;
    c.dirX = 1; c.dirY = 0;
    updateEnemySpawns(level, c);
    assert(boss.active && boss.hp == 80 && !boss.revived && !pendingOnFloor(0));

    c = room(level);
    c.px = 5.5;
    auto& blocked = spawn(0x2b);
    for (int y = 15; y <= 17; ++y) for (int x = 15; x <= 17; ++x)
        pendingSpawns().push_back({x,y,0,0x29});
    updateActors(level, c);
    assert(blocked.active && ztEnemiesRemaining(level, 0, 1, true) == 10);
    pendingSpawns().pop_back();
    updateActors(level, c);
    assert(!blocked.active && pendingOnFloor(0) == 9);
    assert(pendingSpawns().back().x == 17 && pendingSpawns().back().y == 17);

    c = room(level);
    auto& dying = spawn(0x2b);
    dying.hp = 0; dying.hitT = 1; dying.vx = dying.vy = 0;
    assert(updateActors(level, c));
    assert(ztEnemiesRemaining(level, 0, 1, true) == 0);
    c.px = 10.75;
    assert(!updateActors(level, c));
    assert(level.cellType(0, 16, 16) == 0x6d && staticActors().empty());

    c = room(level);
    auto& last = spawn(0x29);
    last.hp = 0; last.hitT = 1;
    while (allocActorPtr()) {}
    assert(updateActors(level, c));
    assert(last.active && last.think == AT_CORPSE && (last.drop == 7 || last.drop == 10));
    assert(!allocActorPtr());
}

static void doorsAndLift(Level& level) {
    auto c = room(level);
    level.setCell(0, 16, 16, 6);
    assert(rcUpdateDoors(0, 16.5, 16.5, level));
    assert(doorOpen(0, 16, 16) == .5);
    enemiesFrozen() = true;
    auto& a = spawn(0x2b);
    a.floor = 1;
    updateActors(level, c);
    rcUpdateDoors(0, 15.5, 16.5, level);
    assert(doorOpen(0, 16, 16) == .75);
    a.active = false;
    rcUpdateDoors(1, 16.5, 16.5, level);
    assert(doorOpen(0, 16, 16) == 1);
    rcUpdateDoors(1, 15.5, 16.5, level);
    assert(doorOpen(0, 16, 16) == .75);

    c = room(level);
    for (int i = 0; i < 16; ++i) doorMap()[doorKey(0,i,10)] = 1;
    level.setCell(0, 16, 16, 7);
    assert(!rcUpdateDoors(0, 16.5, 16.5, level));
    auto& opener = spawn(0x29, 15.99);
    opener.aimX = 17.5;
    updateActors(level, c);
    assert(opener.x < 16 && !doorOpen(0,16,16) && doorMap().size() == 16);
    doorMap().erase(doorKey(0,0,10));
    updateActors(level, c);
    assert(doorOpen(0,16,16) == .25 && doorMap().size() == 16);

    for (int offset : {-24,-23,23,24}) {
        c = room(level);
        level.setCell(0, 16, 16, 0x32);
        c.px = 16.; c.py = 16 + 254 / 256.; c.cabin = offset;
        c.turnV = 7; c.turnVel = .5;
        c.fwdV = 12; c.strafeV = 8;
        player().knockVx = .25; player().knockVy = -.5;
        constrainPlayerInLift(c, level);
        assert(c.turnV == 7 && c.turnVel == .5);
        if (std::abs(offset) == 24) {
            assert(c.pxI == 4128 && c.pyI == 4319);
            assert(!c.fwdV && !c.strafeV && !player().knockVx && !player().knockVy);
            c.fwdV = 6;
            constrainPlayerInLift(c, level);
            assert(c.fwdV == 6);
        } else assert(c.fwdV == 12 && c.strafeV == 8 && player().knockVx == .25);
    }
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    auto& level = gd.levels[0];
    crawler(level);
    markers(level);
    persistence(level);
    doorsAndLift(level);
}
