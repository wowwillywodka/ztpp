// Rev A reference pixels from sprite_render_model.py and held_weapon_graphics.py.
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"
#include "faithful.hpp"

static uint32_t hashPixels(const std::vector<uint32_t>& pixels) {
    uint32_t hash = 2166136261u;
    for (uint32_t p : pixels) hash = (hash ^ p) * 16777619u;
    return hash;
}

static void checkObjects(GameData& gd) {
    Level& level = gd.levels[0];
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    level.celltypesT[0] = 0;
    level.setCell(0, 16, 14, 1);
    level.envT[0] = 1;
    Camera eye;
    eye.dirX = 0;
    eye.dirY = -1;
    eye.px = 16.5;
    eye.py = 14.5 + 340.0 / 256;
    decorFrame() = 2;
    Palette indices;
    for (int i = 0; i < 16; ++i) indices.c[i] = i;
    ShadeRamps ramps;
    struct Case { int cell; uint32_t hash; };
    const Case cases[] = {
        {0x19,0x6653d152}, {0x1d,0xa87ae7b2}, {0x20,0x21f60019}, {0x26,0x268217b3},
        {0x37,0xba97d674}, {0x5d,0xc6fb7b2e}, {0x5e,0x0377cbee}, {0x5f,0x61d8d985},
        {0x62,0x50bc1a6a}, {0x64,0x0d1aeb0c}, {0x75,0x35034b3d}, {0x78,0x9ede3a36}
    };
    for (const auto& test : cases) {
        level.celltypesT[1] = test.cell;
        std::vector<uint32_t> pixels(256 * 80);
        worldFx().clear();
        if (test.cell == 0x26) {
            alarmCams() = {{16,14,0}};
            pushCameraBillboards(0);
        }
        drawDecorBillboards(256, 80, level, eye, gd.obj, indices, ramps, true, 16,
            [&](int x, int y, uint32_t c) { pixels[y * 256 + x] = c; },
            [](int, double) { return false; },
            [](double f, double l) { return 128 * (1 + l / f); },
            [](double f) { return 64 / f; });
        assert(hashPixels(pixels) == test.hash);
    }
    assert(mapSpriteExtent(0x64, 0, 63, -16).rows == 7);
    assert(mapSpriteExtent(0x64, 1, 63, -16).rows == 3);
    assert(mapSpriteExtent(0x78, 0, 63, 16).rows == 11);
}

static void checkHeld(const GameData& gd) {
    struct Case { int id; uint32_t first, second; };
    const Case cases[] = {
        {4,0xf188b452,0xa7daeba8}, {8,0xbf3b43ad,0x33603b25}, {10,0xf66cd1b5,0x9856981d},
        {11,0x32c11254,0xecea5f97}, {12,0x5d19fabb,0x0e296427},
        {13,0xf5e99115,0x4d7862e9}, {14,0xbb98af15,0x486a956c}
    };
    for (const auto& test : cases) {
        Inventory inv;
        inv.current = test.id;
        inv.fire = 1;
        for (auto expected : {test.first, test.second}) {
            updateHeld(inv);
            std::vector<uint32_t> pixels(256 * 80);
            auto put = [&](int x, int y, uint32_t c) { pixels[(y - 40) * 256 + x - 32] = c; };
            drawLaserSight(put, 32, 40, 256, 80, gd, inv, 64, {});
            drawHeldNative(put, 32, 40, 256, 80, gd, inv, {});
            assert(hashPixels(pixels) == expected);
        }
    }
    Camera cam;
    cam.bob.yaw = -2;
    std::vector<double> depth(256, 1e9);
    depth[120] = 64.0 / 31;
    assert(laserWallScale(cam, gd.levels[0], depth) == 31);
}

static void checkSight(GameData& gd) {
    Level& level = gd.levels[0];
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    level.envT[0] = 3;
    level.celltypesT[210] = 0x37;
    faHStretch() = 1;
    activeBg() = &gd.bgSpace;
    MetaCache meta;
    meta.wall = &gd.wall;
    meta.obj = &gd.obj;
    meta.shadeRampData = gd.shadeRamps.data();
    meta.fcTemplateData = gd.fcTemplates.data();
    meta.reset(&level);
    Camera camera;
    camera.angI = 0;
    camera.dirX = 0;
    camera.dirY = -1;
    camera.px = camera.py = 16.5;
    for (int id : {0, 31, 210}) {
        level.setCell(0, 16, 14, id);
        std::vector<double> depth;
        SightMask mask{26}; // recoil 7, above the horizon
        renderFaithful([](int, int, uint32_t) {}, 256, 80, level, gd.wallPal,
                       meta, camera, depth, 3, 128, 80, &mask);
        // Sky suppresses the dot. A wall or a tree in front of it restores it.
        assert(mask.background == (id == 0 ? 3u : 0u));
        assert(laserWallScale(camera, level, depth) == (id == 31 ? 29 : 0));
    }
}

// Look along a wall two cells from the victim. Compare actual sprite pixels
// with and without the wall mask, then place a solid wall across the sightline.
static void checkCorpseAtWall(GameData& gd) {
    Level level = gd.levels[0];
    level.envT[0] = 0;
    level.celltypesT[0] = 0;
    level.celltypesT[31] = 1;
    Camera cam;
    cam.angI = 0;
    cam.dirX = 0;
    cam.dirY = -1;
    cam.px = cam.py = 16.5;
    cam.pxI = cam.pyI = 4224;
    Camera eye = cam;
    if (faCamBack()) rcOffsetEye(eye);
    MetaCache meta;
    meta.wall = &gd.wall;
    meta.obj = &gd.obj;
    meta.shadeRampData = gd.shadeRamps.data();
    meta.fcTemplateData = gd.fcTemplates.data();
    std::vector<double> depth;
    auto walls = [&] {
        meta.reset(&level);
        renderFaithful([](int, int, uint32_t) {}, 256, 80, level, gd.wallPal,
                       meta, cam, depth, 0, 128, 80);
    };
    auto pixels = [&](bool mask) {
        int count = 0;
        ShadeRamps ramps;
        drawDecorBillboards(256, 80, level, eye, gd.obj, gd.wallPal, ramps, false, 6,
            [&](int, int, uint32_t) { ++count; },
            [&](int x, double f) { return mask && std::lround(64 / depth[x]) > fxSpriteD0FromPerp(f); },
            [](double f, double l) { return 128 * (1 + l / f); },
            [](double f) { return 64 / f; });
        return count;
    };
    const bool oldScaling = megaScaling();
    for (bool smooth : {false, true}) for (int side : {-1, 1}) for (int type : {0x29, 0x2a, 0x69}) {
        megaScaling() = smooth;
        clearActors();
        clearFloorState();
        std::fill(level.mapT.begin(), level.mapT.end(), 0);
        for (int y = 12; y <= 18; ++y) level.setCell(0, 16 + side, y, 31);
        spawnEnemyByType(0, 16.5 + side * .25, 14.5, type);
        auto& a = actors()[0];
        a.hp = 0;
        a.hitT = 1;
        a.vx = side * 32. / 256;
        for (int i = 0; i < 10; ++i) updateActors(level, cam);
        assert(a.think == AT_CORPSE);
        walls();
        const int full = pixels(false), visible = pixels(true);
        if (visible != full) std::fprintf(stderr, "type %02x x=%.6f: %d/%d pixels\n", type, a.x, visible, full);
        assert(full > 0 && visible == full);
        const double expected = 16 + (side < 0 ? 32 : 223) / 256.;
        assert(a.x == expected && a.vx == 0);
        corpseHit(a, 16.5, a.y, 1024);
        for (int i = 0; i < 9; ++i) updateActors(level, cam);
        assert(a.x == expected && a.vx == 0 && pixels(true) == pixels(false));
        level.setCell(0, 16, 15, 31);
        walls();
        assert(pixels(true) == 0);
        // Recoil away from the wall still works. The first corpse step uses half the impulse.
        corpseHit(a, a.x + side, a.y, 1024);
        updateActors(level, cam);
        assert(a.x == expected - side * 32. / 256);
        assert(a.vx == -side * 32. / 256);
    }
    megaScaling() = oldScaling;
    clearActors();
}

static void checkNight(const Rom& rom, const GameData& gd) {
    const bool subway = gd.build == Build::ZTU;
    assert(gd.heldPal.c == readPalette(rom, subway ? 0x21d4 : 0x2112).c);
    assert(gd.nvHeldPal.c == readPalette(rom, subway ? 0x2154 : 0x2092).c);
    assert(gd.hudIconPal.c == readPalette(rom, subway ? 0x2194 : 0x20d2).c);
    if (subway) {
        assert(!gd.bgSpace.valid() && !gd.bgCity.valid());
    } else {
        assert(gd.bgCity.nightPalette.c == readPalette(rom, 0x20b2).c);
        assert(gd.bgSpace.nightPalette.c == readPalette(rom, 0x21b2).c);
    }
    Inventory inv;
    inv.carried = {9, 6};
    inv.ammo[9] = 1;
    inv.ammo[6] = 2;
    for (int tick = 1; tick <= 128; ++tick) updateZtLighting(inv, tick);
    assert(!inv.has(9) && inv.ammo[6] == 2);
    for (int tick = 129; tick < 240; ++tick) updateZtLighting(inv, tick);
    assert(inv.ammo[6] == 2);
    updateZtLighting(inv, 240);
    assert(inv.ammo[6] == 1);
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    checkObjects(gd);
    checkHeld(gd);
    if (gd.build == Build::ZT) checkSight(gd);
    checkCorpseAtWall(gd);
    checkNight(rom, gd);
}
