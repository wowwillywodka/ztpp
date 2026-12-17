// Rev A BlastEm fixtures: earth-final-boundaries, space-boss-boundaries,
// projectile-collisions. Coordinates below are in 1/256 cells.
#undef NDEBUG
#include <cassert>
#include "actors.hpp"

static Camera eye(int x = 3712, int y = 4224) {
    Camera c;
    c.px = x / 256.;
    c.py = y / 256.;
    return c;
}

static void reset() {
    clearActors();
    player() = PlayerState{};
    playerFighter() = 1;
}

// Invert the Rev A LCG so the next draw lands on the requested boundary.
static void nextRoll(uint32_t value) {
    seedZtRandom((value - 1) * 0x4e552ebbu);
}

static Actor& boss(int type, int phase, int x = 4224, int y = 4224) {
    reset();
    spawnEnemyByType(0, x / 256., y / 256., type);
    Actor& a = actors()[0];
    a.state = 2;
    a.timer = phase;
    a.aimX = a.x;
    a.aimY = a.y;
    return a;
}

static Actor& shot(int x, int vx, int z = 0, int vz = 0) {
    reset();
    Actor& s = allocActor();
    s.think = AT_ENEMY_SHOT;
    s.state = 1;
    s.x = x / 256.;
    s.y = 16.5;
    s.vx = vx / 256.;
    s.z = z;
    s.vz = vz;
    return s;
}

static void choices(Level& level) {
    const auto cam = eye(4120);
    for (int hp : {1999, 2000}) for (unsigned roll : {0u, 128u, 65536u, 65664u}) {
        Actor& a = boss(0x6a, 1);
        a.state = 1;
        a.hp = 20;
        a.meleeDamageRemainder = 2000 - hp;
        nextRoll(roll);
        updateActors(level, cam);
        const bool ranged = hp == 1999 && (roll & 128);
        const int chosen = ranged ? 2 : (roll & 65536) ? 3 : 4;
        assert(a.state == chosen && a.timer == 9);
        for (int t = 8; t >= 3; --t) {
            updateActors(level, cam);
            assert(a.timer == t && a.state == chosen);
            if (t >= 4 && t <= 6) {
                assert(!worldFx().empty() && worldFx().front().animation == (ranged ? 4 : 2));
            }
        }
        assert(player().hp == (ranged ? 73 : 88));
        assert(ztRandomNext() == roll * 0xbb40e673u + 1);
    }
    for (int goal : {48, 52}) {
        Actor& a = boss(0x6a, 20);
        a.state = 1;
        a.aimX += goal / 256.;
        nextRoll(0);
        updateActors(level, cam);
        assert(a.x * 256 == (goal == 48 ? 4233 : 4234));
        assert(a.timer == (goal == 48 ? 9 : 19));
        assert(a.state == (goal == 48 ? 4 : 1));
    }
    for (int state : {3, 4}) for (int distance : {127, 128}) {
        Actor& a = boss(0x6a, 6);
        a.state = state;
        updateActors(level, eye(4224 - distance));
        assert(player().hp == (distance == 127 ? 88 : 100));
    }
}

static void bursts(Level& level) {
    for (int type : {0x6b, 0x6a}) {
        for (int t : {7, 6, 5, 4, 3}) {
            Actor& a = boss(type, t + 1);
            updateActors(level, eye());
            assert(a.state == 2 && a.timer == t);
            assert(player().hp == (t >= 4 && t <= 6 ? 91 : 100));
        }
        for (int d : {1023, 1024}) {
            boss(type, 7);
            updateActors(level, eye(4224 - d));
            assert(player().hp == (d == 1023 ? 91 : 100));
        }
        Actor& blocked = boss(type, 7);
        level.setCell(0, 15, 16, 1);
        updateActors(level, eye());
        assert(blocked.state == 1 && player().hp == 100);
        level.setCell(0, 15, 16, 0);
        for (int pitch : {-1, 0}) for (int light : {0, 1}) {
            const int limit = pitch < 0 ? (light ? 379 : 512) : (light ? 768 : 1024);
            for (int q : {limit - 1, limit}) {
                if (q == 1024) continue;
                boss(type, 7);
                Camera cam = eye();
                cam.pitch = pitch;
                level.envT[0] = light;
                nextRoll(q << 8);
                updateActors(level, cam);
                assert(player().hp == (q == limit ? 100 : pitch ? 95 : 91));
            }
        }
        level.envT[0] = 0;
    }
    enemyTimerScale() = 2;
    boss(0x6b, 20);
    for (int t = 0; t < 19; ++t) updateActors(level, eye());
    assert(player().hp == 73);
    enemyTimerScale() = 1;
    Actor& a = boss(0x6b, 0);
    a.state = 1;
    updateActors(level, eye());
    assert(a.timer == 255 && a.state == 1);
}

static void launch(Level& level) {
    const Camera cam = eye(3824, 5504);
    for (int slot : {0, 1}) {
        boss(0x67, 6, 4224, 5504);
        if (!slot) std::swap(actors()[0], actors()[1]);
        nextRoll(7u << 16);
        updateActors(level, cam);
        Actor& a = actors()[slot];
        assert(a.active && a.think == AT_ENEMY_SHOT);
        assert(a.x * 256 == 4195 && a.y * 256 == 5504 && a.vx * 256 == -57 && a.vy == 0);
        assert(a.z == 8 && a.vz == 3);
        actors()[1 - slot].active = false;
        updateActors(level, cam);
        assert(a.active && a.x * 256 == 4138 && a.z == 11);
    }
    Actor& b = boss(0x67, 6, 4224, 5504);
    while (allocActorPtr()) {}
    nextRoll(0x12345678);
    updateActors(level, cam);
    assert(b.timer == 5 && ztRandomNext() == 0x12345678);
    actors()[5].active = false;
    updateActors(level, cam);
    assert(b.timer == 4 && !actors()[5].active);
}

static void collisions(Level& level) {
    Camera c = eye();
    for (int d : {64, 65}) {
        Actor& a = shot(3712 + d + 32, -32);
        updateActors(level, c);
        assert(a.x * 256 == 3712 + d && a.active == (d == 65));
        assert(player().hp == (d == 64 ? 91 : 100));
    }
    for (int z : {-9, -8, 8, 9}) for (int pitch : {-1, 0, 1}) {
        Actor& a = shot(3776, 0, z);
        c.pitch = pitch;
        updateActors(level, c);
        const bool missed = (z < -8 && pitch > 0) || (z > 8 && pitch < 0);
        assert(a.active == missed);
        assert(player().hp == (missed ? 100 : pitch < 0 ? 95 : pitch > 0 ? 89 : 91));
    }
    c.pitch = 0;
    for (int sign : {-1, 1}) {
        Actor& a = shot(4112, 0, sign * 27, sign * 3);
        a.timer = 80;
        for (int i = 0; i < 96; ++i) updateActors(level, c);
        assert(a.active && a.z == sign * 28 && a.vz == sign * 3);
    }
    Actor& crossed = shot(3584, 256);
    updateActors(level, c);
    assert(crossed.active && player().hp == 100);
    Actor& blocked = shot(3680, 32);
    level.setCell(0, 14, 16, 1);
    updateActors(level, c);
    assert(!blocked.active && blocked.x * 256 == 3680 && player().hp == 100);
    level.setCell(0, 14, 16, 0);
    Actor& other = shot(3776, 0);
    other.floor = 1;
    updateActors(level, c);
    assert(!other.active && player().hp == 100);
    Actor& rejected = shot(3776, 0);
    player().godmode = true;
    updateActors(level, c);
    assert(!rejected.active && player().hp == 100);
    Actor& hit = shot(3776, 0);
    spawnEnemyByType(0, hit.x, hit.y, 0x2b);
    const int hp = actors()[1].hp;
    updateActors(level, c);
    assert(!hit.active && actors()[1].hp == hp && player().hp == 91);
}

static void passage(Level& level, bool open) {
    const auto cam = eye();
    assert(enemyLOS(level, 0, 16.5, 16.5, 18.5, 16.5) == open);
    assert(projectileStepBlocked(level, 0, 17.0625, 16.5) != open);
    for (int kind : {AT_ENEMY_SHOT, AT_BULLET, AT_GRENADE}) {
        Actor& a = shot(4336, 32);
        a.think = kind;
        a.state = kind == AT_ENEMY_SHOT;
        a.z = kind == AT_GRENADE ? .5 : 0;
        a.timer = 40;
        updateActors(level, cam);
        if (open) assert(a.active && a.think == kind && a.x * 256 == 4368);
        else if (kind == AT_ENEMY_SHOT) assert(!a.active);
        else if (kind == AT_GRENADE) assert(a.vx < 0 && a.x < 17);
        else assert(a.think == AT_EXPLOSION);
    }
}

static void doors(Level& level) {
    for (int type : {6, 7}) {
        level.setCell(0, 17, 16, type);
        passage(level, false);
        // Use the ordinary door-opening AI and game door updater.
        Actor& opener = boss(0x29, 40, 4336);
        opener.state = 1;
        opener.aimX = 18.5;
        updateActors(level, eye(4736));
        assert(doorOpen(0, 17, 16) == .25);
        passage(level, true);
        for (double phase : {.5, .75, 1., .75, .5, .25, 0.}) {
            const bool opening = phase > doorOpen(0, 17, 16);
            rcUpdateDoors(0, opening ? 17.5 : 16.5, 16.5, level);
            assert(doorOpen(0, 17, 16) == phase);
            passage(level, phase > 0);
        }
    }
    for (int type : {0x2d, 0x2e, 0x83, 0x84}) {
        level.setCell(0, 17, 16, type);
        passage(level, type < 0x80);
    }
}

// Use original map IDs and floor offsets before setting up the isolated scenes.
// Probe inside the door so adjacent walls do not affect the visibility check.
static void mapDoors(GameData& gd) {
    int count[2]{};
    for (int ep = 0; ep < gd.episodes(); ++ep) {
        const auto& level = gd.levels[ep];
        for (int f = 0; f < level.floors; ++f) {
            for (int y = 0; y < level.fh[f]; ++y) for (int x = 0; x < level.fw[f]; ++x) {
                const int type = level.cellType(f, x, y);
                if (type != 6 && type != 7) continue;
                ++count[type - 6];
                const int id = level.cellId(f, x, y);
                auto verify = [&](double phase) {
                    const bool open = phase > 0;
                    assert(doorOpen(f, x, y) == phase && level.cellId(f, x, y) == id);
                    assert(projectileStepBlocked(level, f, x + .5, y + .5) != open);
                    assert(enemyLOS(level, f, x + .25, y + .25, x + .75, y + .75) == open);
                };
                verify(0);
                for (double phase : {.5, .75, 1.}) {
                    rcUpdateDoors(f, x + .5, y + .5, level);
                    verify(phase);
                }
                for (double phase : {.75, .5, .25, 0.}) {
                    rcUpdateDoors(f, -1, -1, level);
                    verify(phase);
                }
            }
        }
    }
    assert(count[0] && count[1]);
    std::printf("Map doors checked: %d + %d\n", count[0], count[1]);
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    mapDoors(gd);
    auto& level = gd.levels[0];
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    level.envT[0] = 0;
    for (int type : {0, 1, 6, 7, 0x2d, 0x2e, 0x83, 0x84}) level.celltypesT[type] = type;
    choices(level);
    bursts(level);
    launch(level);
    collisions(level);
    doors(level);
}
