// ZT Rev A player-damage captures and ZTU DamagePlayer ($DA9C).
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"
#include "password.hpp"

static PlayerState& reset(int fighter = 0) {
    clearActors();
    playerFighter() = fighter;
    player() = PlayerState{};
    return player();
}

static void hit(int distance, int stance = 0, int x = 80, int y = 0) {
    damagePlayerAtDistance(distance, stance, 16, 16, 16 + x / 256., 16 + y / 256.);
}

static void reactions(const Rom& rom, int table) {
    for (int fighter = 0; fighter < 5; ++fighter) {
        const int expected[] = {91, 91, 91, 93, 96};
        auto& p = reset(fighter);
        hit(500);
        assert(p.hp == expected[fighter]);
        for (int i = 0; i < 16; ++i) for (bool armored : {false, true}) {
            reset(fighter);
            if (armored) p.armor = 10;
            hit(64 * i, 0, 80, -40);
            const int loss = 16 - i;
            const int actual = fighter == 3 ? (3 * loss + 3) / 4 : fighter == 4 ? loss / 2 : loss;
            const int row = armored ? i : (16 - actual) % 16;
            const int lift = rom.u16(table + 4 * row);
            const int force = int16_t(rom.u16(table + 4 * row + 2));
            assert(!p.armor && p.hp == (armored ? 100 : 100 - actual));
            assert(p.jumpVel == lift && p.knockTimer == (lift >= 7 ? 20 : 0));
            assert(p.flashCram == (armored ? 0 : 15 - row / 2));
            assert(p.knockVx * 256 == 80 * force / 101);
            assert(p.knockVy * 256 == -40 * force / 101);
        }
    }
}

static void successiveHits() {
    auto& p = reset();
    hit(256);
    assert(p.hp == 88 && p.knockVx * 256 == -124 && p.jumpVel == 5);
    hit(256, 0, -80);
    assert(p.hp == 76 && p.knockVx * 256 == 124 && p.jumpVel == 5);
    hit(0, 0, 0);
    assert(!p.knockVx && !p.knockVy && p.jumpVel == 5 && p.knockTimer == 20);
    reset();
    p.armor = 10;
    hit(256);
    assert(p.hp == 100 && !p.armor && !p.flashCram);
    hit(256);
    assert(p.hp == 88 && p.flashCram == 13);
    reset();
    p.hp = 13;
    hit(256);
    assert(p.hp == 1 && !p.dead);
    hit(256);
    assert(!p.hp && !p.dead);
    p.dead = true;
    p.armor = 10;
    hit(0);
    assert(p.armor == 10);
    reset();
    p.hp = 51;
    hit(1000);
    assert(p.lowHealthWarning && !p.criticalHealthWarning);
    p.hp = 16;
    hit(1000);
    assert(p.criticalHealthWarning);
    resetPlayerHP();
    assert(!p.lowHealthWarning && !p.criticalHealthWarning);
}

static void stanceAndMotion(const Level& level) {
    auto& p = reset();
    hit(683, -16);
    assert(p.hp == 100 && !p.flashCram && !p.knockVx);
    hit(682, -16);
    assert(p.hp == 99);
    reset();
    hit(700, -16);
    assert(p.hp == 100);
    hit(650, -16);
    assert(p.hp == 99 && !p.jumpVel);
    reset();
    hit(100, 8);
    assert(p.hp == 85 && !p.jumpVel && p.knockTimer == 20);
    reset(4);
    hit(1000);
    assert(p.hp == 100 && p.jumpVel == 9 && p.flashCram == 15 && p.knockTimer == 20);
    for (int height : {9, 16, 21, 24, 25, 24, 21, 16, 9, 0}) {
        advanceZtPlayerPose(true, false);
        assert(p.jumpY == height && !p.crouchY);
    }
    for (int i = 0; i < 9; ++i) advanceZtPlayerPose(false, false);
    assert(p.crouchY == -16 && p.knockTimer == 1);
    advanceZtPlayerPose(false, false);
    assert(p.crouchY == -12 && !p.knockTimer);
    reset();
    p.knockVx = 16 / 256.;
    Camera c;
    c.angI = 0;
    c.pxI = c.pyI = 0x1080;
    c.px = c.py = 16.5;
    rcMovePhysics(c, level, false, false, false, false, false, false, false, false,
                  false, advanceZtPlayerPose(false, false));
    assert(c.pxI == 0x108c && c.pyI == 0x1070 && p.knockVx * 256 == 12);
}

static void enemyAttacks(Level& level) {
    Camera c;
    c.px = c.py = 16.5;
    level.envT[0] = 0;
    auto spawn = [&](int type, int dx, int state, int timer) {
        const double x = c.px + dx / 256.;
        spawnEnemyByType(0, x, c.py, type);
        for (Actor& a : actors()) {
            if (!a.active || a.x != x) continue;
            a.aimX = a.x;
            a.aimY = a.y;
            a.state = state;
            a.timer = timer;
            a.fireCd = 0;
            return;
        }
        assert(false);
    };
    auto& p = reset();
    spawn(0x2b, -80, 2, 5);
    spawn(0x2b, 80, 2, 5);
    updateActors(level, c);
    assert(p.hp == 76 && p.knockVx * 256 == -124 && p.jumpVel == 5);
    for (int distance : {99, 100}) {
        reset();
        spawn(0x2b, distance, 2, 5);
        updateActors(level, c);
        assert(p.hp == (distance == 99 ? 88 : 100));
    }
    for (int distance : {682, 683}) {
        reset();
        c.pitch = p.crouchY = -16;
        spawn(0x2a, distance, 2, 6);
        seedZtRandom(0);
        updateActors(level, c);
        assert(p.hp == (distance == 682 ? 99 : 100));
    }
}

static void explosives(Level& level) {
    Camera c;
    c.px = c.py = 16.5;
    for (int fighter : {0, 1}) {
        auto& p = reset(fighter);
        blastAt(level, c.px + 400 / 256., c.py, 0, c);
        assert(p.hp == (fighter ? 96 : 90));
        reset(fighter);
        spawnMine(c.px, c.py, 0);
        actors()[0].timer = 0;
        updateActors(level, c);
        assert(actors()[0].think == (fighter ? AT_MINE : AT_EXPLOSION));
    }
}

static void healthAndInventory(Level& level) {
    auto& p = reset(2);
    Inventory inv;
    rcResetPickups();
    level.celltypesT[0x25] = 0x25;
    level.setCell(0, 10, 10, 0x25);
    p.hp = 51;
    hit(1000);
    assert(rcTryPickup(inv, level, 0, 10.5, 10.5) == PICK_MEDKIT);
    assert(p.hp == 90 && p.lowHealthWarning);
    assert(grantPickup(inv, 3, 1));
    p.armor = inv.ammo[3] * 10;
    hit(256);
    syncArmorCharges(inv);
    assert(p.hp == 90 && !inv.has(3));
    hit(256);
    assert(p.hp == 78);

    for (int hp = 0; hp <= 100; ++hp) {
        ztpass::PwState saved, restored;
        saved.hp = hp;
        assert(ztpass::decode(ztpass::encode(saved).c_str(), restored));
        // First six-bit bucket whose upper bound covers hp.
        int bucket = 0;
        while (100 * (bucket + 1) < 64 * hp) ++bucket;
        assert(restored.hp == (100 * bucket + 50) / 64);
    }
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    Level& level = gd.levels[0];
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    reactions(rom, gd.build == Build::ZTU ? 0xdb9c : 0xd900);
    successiveHits();
    stanceAndMotion(level);
    enemyAttacks(level);
    explosives(level);
    healthAndInventory(level);
}
