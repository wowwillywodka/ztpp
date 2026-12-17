// Rev A. Expected charge, phases and HP from BlastEm player-weapons,
// player-aux-weapons and handgun-bug fixtures. The two targets are stationary.
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"
#include "sound.hpp"

static Inventory equip(int id, int charge = 2048) {
    Inventory inv;
    assert(inv.addItem(id));
    inv.current = id;
    inv.ammo[id] = (charge + 255) / 256;
    if (id == 10) inv.laserUsed = inv.ammo[id] * 256 - charge;
    return inv;
}

static Actor& bug(const Camera& cam, int distance, int lateral = 0) {
    Actor& a = allocActor();
    a.think = AT_ENEMY;
    a.srcType = 0x2b;
    a.hp = 50;
    a.x = cam.px + distance / 256.0;
    a.y = cam.py + lateral / 256.0;
    return a;
}

static int hp(const Actor& a) { return a.hp * 100 - a.meleeDamageRemainder; }
static int charge(const Inventory& inv) { return inv.ammo[10] * 256 - inv.laserUsed; }

static void laser(Level& level, const Camera& cam) {
    clearActors();
    playerFighter() = 1;
    auto inv = equip(10);
    auto& first = bug(cam, 400);
    auto& second = bug(cam, 600);
    const int health[] = {3576, 2864, 2152, 1440};
    for (int tick = 0; tick < 4; ++tick) {
        assert(!updateZtHitscan(inv, level, cam, true, tick == 0));
        assert(hp(first) == health[tick] && hp(second) == 5000);
        assert(inv.fire == (tick % 2 ? 1 : 2) && charge(inv) == 1728 - 64 * tick);
    }
    updateZtHitscan(inv, level, cam, false, false);
    assert(charge(inv) == 1536 && hp(first) == 1440);
    for (int fuel : {256, 320, 321}) {
        clearActors();
        auto& a = bug(cam, 400);
        inv = equip(10, fuel);
        updateZtHitscan(inv, level, cam, true, true);
        assert(charge(inv) == (fuel == 321 ? 1 : 0));
        assert(hp(a) == (fuel == 321 ? 3576 : 4288));
        assert(inv.has(10) == (fuel == 321));
        updateZtHitscan(inv, level, cam, true, false);
        assert(!inv.has(10) && charge(inv) == 0);
    }
    inv = equip(10, ITEMS[10].ammoCap * 256 - 64);
    assert(applyPickup(inv, 10) && charge(inv) == ITEMS[10].ammoCap * 256);
    assert(!applyPickup(inv, 10));
    for (int left : {511, 512, 767, 768}) {
        inv = equip(10, left + 256);
        assert(updateZtHitscan(inv, level, cam, true, true) == (left >= 512 && left < 768));
        assert(charge(inv) == left - 64);
        assert(!updateZtHitscan(inv, level, cam, true, false));
    }
    inv = equip(10);
    updateZtHitscan(inv, level, cam, true, true);
    assert(inv.addItem(8));
    inv.ammo[8] = 6;
    cycleWeapon(inv, 1);
    for (int i = 0; i < 7; ++i) updateZtHitscan(inv, level, cam, true, false);
    assert(inv.current == 8 && inv.ammo[8] == 6 && charge(inv) == 1728);
}

static void single(Level& level, const Camera& cam) {
    struct Shot { int id, fighter, x, y, damage; };
    const Shot shots[] = {
        {8,0,760,0,460}, {8,2,760,0,460}, {8,1,724,0,1}, {8,1,725,0,0},
        {12,1,1023,0,1}, {12,1,1024,0,0}, {12,0,2047,0,1}, {12,0,2048,0,0},
        {14,1,2047,0,1}, {14,1,2048,0,0}, {14,0,4095,0,1}, {14,0,4096,0,0},
        {10,0,400,0,712+868}, {10,2,400,0,712+712},
        {10,0,400,60,844}, {10,1,400,60,0}, {10,1,724,0,2}, {10,1,725,0,0},
        {10,1,4096,0,2048}, {12,1,400,88,0}, {12,0,400,88,802}
    };
    for (auto s : shots) {
        clearActors();
        auto& a = bug(cam, s.x, s.y);
        auto inv = equip(s.id);
        playerFighter() = s.fighter;
        updateZtHitscan(inv, level, cam, true, true);
        assert(hp(a) == 5000 - s.damage);
        assert(inv.ammo[s.id] == 7);
    }

    // Zero native HP still survives. One further unit kills.
    clearActors();
    playerFighter() = 1;
    auto& a = bug(cam, 1023);
    auto inv = equip(12);
    a.hp = 1;
    a.meleeDamageRemainder = 99;
    updateZtHitscan(inv, level, cam, true, true);
    assert(hp(a) == 0 && a.hp > 0);
    updateZtHitscan(inv, level, cam, false, false);
    updateZtHitscan(inv, level, cam, true, true);
    assert(hp(a) == -1 && a.hp <= 0);
}

static void buttons(Level& level, const Camera& cam) {
    playerFighter() = 1;
    for (int id : {8, 12, 14}) {
        clearActors();
        auto& a = bug(cam, 400);
        auto inv = equip(id);
        const int raw = id == 12 ? 624 : id == 14 ? 824 : 712;
        updateZtHitscan(inv, level, cam, true, true);
        updateZtHitscan(inv, level, cam, false, false);
        assert(inv.fire == 3);
        updateZtHitscan(inv, level, cam, true, true);
        assert(inv.fire == 2 && inv.heldRenderFire == 1);
        for (int t = 0; t < 5; ++t) updateZtHitscan(inv, level, cam, true, false);
        assert(hp(a) == 5000 - 2 * raw && inv.ammo[id] == 6 && inv.fire == 0);
        for (int n = 5; n >= 0; --n) {
            updateZtHitscan(inv, level, cam, false, false);
            assert(updateZtHitscan(inv, level, cam, true, true) == (n == 2));
            assert(inv.ammo[id] == n);
        }
        assert(!inv.has(id));
    }
    for (int id : {8, 10, 12, 14}) {
        auto inv = equip(id);
        inv.slide = 0.25;
        updateZtHitscan(inv, level, cam, true, true);
        inv.switching = 1;
        updateZtHitscan(inv, level, cam, true, true);
        player().dead = true;
        updateZtHitscan(inv, level, cam, true, true);
        player().dead = false;
        assert(inv.ammo[id] == 8 && inv.fire == 0);
    }
}

// BlastEm Rev A pulse-held and laser-held, with the button down for 26
// NTSC fields. The first pair shares a game update but not a DAC start.
static void energyAudio(const Rom& rom, const GameData& gd, Level& level, const Camera& cam) {
    assert(SDL_Init(SDL_INIT_AUDIO) == 0);
    soundOn() = true;
    snd::load(rom, gd.sndSamp, gd.sndPatch, gd.sndSeq, gd.sndSfx, gd.sndSfxCount);
    assert(snd::dev());
    SDL_PauseAudioDevice(snd::dev(), 1);
    const int tick = int(snd::NATIVE_RATE / 15);
    for (bool dual : {false, true}) {
        snd::setDual(dual);
        for (int id : {14, 10}) {
            clearActors();
            bug(cam, 400);
            bug(cam, 600);
            auto inv = equip(id);
            int l, r;
            for (int i = 0; i < tick; ++i) snd::genNative(l, r);
            const long origin = snd::nativeClock();
            std::vector<double> starts;
            double last = 0;
            for (int t = 0; t < 16; ++t) {
                updateZtHitscan(inv, level, cam, t < 7, t == 0);
                for (int i = 0; i < tick; ++i) {
                    snd::genNative(l, r);
                    if (!dual) {
                        if (snd::chip().dacen) last = (snd::nativeClock() - origin) / snd::NATIVE_RATE;
                        continue;
                    }
                    auto* dac = snd::dacv();
                    assert(!dac[0].active || !dac[1].active);
                    for (int c = 0; c < 2; ++c) {
                        if (!dac[c].active) continue;
                        assert(dac[c].s == &snd::samples()[7]);
                        const double start = (dac[c].started - origin) / snd::NATIVE_RATE;
                        if (starts.empty() || start != starts.back()) starts.push_back(start);
                    }
                }
            }
            if (dual) {
                assert(starts.size() == (id == 14 ? 4u : 7u));
                assert(starts[0] == 0 && starts[1] > .008 && starts[1] < .011);
                for (size_t i = 2; i < starts.size(); ++i) {
                    const double gap = starts[i] - starts[i-1];
                    assert(gap > .078 && gap < .086);
                }
            } else {
                // The original Z80 keeps DAC enabled across restarts. Include
                // the ~266 ms tail, allowing for command processing jitter.
                assert(id == 14 ? (last > .430 && last < .460) : (last > .675 && last < .710));
            }
        }
    }
    SDL_CloseAudioDevice(snd::dev());
    SDL_Quit();
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    auto& level = gd.levels[0];
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    Camera cam;
    cam.px = 3712.0 / 256;
    cam.py = 4224.0 / 256;
    cam.angI = 128;
    laser(level, cam);
    single(level, cam);
    buttons(level, cam);
    energyAudio(rom, gd, level, cam);
}
