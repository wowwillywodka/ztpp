// Rev A cell triggers and the player-respawn BlastEm scenes.
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"

static void pickups(Level& level) {
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    for (int type : {0, 0x25, 0x20, 0x19}) level.celltypesT[type] = type;
    level.setCell(0, 10, 10, 0x25);
    level.setCell(0, 11, 10, 0x20);
    level.setCell(1, 10, 10, 0x19);
    Inventory inv;
    auto collect = [&](double x = 10.5, int floor = 0) {
        return rcTryPickup(inv, level, floor, x, 10.5);
    };
    for (int fighter : {1, 2}) {
        playerFighter() = fighter;
        rcResetPickups();
        inv.reset();
        resetPlayerHP();
        assert(collect() == -1);
        player().hp = 50;
        assert(collect(10.02) == -1 && collect(10.99) == -1 && player().hp == 50);
        assert(collect(9.9) == -1);
        assert(collect() == PICK_MEDKIT && player().hp == (fighter == 2 ? 90 : 70));
        assert(pickupIsConsumed(0, 10, 10));
        assert(collect(10.5, 1) == 1);
    }
    inv.reset();
    rcResetPickups();
    player().hp = 75;
    assert(collect() == PICK_MEDKIT && player().hp == 100);

    inv.reset();
    rcResetPickups();
    for (int id : {1, 3, 5, 6, 9}) assert(grantPickup(inv, id));
    assert(collect(11.5) == -1 && !pickupIsConsumed(0, 11, 10));
    inv.dropItem(5);
    assert(collect(11.5) == 8 && inv.carried[2] == 8 && !inv.pickupRetry);
    assert(collect(11.5) == -1 && inv.ammo[8] == 6);

    // One stationary retry even if it fails. Losing health alone is not a trigger.
    assert(collect() == -1);
    inv.dropItem(1);
    assert(collect() == -1 && !inv.pickupRetry);
    player().hp = 50;
    assert(collect() == -1 && !pickupIsConsumed(0, 10, 10));
    for (int hp : {1, 0, 75}) {
        inv.reset();
        rcResetPickups();
        player().hp = hp;
        player().dead = hp == 75;
        assert(collect() == -1 && collect(11.5) == -1);
        assert(player().hp == hp && pickedSet().empty() && inv.carried.empty());
    }
    resetPlayerHP();
    ztReleaseEffects() = false;
    assert(collect() == -1);
    player().hp = 50;
    assert(collect() == PICK_MEDKIT && player().hp == 70);
    ztReleaseEffects() = true;
}

static void replacement(const GameData& gd) {
    Inventory inv;
    for (int id : {10, 12, 1, 3, 5}) assert(grantPickup(inv, id, 1));
    inv.laserUsed = 192;
    inv.dropItem(1);
    inv.sel = 3;
    inv.fire = 3;
    inv.spentItem = 10;
    inheritZtInventory(inv, gd, 3, 0, 0);
    assert((inv.ring() == std::vector<int>{10,12,3,5,-1}));
    assert(inv.sel == 0 && inv.current == 10 && !inv.laserUsed && !inv.pickupRetry);
    assert(!inv.fire && inv.spentItem == -1 && inv.ammo[10] == 10 && inv.ammo[12] == 1);
    assert(player().armor == 10 && inv.has(3) && inv.has(5));
    std::vector<uint32_t> actual(320*224), expected(320*224);
    Inventory ref;
    ref.carried = {10,12,3,5};
    ref.ammo[10] = 10;
    ref.ammo[12] = ref.ammo[3] = ref.ammo[5] = 1;
    ref.syncCurrent();
    drawInventoryHud(actual.data(), 320, 224, gd, inv);
    drawInventoryHud(expected.data(), 320, 224, gd, ref);
    assert(actual == expected && std::any_of(actual.begin(), actual.end(), [](auto c){ return c != 0; }));

    inv.reset();
    for (int id : {1,8,7,5,3}) assert(grantPickup(inv, id, 1));
    inv.ammo[8] = 98;
    inv.sel = 2;
    inheritZtInventory(inv, gd, 0, 0, 0);
    assert(inv.ammo[8] == 99 && inv.ammo[3] == 10 && player().armor == 100);
    assert(inv.sel == 0 && inv.current == -1 && inv.has(1));
    inv.dropItem(8);
    assert(grantPickup(inv, 13, 4));
    inv.flameUsed = 129;
    inv.ammo[3] = 2;
    inheritZtInventory(inv, gd, 0, 0, 0);
    assert(!inv.has(8) && inv.ammo[3] == 10 && inv.ammo[13] == 3 && inv.flameUsed == 0);

    inv.reset();
    inheritZtInventory(inv, gd, 1, 1, 15);
    assert(inv.carried.empty() && player().armor == 0);
    inheritZtInventory(inv, gd, 1, 1, 14);
    assert((inv.carried == std::vector<int>{8,2}) && inv.ammo[8] == 6 && inv.ammo[2] == 2);
    inv.reset();
    inv.unlimited = true;
    for (int id : {1,2,3,4,5,6,7}) assert(grantPickup(inv, id));
    inv.dropItem(2);
    inheritZtInventory(inv, gd, 3, 0, 0);
    assert(inv.unlimited && (inv.carried == std::vector<int>{1,3,4,5,6,7}));
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    pickups(gd.levels[0]);
    replacement(gd);
}
