// Standalone Rev A sprite regressions. Pass the ROM path as argv[1].
#undef NDEBUG
#include <cassert>
#include "actors.hpp"
#include "faithful.hpp"

// FNV-1a over (pixel offset << 4 | palette index) on an empty viewport.
// The reference hashes use zt_disasm/zt/tools/sprite_render_model.py.
static uint32_t render(const GameData& gd, WorldFx fx, int blockFirst = 0, int blockEnd = 0,
                       uint32_t hash = 2166136261u) {
    Camera eye;
    eye.px = 16.5;
    eye.py = 4256.0 / 256;
    eye.dirX = 0;
    eye.dirY = -1;
    Palette pal{};
    for (int i = 0; i < 16; ++i) pal.c[i] = i;
    uint8_t pixels[256 * 80]{};
    worldFx() = {fx};
    ShadeRamps ramps;
    drawDecorBillboards(256, 80, gd.levels[0], eye, gd.obj, pal, ramps, true, 5,
        [&](int x, int y, uint32_t c) { pixels[y * 256 + x] = c; },
        [&](int x, double) { return x / 2 >= blockFirst && x / 2 < blockEnd; },
        [](double f, double l) { return 128 * (1 + l / f); },
        [](double f) { return 64 / f; });
    for (unsigned i = 0; i < sizeof pixels; ++i)
        if (pixels[i]) hash = (hash ^ ((i << 4) | pixels[i])) * 16777619u;
    return hash;
}

static void checkBug(const GameData& gd) {
    // BlastEm sprite-rendering fixture, with the wall mask reduced to the
    // interval that intersects the sprite. A zero-byte source leaves a hole.
    struct Case { int distance, x, z, vx; uint32_t hash; int left = 0, right = 0, light = 0; };
    const Case cases[] = {
        {500, 0, 0, -128, 0xe4e18239}, {150, 0, 0, -128, 0x54579102},
        {150, -145, 0, -128, 0xee363a20}, {150, 145, 0, -128, 0x53a4001c},
        {500, -495, 0, -128, 0xed590316}, {500, 495, 0, -128, 0x8ddf0dfa},
        {150, 0, 16, -128, 0x0adf8e18}, {150, 0, -40, -128, 0x1ef64297},
        {1, 0, 0, -128, 0x0471004d}, {150, 0, 0, 128, 0xb07f8097},
        {500, 0, 0, 128, 0x5888d397}, {1, 0, 0, 128, 0x3932611f},
        {216, -128, 0, -128, 0x0a44a6d8, 0, 27},
        {356, -80, 0, -128, 0x95bc36a9, 22, 51},
        {356, -54, 0, -128, 0x2d02fbad, 22, 51},
        {356, -54, 0, -128, 0x811c9dc5, 36, 93},
        {150, 0, 0, -128, 0x50f6848a, 0, 0, 1},
        {150, 0, 0, -128, 0xeebeef45, 0, 0, 2},
        {500, -55, 0, -128, 0x04073d5e, 0, 0, 1},
        {0, 0, 0, -128, 0x811c9dc5}, {-32, 0, 0, -128, 0x811c9dc5},
        {1, 776, 0, -128, 0x811c9dc5}
    };
    for (const auto& test : cases) {
        WorldFx fx{};
        fx.sprId = 2;
        fx.wx = (4224 + test.x) / 256.;
        fx.wy = (4256 - test.distance) / 256.;
        fx.zlift = (32 + test.z) / 64.f;
        fx.velocityX = test.vx;
        Actor actor{};
        actor.vx = test.vx / 256.;
        fx.efr = walkFrame(actor, 7);
        flActive() = test.light != 0;
        nvActive() = test.light == 2;
        assert(render(gd, fx, test.left, test.right) == test.hash);
    }
}

static void checkBanks(const GameData& gd) {
    // Explicitly request every animation, direction and frame at scale 64.
    // Last two entries are the alternative soldier and burnt remains.
    const uint32_t expected[] = {
        0x7cd32f34, 0xbc51f40f, 0x7787d4be, 0x417d034c, 0x6c1a236e, 0x7bfdd80a,
        0x9773900a, 0xd9cc635c, 0xc6cd3afb, 0x63fa4929, 0xddc2d508, 0x2bd41b17
    };
    for (int i = 0; i < 12; ++i) {
        WorldFx fx{};
        fx.wx = 16.5;
        fx.wy = 4256.0 / 256 - 1;
        fx.zlift = .5f;
        fx.mapMarker = true;
        fx.sprId = i == 10 ? 1 : i == 11 ? 0 : i;
        fx.variant = i == 10;
        fx.burned = i == 11;
        const auto& bank = fx.variant ? g_enemyAnimVar2[1] : g_enemyAnim[fx.sprId];
        uint32_t hash = 2166136261u;
        const int animations = fx.burned ? 1 : int(bank.animations.size());
        for (int a = 0; a < animations; ++a) {
            fx.animation = a;
            const int directions = fx.burned ? 1 : bank.directions(a);
            for (int d = 0; d < directions; ++d) {
                fx.dir = d;
                const auto& frames = fx.burned ? g_burntRemains : bank.frames(a, d);
                assert(!frames.empty());
                if (!fx.burned) assert(frames.size() == bank.frames(a, 0).size());
                for (int f = 0; f < int(frames.size()); ++f) {
                    fx.efr = f;
                    hash = render(gd, fx, 0, 0, hash);
                }
            }
        }
        assert(hash == expected[i]);
    }
    // At depth 256 the Robodog tile has 128 rows, clipped at the top.
    // The final fractional carry reads the next ROM column at screen y=39.
    WorldFx dog{};
    dog.sprId = 6;
    dog.wx = 16.5;
    dog.wy = (4256 - 64) / 256.;
    dog.zlift = .5f;
    dog.velocityY = 128;
    assert(render(gd, dog) == 0xa557237d);
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    std::fill(gd.levels[0].mapT.begin(), gd.levels[0].mapT.end(), 0);
    gd.levels[0].envT[0] = 1;
    checkBug(gd);
    checkBanks(gd);
}
