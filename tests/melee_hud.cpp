// Rev A sprite mappings, HUD tile composition and punch targeting.
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"

static int nibble(const Rom& rom, size_t address, int x) {
    return (rom.u8(address + x / 2) >> ((x & 1) ? 0 : 4)) & 15;
}

static void checkMeleeSprites(const Rom& rom, const GameData& gd) {
    const bool subway = gd.build == Build::ZTU;
    for (int mode = 0; mode < 6; ++mode) {
        Inventory inv;
        startZtMelee(inv, mode >= 4, mode < 2, !(mode & 1));
        const bool kick = mode < 2;
        for (int phase = 1; phase <= (kick ? 5 : 3); ++phase) {
            updateHeld(inv, 0);
            assert(inv.heldRenderFire == phase);
            std::vector<uint32_t> actual(320 * 224), expected(actual.size());
            drawHeldNative([&](int x, int y, uint32_t color) { actual[y * 320 + x] = color; },
                           0, 0, 320, 224, gd, inv, {1, -3});
            if (!kick || (phase >= 2 && phase <= 4)) {
                for (int part = 0; part < (mode >= 4 ? 2 : 1); ++part) {
                    const int entry = (subway ? 0x12b4c : 0x1219a) + mode * 24 + (phase - (kick ? 2 : 1)) * 8 + part * 48;
                    const int size = rom.u16(entry + 2) >> 8, attr = rom.u16(entry + 4);
                    const int width = 8 * (1 + (size >> 2)), height = 8 * (1 + (size & 3));
                    const int left = rom.u16(entry + 6) - 128, top = rom.u16(entry) - 128;
                    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
                        const int sx = (attr & 0x800) ? width - 1 - x : x;
                        const int tile = (attr & 2047) - 0x500 + (sx / 8) * (height / 8) + y / 8;
                        const int base = (subway ? 0x17936c : 0x16c2b8) - (kick ? 0x280 : 0) + 32 * tile + 4 * (y & 7);
                        const int index = nibble(rom, base, sx & 7);
                        if (index) expected[(top + y) * 320 + left + x] = gd.heldPal.c[index];
                    }
                }
            }
            assert(actual == expected);
        }
        assert(inv.fire == 0);
    }
}

static void checkHud(const Rom& rom, const GameData& gd) {
    std::vector<uint32_t> frame(320 * 224);
    const bool subway = gd.build == Build::ZTU;
    for (int hp = 0; hp <= 100; ++hp) {
        player().hp = hp;
        drawHpHud(frame.data(), 320, 224, gd);
        const int shown = std::max(0, hp - 1);
        drawEnemyCountHud(frame.data(), 320, 224, gd, shown);
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 16; ++x) {
            const int digit = x < 8 ? shown / 10 : shown % 10;
            const int offset = digit * 32 + y * 4;
            const int enemies = nibble(rom, (subway ? 0x17bb4c : 0x16ea98) + offset, x & 7);
            assert(frame[(72 + y) * 320 + 8 + x] == gd.hudIconPal.c[enemies]);
            const int pair = shown > 80 ? 0x77 : shown > 60 ? 0x76 : shown > 40 ? 0x66 : shown > 20 ? 0x65 : 0x55;
            const int mask = (x + y) % 2 ? pair & 15 : pair >> 4;
            const int health = nibble(rom, (subway ? 0x17b6cc : 0x16e618) + offset, x & 7) | mask;
            assert(frame[(72 + y) * 320 + 296 + x] == gd.hudIconPal.c[health]);
        }
    }
    for (int id : {1, 3, 7, 8}) for (int amount : {1, 6, 10, 98}) {
        Inventory inv;
        inv.carried = {id};
        inv.ammo[id] = amount;
        std::fill(frame.begin(), frame.end(), 0);
        drawInventoryHud(frame.data(), 320, 224, gd, inv);
        const int art = rom.u32((subway ? 0x10f40 : 0x10ac8) + 4 * (id - 1));
        for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
            int color = nibble(rom, art + (x / 8) * 128 + y * 4, x & 7);
            if (y >= 26 && x < 8) {
                const int d = x < 4 ? amount / 10 : amount % 10;
                const int row = (subway ? 0x173616 : 0x15a06e) + (d / 2) * 24 + (y - 26) * 4 + (d & 1) * 2;
                color = x < 4 && amount < 10 ? 0 : nibble(rom, row, x & 3);
            }
            assert(frame[(3 + y) * 320 + 144 + x] == (color ? gd.hudIconPal.c[color] : 0));
        }
        assert(frame[2 * 320 + 143] == 0);
    }
}

static void checkWorld(Level& level) {
    Camera camera;
    camera.px = camera.py = 10.5;
    camera.angI = 128;
    camera.dirX = 1;
    camera.dirY = 0;
    for (int fighter : {0, 3, 4}) {
        clearActors();
        Actor& front = allocActor();
        front.think = AT_ENEMY;
        front.x = 10.75;
        front.y = 10.5;
        front.hp = 50;
        playerFighter() = fighter;
        Actor& behind = allocActor();
        behind = front;
        behind.x = 10.375;
        Inventory inv;
        startZtMelee(inv, false, false, false);
        fireSpawn(inv, level, camera, false);
        assert(front.hp == 50 && behind.hp == 50);
        behind.active = false;
        fireSpawn(inv, level, camera, false);
        const int raw = fighter == 3 ? 824 : fighter == 4 ? 524 : 256;
        assert(100 * front.hp - front.meleeDamageRemainder == 5000 - raw);
        assert(front.vx > 0 && front.vy < 0);
        const int reach = fighter == 3 ? 162 : 101;
        front.x = camera.px + (reach + 1) / 256.0;
        fireSpawn(inv, level, camera, false);
        assert(100 * front.hp - front.meleeDamageRemainder == 5000 - raw);
        front.x = camera.px + reach / 256.0;
        fireSpawn(inv, level, camera, false);
        assert(100 * front.hp - front.meleeDamageRemainder == 5000 - 2 * raw);
        front.hp = (raw + 99) / 100;
        front.meleeDamageRemainder = front.hp * 100 - raw;
        fireSpawn(inv, level, camera, false);
        assert(front.hp > 0 && front.hp * 100 == front.meleeDamageRemainder);
        fireSpawn(inv, level, camera, false);
        assert(front.hp <= 0);
    }
    clearActors();
    clearFloorState();
    int expected = 0;
    for (int y = 0; y < level.fh[1]; ++y) for (int x = 0; x < level.fw[1]; ++x) {
        const int type = level.cellType(1, x, y);
        if ((type >= 0x29 && type <= 0x2b) || (type >= 0x65 && type <= 0x6b)) ++expected;
    }
    assert(expected > 0 && ztEnemiesRemaining(level, 1, 1, true) == expected);
    // Leave a live enemy on floor 0 and enter floor 1 before securing it.
    pwProgressFloor() = 0;
    auto& leftBehind = allocActor();
    leftBehind.think = AT_ENEMY;
    leftBehind.floor = 0;
    assert(!hudCurrentFloor());
    assert(ztHudEnemyCount(level, 1, 1, true) == 1);
    hudCurrentFloor() = true;
    assert(ztHudEnemyCount(level, 1, 1, true) == expected);
    collectEnemyMarkers(level, 1);
    assert(ztEnemiesRemaining(level, 1, 3, true) == expected);
    const int progress = ztEnemiesRemaining(level, pwProgressFloor(), 3, true);
    assert(progress == 1 && expected > 1);
    assert(ztHudEnemyCount(level, 1, 3, true, progress) == expected);
    // Wake one marker, kill it, then return to the first floor.
    pendingSpawns().pop_back();
    auto& target = allocActor();
    target.think = AT_ENEMY;
    target.floor = 1;
    assert(ztHudEnemyCount(level, 1, 3, true, progress) == expected);
    target.think = AT_CORPSE;
    assert(ztHudEnemyCount(level, 1, 3, true, progress) == expected - 1);
    assert(ztHudEnemyCount(level, 0, 3, true, progress) == 1);
    assert(pwProgressFloor() == 0 && ztEnemiesRemaining(level, 0, 3, true) == progress);
    hudCurrentFloor() = false;
    assert(ztHudEnemyCount(level, 1, 3, true, progress) == progress);
    assert(ztHudEnemyCount(level, 1, 3, true, 0) == 0);
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    checkMeleeSprites(rom, gd);
    checkHud(rom, gd);
    checkWorld(gd.levels[0]);
}
