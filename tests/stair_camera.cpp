// Standalone regression for the High Rise landing. The ROM's fixed camera
// ticks and the intermediate positions were checked in BlastEm on floor 164.
#undef NDEBUG
#include <cassert>
#include "raycaster.hpp"
#include "transit_view.hpp"

// Recorded at the end of a flight and during a turn through the doorway.
static void checkLandingFaces(const char* path) {
    Rom rom;
    assert(rom.load(path));
    loadZAngLUT(rom);
    loadZFanLUT(rom);
    Level level;
    loadLevelFromRom(level, rom, 0x160420, 0x5914);
    assert(level.valid());
    // Hold forward for 20 ticks at the two inner edges on floor 164.
    // Body coordinates from Rev A, sampled after movement at ticks 8, 14 and 20.
    struct Walk {
        int x, y, angle;
        int expected[3][2];
    };
    const Walk walks[] = {
        {1759, 1659, 18, {{1759, 1568}, {1759, 1568}, {1759, 1501}}},
        {2081, 1664, 480, {{2041, 1575}, {1982, 1568}, {1908, 1568}}}
    };
    for (const auto& walk : walks) {
        Camera body;
        body.floor = 1;
        body.angI = walk.angle;
        body.pxI = walk.x;
        body.pyI = walk.y;
        for (int tick = 1; tick <= 20; ++tick) {
            rcMovePhysics(body, level, true, false, false, false, false, false, false, false, false);
            rcCenterOnStair(body, level);
            if (tick == 8 || tick == 14 || tick == 20) {
                const auto& position = walk.expected[(tick - 8) / 6];
                assert(body.pxI == position[0] && body.pyI == position[1]);
            }
        }
    }
    auto trace = [&](int floor, int x, int y, int angle) {
        Camera eye;
        eye.floor = floor;
        eye.px = x / 256.0;
        eye.py = y / 256.0;
        eye.angI = angle;
        rcOffsetEye(eye);
        transit::Geometry geometry;
        int env = level.env(floor);
        geometry.traceWalls(eye, level, drawDistForEnv(env), env);
        return geometry;
    };
    auto top = trace(0, 2201, 1676, 376);
    assert(std::any_of(top.walls.begin(), top.walls.end(), [](const transit::Face& face) {
        return face.x == 7 && face.y == 6 && face.side == 7;
    }));
    auto landing = trace(1, 1627, 1676, 200);
    const int expected[][3] = {{8,7,1}, {7,7,0}, {9,7,1}, {8,7,1}};
    int next = 0;
    for (const auto& face : landing.walls) {
        if (face.x == expected[next][0] && face.y == expected[next][1] && face.side == expected[next][2]) {
            if (++next == 4) break;
        }
    }
    assert(next == 4);
}

int main(int argc, char** argv) {
    ztReleaseEffects() = true;
    Level level;
    level.fw[0] = level.W = 10;
    level.fh[0] = level.H = 8;
    level.mapT.resize(80);
    for (int i = 0; i < 256; ++i) level.celltypesT[i] = i;
    for (int x : {6, 8}) {
        level.setCell(0, x, 4, x == 6 ? 0x15 : 0x16);
        level.setCell(0, x, 5, x == 6 ? 0x12 : 0x14);
        level.setCell(0, x, 6, 0x13);
        level.setCell(0, x, 7, 0x01);
    }
    level.setCell(0, 7, 4, 0x17);
    zAngLUT()[0] = 0;
    zAngLUT()[1] = -256;
    zAngLUTok() = true;

    for (int x : {6, 8}) {
        Camera body;
        body.px = x + 0.5;
        body.py = 4.25;
        rcCenterOnStair(body, level);
        assert(body.px == x + 0.5 && body.py == 4.5 && body.pyI == 4 * 256 + 128);

        body.angI = 0;
        body.dirX = 0;
        body.dirY = -1;
        body.py = 1522 / 256.0;
        rcUpdateTransit(body, level, false);
        Camera next = body;
        next.py = 1482 / 256.0;
        rcUpdateTransit(next, level, false);
        // Halfway through this tick the offset eye is two subunits onto the ramp.
        // At one quarter of the tick the eye is still on the flat landing.
        Camera flat = rcInterpolateView(body, next, level, 0.25);
        Camera ramp = rcInterpolateView(body, next, level, 0.5);
        assert(flat.cabin == 0 && flat.pitch == 0);
        assert(ramp.cabin == (x == 6 ? -1 : 0) && ramp.pitch == -ramp.cabin);
        assert(body.cabin == 0 && next.cabin == (x == 6 ? -6 : 5));

        // Half a step of walking bob during the constant-height part of
        // each flight. Both the walls and the gradient use the same bob.
        Camera high = body;
        high.py = 4.5;
        rcUpdateTransit(high, level, false);
        Camera bob = high;
        bob.pitch += x == 6 ? -1 : 1;
        const Camera halfStep = rcInterpolateView(high, bob, level, 0.5);
        assert(halfStep.pitch == bob.pitch);

        body.pyI = 6 * 256 + 210;
        body.py = body.pyI / 256.0;
        body.fwdV = -20;
        rcMovePhysics(body, level, false, true, false, false, false, false, false, false, false);
        assert(body.pyI == 6 * 256 + 223);
    }
    Camera from, to;
    from.px = to.px = 6.5;
    from.py = to.py = 5.5;
    from.angI = 508;
    to.angI = 4;
    Camera middle = rcInterpolateView(from, to, level, 0.5);
    assert(middle.angI == 0 && middle.dirX == 0 && middle.dirY == -1);
    if (argc == 2) checkLandingFaces(argv[1]);
}
