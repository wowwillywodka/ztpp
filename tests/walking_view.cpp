// Walking regression for Rev A, German and Underground. Pass the ROM path as argv[1].
#undef NDEBUG
#include <cassert>
#include "weapons.hpp"

static Camera start() {
    Camera c;
    c.angI = 0;
    c.pxI = c.pyI = 4224;
    c.px = c.py = 16.5;
    return c;
}

static int step(Camera& c, const Level& level, bool ramos, int forward, int side) {
    rcMovePhysics(c, level, forward > 0, forward < 0, side > 0, side < 0,
                  false, false, ramos, false, true);
    return rcTickWalkingView(c);
}

static void checkFootsteps(const Level& level, bool underground) {
    // BlastEm, 32 straight ticks from phase zero at cruising speed.
    // Observed changes at $FF2726 (Rev A) and $FF272A (Underground).
    constexpr int zt[] = {7, 13, 20, 26, 32};
    constexpr int ztu[] = {6, 12, 18, 24, 30};
    Camera c = start();
    c.fwdV = underground ? 44 : 40;
    int count = 0;
    for (int tick = 1; tick <= 32; ++tick) {
        const int sound = step(c, level, false, 1, 0);
        if (count < 5 && tick == (underground ? ztu : zt)[count]) {
            assert(sound == (count % 2 ? 0x65 : 0x66));
            ++count;
        } else assert(sound == 0);
    }
    assert(count == 5);
    c.walkPhase = 255;
    c.fwdV = -20;
    assert(rcTickWalkingView(c) == 0x66 && !c.walkBob);
    c.fwdV = 0;
    assert(rcTickWalkingView(c) == 0);
}

static void checkMotion(const Level& level, bool ramos, bool underground) {
    const int firstBob = underground ? (ramos ? 6 : 7) : (ramos ? 23 : 26);
    const int phase26 = underground ? (ramos ? 117 : 7) : (ramos ? 205 : 145);
    const int forward = underground ? (ramos ? 49 : 44) : (ramos ? 45 : 40);
    const int reverse = underground ? (ramos ? -34 : -24) : (ramos ? -35 : -20);
    const int side = underground ? 44 : 40;
    Camera straight = start(), left = start(), right = start(), back = start();
    for (int tick = 1; tick <= 42; ++tick) {
        const int move = tick <= 38;
        step(straight, level, ramos, move, 0);
        step(left, level, ramos, move, -move);
        step(right, level, ramos, move, move);
        step(back, level, ramos, -move, 0);
        assert(straight.walkBob == (tick >= firstBob && move));
        assert(!back.walkBob);
        for (auto c : {left, right}) {
            assert(c.walkPhase == straight.walkPhase && c.walkBob == straight.walkBob);
            assert(c.fwdV == straight.fwdV && c.pyI == straight.pyI);
        }
        if (tick == 26) assert(straight.walkPhase == phase26);
        if (tick == 38) {
            assert(straight.fwdV == forward);
            assert(back.fwdV == reverse);
            assert(left.strafeV == -side && right.strafeV == side);
        }
    }
    // On the original pad, a change from forward to strafe includes inertia.
    const unsigned phase = straight.walkPhase;
    step(straight, level, ramos, 0, 1);
    assert(straight.walkPhase == ((phase + straight.fwdV + straight.strafeV) & 511));
}

static void checkAnalog(const Level& level, bool underground) {
    // Sample a half-deflected stick on simulation ticks, including catch-up frames.
    for (int fps : {5, 12, 15, 30, 60}) {
        Camera c = start();
        int credit = 0;
        for (int frame = 0; frame < 3*fps; ++frame) {
            credit += 12;
            while (credit >= fps) {
                credit -= fps;
                rcMovePhysics(c, level, .5, 0, .5, 0, 0, .5, false, false, true);
            }
        }
        assert(c.fwdV == (underground ? 22 : 20));
        assert(c.strafeV == c.fwdV && c.turnV == 8);
        assert(c.angI == 260);
    }
}

static void checkStickMovement(const Level& level, bool underground) {
    const int speed = underground ? 44 : 40;
    Camera c = start();
    PlayerMotion motion;
    motion.stickMove = true;
    auto move = [&](double forward, double side, bool crouch = false, bool ramos = false) {
        rcMovePhysics(c, level, std::max(0., forward), std::max(0., -forward),
                      std::max(0., side), std::max(0., -side), 0, 0, ramos, crouch, true, motion);
        rcTickWalkingView(c);
    };
    move(1, 0);
    assert(c.fwdV == speed / 2);
    move(0, 1); // Transfer the first tick's acceleration to the other axis.
    assert(c.fwdV == 0 && c.strafeV == speed);
    for (int sign : {-1, 1}) {
        for (int i = 0; i <= 20; ++i) {
            const unsigned phase = c.walkPhase;
            move(std::min(1., i / 10.), sign * std::min(1., (20 - i) / 10.));
            assert(c.walkBob && c.walkPhase == ((phase + speed) & 511));
            if (i == 10) assert(c.fwdV == speed && c.strafeV == sign * speed);
        }
    }
    move(0, -1);
    assert(!c.fwdV && c.strafeV == -speed);
    motion.airborne = true;
    move(1, 0);
    assert(!c.fwdV && c.strafeV == -speed);
    motion.airborne = false;
    move(1, 0, false, true);
    assert(c.fwdV == speed + 5 && !c.strafeV);
    move(-1, 0);
    assert(c.fwdV == (underground ? -24 : -20));
    move(0, 1, true);
    assert(!c.fwdV && c.strafeV == speed / 2);
    move(.25, 0);
    assert(c.fwdV == speed / 4 && !c.strafeV);
    move(0, 0);
    assert(!c.fwdV && !c.strafeV);

    const bool fixed = faFixedMove();
    faFixedMove() = false;
    move(1, 0);
    assert(c.fwdVel == ztmove::FWD / 2);
    move(0, -1);
    assert(!c.fwdVel && c.strafeVel == -ztmove::STRAFE);
    move(0, 0);
    assert(!c.fwdVel && !c.strafeVel);
    faFixedMove() = fixed;
}

static void checkFrames(const Rom& rom, const GameData& gd) {
    const int laserTiles = gd.build == Build::ZTU ? 0x171976 :
                           gd.build == Build::ZT_German ? 0x1583ce - ztGermanDataShift : 0x1583ce;
    Camera body = start();
    const Level& level = gd.levels[0];
    Inventory inv;
    inv.current = 10;
    for (int tick = 1; tick <= 40; ++tick) {
        const Camera before = rcWalkingView(body);
        step(body, level, false, tick <= 38, 0);
        const Camera after = rcWalkingView(body);
        for (double alpha : {0., .25, .5, .75, 1.}) {
            const Camera v = rcInterpolateView(before, after, level, alpha);
            const double yaw = before.bob.yaw + (after.bob.yaw - before.bob.yaw) * alpha;
            assert(v.bob.yaw == yaw);
            assert(((v.angI + 256) & 511) - 256 + v.yawFraction == yaw);
            assert(v.bob.pitch == std::lround(v.pitch));
            int left = 320, top = 224;
            drawHeldNative([&](int x, int y, uint32_t) {
                left = std::min(left, x);
                top = std::min(top, y);
            }, 32, 40, 256, 80, gd, inv, v.bob);
            // SAT origin (149,89). First nontransparent column and row are 2 and 1.
            assert(left == 151 + std::lround(2 * yaw) && top == 90 + v.bob.pitch);
            for (int size = 0; size < 5; ++size) {
                const int x0 = 157 + int(std::lround(4 * yaw));
                uint32_t pixels[64]{};
                drawLaserSight([&](int x, int y, uint32_t color) {
                    assert(x >= x0 && x < x0 + 8 && y >= 78 && y < 86);
                    pixels[(y - 78) * 8 + x - x0] = color;
                }, 32, 40, 256, 80, gd, inv, size * 16, v.bob);
                for (int i = 0; i < 64; ++i) {
                    const int pair = rom.u8(laserTiles + size * 32 + i / 2);
                    const int index = (i & 1) ? pair & 15 : pair >> 4;
                    assert(pixels[i] == (index ? gd.heldPal.c[index] : 0));
                }
            }
        }
    }
    Camera turn = body;
    turn.angI = 498;
    turn.pitch = -16;
    const Camera half = rcInterpolateView(rcWalkingView(body), rcWalkingView(turn), level, .5);
    assert(half.bob.yaw == 0 && half.bob.pitch == 0);

    // A crossing through yaw zero at 60 FPS / 12 Hz must reach the odd
    // hand pixels between the native poses, with the eye moving in sync.
    Camera walk = start();
    walk.walkBob = true;
    double lastX = -1;
    for (unsigned phase : {192u, 256u}) {
        walk.walkPhase = phase;
        const auto a = rcWalkingView(walk);
        walk.walkPhase += 64;
        const auto b = rcWalkingView(walk);
        for (int frame = 0; frame < 5; ++frame) {
            const auto v = rcInterpolateView(a, b, level, frame / 5.0);
            assert(v.dirX > lastX);
            lastX = v.dirX;
            assert(v.bob.offsetX(2) == a.bob.yaw * 2 + std::lround(2 * frame / 5.0));
        }
    }
    walk.walkPhase = 192;
    const Camera a = rcWalkingView(walk);
    walk.angI = 511;
    walk.walkPhase = 256;
    const Camera b = rcWalkingView(walk);
    const Camera crossing = rcInterpolateView(a, b, level, .5);
    assert(crossing.dirX == a.dirX && crossing.dirY == a.dirY);
    assert(crossing.bob.offsetX(2) == -1);
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(ztReleaseEffects());
    std::fill(gd.levels[0].mapT.begin(), gd.levels[0].mapT.end(), 0);
    checkFootsteps(gd.levels[0], gd.build == Build::ZTU);
    checkMotion(gd.levels[0], false, gd.build == Build::ZTU);
    checkMotion(gd.levels[0], true, gd.build == Build::ZTU);
    checkAnalog(gd.levels[0], gd.build == Build::ZTU);
    checkStickMovement(gd.levels[0], gd.build == Build::ZTU);
    checkFrames(rom, gd);
}
