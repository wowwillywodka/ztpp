// Standalone Rev A regression. Pass the ROM path to load its camera tables.
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"

static Actor* grenadeInFlight() {
    for (Actor& a : actors())
        if (a.active && a.think == AT_GRENADE) return &a;
    return nullptr;
}

static Actor throwAt(Level& level, const Camera& camera, ActorThink target = AT_ENEMY,
                     double y = 10.5) {
    clearActors();
    Actor& actor = allocActor();
    actor.think = target;
    actor.hp = 10;
    actor.x = 14.5;
    actor.y = y;
    Inventory inventory;
    inventory.current = 7;
    fireSpawn(inventory, level, camera);
    assert(grenadeInFlight());
    return *grenadeInFlight();
}

static void checkPlayer(const Rom& rom, int angleBase, Level& level, Camera camera) {
    assert(throwAt(level, camera).timer == 24);
    playerFighter() = 1;
    const Actor fast = throwAt(level, camera);
    assert(fast.timer == 12 && fast.x == 10.75 && fast.vx == 0.5);
    playerFighter() = 0;
    camera.walkBob = true;
    for (int step : {2, 6}) {
        camera.walkPhase = step * 64;
        const int angle = 128 + (step == 2 ? -2 : 2);
        const int vx = int16_t(rom.u16(angleBase + 4 * angle)) >> 2;
        const int vy = int16_t(rom.u16(angleBase + 2 + 4 * angle)) >> 2;
        const Actor g = throwAt(level, camera);
        assert(g.x == camera.px + vx / 256.0 && g.y == camera.py + vy / 256.0);
        assert(g.vx == vx / 256.0 && g.vy == vy / 256.0);
        assert(g.z == 25.0 / 64 && g.vz == 8.0 / 64);
    }
    camera.walkPhase = 2 * 64;
    assert(throwAt(level, camera, AT_MINE).timer == 24);
    camera.walkPhase = 0;
    assert(throwAt(level, camera, AT_MINE).timer == 50);
    camera.walkBob = false;
    camera.py = 10.75;
    level.setCell(0, 13, 11, 1);
    assert(!enemyLOS(level, 0, 14.5, 11.4, camera.px, camera.py));
    assert(throwAt(level, camera, AT_ENEMY, 11.4).timer == 25);
    level.setCell(0, 12, 10, 1);
    assert(throwAt(level, camera, AT_ENEMY, 11.4).timer == 50);
    level.setCell(0, 12, 10, 7);
    assert(throwAt(level, camera, AT_ENEMY, 11.4).timer == 50);
    doorMap()[doorKey(0, 12, 10)] = 1;
    assert(throwAt(level, camera, AT_ENEMY, 11.4).timer == 25);
    level.setCell(0, 12, 10, 0);
    level.setCell(0, 13, 11, 0);
    doorMap().clear();
}

static void checkSoldier(Level& level, Camera camera, int type) {
    clearActors();
    Actor& soldier = allocActor();
    soldier.think = AT_ENEMY;
    soldier.srcType = type;
    soldier.hp = 30;
    soldier.aimX = soldier.x = 14.5;
    soldier.aimY = soldier.y = 11.25;
    // Let the production AI choose its throw on entry to the attack window.
    for (int i = 0; i < 256; ++i) {
        soldier.state = 1;
        soldier.timer = 1;
        updateActors(level, camera);
        if (soldier.atkPose) break;
    }
    assert(soldier.atkPose && soldier.timer == ticks(10) - 1);
    while (soldier.timer > ticks(4)) {
        assert(!grenadeInFlight());
        updateActors(level, camera);
    }
    Actor* g = grenadeInFlight();
    assert(g && g->timer == 40);
    const int x = std::lround(soldier.x * 256), y = std::lround(soldier.y * 256);
    const int vx = (int(std::lround(camera.px * 256)) - x) >> 4;
    const int vy = (int(std::lround(camera.py * 256)) - y) >> 4;
    assert(g->x == (x + (vx >> 1)) / 256.0 && g->y == (y + (vy >> 1)) / 256.0);
    assert(g->vx == vx / 256.0 && g->vy == vy / 256.0);
    assert(g->z == 26.0 / 64 && g->vz == 8.0 / 64);
    soldier.active = false;
    for (int tick = 1; tick <= 40; ++tick) {
        updateActors(level, camera);
        if (tick < 40) assert(g->think == AT_GRENADE && g->timer == 40 - tick);
        if (tick == 1) assert(g->z == 34.0 / 64 && g->vz == 5.0 / 64);
        if (tick == 8) assert(g->z == 8.0 / 64 && g->vz == 4.0 / 64);
    }
    assert(g->think == AT_EXPLOSION);
}

int main(int argc, char** argv) {
    Rom rom;
    assert(argc == 2 && rom.load(argv[1]));
    GameData gd;
    assert(loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    Level level;
    level.fw[0] = level.W;
    level.fh[0] = level.H;
    level.mapT.resize(level.W * level.H);
    for (int i = 0; i < 256; ++i) level.celltypesT[i] = i;
    Camera camera;
    camera.px = camera.py = 10.5;
    camera.angI = 128;
    checkPlayer(rom, gd.build == Build::ZTU ? 0x81e6 : 0x8124, level, camera);
    checkSoldier(level, camera, 0x29);
    checkSoldier(level, camera, 0x69);
}
