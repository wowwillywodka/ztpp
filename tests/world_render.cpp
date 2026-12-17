// Rev A frames captured in BlastEm before the actor compositor (1329A).
#undef NDEBUG
#include <cassert>
#include "faithful.hpp"
#include "zt_random.hpp"

static void checkWalls(GameData& gd) {
    Level& level = gd.levels[0];
    MetaCache meta;
    meta.wall = &gd.wall;
    meta.shadeRampData = gd.shadeRamps.data();
    meta.fcTemplateData = gd.fcTemplates.data();
    meta.reset(&level);
    Palette pal{};
    for (int i = 0; i < 16; ++i) pal.c[i] = 0xff000000u | i;
    faDecor() = false;
    faHStretch() = 1;
    activeBg() = nullptr;

    // FNV-1a of 256 x 80 unpacked palette indices followed by 128 big-endian
    // depth words from wall-pixels, wall-clipping and wall-door-geometry.
    struct Case { int x, y, yaw, env, cellId, phase; uint32_t expected; };
    const Case cases[] = {
        {4224,4256,  0,1,31, -1,0x4bb6ff4e},
        {4160,3776, 65,1,31, -1,0x45038d7c},
        {4160,3648,193,3,32, -1,0x45038d7c},
        {4288,3648,321,3,33, -1,0x45038d7c},
        {4288,3776,449,3,34, -1,0x45038d7c},
        {4224,4212,  0,1,10, 32,0x68d6b164},
        {4320,3872,  0,1,10, 32,0x4d702ecd},
        {4224,4256,  0,3,10,  0,0x786c29c0},
        {4224,4256,  0,3,10,128,0xda2759c5},
        {4256,4224,384,3,11, 64,0xdfa359c0},
        {3168,4224,128,3,11, 32,0x790843d0}
    };
    for (const auto& test : cases) {
        Camera camera;
        const auto* dir = zAngLUT() + 2 * test.yaw;
        camera.angI = test.yaw;
        camera.dirX = dir[0] / 256.;
        camera.dirY = dir[1] / 256.;
        camera.px = (test.x + (dir[0] >> 3)) / 256.;
        camera.py = (test.y + (dir[1] >> 3)) / 256.;
        const bool verticalDoor = test.cellId == 11;
        const int x = verticalDoor ? 14 : 16, y = verticalDoor ? 16 : 14;
        std::fill_n(level.mapT.begin(), 1024, 0);
        level.setCell(0, x, y, test.cellId);
        level.envT[0] = test.env;
        doorMap().clear();
        if (test.phase >= 0) doorMap()[doorKey(0,x,y)] = test.phase / 128.;
        uint8_t pixels[256 * 80]{};
        std::vector<double> depth;
        renderFaithful([&](int u, int v, uint32_t c) { pixels[v * 256 + u] = uint8_t(c); },
                       256, 80, level, pal, meta, camera, depth, test.env, 128, 80);
        uint32_t hash = 2166136261u;
        auto add = [&](uint8_t v) { hash = (hash ^ v) * 16777619u; };
        for (auto v : pixels) add(v);
        for (int i = 0; i < 256; i += 2) {
            const int scale = int(std::lround(64 / depth[i]));
            add(scale >> 8);
            add(scale);
        }
        if (hash != test.expected)
            std::fprintf(stderr, "Eye (%d,%d), yaw %d, cell %d, phase %d: %08x vs %08x\n",
                         test.x, test.y, test.yaw, test.cellId, test.phase, hash, test.expected);
        assert(hash == test.expected);
    }
}

static void checkPanoramas(const Rom& rom, GameData& gd) {
    Camera camera;
    for (int yaw : {0, 65, 128, 257, 511}) {
        camera.angI = yaw;
        const PanoramaView view(camera);
        for (const auto* bg : {&gd.bgSpace, &gd.bgCity})
            for (int x = 0; x < 256; ++x)
                assert(view.sample(*bg, x, 256, 0, 40) == bg->sample(x + 16 + 2*yaw, 8));
    }
    camera.cabin = -1;
    assert(PanoramaView(camera).top == 7);
    camera.cabin = 64;
    const double top = PanoramaView(camera).top;
    ++camera.floor;
    camera.cabin = -64;
    assert(PanoramaView(camera).top == top);

    seedZtRandom(0x12345678);
    CityPanoramaAnimation lights;
    lights.reset(rom, gd.bgCity);
    const auto before = gd.bgCity.sample(163, 24);
    for (int i = 0; i < 12; ++i) lights.tick(rom, gd.bgCity);
    assert(gd.bgCity.sample(163, 24) != before);
    assert(gd.bgCity.sample(163, 24) == gd.bgCity.sample(188, 24));
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    ztReleaseEffects() = true;
    checkWalls(gd);
    checkPanoramas(rom, gd);
}
