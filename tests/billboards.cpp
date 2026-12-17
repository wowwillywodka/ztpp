// BlastEm wall-object-renderer captures at the $1329A and $13324 boundaries.
#undef NDEBUG
#include <cassert>
#include "actors.hpp"
#include "faithful.hpp"

static Camera north(int yaw = 0) {
    Camera eye;
    eye.angI = yaw & 511;
    const auto* dir = zAngLUT() + 2 * eye.angI;
    eye.dirX = dir[0] / 256.;
    eye.dirY = dir[1] / 256.;
    eye.px = 16.5;
    eye.py = 4256 / 256.;
    return eye;
}

static void queues(Level& level) {
    const auto eye = north();
    transit::BillboardQueue q;
    q.reset(level);
    q.mapObject(0, 16, 14, 30);
    q.mapObject(1, 15, 13, 20);
    assert((q.drawOrder(eye, level, 16) == std::vector<int>{0,1}));

    // The ROM's first 20 unique coordinates in the 13 x 11 pickup field.
    const std::pair<int,int> cells[] = {
        {15,15},{14,15},{14,14},{13,14},{13,13},{12,13},{12,12},{11,12},
        {11,11},{10,11},{10,10},{14,13},{13,12},{12,11},{11,10},{10,9},
        {15,14},{10,8},{16,15},{12,10}
    };
    for (int count : {20,21,143}) {
        q.reset(level);
        auto add = [&](int x, int y) {
            const auto p = projectMapObject(eye, x + .5, y + .5);
            q.mapObject(32 * y + x, x, y, 65536 / p.forward);
        };
        if (count == 143) {
            for (int y = 5; y <= 15; ++y) for (int x = 10; x <= 22; ++x) add(x,y);
        } else {
            for (auto [x,y] : cells) add(x,y);
            if (count == 21) add(17,15);
        }
        q.mapObject(999, 15, 15, 56);
        q.actor(1001, 300);
        const auto& order = q.drawOrder(eye, level, 16);
        assert(order.size() == 21 && order.back() == 1001);
        for (int i = 0; i < 20; ++i) {
            const auto [x,y] = cells[19-i];
            if (order[i] != 32*y+x)
                std::fprintf(stderr, "field %d, draw %d: got %d,%d, expected %d,%d\n",
                             count, i, order[i]%32, order[i]/32, x, y);
            assert(order[i] == 32*y+x);
        }
    }
    q.reset(level);
    q.mapObject(0, 15, 14, 30);
    q.mapObject(1, 17, 13, 20);
    q.actor(2, 30);
    assert((q.drawOrder(eye, level, 16) == std::vector<int>{1,0,2}));
    q.reset(level);
    q.actor(0, 300); q.actor(1, 305); q.actor(2, 301);
    assert((q.drawOrder(eye, level, 16) == std::vector<int>{0,2,1}));
    q.reset(level);
    for (int i = 0; i < 256; ++i) q.actor(i, 256-i);
    const auto& order = q.drawOrder(eye, level, 16);
    assert(order.size() == 256);
    for (int i = 0; i < 256; ++i) assert(order[i] == 255-i);
}

static void overlap(GameData& gd) {
    auto& level = gd.levels[0];
    Palette pal{};
    for (int i = 0; i < 16; ++i) pal.c[i] = 0xff000000u | i;
    ShadeRamps ramps;
    for (int type : {0x19, 0x5d}) {
        level.celltypesT[1] = type;
        for (int yaw = -3; yaw <= 3; ++yaw) for (int delta : {0, -1, -64}) {
            auto eye = north(yaw);
            WorldFx bug{};
            bug.wx = 16.5;
            bug.wy = 14.5 + delta / 256.;
            bug.sprId = 2;
            bug.velocityY = 128;
            auto render = [&](bool cell, bool actor) {
                std::vector<uint32_t> pixels(256 * 80);
                worldFx().clear();
                if (actor) worldFx().push_back(bug);
                level.setCell(0, 16, 14, cell ? 1 : 0);
                drawDecorBillboards(256, 80, level, eye, gd.obj, pal, ramps, true, 16,
                    [&](int x, int y, uint32_t c) { pixels[y * 256 + x] = c; },
                    [](int, double) { return false; },
                    [](double f, double l) { return 128 * (1 + l / f); },
                    [](double f) { return 64 / f; });
                return pixels;
            };
            const auto cell = render(true, false);
            const auto actor = render(false, true);
            const auto both = render(true, true);
            const int cellScale = 65536 / projectMapObject(eye, 16.5, 14.5).forward;
            const int actorScale = 65536 / projectEnemy(eye, bug.wx, bug.wy).forward;
            assert((cellScale == actorScale) == (delta != -64));
            int different = 0;
            for (size_t i = 0; i < both.size(); ++i) {
                if (!cell[i] || !actor[i] || cell[i] == actor[i]) continue;
                ++different;
                assert(both[i] == (cellScale == actorScale ? actor[i] : cell[i]));
            }
            assert(different > 0);
        }
    }
}

static void pointSampling() {
    Palette pal{};
    pal.c[1] = 0xffff0000;
    pal.c[2] = 0xff00ff00;
    uint8_t tile[512] = {0x12};
    uint32_t pixels[4] = {};
    auto draw = [&](bool mirror, bool hideRight) {
        std::fill_n(pixels, 4, 0xff0000ff);
        drawSmoothSprite(2, 2, {mirror ? -29.75 : .25, .5, 32, 32},
            {nullptr, tile, mirror}, pal, [](int) -> const uint8_t* { return nullptr; },
            [&](int x) { return hideRight && x == 1; },
            [&](int x, int y, uint32_t c) { pixels[y*2+x] = c; });
        assert(pixels[0] == pal.c[mirror ? 2 : 1]);
        assert(pixels[1] == (hideRight ? 0xff0000ff : pal.c[mirror ? 1 : 2]));
        assert(pixels[2] == 0xff0000ff && pixels[3] == 0xff0000ff);
    };
    draw(false, false);
    draw(true, false);
    draw(false, true);
    // At 2/3 size the samples are at .75 and 2.25. The green texel
    // between them must not bleed into either output pixel.
    tile[32] = 0x10;
    pixels[0] = pixels[1] = 0;
    drawSmoothSprite(2, 1, {0, 0, 64./3, 32}, {nullptr, tile, false}, pal,
        [](int) -> const uint8_t* { return nullptr; }, [](int) { return false; },
        [&](int x, int, uint32_t c) { pixels[x] = c; });
    assert(pixels[0] == pal.c[1] && pixels[1] == pal.c[1]);
    EnemySprite frame;
    frame.w = 64;
    frame.h = 32;
    frame.drawW = 6;
    frame.drawH = 8;
    const auto rect = spriteFrameRect(frame, 12.25, 25.75, 30.5, 1.);
    assert(rect.width == 22.875 && rect.height == 15.25);
    assert(rect.left + rect.width / 2 == 12.25 && rect.top + rect.height == 25.75);
}

static void subpixels(GameData& gd) {
    auto& level = gd.levels[0];
    ShadeRamps ramps;
    auto render = [&](Camera eye) {
        std::vector<uint32_t> pixels(256 * 80, 0xff192637);
        drawDecorBillboards(256, 80, level, eye, gd.obj, gd.wallPal, ramps, true, 16,
            [&](int x, int y, uint32_t c) { pixels[y * 256 + x] = c; },
            [&](int, double f) {
                assert(f == projectMapObject(eye, 16.5, 14.5).forward / 1024.);
                return false;
            },
            [](double f, double l) { return 128 * (1 + l / f); },
            [](double f) { return 64 / f; });
        return pixels;
    };
    for (int type : {0x19, 0x5d, 0}) { // pickup, lamp, moving enemy
        clearActors();
        level.celltypesT[1] = type;
        level.setCell(0, 16, 14, type ? 1 : 0);
        if (!type) {
            WorldFx bug{};
            bug.wx = 16.5;
            bug.wy = 14.5;
            bug.sprId = 2;
            bug.velocityY = 128;
            worldFx().push_back(bug);
        }
        megaScaling() = false;
        const auto original = render(north());
        for (bool sideways : {false, true}) {
            for (bool smooth : {false, true}) {
                megaScaling() = smooth;
                auto eye = north();
                auto last = render(eye);
                int changes = 0;
                for (int i = 0; i < 14; ++i) {
                    (sideways ? eye.px : eye.py) -= 1./512;
                    auto next = render(eye);
                    changes += last != next;
                    if (smooth) for (auto c : next) {
                        const auto& colors = gd.wallPal.c;
                        assert(c == 0xff192637 || std::find(colors.begin(), colors.end(), c) != colors.end());
                    }
                    last = std::move(next);
                }
                // Tiny displacements may select the same texel for a few frames.
                // A fractional move must still show up within a single ROM step.
                assert(smooth ? changes > 0 : changes == 0);
            }
        }
        megaScaling() = false;
        assert(original == render(north()));
    }
    megaScaling() = true;
    auto eye = north();
    auto& bug = worldFx().front();
    bug.stepX = .125;
    const auto end = render(eye);
    eye.spriteAlpha = .5;
    const auto mid = render(eye);
    assert(mid != end && bug.wx == 16.5);
    bug.wx -= .0625;
    assert(mid == render(north()));
    clearActors();

    // Use an actual tick as well. Reusing the slot must discard motion history.
    auto& moving = allocActor();
    moving.think = AT_BULLET;
    moving.x = 16.5;
    moving.y = 14.5;
    moving.vx = .125;
    moving.timer = 10;
    updateActors(level, north());
    assert(worldFx().size() == 1 && worldFx().front().stepX == .125);
    assert(moving.x == 16.625 && moving.timer == 9);
    moving.active = false;
    assert(allocActor().beforeMove.floor == -1);
    clearActors();
    megaScaling() = false;
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    auto& level = gd.levels[0];
    std::fill(level.mapT.begin(), level.mapT.end(), 0);
    level.celltypesT[0] = 0;
    level.envT[0] = 0;
    queues(level);
    overlap(gd);
    pointSampling();
    subpixels(gd);
}
