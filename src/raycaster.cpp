// ztpp — src/raycaster.cpp: холодные per-frame функции рейкастера (движение/переходы/спавн).
// НЕ в шаблонах рендера и НЕ per-pixel → безопасно вне заголовка (компилируются один раз, не в каждой TU).
// Горячие хелперы (shade/floorCeil*/bandFor*/rcColumnHitCt/…), предикаты и ШАБЛОНЫ рендера — в raycaster.hpp.
#include "raycaster.hpp"
#include "transit_view.hpp"

bool& megaScaling() {
    static bool enabled = false;
    return enabled;
}

bool rcTryOpenDoor(int key) {
    auto& doors = doorMap();
    auto it = doors.find(key);
    if (it != doors.end() && it->second > 0) return false;
    if (ztReleaseEffects() && it == doors.end() && doors.size() >= ZT_DOOR_CAPACITY) return false;
    doors[key] = 0.25;
    return true;
}

bool rcUpdateDoors(int floor, double px, double py, const Level& lvl) {
    auto& doors = doorMap();
    const bool release = ztReleaseEffects();
    if (!release) {
        static int lastFloor = -1;
        if (lastFloor >= 0 && lastFloor != floor) doors.clear();
        lastFloor = floor;
    }
    const int x = int(std::floor(px)), y = int(std::floor(py));
    const bool inside = lvl.cellIndex(floor, x, y) >= 0;
    const int key = inside ? doorKey(floor, x, y) : -1;
    const bool onDoor = inside && cellIsDoor(lvl.cellType(floor, x, y));
    bool sound = onDoor && rcTryOpenDoor(key);

    // ZT $B35C / ZTU $B598: the record belongs to a floor, occupancy only compares XY.
    const int area = cellKeyStride() * cellKeyStride();
    const int playerKey = release ? key % area : onDoor ? key : -1;
    for (auto it = doors.begin(); it != doors.end();) {
        const int occupiedKey = release ? it->first % area : it->first;
        const bool held = playerKey == occupiedKey || doorHoldSet().count(occupiedKey);
        const double phase = it->second + (held ? 0.25 : -0.25) * simDt();
        if (!held && phase <= 0) {
            if (it->second > 0) sound = true;
            it = doors.erase(it);
        } else {
            it->second = std::clamp(phase, 0.0, 1.0);
            ++it;
        }
    }
    doorHoldSet().clear();
    return sound;
}

PanoramaView::PanoramaView(const Camera& camera) {
    if (ztReleaseEffects()) {
        night = nvActive();
        // 1470/15EC. Plane A scroll = (16 - 2*yaw, 4*floor + (offset ASR 5) - 32).
        // The viewport starts at screen (32,40). Only horizontal scroll is subtracted.
        const int yaw = camera.angI >= 0 ? camera.angI
            : (int(std::lround(camDirToAng512(camera))) + 128) & 511;
        left = HUD_VX - 16 + 2 * yaw + std::floor(2 * camera.yawFraction + 0.5);
        top = HUD_VY - 32 + 4 * camera.floor + std::floor(camera.cabin / 32.0);
        return;
    }
    const JuneBgMotion& june = juneBgMotion();
    const double angle = std::atan2(camera.dirY, camera.dirX) * (512.0 / ztmove::PI2);
    left = 2 * angle - 128 + junePlanAXOffset() - (june.active ? june.drift : 0);
    top = HUD_VY + 4 * junePlanAFloor(camera.floor) + camera.cabin / 32.0
        + (june.active ? june.shownVScroll : -32);
}

void WallAnimator::applyFrame(size_t animation, int frame) {
    for (const auto& patch : lvl->wallAnims[animation].frames[frame]) {
        const unsigned offset = patch.first;
        if (offset + 1 >= live.size() * 2) continue;
        live[offset / 2] = patch.second;
        if (mc) mc->invalidate(uint16_t(offset / 16));
    }
}

void WallAnimator::init(const Level& level, MetaCache& cache) {
    lvl = &level;
    mc = &cache;
    live.assign(level.texdefT, level.texdefT + 256 * 8);
    mc->lvl = &level;
    mc->texdefSrc = live.data();
    mc->cache.clear();
    const bool release = ztReleaseEffects();
    const size_t count = level.wallAnims.size();
    active = count != 0;
    // LoadEpisode copies both the base descriptors and the countdown. The
    // first patch is applied by AnimateWalls only when that countdown expires.
    frameIdx.assign(count, release ? -1 : 0);
    counter.resize(count);
    for (size_t i = 0; i < count; ++i) {
        const auto& anim = level.wallAnims[i];
        counter[i] = release ? (anim.initialCountdown ? anim.initialCountdown : 256)
                             : std::max(1, int(anim.period));
        if (!release && !anim.frames.empty()) applyFrame(i, 0);
    }
}

void WallAnimator::update() {
    if (!active) return;
    for (size_t i = 0; i < lvl->wallAnims.size(); ++i) {
        const auto& anim = lvl->wallAnims[i];
        if (anim.frames.empty() || --counter[i] > 0) continue;
        const int period = anim.period ? anim.period : (ztReleaseEffects() ? 256 : 1);
        counter[i] = std::max(1, int(std::lround(period * wallAnimSlow())));
        frameIdx[i] = (frameIdx[i] + 1) % int(anim.frames.size());
        applyFrame(i, frameIdx[i]);
    }
}

void MetaCache::setFloorSign(int floor) {
    if (signFloor == floor) return;
    signFloor = floor;
    invalidate(20);
}

uint16_t MetaCache::texdefAt(uint16_t meta, int sub) const {
    // LoadFloor (B92A) replaces the three upper tiles of the landing sign.
    if (signFloor >= 0 && meta == 20 && (sub == 0 || sub == 2 || sub == 4)) {
        static constexpr uint16_t digits[] = {0x28,0x29,0x30,0x31,0x32,0x33,0x34,0x35,0x36,0x37};
        const int number = 165 - signFloor;
        const int place = sub == 0 ? 100 : sub == 2 ? 10 : 1;
        return number < place ? 0x2e : digits[(number / place) % 10];
    }
    return texdefSrc ? texdefSrc[(static_cast<size_t>(meta & 255) * 8) + sub] : lvl->texdef(meta, sub);
}

// A456..A516. On the turn the body can travel along the landing, but only
// on the open half of its cell. Run before the renderer samples the offset eye.
void rcCenterOnStair(Camera& c, const Level& lvl) {
    const int x = int(c.px), y = int(c.py);
    int direction = lvl.cellType(c.floor, x, y);
    if (direction == 0x15 || direction == 0x16) {
        const int side = direction == 0x15 ? 1 : -1;
        if (lvl.cellType(c.floor, x + side, y) == 0x17) direction = 0x17;
        else if (lvl.cellType(c.floor, x - side, y) == 0x3f) direction = 0x3f;
        else if (lvl.cellType(c.floor, x, y + side) == 0x47) direction = 0x47;
        else direction = 0x4f;
    }
    switch (direction) {
        case 0x17: c.py = std::max(c.py, y + 0.5); break;
        case 0x3f: c.py = std::min(c.py, y + 0.5); break;
        case 0x47: c.px = std::min(c.px, x + 0.5); break;
        case 0x4f: c.px = std::max(c.px, x + 0.5); break;
        default: return;
    }
    c.pxI = int(std::lround(c.px * 256));
    c.pyI = int(std::lround(c.py * 256));
}

int WalkingBob::offsetX(int pixelsPerUnit) const {
    return int(std::lround(yaw * pixelsPerUnit));
}

int rcTickWalkingView(Camera& c) {
    // EC1C adds both velocities during a change of direction. Simultaneous
    // forward/strafe input is a port extension: count the stronger axis once.
    const int forward = std::abs(c.fwdV), side = std::abs(c.strafeV);
    const int speed = !playerPhysics() || c.angI < 0 ? 0
        : c.diagonalInput ? std::max(forward, side) : forward + side;
    const unsigned previous = c.walkPhase;
    c.walkPhase = (previous + speed) & 511;
    c.walkBob = speed >= 40;
    // ZT $EBE0 / ZTU $F058: the two halves of the phase table select
    // $65 and $66 even at speeds below the visual bob threshold.
    if (!((previous ^ c.walkPhase) & 256)) return 0;
    return (c.walkPhase & 256) ? 0x66 : 0x65;
}

Camera rcWalkingView(const Camera& c) {
    Camera view = c;
    view.bob = {};
    if (!c.walkBob || c.angI < 0 || !zAngLUTok()) return view;
    // ViewDirectionSteps (ECA0), indexed after the phase advance.
    static constexpr int pitch[] = {1, 0, -1, 0, 1, 0, -1, 0};
    static constexpr int yaw[] = {0, -1, -2, -1, 0, 1, 2, 1};
    const unsigned step = (c.walkPhase >> 6) & 7;
    view.bob = {double(yaw[step]), pitch[step]};
    view.pitch += view.bob.pitch;
    view.angI = (c.angI + yaw[step]) & 511;
    view.ang512 = (view.angI - 128) & 511;
    view.dirX = zAngLUT()[2 * view.angI] / 256.0;
    view.dirY = zAngLUT()[2 * view.angI + 1] / 256.0;
    view.planeX = -view.dirY * 0.66;
    view.planeY = view.dirX * 0.66;
    return view;
}

// Wall discovery uses the 8.8 camera. Retain its eye offset while restoring
// the fractional part of the camera position for Mega Scaling.
Camera rcSpriteEye(const Camera& eye, const Camera& camera) {
    Camera sprites = eye;
    if (faCamBack() && megaScaling() && ztReleaseEffects()) {
        sprites.px += camera.px - std::round(camera.px * 256) / 256;
        sprites.py += camera.py - std::round(camera.py * 256) / 256;
    }
    return sprites;
}

void rcOffsetEye(Camera& c) {
    if (zAngLUTok() && c.angI >= 0 && c.yawFraction == 0) {
        const auto* dir = zAngLUT() + 2 * c.angI;
        c.px = (std::lround(c.px * 256) - (dir[0] >> 3)) / 256.0;
        c.py = (std::lround(c.py * 256) - (dir[1] >> 3)) / 256.0;
    } else if (ztReleaseEffects()) {
        c.px = (std::lround(c.px * 256) - (std::lround(c.dirX * 256) >> 3)) / 256.0;
        c.py = (std::lround(c.py * 256) - (std::lround(c.dirY * 256) >> 3)) / 256.0;
    } else {
        c.px -= c.dirX / 8;
        c.py -= c.dirY / 8;
    }
}

// Rev A calls B768/B7AA once per scene at BAE6. BlastEm NTSC, Docking Bay
// and High Rise: first two intervals ~5 VBlanks, then 7, even on through
// floors. One fixed game tick covers 4 VBlanks at normal game speed.
static constexpr int vblanksPerTick = 4;
static constexpr int liftInterval = 7;
static constexpr int liftStartInterval = 5;

static int liftPhase(int t) {
    const int start = 2 * liftStartInterval;
    return t < start ? t % liftStartInterval : (t - start) % liftInterval;
}

bool rcLiftFrame(const Camera& c) {
    return c.liftVblanks < 0 || liftPhase(c.liftVblanks) < vblanksPerTick;
}

// Spread each four-unit step across its whole scene interval for smooth
// rendering. Keep the integer offset for collisions and floor changes.
static double liftViewHeight(const Camera& c) {
    const int t = c.liftVblanks;
    if (t < 0 || std::abs(c.elevState) != 1) return c.cabin;
    const int interval = t < 2 * liftStartInterval ? liftStartInterval : liftInterval;
    const double remaining = 1.0 - double(liftPhase(t)) / interval;
    return std::clamp(c.cabin + c.elevState * 4.0 * remaining, -64.0, 64.0);
}

void rcBlendTransit(Camera& c, double oldPitch, double oldCabin, double alpha) {
    // Interpolate the shaft's forced low bit from the two simulation poses.
    // Recomputing it from an in-between, odd cabin height makes the shaft bob.
    const int oldMarker = 1 - (int(std::lround(oldCabin)) & 1);
    const int newMarker = 1 - (int(std::lround(c.cabin)) & 1);
    c.shaftMarker = int(std::lround(oldMarker + (newMarker - oldMarker) * alpha));
    c.cabin = oldCabin + (c.cabin - oldCabin) * alpha;
    c.pitch = oldPitch + (c.pitch - oldPitch) * alpha;
}

Camera rcInterpolateView(const Camera& previous, const Camera& current, const Level& level, double alpha) {
    if (alpha >= 1 || previous.floor != current.floor ||
        std::abs(current.px - previous.px) + std::abs(current.py - previous.py) >= 1 ||
        std::abs(current.pitch - previous.pitch) >= 60) return current;
    if (alpha <= 0 && previous.liftVblanks < 0) return previous;
    auto blend = [alpha](double a, double b) { return a + (b - a) * alpha; };
    Camera view = current;
    view.px = blend(previous.px, current.px);
    view.py = blend(previous.py, current.py);
    if (ztReleaseEffects() && previous.angI >= 0 && current.angI >= 0 && zAngLUTok()) {
        // Keep the walk displacement until projection. One ROM angle unit
        // spans two native hand pixels and four sight pixels.
        view.bob.yaw = blend(previous.bob.yaw, current.bob.yaw);
        view.bob.pitch = int(std::lround(blend(previous.bob.pitch, current.bob.pitch)));
        // Blend the combined angle so a turn cancelling a step keeps a
        // stationary view. Keep the original integer fan for wall discovery.
        const int arc = ((current.angI - previous.angI + 256) & 511) - 256;
        const int turn = int(std::lround(arc * alpha));
        view.angI = (previous.angI + turn) & 511;
        const double fraction = previous.walkBob || current.walkBob ? arc * alpha - turn : 0;
        view.yawFraction = fraction;
        view.ang512 = ((view.angI - 128) & 511) + fraction;
        const int next = (view.angI + (fraction < 0 ? -1 : 1)) & 511;
        auto component = [&](int axis) {
            const auto* lut = zAngLUT();
            const int a = lut[2 * view.angI + axis], b = lut[2 * next + axis];
            return (a + (b - a) * std::abs(fraction)) / 256.0;
        };
        view.dirX = component(0);
        view.dirY = component(1);
        view.planeX = -view.dirY * 0.66;
        view.planeY = view.dirX * 0.66;
    } else if (previous.dirX != current.dirX || previous.dirY != current.dirY) {
        double dx = blend(previous.dirX, current.dirX), dy = blend(previous.dirY, current.dirY);
        const double len = std::hypot(dx, dy);
        if (len > 1e-6) {
            view.dirX = dx / len; view.dirY = dy / len;
            view.planeX = -view.dirY * 0.66; view.planeY = view.dirX * 0.66;
        }
        view.angI = -1;
    }
    if (!ztReleaseEffects()) {
        view.pitch = blend(previous.pitch, current.pitch);
        return view;
    }
    rcBlendTransit(view, previous.pitch, previous.cabin, alpha);
    if (current.liftVblanks >= 0) {
        const double height = blend(liftViewHeight(previous), liftViewHeight(current));
        view.pitch = (view.pitch + view.cabin) - height;
        view.cabin = height;
        return view;
    }
    if (!faElevZT() || std::abs(view.elevState) == 1) return view;
    Camera eye = view;
    rcOffsetEye(eye);
    const int x = int(std::lround(eye.px * 256)), y = int(std::lround(eye.py * 256));
    const int type = level.cellType(view.floor, x >> 8, y >> 8);
    // At the join, height is constant on the landing and varies only on the ramp.
    // The four floor-switch triggers are simulation events, never run them here.
    if (type != 0x17 && type != 0x3f && type != 0x47 && type != 0x4f) {
        // EC1C supplies an integer walking pitch before BAEE subtracts the
        // stair height. Rounding the sum later shifts walls against the floor.
        const long basePitch = std::lround(blend(previous.pitch + previous.cabin,
                                                  current.pitch + current.cabin));
        if (rcStairCabin(view, type, x & 255, y & 255)) view.pitch = basePitch - view.cabin;
    }
    return view;
}

void rcSpawn(Camera& cam, const Level& lvl) {
    int bx = -1, by = -1;
    // ⭐ROM-спавн (респавн-путь смерти 0x1916-0x1954, VERIFIED 2026-07-24): линейный (row-major) скан
    // ВСЕЙ карты этажа на celltype 0x77 «респавн-камера», позиция = ЦЕНТР клетки (+0x80 в 8.8).
    for (int y = 0; y < lvl.H && by < 0; ++y)
        for (int x = 0; x < lvl.W; ++x)
            if (cellIcon(lvl.cellType(cam.floor, x, y)) == 8) { bx = x; by = y; break; }
    if (bx < 0) { bx = 8; by = 20; }                // ⭐ФОЛБЭК ROM 0x1938: индекс 0x288 = x8,y20 (была эвристика «открытая клетка»)
    cam.px = bx + 0.5; cam.py = by + 0.5;
    // Release yaw zero indexes (0,-256) at $8124.
    if (ztReleaseEffects() || !lvl.transitT.empty()) { cam.dirX = 0; cam.dirY = -1; cam.ang512 = 384; }
    else                       { cam.dirX = 1; cam.dirY = 0;  cam.ang512 = 0; }
    cam.planeX = -cam.dirY * 0.66; cam.planeY = cam.dirX * 0.66;
    cam.angI = -1;                                                                  // fixedmove пере-синхр. из новой позы
}

// Лестничный наклон cabin по суб-позиции игрока (ZT @b51a). Возвращает false, если ct — не лестничная клетка.
bool rcStairCabin(Camera& c, uint8_t ct, double subX, double subY) {
    switch (ct) {
        case 0x12: c.cabin = (subY - 255.0) / 4.0; break;   // b612
        case 0x14: c.cabin = (255.0 - subY) / 4.0; break;   // b664
        case 0x3c: c.cabin = (-subY) / 4.0;        break;   // b626
        case 0x3e: c.cabin = ( subY) / 4.0;        break;   // b67a
        case 0x44: c.cabin = (-subX) / 4.0;        break;   // b638
        case 0x46: c.cabin = ( subX) / 4.0;        break;   // b68a
        case 0x4c: c.cabin = (subX - 255.0) / 4.0; break;   // b64a
        case 0x4e: c.cabin = (255.0 - subX) / 4.0; break;   // b69a
        case 0x13: case 0x3d: case 0x45: case 0x4d: c.cabin = 0.0; break;  // площадка пролёта (b65e)
        case 0x15: c.cabin = -64.0; break;                  // interstorey-up (b6b0)
        case 0x16: c.cabin =  64.0; break;                  // interstorey-down (b6b8)
        case 0x17: rcStairTrans(c, subX, true);  break;     // переход, ось X, high (b6c0)
        case 0x3f: rcStairTrans(c, subX, false); break;     // переход, ось X, low  (b6ea)
        case 0x47: rcStairTrans(c, subY, true);  break;     // переход, ось Y, high (b714)
        case 0x4f: rcStairTrans(c, subY, false); break;     // переход, ось Y, low  (b73e)
        default:   return false;
    }
    if (ztReleaseEffects()) c.cabin = std::floor(c.cabin);  // ASR.W #2 on the signed slope numerator
    return true;
}

// ZT $A3EC / ZTU $A62A. Test the body cell before the camera advances the ride.
bool rcClampLiftPlayer(Camera& c, const Level& lvl) {
    if (std::abs(c.cabin) < 24 || !rcElevCabin(lvl.cellType(c.floor, int(c.px), int(c.py)))) return false;
    auto clamp = [](double v) {
        const double origin = std::floor(v);
        return std::clamp(v, origin + 32 / 256., origin + 223 / 256.);
    };
    const double x = clamp(c.px), y = clamp(c.py);
    if (x == c.px && y == c.py) return false;
    c.px = x; c.py = y;
    c.pxI = int(std::lround(x * 256)); c.pyI = int(std::lround(y * 256));
    c.fwdV = c.strafeV = 0;
    c.fwdVel = c.strafeVel = 0;
    return true;
}

// ── ROM-ТОЧНЫЙ АВТОМАТ ПЕРЕХОДОВ (faElevZT) ──
bool rcUpdateTransitZT(Camera& c, const Level& lvl, bool enteredNewCell) {
    int cx = (int)std::floor(c.px), cy = (int)std::floor(c.py);
    bool inb = (cx >= 0 && cy >= 0 && cx < lvl.W && cy < lvl.H);
    uint8_t ct = inb ? lvl.cellType(c.floor, cx, cy) : 0;
    double subX = (c.px - cx) * 256.0, subY = (c.py - cy) * 256.0;

    // (A) STEP-ON диспетчер (при СМЕНЕ клетки, e3f8→@e420): старт поездки / стоп на площадке.
    if (enteredNewCell) {
        if      (ctElevUp(ct))   { if (c.cabin == 0.0) c.elevState = +1; }                       // e69e
        else if (ctElevDown(ct)) { if (c.cabin == 0.0) c.elevState = -1; }                       // e6fe
        else if (ctElevUpdn(ct)) { if (c.cabin == 0.0) c.elevState = (c.elevState < 0 ? -1 : +1); } // e75e
        else if (ctElevArea(ct)) { if (c.elevState != 0) c.elevState = (c.elevState < 0 ? -2 : +2); c.cabin = 0.0; } // e7d6
    }

    const bool release = ztReleaseEffects();
    Camera eye = release ? rcWalkingView(c) : c;
    if (release) rcOffsetEye(eye);
    const int eyeX = int(std::lround(eye.px * 256));
    const int eyeY = int(std::lround(eye.py * 256));
    const uint8_t eyeType = release ? lvl.cellType(c.floor, eyeX >> 8, eyeY >> 8) : ct;
    if (release && eyeType >= 0x12 && eyeType <= 0x4f)
        rcStairCabin(c, eyeType, eyeX & 255, eyeY & 255);
    if (!release || std::abs(c.elevState) != 1) c.liftVblanks = -1;
    else c.liftVblanks = c.liftVblanks < 0 ? 0 : c.liftVblanks + vblanksPerTick;
    const bool updateRide = !release || (eyeType >= 0x12 && rcLiftFrame(c));

    // (B) PER-FRAME автомат (b4e4 при ct>=0x12): рампа кабины ±4/кадр + своп этажа на пробое ±0x40.
    if (updateRide && c.elevState == +1) {                                    // UP по зданию: floor--
        if (ctElevDown(eyeType)) {                                   // b798: доезд к 0 на встречной down-кабине
            c.cabin -= 4.0 * simDt(); if (c.cabin < 0.0) { c.cabin = 0.0; c.elevState = +2; }
        } else {                                                // b768→b7ec: пробой -0x40 → floor--, cabin→+0x40
            c.cabin -= 4.0 * simDt();
            if (c.cabin < -64.0) { c.cabin = 64.0; if (c.floor > 0) c.floor--; }
        }
    } else if (updateRide && c.elevState == -1) {                             // DOWN по зданию: floor++
        if (ctElevUp(eyeType)) {                                     // b7da: доезд к 0 на встречной up-кабине
            c.cabin += 4.0 * simDt(); if (c.cabin >= 0.0) { c.cabin = 0.0; c.elevState = -2; }
        } else {                                                // b7aa→b862: пробой +0x40 → floor++, cabin→-0x40
            c.cabin += 4.0 * simDt();
            if (c.cabin > 64.0) { c.cabin = -64.0; if (c.floor < 15) c.floor++; }
        }
    } else if (!release) {
        if (!rcStairCabin(c, ct, subX, subY)) {
            if      (c.cabin > 0.0) { c.cabin -= 4.0 * simDt(); if (c.cabin < 0.0) c.cabin = 0.0; }
            else if (c.cabin < 0.0) { c.cabin += 4.0 * simDt(); if (c.cabin > 0.0) c.cabin = 0.0; }
        }
    }

    // (C) ЦЕНТРИРОВАНИЕ в кабине (a3ec): при |cabin|>=0x18 суб-позиция клампится в [0x20,0xdf] + гасится скорость.
    if (!release && rcClampLiftPlayer(c, lvl)) c.turnV = c.turnVel = 0;
    c.pitch = release && eyeType < 6 ? 0.0 : -c.cabin;                                         // baee: viewPitch -= cabin (транзитно)
    return false;                                              // ZT НЕ блокирует движение (только центрирует)
}

// Вызывать КАЖДЫЙ кадр. enteredNewCell=true в кадре, когда игрок вошёл в новую клетку (x,y).
// ── ⭐ТРАНЗИТ June: лифты по ТАБЛИЦЕ ПЕРЕХОДОВ эпизода [VERIFIED 0xAD84..0xAF5A] ──
// (лестниц в June-картах НЕТ — findct 0x12-0x16 пуст; поезд эп.3 — отдельная подсистема.)
static int juneCabinGroup(uint8_t t) {
    if (t == 0x32 || t == 0x33 || t == 0x34) return 0; // left-side cabin group
    if (t == 0x51 || t == 0x52 || t == 0x53) return 1; // right-side cabin group
    if (t == 0x55 || t == 0x56 || t == 0x57) return 2; // bottom-side cabin group
    if (t == 0x59 || t == 0x5A || t == 0x5B) return 3; // top-side cabin group
    return -1;
}

static bool juneCabin(uint8_t t) { return juneCabinGroup(t) >= 0; }
static bool juneCabinStartsPositive(uint8_t t) { return t == 0x32 || t == 0x51 || t == 0x55 || t == 0x59; }
static bool juneCabinStartsNegative(uint8_t t) { return t == 0x33 || t == 0x52 || t == 0x56 || t == 0x5A; }
static bool juneCabinStopsPositive(uint8_t t) { return juneCabinStartsNegative(t); } // AD84 arrival branch
static bool juneCabinStopsNegative(uint8_t t) { return juneCabinStartsPositive(t); } // ADC6 arrival branch

static void juneSetAngleDelta(Camera& c, int delta512) {
    double base = (c.angI >= 0) ? (double)((c.angI - 128) & 0x1FF) : c.ang512;
    camSetAngleU(c, base + delta512);
    c.angI = (((int)std::lround(c.ang512)) + 128) & 0x1FF;
}

static void juneApplyTransitArrival(Camera& c, uint8_t fromCt, uint8_t toCt, int toX, int toY,
                                    int oldLowX, int oldLowY) {
    int fg = juneCabinGroup(fromCt), tg = juneCabinGroup(toCt);
    int transform = 0; // 0 none, 1 +90/swap, 2 -90/swap, 3 180/neg
    if (fg >= 0 && tg >= 0) {
        // Matrix from AF5A dispatch:
        // B174 = +0x80 angle + swap low bytes; B18C = -0x80 + swap; B1A4 = +0x100 + neg lows.
        static constexpr int M[4][4] = {
            {0, 3, 2, 1}, // src 0x32/33/34
            {3, 0, 1, 2}, // src 0x51/52/53
            {1, 2, 0, 3}, // src 0x55/56/57
            {2, 1, 3, 0}, // src 0x59/5A/5B
        };
        transform = M[fg][tg];
    }
    int lx = oldLowX & 0xFF, ly = oldLowY & 0xFF;
    if (transform == 1 || transform == 2) {
        int t = lx; lx = ly; ly = t;
        juneSetAngleDelta(c, transform == 1 ? +128 : -128);
    } else if (transform == 3) {
        lx = (-lx) & 0xFF; ly = (-ly) & 0xFF;
        juneSetAngleDelta(c, +256);
    }
    c.px = toX + lx / 256.0;
    c.py = toY + ly / 256.0;
    c.pxI = (int)std::lround(c.px * 256.0);
    c.pyI = (int)std::lround(c.py * 256.0);
}

static bool rcUpdateTransitJune(Camera& c, const Level& lvl, bool enteredNewCell) {
    int cx = (int)c.px, cy = (int)c.py;
    bool inb = (cx >= 0 && cy >= 0 && cx < lvl.W && cy < lvl.H);
    uint8_t ct = inb ? lvl.cellType(c.floor, cx, cy) : 0;
    // ── ⭐ЛИФТ June: назначение из ТАБЛИЦЫ ПЕРЕХОДОВ эпизода [VERIFIED 0xAD84..0xAF5A] ──
    // Фаза -$6E52: ±4/тик до ±0x40 (питч-фейк); |фаза|≥0x18 → кламп игрока внутрь кабины;
    // на переполнении — телепорт по записи {вниз/вверх: этаж,x,y} С СОХРАНЕНИЕМ суб-координат;
    // прибытие = у клетки назначения нет продолжения в направлении движения. Лестниц в June нет.
    {
        if (c.elevState == +1 || c.elevState == -1) {
            int dir = c.elevState;
            if (!juneCabin(ct)) { c.elevState = 0; }
            else {
                if (c.cabin >= 24.0 || c.cabin <= -24.0) {          // ROM 9B14: кламп [0x20,0xDF] при |фазе|≥0x18
                    double fx = c.px - cx, fy = c.py - cy;
                    if (fx < 0.125) c.px = cx + 0.125; else if (fx > 0.871) c.px = cx + 0.871;
                    if (fy < 0.125) c.py = cy + 0.125; else if (fy > 0.871) c.py = cy + 0.871;
                    c.pxI = (int)std::lround(c.px * 256.0); c.pyI = (int)std::lround(c.py * 256.0);
                }
                const Level::Transit* tr = lvl.findTransit(c.floor, cx, cy);
                if (dir > 0) {                                      // ROM -$6E50=+1: AD84, phase -= 4
                    c.cabin -= 4.0 * simDt();
                    if (juneCabinStopsPositive(ct)) {
                        if (c.cabin < 0.0) { c.cabin = 0.0; c.elevState = +2; }
                    } else if (c.cabin < -64.0) {
                        if (!tr || tr->dnF == 0xFF) { c.cabin = 0.0; c.elevState = 0; }
                        else {
                            int oldLowX = ((int)std::floor(c.px * 256.0)) & 0xFF;
                            int oldLowY = ((int)std::floor(c.py * 256.0)) & 0xFF;
                            uint8_t fromCt = ct;
                            c.cabin = 64.0;
                            c.floor = tr->dnF;
                            uint8_t toCt = lvl.cellType(c.floor, tr->dnX, tr->dnY);
                            juneApplyTransitArrival(c, fromCt, toCt, tr->dnX, tr->dnY, oldLowX, oldLowY);
                        }
                    }
                } else {                                            // ROM -$6E50=-1: ADC6, phase += 4
                    c.cabin += 4.0 * simDt();
                    if (juneCabinStopsNegative(ct)) {
                        if (c.cabin >= 0.0) { c.cabin = 0.0; c.elevState = -2; }
                    } else if (c.cabin > 64.0) {
                        if (!tr || tr->upF == 0xFF) { c.cabin = 0.0; c.elevState = 0; }
                        else {
                            int oldLowX = ((int)std::floor(c.px * 256.0)) & 0xFF;
                            int oldLowY = ((int)std::floor(c.py * 256.0)) & 0xFF;
                            uint8_t fromCt = ct;
                            c.cabin = -64.0;
                            c.floor = tr->upF;
                            uint8_t toCt = lvl.cellType(c.floor, tr->upX, tr->upY);
                            juneApplyTransitArrival(c, fromCt, toCt, tr->upX, tr->upY, oldLowX, oldLowY);
                        }
                    }
                }
                c.pitch = -c.cabin;
                return true;
            }
        }
        // старт поездки: вход в кабину с записью в таблице
        if (enteredNewCell && juneCabin(ct) && c.cabin == 0.0) {
            if (const Level::Transit* tr = lvl.findTransit(c.floor, cx, cy)) {
                bool dnOk = tr->dnF != 0xFF, upOk = tr->upF != 0xFF;
                int dep = 0;
                if (juneCabinStartsPositive(ct)) dep = +1;
                else if (juneCabinStartsNegative(ct)) dep = -1;
                else dep = (c.elevState < 0) ? -1 : +1;             // 0x34/53/57/5B preserve sign; idle -> +1
                if ((dep > 0 && !dnOk) || (dep < 0 && !upOk)) dep = 0;
                if (dep != 0) {
                    c.elevState = dep; c.cabin = 0.0; c.pitch = 0.0;
                    c.pxI = (int)std::lround(c.px * 256.0); c.pyI = (int)std::lround(c.py * 256.0);
                    return true;
                }
            }
        }
        // питч плавно к нулю; ZT-веток лестниц/скана колонки для June нет
        if (c.cabin > 0.0) { c.cabin -= 4.0 * simDt(); if (c.cabin < 0.0) c.cabin = 0.0; }
        else if (c.cabin < 0.0) { c.cabin += 4.0 * simDt(); if (c.cabin > 0.0) c.cabin = 0.0; }
        c.pitch = -c.cabin;
        return false;
    }
}

bool rcUpdateTransit(Camera& c, const Level& lvl, bool enteredNewCell) {
    if (!lvl.transitT.empty() || !faElevZT()) c.liftVblanks = -1;
    if (!lvl.transitT.empty()) return rcUpdateTransitJune(c, lvl, enteredNewCell);  // ⭐June: таблица переходов (до ZT-тумблера)
    if (faElevZT()) return rcUpdateTransitZT(c, lvl, enteredNewCell);   // ROM-точный автомат (дефолт)
    int cx = (int)c.px, cy = (int)c.py;
    bool inb = (cx >= 0 && cy >= 0 && cx < lvl.W && cy < lvl.H);
    uint8_t ct = inb ? lvl.cellType(c.floor, cx, cy) : 0;
    double subX = (c.px - cx) * 256.0, subY = (c.py - cy) * 256.0;

    // ── ЛИФТ: поездка в процессе ──
    if (c.elevState != 0) {
        int dir = c.elevState;
        if (!rcElevCabin(ct)) {
            c.elevState = 0;                            // сошёл с кабины → cabin сам плавно затухнет до 0
        } else {
            if (c.cabin >= 24.0 || c.cabin <= -24.0) {
                double fx = c.px - cx, fy = c.py - cy;
                if (fx < 0.125) c.px = cx + 0.125; else if (fx > 0.871) c.px = cx + 0.871;
                if (fy < 0.125) c.py = cy + 0.125; else if (fy > 0.871) c.py = cy + 0.871;
            }
            if (dir > 0) {                              // вниз по зданию (floor++)
                c.cabin += 4.0 * simDt();
                if (rcElevArrival(ct, dir)) { if (c.cabin >= 0.0) { c.cabin = 0.0; c.elevState = 0; } }
                else if (c.cabin > 64.0)    { c.cabin = -64.0; if (c.floor < 15) c.floor++; }
            } else {                                    // вверх по зданию (floor--)
                c.cabin -= 4.0 * simDt();
                if (rcElevArrival(ct, dir)) { if (c.cabin <= 0.0) { c.cabin = 0.0; c.elevState = 0; } }
                else if (c.cabin < -64.0)   { c.cabin = 64.0;  if (c.floor > 0)  c.floor--; }
            }
            c.pitch = -c.cabin;
            return true;
        }
    }

    // ── ЛИФТ: старт по входу в клетку-departure ──
    int dep = rcElevDepart(ct);
    if (dep == 0 && (ct == 0x34 || ct == 0x53 || ct == 0x57 || ct == 0x5b)) {  // up/down: по соседу
        if (c.floor < 15 && rcElevCell(lvl.cellType(c.floor + 1, cx, cy))) dep = +1;
        else if (c.floor > 0 && rcElevCell(lvl.cellType(c.floor - 1, cx, cy))) dep = -1;
    }
    if (dep != 0 && enteredNewCell) {
        c.elevState = dep; c.cabin = 0.0; c.px = cx + 0.5; c.py = cy + 0.5; c.pitch = 0.0;
        return true;
    }

    // ── ЛЕСТНИЦЫ: наклон по суб-позиции + своп на клетке-перехода ──
    bool onStair = true;
    switch (ct) {
        case 0x12: c.cabin = (subY - 255.0) / 4.0; break;   // b612
        case 0x14: c.cabin = (255.0 - subY) / 4.0; break;   // b664
        case 0x3c: c.cabin = (-subY) / 4.0;        break;   // b626
        case 0x3e: c.cabin = ( subY) / 4.0;        break;   // b67a
        case 0x44: c.cabin = (-subX) / 4.0;        break;   // b638
        case 0x46: c.cabin = ( subX) / 4.0;        break;   // b68a
        case 0x4c: c.cabin = (subX - 255.0) / 4.0; break;   // b64a
        case 0x4e: c.cabin = (255.0 - subX) / 4.0; break;   // b69a
        case 0x13: case 0x3d: case 0x45: case 0x4d: c.cabin = 0.0; break;  // площадка (b65e)
        case 0x15: c.cabin = -64.0; break;                  // interstorey-up (b6b0)
        case 0x16: c.cabin =  64.0; break;                  // interstorey-down (b6b8)
        case 0x17: rcStairTrans(c, subX, true);  break;     // переход, ось X, high (b6c0)
        case 0x3f: rcStairTrans(c, subX, false); break;     // переход, ось X, low  (b6ea)
        case 0x47: rcStairTrans(c, subY, true);  break;     // переход, ось Y, high (b714)
        case 0x4f: rcStairTrans(c, subY, false); break;     // переход, ось Y, low  (b73e)
        default:   onStair = false; break;
    }
    if (!onStair) {                                          // не на лестнице → питч плавно к 0
        if (c.cabin > 0.0) { c.cabin -= 4.0 * simDt(); if (c.cabin < 0.0) c.cabin = 0.0; }
        else if (c.cabin < 0.0) { c.cabin += 4.0 * simDt(); if (c.cabin > 0.0) c.cabin = 0.0; }
    }
    c.pitch = -c.cabin;
    return false;
}

// UpdatePlayerMovement ($DD9E..$E1AE). Test the destination, slide when
// blocked, then apply clearance in the cell the player actually reached.
static void moveStairPlayer(Camera& c, const Level& level, int dx, int dy) {
    auto cellClass = [&](int x, int y) -> int {
        if (level.cellIndex(c.floor, x, y) < 0) return 1;
        return COLL_CLASS[level.cellType(c.floor, x, y)];
    };
    auto blocked = [&](int stepX, int stepY) -> int {
        const int x = c.pxI + stepX, y = c.pyI + stepY;
        const int u = x & 255, v = y & 255;
        switch (cellClass(x >> 8, y >> 8)) {
            case 1: return 1;
            case 2: return u >= v ? 2 : 0;
            case 3: return u + v >= 255 ? 3 : 0;
            case 4: return u <= v ? 4 : 0;
            case 5: return u + v <= 255 ? 5 : 0;
            default: return 0;
        }
    };
    const int obstacle = blocked(dx, dy);
    if (obstacle == 1) {
        if (!blocked(dx, 0)) dy = 0;
        else if (!blocked(0, dy)) dx = 0;
        else return;
    } else if (obstacle) {
        const int slideY = (dy - dx) >> 1;
        if (!blocked(-slideY, slideY)) {
            dx = -slideY;
            dy = slideY;
        } else {
            dx += slideY;
            dy -= slideY;
            if (blocked(dx, dy)) return;
        }
    }
    const int x = c.pxI + dx, y = c.pyI + dy;
    const int cx = x >> 8, cy = y >> 8;
    int u = x & 255, v = y & 255;
    const bool east = u >= 128, south = v >= 128;
    const int nx = cx + (east ? 1 : -1), ny = cy + (south ? 1 : -1);
    const int wallX = cellClass(nx, cy), wallY = cellClass(cx, ny);
    if (east && (wallX == 1 || wallX == 4 || wallX == 5)) u = std::min(u, 223);
    if (!east && (wallX == 1 || wallX == 2 || wallX == 3)) u = std::max(u, 32);
    if (south && (wallY == 1 || wallY == 2 || wallY == 5)) v = std::min(v, 223);
    if (!south && (wallY == 1 || wallY == 3 || wallY == 4)) v = std::max(v, 32);
    if ((u < 32 || u > 223) && (v < 32 || v > 223)) {
        const int corner = cellClass(nx, ny);
        const int openCorner = east ? (south ? 3 : 2) : (south ? 4 : 5);
        if (corner >= 1 && corner <= 5 && corner != openCorner) {
            u = east ? 223 : 32;
            v = south ? 223 : 32;
        }
    }
    // A diagonal inside the current cell uses a 45-subunit margin. The
    // comparison is unsigned byte arithmetic, even at the tip of a triangle.
    switch (cellClass(cx, cy)) {
        case 2:
            if (!east && !south) v = std::max(v, (u + 45) & 255);
            else if (south) u = std::min(u, (v - 45) & 255);
            break;
        case 3:
            if (!east) v = std::min(v, (211 - u) & 255);
            else if (!south) u = std::min(u, (211 - v) & 255);
            break;
        case 4:
            if (east && south) v = std::min(v, (u - 45) & 255);
            else if (!south) u = std::max(u, (v + 45) & 255);
            break;
        case 5:
            if (south) u = std::max(u, (45 - v) & 255);
            else if (east) v = std::max(v, (45 - u) & 255);
            break;
    }
    c.pxI = cx * 256 + u;
    c.pyI = cy * 256 + v;
}

static void moveFixedAxis(int& pos, int delta, int other, bool alongX, const Level& level, int floor) {
    if (!delta) return;
    const double probe = (pos + delta) / 256.0 + (delta > 0 ? 0.18 : -0.18), cross = other / 256.0;
    if (!rcBlockedPt(level, floor, alongX ? probe : cross, alongX ? cross : probe)) pos += delta;
}

// Modern sticks steer the existing speed. Limit only the increase in stride
// per tick, using the same dominant axis as the diagonal walking animation.
static double stickMoveScale(double forward, double side, double targetForward, double targetSide,
                             double step) {
    const double speed = std::max(std::abs(forward), std::abs(side));
    const double target = std::max(std::abs(targetForward), std::abs(targetSide));
    return target > speed + step ? (speed + step) / target : 1.;
}

void rcMovePhysics(Camera& c, const Level& lvl, double fwd, double back, double strafeL, double strafeR,
                   double turnL, double turnR, bool runMod, bool halveMove, bool noclip, PlayerMotion motion) {
    if (faFixedMove() && zAngLUTok()) {
        // ══ ЦЕЛОЧИСЛЕННОЕ ДВИЖЕНИЕ как МД (DAB8): угол/позиция/скорости целые → траектория бит-в-бит ══
        if (c.angI < 0) {                                                       // синхр. из float (спавн/переключение)
            c.pxI = (int)std::lround(c.px * 256.0); c.pyI = (int)std::lround(c.py * 256.0);
            c.angI = ((int)std::lround(camDirToAng512(c)) + 128) & 0x1FF;       // порт ang512 (+128 = МД-угол, a0=−Y)
            c.turnV = c.fwdV = c.strafeV = 0;
        }
        int turnT   = int(std::lround((turnR - turnL) * 16));                      // цель поворота ±16 (МД -$7180)
        // Underground's independent strafe controls (six-button layout).
        const bool underground = undergroundMovement();
        const int forward = underground ? (runMod ? 49 : 44) : (runMod ? 45 : 40);
        const int reverse = underground ? (runMod ? -34 : -24) : (runMod ? -35 : -20);
        int fwdT = int(std::lround(fwd ? fwd * forward : back * reverse));
        int strafeT = int(std::lround((strafeL - strafeR) * (underground ? 44 : 40)));
        if (halveMove) { fwdT >>= 1; strafeT >>= 1; }                           // присед/нокдаун ÷2 (asr)
        auto easeMD = [](int vel, int tgt, int accelSh) -> int {                // инерция МД (asr-усечение)
            int sh = (tgt != 0) ? accelSh : 1; int d = tgt - vel;
            if (d > 0) vel -= ((-d) >> sh); else if (d < 0) vel += (d >> sh);
            return vel;
        };
        if (!motion.airborne) {
            c.turnV = easeMD(c.turnV, turnT, 3);
            if (motion.stickMove) {
                const double scale = stickMoveScale(c.fwdV, c.strafeV, fwdT, strafeT, (forward + 1) / 2);
                c.fwdV = int(std::lround(fwdT * scale));
                c.strafeV = int(std::lround(strafeT * scale));
            } else {
                c.fwdV = easeMD(c.fwdV, fwdT, underground ? 2 : 4);
                c.strafeV = easeMD(c.strafeV, strafeT, underground ? 2 : 4);
            }
        }
        if (fwdT && strafeT) c.diagonalInput = true;
        else if (!c.fwdV || !c.strafeV) c.diagonalInput = false;
        c.angI = (c.angI + c.turnV) & 0x1FF;                                     // угол += turnVel, andi #$1ff (целый!)
        int cs = zAngLUT()[c.angI * 2], sn = zAngLUT()[c.angI * 2 + 1];         // cos/sin ×256 (LUT 0x8124)
        // With no forward speed D0 still contains the OR of the old impulse words.
        const int speed = c.fwdV ? c.fwdV : motion.impulseForward;
        int dx = ((cs * speed) >> 8) + motion.impulseX;
        int dy = ((sn * speed) >> 8) + motion.impulseY;
        if (c.strafeV != 0) { dx += (-sn * c.strafeV) >> 8; dy += (cs * c.strafeV) >> 8; }  // + стрейф (−sin,cos)
        if (noclip) { c.pxI += dx; c.pyI += dy; }
        else if (ztReleaseEffects() && transit::bordersStairs(lvl, c.floor, c.pxI >> 8, c.pyI >> 8)) {
            if (c.fwdV || c.strafeV || motion.impulseForward) moveStairPlayer(c, lvl, dx, dy);
        } else {
            moveFixedAxis(c.pxI, dx, c.pyI, true, lvl, c.floor);
            moveFixedAxis(c.pyI, dy, c.pxI, false, lvl, c.floor);
        }
        c.px = c.pxI / 256.0; c.py = c.pyI / 256.0;                             // ВЫВЕСТИ float из целого (для рендера/остального)
        c.dirX = cs / 256.0; c.dirY = sn / 256.0;
        c.planeX = -c.dirY * 0.66; c.planeY = c.dirX * 0.66;
        c.ang512 = (double)((c.angI - 128) & 0x1FF);
        return;
    }
    using namespace ztmove;
    c.angI = -1;                                                                // float-путь: инвалидируем целое (fixedmove пере-синхр.)
    double fwdT = 0.0, strafeT = 0.0, turnT = 0.0;
    strafeT = (strafeL - strafeR) * STRAFE;
    turnT = (turnR - turnL) * TURN;
    if (fwd)  fwdT = fwd * (runMod ? FWD_RUN : FWD);
    if (back) fwdT = back * (runMod ? BACK_RUN : BACK);        // назад вдвое медленнее вперёда (40 vs 20)
    if (halveMove) { fwdT *= 0.5; strafeT *= 0.5; }   // присед/нокдаун ÷2
    c.turnVel   = ztEase(c.turnVel,   turnT,   1.0 / 8.0);   // поворот: разгон ÷8
    if (motion.stickMove) {
        if (!motion.airborne) {
            const double scale = stickMoveScale(c.fwdVel, c.strafeVel, fwdT, strafeT, (runMod ? FWD_RUN : FWD) / 2);
            c.fwdVel = fwdT * scale;
            c.strafeVel = strafeT * scale;
        }
    } else {
        c.fwdVel    = ztEase(c.fwdVel,    fwdT,    1.0 / 16.0);  // вперёд:  разгон ÷16
        c.strafeVel = ztEase(c.strafeVel, strafeT, 1.0 / 16.0);  // стрейф:  разгон ÷16
    }
    if (c.turnVel != 0.0) {
        if (faAngle512()) camSetAngleU(c, c.ang512 + c.turnVel * (512.0 / PI2));  // квант. 512 шагов (ROM)
        else { rcRotate(c, c.turnVel); c.ang512 = camDirToAng512(c); }           // непрерывно (+ синхр. аккумулятор)
    }
    const double sx = c.dirY, sy = -c.dirX;                  // единичный вектор «ВЛЕВО»
    double dx = c.dirX * c.fwdVel + sx * c.strafeVel + motion.impulseX / 256.0;
    double dy = c.dirY * c.fwdVel + sy * c.strafeVel + motion.impulseY / 256.0;
    if (dx != 0.0 || dy != 0.0) rcMove(c, lvl, dx, dy, noclip);
}
