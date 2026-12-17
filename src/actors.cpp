// ztpp — src/actors.cpp: гигантский per-frame AI/update-цикл updateActors (вынесен из actors.hpp).
// Не-шаблон, не per-pixel (раз в кадр) → компилируется один раз, не в каждой TU. Прочая логика — в actors.hpp.
#include "weapons.hpp"
#include "transit_view.hpp"
#include <bitset>
#include <iterator>
#include "sniper_overlay.hpp"   // фоновый снайпер: ракета за край крыши → трассер 28b4

uint32_t enemyRng() {
    if (ztReleaseEffects()) return ztRandomNext();
    static uint32_t legacy = 0x13579bdfu;
    legacy = legacy * 1664525u + 1013904223u;
    return legacy;
}

static int units(double x) { return int(std::lround(x * 256)); }

int playerDistance(double px, double py, double sx, double sy) {
    return enemyOctagonal(units(px) - units(sx), units(py) - units(sy));
}

// ZT $D800 / ZTU $DA9C. Keep the original argument until after the pose adjustment.
void damagePlayerAtDistance(int distance, double stance, double px, double py, double sx, double sy) {
    PlayerState& p = player();
    const bool release = ztReleaseEffects();
    if (p.dead || (!release && p.hp <= 0)) return;
    if (stance > 0) distance -= distance / 4;
    if (stance < 0) distance += distance / 2;
    if (distance < 0 || distance >= 1024) return;

    int row = distance >> 6;
    const bool absorbed = !p.godmode && p.armor > 0;
    if (absorbed) {
        p.armor = std::max(0, p.armor - 10);
    } else {
        int loss = 16 - row;
        if (playerFighter() == 3) loss -= loss >> 2;
        if (playerFighter() == 4) loss >>= 1;
        if (!p.godmode) {
            const int hp = p.hp - loss;
            // QueueDamageStatusMessage compares unsigned words before HUD clamping.
            if (release) {
                if (p.hp > 50 && uint16_t(hp) <= 50) p.lowHealthWarning = true;
                else if (p.hp > 15 && uint16_t(hp) <= 15) p.criticalHealthWarning = true;
            }
            p.hp = std::max(0, hp);
        }
        // Zero loss for Gjoerup wraps back to the strongest reaction.
        if (release) row = (16 - loss) & 15;
        p.flashCram = std::max(p.flashCram, 15 - row / 2);
    }

    // PlayerDamageViewOffsets (ZT $D900, ZTU $DB9C).
    struct Reaction { int lift, force; };
    static constexpr Reaction table[] = {
        {9,136}, {7,135}, {7,133}, {5,130}, {5,126}, {3,121}, {3,115}, {1,108},
        {1,100}, {1,91},  {0,81},  {0,70},  {0,58},  {0,45},  {0,31},  {0,16}
    };
    const Reaction hit = table[row];
    if (hit.lift >= 7) p.knockTimer = 20;
    if (release) {
        if (p.jumpVel == 0 && stance == 0) p.jumpVel = hit.lift;
        const int dx = units(px) - units(sx), dy = units(py) - units(sy);
        const int divisor = enemyOctagonal(dx, dy) + 1;
        p.knockVx = (dx * hit.force / divisor) / 256.0;
        p.knockVy = (dy * hit.force / divisor) / 256.0;
    } else {
        const double dx = px - sx, dy = py - sy, d = std::hypot(dx, dy);
        if (d > 0.01) {
            p.knockVx = dx / d * hit.force / 256.0;
            p.knockVy = dy / d * hit.force / 256.0;
        }
        if (p.hp == 0) p.dead = true;
    }
}

PlayerMotion advanceZtPlayerPose(bool crouch, bool dying) {
    PlayerState& p = player();
    if (p.knockTimer > 0) --p.knockTimer;
    if (p.jumpVel != 0 || p.jumpY > 0) {
        p.jumpY += p.jumpVel;
        p.jumpVel -= 2;
        if (p.jumpY <= 0) p.jumpY = p.jumpVel = 0;
    } else {
        const double target = dying ? -28 : (crouch || p.knockTimer > 0) ? -16 : 0;
        p.crouchY += std::clamp(target - p.crouchY, -4.0, 4.0);
    }
    const int x = units(p.knockVx), y = units(p.knockVy);
    // DIV toward zero leaves the same remainder as subtracting ceil(abs(v)/4).
    const PlayerMotion motion{x * 3 / 4, y * 3 / 4, x | y, p.jumpY > 0};
    p.knockVx = motion.impulseX / 256.0;
    p.knockVy = motion.impulseY / 256.0;
    return motion;
}

void damagePlayer(int dmg, double px, double py, double sx, double sy) {
    if (dmg <= 0) return;
    damagePlayerAtDistance((16 - dmg) * 64, player().jumpY + player().crouchY, px, py, sx, sy);
}

// GetActorMoveCellType ($13D4C) tests the low bytes of the destination coordinates.
static bool projectileCellBlocked(const Level& lvl, int floor, double x, double y, bool flame) {
    const int cx = (int)std::floor(x), cy = (int)std::floor(y);
    if (lvl.cellIndex(floor, cx, cy) < 0) return true;
    const int fx = (int)(x * 256) & 255, fy = (int)(y * 256) & 255;
    switch (COLL_CLASS[lvl.cellType(floor, cx, cy)]) {
        case 0: return false;
        case 2: return fx > fy;
        case 3: return fx > 255 - fy;
        case 4: return fx < fy;
        case 5: return fx < 255 - fy;
        case 6: case 7:
            // $B1C4 changes a door to passable $2D/$2E at the first moving phase.
            return flame ? doorOpen(floor, cx, cy) <= 0 : doorBlocksTrace(floor, cx, cy);
        default: return true;
    }
}

bool projectileStepBlocked(const Level& lvl, int floor, double x, double y) {
    return projectileCellBlocked(lvl, floor, x, y, false);
}

bool isZtHitscan(int id) {
    return id == 8 || id == 10 || id == 12 || id == 14;
}

int playerWeaponRawDamage(int id, double distCells, bool sustained) {
    // $12EAC/$12F62/$1256E/$1303C/$130DE. Truncate distance before
    // squaring, then ASR.W on the low word. In particular 4096 wraps to 0.
    if (ztReleaseEffects() && isZtHitscan(id)) {
        const int distance = int(distCells * 256);
        const int fighter = playerFighter();
        int inverse = distance;
        if (id == 8 || id == 10) {
            inverse = int16_t((uint32_t(distance) * distance) >> 8) >> 1;
            if (inverse < 0) return 0; // unsigned CMP.W
            if ((id == 8 && (fighter == 0 || fighter == 2)) ||
                (id == 10 && sustained && fighter == 0)) inverse >>= 1;
        } else {
            if (id == 14) inverse >>= 1;
            if (fighter == 0) inverse >>= 1;
        }
        return std::max(0, 1024 - inverse);
    }
    double du = distCells * 256.0, X;
    int fg = playerFighter();
    switch (id) {
        case 8:  X = du * du / 512.0; if (fg == 0 || fg == 2) X *= 0.5; break;   // HANDGUN (боец0/2 фолофф÷2)
        case 10: X = du * du / 512.0; break;                                     // LASER GUN
        case 12: X = du;              if (fg == 0)            X *= 0.5; break;    // SHOTGUN (боец0 ÷2)
        case 14: X = du * 0.5;        if (fg == 0)            X *= 0.5; break;    // PULSE LASER (боец0 ÷2)
        case 4:  if (distCells > 1.17) return 0; X = 1000.0; break;              // FIRE EXT — фикс 0x3e8, дальность <0x12c
        default: X = du; break;                                                  // прочий hitscan ≈ shotgun
    }
    if (X >= 1024.0) return 0;                           // вне дальности (X ≥ 0x400)
    return (int)(1024.0 - X);
}

// Shared by Rev A hit callbacks. Zero native HP still survives.
int ztDamageUnits(Actor& actor, int raw) {
    const int total = actor.meleeDamageRemainder + raw;
    int damage = total / 100;
    actor.meleeDamageRemainder = total % 100;
    if (actor.hp == damage && actor.meleeDamageRemainder == 0) {
        --damage;
        actor.meleeDamageRemainder = 100;
    }
    return damage;
}

namespace {
// $1B3CA / $19D7A. Both soldiers aim at the target's current position.
Actor* throwSoldierGrenade(const Actor& soldier, const Camera& target) {
    Actor* grenade = allocActorPtr();
    if (!grenade) return nullptr;
    const int x = std::lround(soldier.x * 256), y = std::lround(soldier.y * 256);
    const int vx = (int(std::lround(target.px * 256)) - x) >> 4;
    const int vy = (int(std::lround(target.py * 256)) - y) >> 4;
    grenade->think = AT_GRENADE;
    grenade->floor = soldier.floor;
    grenade->x = (x + (vx >> 1)) / 256.0;
    grenade->y = (y + (vy >> 1)) / 256.0;
    grenade->vx = vx / 256.0;
    grenade->vy = vy / 256.0;
    grenade->z = (32.0 - 6) / 64;
    grenade->vz = 8.0 / 64;
    grenade->timer = 40;
    grenade->tile = 16;
    grenade->state = 1; // enemy ownership in the port
    return grenade;
}

// $13ADC. Horizontal velocities are in 1/256 cells and Z is in 1/64 wall heights.
void moveThrownGrenade(Actor& a, const Level& lvl, const Camera& cam) {
    const double nx = a.x + a.vx, ny = a.y + a.vy;
    if ((a.vx || a.vy) && projectileStepBlocked(lvl, a.floor, nx, ny)) {
        const int cx = int(std::floor(nx)), cy = int(std::floor(ny));
        if (lvl.cellIndex(a.floor, cx, cy) < 0 || bulletSkyCellId(lvl, lvl.cellId(a.floor, cx, cy), a.z >= 0.5)) {
            a.active = false;
            return;
        }
        const bool blockX = projectileStepBlocked(lvl, a.floor, nx, a.y);
        const bool blockY = projectileStepBlocked(lvl, a.floor, a.x, ny);
        if (blockX || !blockY) a.vx = (-int(std::lround(256 * a.vx)) >> 1) / 256.0;
        if (blockY || !blockX) a.vy = (-int(std::lround(256 * a.vy)) >> 1) / 256.0;
        if (a.floor == cam.floor) snd::playSfx(0x6c);
    }
    a.x += a.vx;
    a.y += a.vy;
    a.z += a.vz;
    constexpr double floorZ = (32.0 - 24) / 64;
    if (a.z > floorZ) {
        a.vz -= 3.0 / 64;
        return;
    }
    a.z = floorZ;
    if (a.vz != 0) {
        const int bounce = (3 - int(std::lround(a.vz * 64))) >> 2;
        a.vz = uint16_t(bounce) >= 3 ? bounce / 64.0 : 0;
        if (a.floor == cam.floor) snd::playSfx(0x6c);
    }
    a.vx = (int(std::lround(256 * a.vx)) / 2) / 256.0;
    a.vy = (int(std::lround(256 * a.vy)) / 2) / 256.0;
}

void transitProjectileImpact(Actor& a, const Camera& cam) {
    snd::ev(snd::SFX_EXPLOSION);
    PlayerState& p = player();
    const double vx = p.knockVx, vy = p.knockVy;
    if (ztReleaseEffects()) {
        const int distance = playerDistance(cam.px, cam.py, a.x, a.y);
        if (distance < 1024) damagePlayerAtDistance(distance, p.jumpY + p.crouchY, cam.px, cam.py, a.x, a.y);
    } else {
        damagePlayer(zdamage(gameDist(a.x - cam.px, a.y - cam.py)), cam.px, cam.py, a.x, a.y);
    }
    p.knockVx = vx; p.knockVy = vy;
    installExplosion(a);
    a.timer = 2;
    a.state = 0;
}

// $D7DC. The last suit charge absorbs exactly one hit, even within a burst.
void applyZtFireDamage(const Actor& source, const Camera& cam, int distance, Inventory* inv) {
    if (inv && inv->has(5) && inv->ammo[5] > 0) {
        if (--inv->ammo[5] == 0) inv->dropItem(5);
        return;
    }
    PlayerState& p = player();
    const int armor = p.armor;
    p.armor = 0;
    damagePlayerAtDistance(distance, p.jumpY + p.crouchY + p.knockPitch,
                           cam.px, cam.py, source.x, source.y);
    p.armor = armor;
}

void updatePlayerStepOnFire(const Camera& cam, Inventory* inv) {
    PlayerState& p = player();
    const int cx = int(cam.px), cy = int(cam.py);
    const int key = cellKey(cam.floor, cx, cy);
    if (key == p.lastCellKey) return;
    p.lastCellKey = key;
    // $E662 triggers only on entering map fire. Fading flame impacts have state 1.
    for (const auto* pool : {&actors(), &staticActors()}) {
        for (const Actor& e : *pool) {
            if (!e.active || e.think != AT_FIRE || e.state != 0 || e.floor != cam.floor ||
                int(e.x) != cx || int(e.y) != cy) continue;
            if (ztReleaseEffects()) {
                const int d = enemyOctagonal(std::lround((e.x - cam.px) * 256),
                                             std::lround((e.y - cam.py) * 256));
                applyZtFireDamage(e, cam, d, inv);
            } else if (p.fireImmune) {
                ++suitBurnAbsorbs();
            } else {
                const int d = int(std::hypot(cam.px - e.x, cam.py - e.y) * 256);
                damagePlayer(std::max(1, 16 - (d >> 6)), cam.px, cam.py, e.x, e.y);
            }
            return;
        }
    }
}

// $166E8. DIVS truncates each step toward zero, then DBRA tests the interior points.
bool flamePathClear(const Level& level, const Actor& flame, int dx, int dy, int distance) {
    const int steps = distance >> 6;
    if (steps < 2) return true;
    int x = std::lround(flame.x * 256), y = std::lround(flame.y * 256);
    const int stepX = dx / steps, stepY = dy / steps;
    for (int i = 1; i < steps; ++i) {
        x += stepX;
        y += stepY;
        if (projectileCellBlocked(level, flame.floor, x / 256.0, y / 256.0, true)) return false;
    }
    return true;
}

// $142C6. The port stores height above the floor, with positive vertical speed upwards.
void moveZtFlame(Actor& a, Level& level, const Camera& cam, Inventory* inv) {
    auto distance = [&](double x, double y) {
        return enemyOctagonal(std::lround((x - a.x) * 256), std::lround((y - a.y) * 256));
    };
    if (a.state == 1) { // $13EC0: stairs and lift cells use a separate close effect.
        snd::ev(snd::SFX_FOAM);
        const double vx = player().knockVx, vy = player().knockVy;
        applyZtFireDamage(a, cam, distance(cam.px, cam.py), inv);
        player().knockVx = vx;
        player().knockVy = vy;
        installExplosion(a);
        a.timer = 2;
        a.state = 0;
        return;
    }

    a.timer = (a.timer - 1) & 255;
    if (a.timer) {
        a.z += a.vz;
        a.vz -= 1.0 / 64;
        const double nx = a.x + a.vx, ny = a.y + a.vy;
        if (a.z >= 4.0 / 64 && !projectileCellBlocked(level, a.floor, nx, ny, true)) {
            a.x = nx;
            a.y = ny;
            return;
        }
    }

    // $14300 checks the last committed position exactly once per particle.
    for (Actor& e : actors()) {
        if (!e.active || e.floor != a.floor) continue;
        if (e.think != AT_ENEMY && e.think != AT_CORPSE && e.think != AT_MINE &&
            e.think != AT_GRENADE && e.think != AT_BULLET) continue;
        const int dx = std::lround((e.x - a.x) * 256), dy = std::lround((e.y - a.y) * 256);
        const int d = enemyOctagonal(dx, dy);
        if (d >= 256 || !flamePathClear(level, a, dx, dy, d)) continue;
        const int raw = 1024 - d;
        if (e.think == AT_ENEMY)
            hitEnemy(e, ztDamageUnits(e, raw), a.x, a.y, raw, 13, HitContext::Flame);
        else if (e.think == AT_CORPSE)
            corpseHit(e, a.x, a.y, raw);
        else
            detonateActor(level, e);
        e.vx = e.vy = 0;
    }
    const int d = distance(cam.px, cam.py);
    // At distance < 48, TraceVisibilityInMap always takes its short clear path.
    if (a.floor == cam.floor && d < 48)
        applyZtFireDamage(a, cam, d, inv);
    // Rev A $143E2 calls PlaySoundEvent before restoring the particle in A0.
    // A0 is the null list tail, so $D740 reads the source floor from ROM[$32].
    constexpr int flameSoundFloor = 0x0a;
    if (cam.floor == flameSoundFloor) snd::playSfx(0x6d);
    a.think = AT_FIRE;
    a.tile = A_FIRE_TILE;
    a.timer = 16;
    a.state = 1;
    a.z = a.vx = a.vy = a.vz = 0;
}

// State 0 initializes a port actor. Live boss states follow in ROM order,
// offset by one. Saving Actor::state also preserves the selected attack.
enum BossState { BossAdvance = 1, BossRanged, BossMeleeA, BossMeleeB };

static bool finalMelee(const Actor& a) {
    return a.srcType == 0x6a && (a.state == BossMeleeA || a.state == BossMeleeB);
}

struct EnemyPose {
    int animation;
    int frame = -1; // DrawEnemyAnimationFrame selects a movement frame for D2=-1.
};

EnemyPose ztEnemyPose(const Actor& a, const Camera& cam, unsigned visualTick) {
    const bool fatal = a.hp < 0;
    if (a.srcType == 0x65) {
        if (a.state >= 3 && a.state <= 10) {
            static constexpr int wallPoses[] = {1, 2, 3, 4, 6, 7};
            return {wallPoses[hydClimbPose(a.state, a.x - cam.px, a.y - cam.py)]};
        }
        if (a.vz > 0) return {8, 1};
        if (a.vz < 0 || a.state == 2) return fatal ? EnemyPose{10, a.z * 48 - 24 > 16 ? 0 : 1} : EnemyPose{1, 0};
        return {a.z > 0.5 ? 5 : 0};
    }
    if (a.hitT > 0) {
        if (a.srcType == 0x66) {
            const int t = 11 - (a.hitT * 10 + ticks(10) - 1) / ticks(10);
            if (fatal) return {t >= 9 ? 8 : t >= 7 ? 4 : t >= 5 ? 6 : 5};
            if (t >= 9 || t <= 2) return {3};
            return {t >= 7 || t <= 4 ? 10 : 9};
        }
        static constexpr int hit[] = {7,1,3,0,3,3,3,1,5,1};
        return {hit[enemyGfxSlot(a.srcType)] + (fatal ? 1 : 0)};
    }
    if (a.srcType == 0x29 && a.state == 98) {
        int elapsed = 9 - (a.timer * 9 + ticks(9) - 1) / ticks(9);
        return {6, std::clamp((elapsed + 1) / 2, 0, 4)};
    }
    if (a.srcType == 0x6a && a.state == 99) {
        if (a.timer < ticks(5)) return {10};
        // Keep visual randomness independent of the AI random stream.
        return {((visualTick * 2654435761u >> 16) & 15) ? 7 : 8};
    }
    if (a.srcType == 0x68) {
        if (a.state != 1) return {0};
        return {a.timer >= 6 && gameDist(a.x - cam.px, a.y - cam.py) >= 1 ? 1 : 2};
    }
    if (a.srcType == 0x66) return {a.state != 9 ? 0 : a.timer >= 4 && a.timer <= 6 ? 2 : 1};
    if (a.state != 2 && !finalMelee(a)) return {0};
    const int t = (a.timer * 10 + ticks(10) - 1) / ticks(10);
    const bool middle = t >= 4 && t <= 6;
    // The AI records grenade/melee choice when it actually attacks.
    const bool soldierThrow = ztReleaseEffects() && (a.srcType == 0x29 || a.srcType == 0x69);
    const bool alternate = a.atkPose && (soldierThrow || (t <= 5 && a.fireAnimT > 0));
    switch (a.srcType) {
        case 0x29:
            if (alternate) return {middle ? 5 : 4};
            if (t == 1 || t == 9) return {1};
            return {t == 4 || t == 6 ? 3 : 2};
        case 0x2a:
            if (t == 1 || t == 9) return {5};
            if (t == 2 || t == 8) return {6};
            return {t == 4 || t == 6 ? 8 : 7};
        case 0x2b: case 0x67: return {middle ? 2 : 1};
        case 0x69:
            if (alternate) return {middle ? 12 : 11};
            if (t >= 6 || t == 1) return {5};
            return {t == 4 || t == 2 ? 6 : 7};
        case 0x6a: {
            const bool melee = ztReleaseEffects() ? finalMelee(a) : t <= 5 && a.fireAnimT > 0 && !a.atkPose;
            return {middle ? (melee ? 2 : 4) : 1};
        }
        case 0x6b: return {middle ? 6 : 5};
        default: return {0};
    }
}

EnemyPose juneEnemyPose(const Actor& a, int slot) {
    const auto& ids = JUNE_ANIMATIONS[slot];
    if (a.think == AT_CORPSE) {
        if (a.juneCorpsePose == 1) return {ids.staggerA, 4};
        if (a.juneCorpsePose == 2) return {ids.staggerB, 5};
        if (a.frameT < 2) return {ids.death, a.frameT + 1};
        return {ids.corpse, 2};
    }
    if (a.juneHitState == 5 && a.juneHitTimer <= ticks(5)) {
        const int t = (a.juneHitTimer * 8 + ticks(8) - 1) / ticks(8);
        return {ids.staggerA, t >= 4 ? 1 : 5 - t};
    }
    if (a.juneHitState == 6) {
        if (slot == 2 || slot == 4) return {-1};
        const int t = (a.juneHitTimer * 6 + ticks(6) - 1) / ticks(6);
        return {ids.staggerB, std::max(1, 6 - t)};
    }
    if (a.juneHitState || a.hitT > 0)
        return {a.juneHitState && a.juneHitState != 5 && a.hp < 0 ? ids.death : ids.hit, 1};
    if (a.fireAnimT > 0) {
        int t = a.fireAnimT;
        return {ids.fire, t >= 8 ? 1 : t >= 6 ? 2 : t == 5 ? 3 : t >= 3 ? 2 : 1};
    }
    return {0};
}

EnemyPose ztCorpsePose(const Actor& a, int slot, unsigned tick) {
    const int animation = ZT_CORPSE_ANIMATION[slot], parity = a.state & 1;
    if (a.burned && !g_burntRemains.empty()) return {animation, int((tick >> 2) & 1) + 3 * parity};
    if (slot == 1 && !(a.variant && g_enemyAnimVar2[1].ok)) {
        static constexpr int flicker[] = {0,2,4,2};
        return {animation, flicker[(tick >> 2) & 3] + parity};
    }
    if (slot == 3) {
        int twitch = ((tick * 1103515245u + 12345u) >> 16 & 15) != 0;
        return {animation, twitch + (a.state ? 2 : 0) + 4 * parity};
    }
    if (slot == 5 || slot == 6 || slot == 8 || slot == 9) return {animation};
    return {animation, parity};
}
} // namespace

void turnIntoCorpse(Actor& enemy, int drop, uint8_t junePose) {
    // Release enemies change their own callback. No extra slot is required.
    Actor body{};
    body.active = true;
    body.think = AT_CORPSE;
    body.x = enemy.x; body.y = enemy.y; body.floor = enemy.floor;
    // Enter*CorpseState clears XY velocity. Only a new hit can move the body.
    if (!ztReleaseEffects()) {
        body.vx = enemy.vx;
        body.vy = enemy.vy;
        body.timer = 14;
    }
    body.srcType = enemy.srcType;
    body.variant = enemy.variant;
    body.burned = enemy.burned;
    body.drop = drop;
    body.juneCorpsePose = junePose;
    if (ztReleaseEffects()) enemy = body;
    else {
        if (auto* slot = allocActorPtr()) *slot = body;
        enemy.active = false;
    }
    snd::playSfx(juneEnemies() ? 0x2d : snd::enemyDeathSfx(body.srcType));
}

static void enterBurntRemains(Actor& a) {
    snd::playSfx(snd::enemyDeathSfx(a.srcType));
    if (a.srcType == 0x65) a.z = 0.125 + 0.75 * a.z;  // Crawler's native floor Z is -24
    a.think = AT_CORPSE;
    a.vx = a.vy = 0;
    a.drop = -1;
    a.timer = 0;
    a.state = 0;  // corpseHit advances the frame pair on subsequent hits
}

// The port stores dormant enemies and consumed pickups separately from the map.
// Reconstruct the ROM's empty cells without overwriting an undiscovered enemy.
static int freeMarkerCell(const Level& level, int floor, int x, int y) {
    constexpr int offsets[][2] = {{0,0}, {-1,0}, {1,0}, {0,-1}, {0,1}, {-1,1}, {1,1}, {1,-1}, {-1,-1}};
    for (const auto& offset : offsets) {
        const int cx = x + offset[0], cy = y + offset[1];
        const int index = level.cellIndex(floor, cx, cy);
        if (index < 0) continue;
        const int type = level.cellType(floor, cx, cy);
        const bool consumed = type >= 0x18 && type <= 0x28 && pickupIsConsumed(floor, cx, cy);
        if (level.cellId(floor, cx, cy) && cellIcon(type) != 9 && !consumed) continue;
        const auto& markers = pendingSpawns();
        if (std::none_of(markers.begin(), markers.end(), [&](const PendingSpawn& m) {
            return m.floor == floor && m.x == cx && m.y == cy;
        })) return index;
    }
    return -1;
}

static bool placeCorpseMarker(Level& level, int floor, int x, int y, int type) {
    const int id = level.remapCellId(type);
    if (id <= 0) return false;
    const int index = freeMarkerCell(level, floor, x, y);
    if (index < 0) return false;
    level.mapT[index] = uint8_t(id);
    return true;
}

void constrainPlayerInLift(Camera& cam, const Level& level) {
    if (rcClampLiftPlayer(cam, level)) player().knockVx = player().knockVy = 0;
}

bool placePlayerDeathMarker(Level& level, const Camera& cam) {
    return placeCorpseMarker(level, cam.floor, int(cam.px), int(cam.py), 0x2c);
}

static void evictEnemy(const Level& level, Actor& a) {
    const int index = freeMarkerCell(level, a.floor, int(a.x), int(a.y));
    // Keep the live slot if the neighbourhood is full. Retry on the next service.
    if (index < 0) return;
    const int local = index - int(level.foff[a.floor]);
    pendingSpawns().push_back({local % level.fw[a.floor], local / level.fw[a.floor], a.floor, a.srcType});
    a.active = false;
}

static void evictCorpse(Level& level, Actor& a) {
    const int slot = enemyGfxSlot(a.srcType);
    const int type = a.burned ? 0x35 : slot == 0 ? 0x2c : 0x6b + slot;
    if (placeCorpseMarker(level, a.floor, int(a.x), int(a.y), type) || !enemyBoss(a.srcType))
        a.active = false;
}

static void spriteStep(WorldFx& fx, const Actor& a) {
    const auto& from = a.beforeMove;
    if (a.floor != from.floor || a.think != from.think ||
        std::abs(a.x-from.x) >= 1 || std::abs(a.y-from.y) >= 1) return;
    fx.stepX = a.x - from.x;
    fx.stepY = a.y - from.y;
    if (fx.effect == EffectSprite::BossShot) fx.stepZ = (a.z - from.z) / 64.;
    else if (std::abs(a.z-from.z) < 1) fx.stepZ = a.z - from.z;
}

static bool queueZtEffect(const Actor& a, unsigned tick, unsigned slot, std::vector<WorldFx>& output) {
    WorldFx fx{a.x, a.y, a.floor, a.tile, 0, 0, 0};
    fx.zlift = static_cast<float>(a.z);
    fx.flameParticle = a.weaponId == 13;
    switch (a.think) {
        case AT_BULLET:
        case AT_FLAME:
            fx.tile = A_EXPL_TILE;
            fx.effect = EffectSprite::Rocket;
            fx.variant = tick & 1;
            break;
        case AT_ENEMY_SHOT:
            if (a.state != 2) {
                fx.tile = A_EXPL_TILE;
                fx.effect = EffectSprite::BossShot;
                fx.zlift = static_cast<float>((32 + a.z) / 64);
                fx.variant = (tick + slot) & 1;
                break;
            }
            [[fallthrough]];
        case AT_GRENADE:
            fx.tile = 16;
            fx.effect = EffectSprite::Grenade;
            break;
        case AT_MINE:
            fx.tile = 8 + ((tick >> 1) & 1);
            fx.effect = EffectSprite::Mine;
            fx.zlift = 0;
            break;
        case AT_FIRE:
            fx.tile = A_FIRE_TILE;
            fx.effect = a.timer < 0 ? EffectSprite::MapFire : EffectSprite::FadingFire;
            fx.phase = a.timer < 0 ? 0 : 16 - std::clamp(a.timer, 0, 16);
            fx.variant = tick & 1;
            fx.zlift = 0;
            break;
        case AT_BLOOD:
            fx.tile = a.state == 0 ? A_BLOOD_FLY : A_BLOOD_SPLAT;
            fx.effect = a.state == 0 ? EffectSprite::BloodDrop :
                        a.state == 1 ? EffectSprite::BloodWall : EffectSprite::BloodFloor;
            fx.phase = std::clamp(a.timer, 0, 255);
            fx.variant = slot & 1;  // actor+$3E
            break;
        default: return false;
    }
    if (megaScaling() && fx.effect != EffectSprite::Mine && fx.effect != EffectSprite::MapFire &&
        fx.effect != EffectSprite::FadingFire) spriteStep(fx, a);
    output.push_back(fx);
    return true;
}

Actor* spawnOneEnemy(const Level& lvl, int floor, int x, int y, uint8_t ctOv) {
    const uint8_t marker = ctOv ? ctOv : lvl.cellType(floor, x, y);
    const uint8_t ct = enemySpawnType(marker);
    { int gs = enemyGfxSlot(ct); if (gs < 0 || !g_enemyAnim[gs].ok) return nullptr; }  // билд без декод. спрайтов (June) — не спавним
    Actor* ap = allocActorPtr(); if (!ap) return nullptr;
    Actor& a = *ap; a.think = AT_ENEMY; a.floor = floor;
    a.x = x + 0.5; a.y = y + 0.5; a.hp = enemyHp(marker); a.srcType = ct; a.tile = enemyTileForCt(ct);
    a.homeX = a.x; a.homeY = a.y;                                          // дом = точка спавна
    a.state = 0; a.timer = 0; a.fireCd = 20 + ((x * 7 + y * 13) % 40);
    // Sgt (0x29): таймер трансформации в FH-SF (ZT state6 0x1b51a — морф человека в инопланетянина по истечении времени).
    if (juneEnemies()) {
        // BZT 92DC: $38=CD, $39=20. CD снимается первым enemy-think;
        // двадцатка — начальное окно движения к позиции игрока, не пауза материализации.
        a.state = 90; a.timer = ticks(20);
    } else {
        a.xformT = (ct == 0x29) ? ticks(50 + ((x * 11 + y * 17) % 32)) : 0;
        a.variant = (ct == 0x2A) ? (uint8_t)((x * 5 + y * 3) & 1) : 0;
        if (ct == 0x65) {
            if (ztReleaseEffects()) {
                a.state = -1; // InitializeCrawlerBrain chooses a plane on the first think.
                a.fireCd = 0;
            } else {
                a.variant = (x * 5 + y * 3) & 1;
                a.z = a.variant;
            }
        }
    }
    { int as = juneEnemies() ? 0x2c : snd::enemyAppearSfx(ct); if (as >= 0) snd::playSfx(as); } // BZT objdef+0x25=0x2C у всех
    return ap;
}

static int octagonalUnits(int dx, int dy) {
    dx = std::abs(dx);
    dy = std::abs(dy);
    return std::max(dx, dy) + (std::min(dx, dy) >> 1);
}

// $9B24 / $A0C2 clear a map cell before allocation. Keep the port's marker
// until commit instead. In particular a failed wake must not secure a floor.
template<class ShouldWake>
static void wakeMarkers(const Level& lvl, double px, double py, ShouldWake shouldWake) {
    auto& markers = pendingSpawns();
    for (size_t i = 0; i < markers.size();) {
        auto& m = markers[i];
        if (!shouldWake(m)) { ++i; continue; }
        Actor* actor = spawnOneEnemy(lvl, m.floor, m.x, m.y, m.ct);
        if (!actor) { ++i; continue; }
        if (ztReleaseEffects()) {
            actor->aimX = px;
            actor->aimY = py;
            actor->timer = ticks(20);
        }
        m = markers.back();
        markers.pop_back();
    }
}

void updateEnemySpawns(const Level& lvl, const Camera& cam) {
    if (pendingSpawns().empty()) return;
    if (!ztReleaseEffects()) {
        const double range = std::min(8, drawDistForEnv(lvl.env(cam.floor)));
        wakeMarkers(lvl, cam.px, cam.py, [&](const PendingSpawn& m) {
            const double x = m.x + 0.5, y = m.y + 0.5;
            return m.floor == cam.floor && std::abs(cam.px - x) <= range && std::abs(cam.py - y) <= range &&
                   enemyLOS(lvl, m.floor, x, y, cam.px, cam.py);
        });
        return;
    }
    const int px = std::lround(cam.px * 256), py = std::lround(cam.py * 256);
    const auto visible = transit::traceWakeCells(cam, lvl);
    wakeMarkers(lvl, cam.px, cam.py, [&](const PendingSpawn& m) {
        if (m.alarmPending) return true;
        if (m.floor != cam.floor) return false;
        const int dx = m.x - int(cam.px), dy = m.y - int(cam.py);
        return std::abs(dx) <= 8 && std::abs(dy) <= 8 && visible[(dy + 8) * 17 + dx + 8] &&
               octagonalUnits(m.x * 256 + 128 - px, m.y * 256 + 128 - py) < 0x800;
    });
}

void wakeBlastMarkers(const Level& lvl, int floor, double x, double y, const Camera& cam) {
    wakeMarkers(lvl, cam.px, cam.py, [&](const PendingSpawn& m) {
        return m.floor == floor && std::abs(m.x + 0.5 - x) < 4.0 && std::abs(m.y + 0.5 - y) < 4.0;
    });
}

void triggerAlarm(const Level& lvl, int floor, int cx, int cy, double px, double py) {
    wakeMarkers(lvl, px, py, [&](PendingSpawn& m) {
        if (m.floor != floor || std::abs(m.x - cx) > 5 || std::abs(m.y - cy) > 5) return false;
        if (ztReleaseEffects()) m.alarmPending = true;
        return true;
    });
    for (int dy = -5; dy <= 5; ++dy)                                  // 15c74: скан 11×11 (±5)
        for (int dx = -5; dx <= 5; ++dx) {
            int x = cx + dx, y = cy + dy;
            if (x < 0 || y < 0 || x >= lvl.W || y >= lvl.H) continue;
            uint8_t ct = lvl.cellType(floor, x, y);
            if (ct == 0x06 || ct == 0x07 || ct == 0x83 || ct == 0x84) // двери 06/07 (b130/b168) + стены 83/84
                requestDestruct(floor, x, y);                         // → 0x2D/0x2E → пусто НАВСЕГДА (applyDestruct)
        }
    // Rev A wakes map markers in state 0. Active patrols keep their own AI.
    if (!ztReleaseEffects()) for (auto& a : actors()) {
        if (!a.active || a.think != AT_ENEMY || a.floor != floor) continue;
        if (std::abs((int)a.x - cx) <= 5 && std::abs((int)a.y - cy) <= 5 && a.state == 0) {
            a.state = 1; a.aimX = px; a.aimY = py;
        }
    }
    snd::playSfx(0x70);                                               // сирена тревоги
    snd::playSfx(0x67);                                               // звук двери
}

void updateAlarmCams(const Level& lvl, int floor, double px, double py) {
    const bool stealth = playerFighter() == 4;
    const int range = stealth ? 0x180 : 0x300;
    for (auto& c : alarmCams()) {
        if (c.dead || c.state == 2) continue;
        if (c.state == 0) {
            if (c.floor != floor) continue;
            const double x = c.x + 0.5, y = c.y + 0.5;
            const bool near = ztReleaseEffects()
                ? octagonalUnits(std::lround((px - x) * 256), std::lround((py - y) * 256)) <= range
                : gameDist(px - x, py - y) * 256 <= range;
            if (near && cameraLOS(lvl, floor, x, y, px, py)) {
                c.state = 1;
                c.timer = stealth ? 49 : 33;
            }
        } else if (ztReleaseEffects() || c.floor == floor) {
            // $15B52 never checks player floor or LOS again once armed.
            if (--c.timer <= 0) {
                c.state = 2;
                triggerAlarm(lvl, c.floor, c.x, c.y, px, py);
            } else if ((c.timer & 7) == 0) snd::playSfx(0x71);
        }
    }
}

static void updateEnemyDoor(const Level& lvl, const Actor& a, int playerFloor) {
    if (!a.active || a.think != AT_ENEMY) return;
    const bool opener = enemyOpensDoors(a.srcType);
    if (!ztReleaseEffects() && (!opener || a.floor != playerFloor)) return;
    const int x = int(a.x), y = int(a.y);
    if (lvl.cellIndex(a.floor, x, y) < 0) return;
    if (ztReleaseEffects()) doorHoldSet().insert(doorKey(0, x, y));
    if (!cellIsDoor(lvl.cellType(a.floor, x, y))) return;
    const int key = doorKey(a.floor, x, y);
    if (opener && rcTryOpenDoor(key) && a.floor == playerFloor) snd::playSfx(0x67);
    if (!ztReleaseEffects()) doorHoldSet().insert(key);
}

struct EMove { double gain, vmax; };

static EMove enemyMove(uint8_t ct) {
    // The 3/4 cap in the older ports is not part of Rev A's MoveActor.
    const double unit = enemySpeedScale() * simDt() * (ztReleaseEffects() ? 1.0 : 0.75) / 256;
    switch (enemyClass(ct)) {
        case EC_RANGED_FAST: return ztReleaseEffects() ? EMove{0.5, 32 * unit} : EMove{1, 64 * unit};
        case EC_GRENADIER:   return {0.125, 45 * unit};
        case EC_MELEE:       return {0.25, 30 * unit};
        case EC_DOG:         return {0.5, 72 * unit};
        case EC_BOSS_PROJ:   return {0.125, 12 * unit};
        case EC_BOSS_MELEE:  return ct == 0x6B ? EMove{0.125, 16 * unit} : EMove{0.25, 32 * unit};
        default:             return {0.125, 40 * unit};
    }
}


static double goalStep(double goal, double pos, double gain, double cap) {
    // ASR rounds toward negative infinity, even one unit away from the goal.
    const double step = ztReleaseEffects() ? std::floor((units(goal) - units(pos)) * gain) / 256
                                           : (goal - pos) * gain;
    return std::clamp(step, -cap, cap);
}

static void separateFromPlayer(Actor& a, const Camera& cam, const Level& lvl) {
    if (!ztReleaseEffects()) {
        enemyPlayerStandoff(a, cam, lvl);
        return;
    }
    const int dx = units(a.x) - units(cam.px), dy = units(a.y) - units(cam.py);
    const int r = octagonalUnits(dx, dy);
    if (r >= (a.srcType == 0x65 ? 24 : 31)) return;
    a.x = (units(cam.px) + dx * 32 / (r + 1)) / 256.0;
    a.y = (units(cam.py) + dy * 32 / (r + 1)) / 256.0;
}

// $145AA / $146FE. The caller has already probed doors it can open.
static void slideEnemy(const Level& lvl, Actor& a, double vx, double vy, bool large) {
    const bool release = ztReleaseEffects();
    const bool canOpen = a.think == AT_ENEMY && enemyOpensDoors(a.srcType);
    const int startX = int(a.x), startY = int(a.y);
    const auto startType = lvl.cellType(a.floor, startX, startY);
    const bool stuck = enemyBlockedAt(startType, a.floor, startX, startY, a.x - startX, a.y - startY);
    auto blocked = [&](int x, int y, bool margin = false) {
        return lvl.cellIndex(a.floor, x, y) < 0 ||
               enemyBlockedAt(lvl.cellType(a.floor, x, y), a.floor, x, y, 0.5, 0.5, (!release || margin) && canOpen);
    };
    auto canStep = [&](double x, double y) {
        const int cx = int(std::floor(x)), cy = int(std::floor(y));
        if (stuck && !release) return true;
        // An old save can strand an actor inside a door. Let it back out,
        // without granting passage across the panel or the next wall.
        if (stuck && cx == startX && cy == startY) {
            if (!cellRendersDoor(startType) || (canOpen && cellIsDoor(startType))) return true;
            return doorIsHoriz(startType) ? (a.y < cy + 0.5) == (y < cy + 0.5)
                                          : (a.x < cx + 0.5) == (x < cx + 0.5);
        }
        return !blocked(cx, cy);
    };
    const double nx = a.x + vx, ny = a.y + vy;
    if (release) {
        if (canStep(nx, ny)) { a.x = nx; a.y = ny; }
        else if (canStep(a.x, ny)) a.y = ny;
        else if (canStep(nx, a.y)) a.x = nx;
    } else {
        if (vx != 0 && canStep(nx, a.y)) a.x = nx;
        if (vy != 0 && canStep(a.x, ny)) a.y = ny;
    }
    if (stuck) return;
    const int cx = int(a.x), cy = int(a.y);
    // A reduced speed cap can be smaller than the clearance. Door openers
    // must still reach a normal door, while locked doors keep the margin.
    const double lo = (large ? 64 : 32) / 256.0, hi = 255 / 256.0 - lo;
    if (a.x < cx + lo && blocked(cx - 1, cy, true)) a.x = cx + lo;
    else if (a.x > cx + hi && blocked(cx + 1, cy, true)) a.x = cx + hi;
    if (a.y < cy + lo && blocked(cx, cy - 1, true)) a.y = cy + lo;
    else if (a.y > cy + hi && blocked(cx, cy + 1, true)) a.y = cy + hi;
}

static int walkEnemy(const Level& lvl, const Camera& cam, Actor& a, double tx, double ty, double scale) {
    const bool release = ztReleaseEffects();
    const EClass ec = enemyClass(a.srcType);
    const bool boss = ec == EC_BOSS_PROJ || ec == EC_BOSS_MELEE;
    EMove mv = enemyMove(a.srcType);
    double gainY = mv.gain;
    if (release && ec == EC_DOG) {
        if (a.state == 0) {
            mv.gain = gainY = 0.125;
            scale = 20.0 / 72;
        } else if (a.state == 2) {
            mv.gain = 0.25;
            gainY = 0.125;
        }
    }
    const double cap = mv.vmax * scale;
    a.vx = goalStep(tx, a.x, mv.gain, cap);
    a.vy = goalStep(ty, a.y, gainY, cap);
    if (release && enemyOpensDoors(a.srcType)) {
        const int probe = !boss ? 1 : a.srcType == 0x6A ? 2 : 8;
        const double x = a.x + probe * a.vx, y = a.y + probe * a.vy;
        const int cx = int(x), cy = int(y);
        if (cellIsDoor(lvl.cellType(a.floor, cx, cy)) && rcTryOpenDoor(doorKey(a.floor, cx, cy))) {
            a.x = x;
            a.y = y;
            if (a.floor == cam.floor) snd::playSfx(0x67);
        }
    }
    const double startX = a.x, startY = a.y;
    // Only the bosses apply raw - (raw ASR 2), after the raw door probe.
    auto step = [&](double v) { return release && boss ? v - std::floor(v * 64) / 256 : v; };
    slideEnemy(lvl, a, step(a.vx), step(a.vy), !release || boss || ec == EC_DOG);
    separateFromPlayer(a, cam, lvl);
    if (release && ec == EC_RANGED_FAST) {
        a.vx = 2 * (a.x - startX);
        a.vy = 2 * (a.y - startY);
    }
    return octagonalUnits(units(a.x - startX), units(a.y - startY));
}

// $19250/$15F38. Allocation precedes both the RNG draw and the sound.
// Crawler: the port stores native Z=-24..24 as 0..1. Integrate in ROM units.
static void chooseCrawlerGoal(Actor& a, const Camera& cam) {
    const int distance = playerDistance(a.x, a.y, cam.px, cam.py);
    a.timer = uint8_t((distance >> 7) + ((enemyRng() >> 16) & 15));
    a.state = a.z == 1 ? 1 : 0;
    const unsigned jitter = enemyRng();
    a.aimX = cam.px + (int((jitter >> 4) & 255) - 128) / 128.;
    a.aimY = cam.py + (int((jitter >> 20) & 255) - 128) / 128.;
}

void hitZtCrawler(Actor& a, int damage, double sx, double sy) {
    a.timer = 0;
    const int dx = units(a.x) - units(sx), dy = units(a.y) - units(sy);
    const int divisor = enemyOctagonal(dx, dy) + 1;
    const int strength = damage >> 3;
    a.vx = ((dx * 256 / divisor * strength) >> 8) / 256.;
    a.vy = ((dy * 256 / divisor * strength) >> 8) / 256.;
    a.state = 2;
    a.vz = a.z == 0 ? 8 / 48. : 0;
}

// Returns true on the branches that end in RefreshEnemyTargetAndCull.
static bool advanceCrawler(Actor& a, Level& level, const Camera& cam) {
    if (a.state == -1) {
        a.state = enemyRng() & 1;
        a.z = a.state;
    }
    auto move = [&](int dx, int dy) {
        a.vx = dx / 256.;
        a.vy = dy / 256.;
        slideEnemy(level, a, a.vx, a.vy, false);
        separateFromPlayer(a, cam, level);
    };
    auto fall = [&](int dx = 0, int dy = 0) {
        a.state = 2;
        a.vx = dx / 256.;
        a.vy = dy / 256.;
        a.vz = 0;
    };
    a.frameT += 2;
    if (a.state == 2) {
        const int height = int(std::lround((a.z + a.vz) * 48));
        if (height <= 0) {
            a.z = a.vz = 0;
            a.variant = 0;
            if (a.hp <= 0) {
                if (a.burned) enterBurntRemains(a);
                else turnIntoCorpse(a, -1);
            } else chooseCrawlerGoal(a, cam);
        } else {
            a.z = height / 48.;
            a.vz = (std::lround(a.vz * 48) - 3) / 48.;
            move(units(a.vx), units(a.vy));
            a.vx = (units(a.vx) >> 1) / 256.;
            a.vy = (units(a.vy) >> 1) / 256.;
        }
        return false;
    }

    struct Wall { int x, y; };
    static constexpr Wall walls[] = {{0,-1}, {0,1}, {1,0}, {-1,0}};
    auto supported = [&](Wall wall) {
        const int x = (units(a.x) + 36 * wall.x) >> 8;
        const int y = (units(a.y) + 36 * wall.y) >> 8;
        return level.cellType(a.floor, x, y) == 1;
    };
    if (a.state >= 3 && a.state <= 10) {
        const Wall wall = walls[(a.state - 3) / 2];
        if (!supported(wall)) {
            fall(-40 * wall.x, -40 * wall.y);
            return false;
        }
        const int tangent = a.state & 1 ? 40 : -40;
        move(wall.y ? tangent : 0, wall.x ? -tangent : 0);
        const int height = int(std::lround((a.z + a.vz) * 48));
        a.z = std::clamp(height, 0, 48) / 48.;
        if (height > 0 && height < 48) return true;
        a.variant = int(a.z);
        a.vz = 0;
        chooseCrawlerGoal(a, cam);
        return false;
    }

    const bool ceiling = a.z > 0.5;
    a.state = a.variant = ceiling ? 1 : 0;
    a.z = a.state;
    if (ceiling && (enemyRng() & 0xfe0) == 0) {
        fall();
        return false;
    }
    const int x = units(a.x) & 255, y = units(a.y) & 255;
    int side = -1;
    if (y >= 64 && y <= 191) side = x <= 32 ? 3 : x >= 223 ? 2 : -1;
    if (x >= 64 && x <= 191) side = y <= 32 ? 0 : y >= 223 ? 1 : -1;
    if (side >= 0 && supported(walls[side])) {
        const uint32_t roll = enemyRng();
        if (!(roll & 0xe0)) {
            a.state = 3 + side * 2 + (walls[side].y ? a.aimX <= a.x : a.aimY > a.y);
            a.vz = (2 + int((roll >> 16) & 3)) / (ceiling ? -48. : 48.);
            return false;
        }
    }

    const int speed = int(std::lround(40 * enemySpeedScale()));
    move(std::clamp((units(a.aimX) - units(a.x)) >> 3, -speed, speed),
         std::clamp((units(a.aimY) - units(a.y)) >> 3, -speed, speed));
    const int targetCell = level.cellType(cam.floor, int(cam.px), int(cam.py));
    int distance = playerDistance(a.x, a.y, cam.px, cam.py);
    if (targetCell >= 2 && targetCell <= 5) distance >>= 1;
    if (distance <= 100 && a.floor == cam.floor) {
        if (ceiling && cam.pitch < 0) fall();
        else if ((ceiling || cam.pitch <= 0) && !a.fireCd) {
            a.fireCd = 10;
            a.fireAnimT = 10;
            snd::playSfx(0x93);
            damagePlayerAtDistance(700, cam.pitch, cam.px, cam.py, a.x, a.y);
        }
    }
    a.timer = uint8_t(a.timer - 1);
    if (a.timer) return true;
    chooseCrawlerGoal(a, cam);
    return false;
}

static Actor* releaseSpaceShot(const Actor& boss, int dx, int dy, int distance) {
    Actor* shot = allocActorPtr();
    if (!shot) return nullptr;
    const int divisor = (distance >> 6) + 1;
    const int vx = dx / divisor, vy = dy / divisor;
    shot->think = AT_ENEMY_SHOT;
    shot->state = 1;
    shot->floor = boss.floor;
    shot->tile = A_EXPL_TILE;
    shot->x = (units(boss.x) + (vx >> 1)) / 256.0;
    shot->y = (units(boss.y) + (vy >> 1)) / 256.0;
    shot->vx = vx / 256.0;
    shot->vy = vy / 256.0;
    shot->z = 8;
    shot->vz = int((enemyRng() >> 16) & 7) - 4;
    snd::playSfx(0x96);
    return shot;
}

static void moveSpaceShot(Actor& shot, const Level& level, const Camera& cam) {
    // $15F6E checks only the destination, before selecting the player.
    shot.z = std::clamp(shot.z + shot.vz, -28.0, 28.0);
    const double x = shot.x + shot.vx, y = shot.y + shot.vy;
    if (projectileStepBlocked(level, shot.floor, x, y)) {
        shot.active = false;
        return;
    }
    shot.x = x;
    shot.y = y;
    if (shot.floor != cam.floor) {
        shot.active = false;
        return;
    }
    if (octagonalUnits(units(x) - units(cam.px), units(y) - units(cam.py)) > 64) return;
    if ((shot.z < -8 && cam.pitch > 0) || (shot.z > 8 && cam.pitch < 0)) return;
    damagePlayerAtDistance(500, cam.pitch, cam.px, cam.py, x, y);
    snd::playSfx(0x1b);
    shot.active = false;
}

static bool ztRangedMiss(double pitch, int light) {
    if (pitch >= 0 && !light) return false;
    const unsigned threshold = pitch < 0 ? (light ? 379 : 512) : 768;
    return ((enemyRng() >> 8) & 1023) >= threshold;
}

// Earth Boss and Final Boss ($1A500). Return true to choose a new goal.
static bool advanceBoss(Actor& a, const Level& level, const Camera& cam, int moved,
                        std::bitset<MAX_ACTORS>& releasedThisTick) {
    if (a.state == BossAdvance) {
        a.timer = a.timer ? a.timer - 1 : 255;
        if (a.timer && !(a.srcType == 0x6a && moved < 10)) return false;
        a.state = BossRanged;
        if (a.srcType == 0x6a) {
            const uint32_t choice = enemyRng();
            const int hp = a.hp * 100 - a.meleeDamageRemainder;
            if (hp >= 2000 || !(choice & 0x80))
                a.state = choice & 0x10000 ? BossMeleeA : BossMeleeB;
        }
        a.timer = ticks(10);
    }

    // The first decrement belongs to the same tick as attack selection.
    const int duration = ticks(10);
    const int previous = a.timer;
    a.timer = previous ? previous - 1 : 255;
    if (!a.timer) return true;
    const auto reached = [&](int phase) {
        return previous * 10 > duration * phase && a.timer * 10 <= duration * phase;
    };
    const bool burst = a.state == BossRanged && a.srcType != 0x67;
    if (a.floor != cam.floor || (!reached(5) && !(burst && (reached(6) || reached(4))))) return false;

    const int dx = units(cam.px) - units(a.x), dy = units(cam.py) - units(a.y);
    const int distance = octagonalUnits(dx, dy);
    if (finalMelee(a)) {
        if (distance < 128) {
            damagePlayerAtDistance(256, cam.pitch, cam.px, cam.py, a.x, a.y);
            snd::playSfx(0x1b);
        }
        return false;
    }
    if (!enemyLOS(level, a.floor, a.x, a.y, cam.px, cam.py)) return true;
    if (a.srcType == 0x67) {
        if (Actor* shot = releaseSpaceShot(a, dx, dy, distance))
            releasedThisTick.set(shot - actors().data());
    } else {
        if (!ztRangedMiss(cam.pitch, level.env(a.floor))) {
            if (distance >= 1024) return false;
            damagePlayerAtDistance(500, cam.pitch, cam.px, cam.py, a.x, a.y);
        }
        snd::playSfx(0x1e);
    }
    return false;
}

bool updateActors(Level& lvl, const Camera& cam, Inventory* inv) {
    bool enemyDied = false;
    auto& v = actors();
    std::bitset<MAX_ACTORS> releasedThisTick;
    // ⭐ЭВИКЦИЯ-ТИК (ROM 16094: сервис зовётся каждый 8-й кадр на актёра, стаггер по номеру слота):
    // актёры живут только «пузырём» вокруг игрока — дальние сериализуются из пула (враг→маркер, труп→статик)
    static uint32_t s_evTick = 0; ++s_evTick;
    if (ztReleaseEffects()) decorFrame() = (decorFrame() + 1) & 0xffff;
    // порог: ROM = жёстко 0xA00 (10 кл, октаг., 2D — ЭТАЖ НЕ УЧАСТВУЕТ); пробуждение статуи-маркера
    // капнуто 8 кл (updateEnemySpawns) → гистерезис 8/10 ROM-точный, кольца спавн/эвикт нет.
    const double evictDist = 10.0;
    doorHoldSet().clear();
    if (!ztReleaseEffects())
        for (const Actor& a : v) updateEnemyDoor(lvl, a, cam.floor);
    updatePlayerStepOnFire(cam, inv);          // ZT e662: урон огнём при ВХОДЕ в клетку карта-огня (step-on, не радиус)
    // скорость игрока (для УПРЕЖДЕНИЯ точки прицела врага, как ZT добавляет target.vx/vy): дельта позы за кадр
    static double s_ppx = cam.px, s_ppy = cam.py;
    double pvx = cam.px - s_ppx, pvy = cam.py - s_ppy; s_ppx = cam.px; s_ppy = cam.py;
    if (!ztReleaseEffects()) { PlayerState& p = player();
      double tgt = (p.knockTimer > 0) ? -16.0 : 0.0;             // НОКДАУН: питч в пол (ZT -0x71e4=-0x10), потом восстанавливается
      if (p.knockTimer > 0) --p.knockTimer;
      if (p.knockPitch < tgt) { p.knockPitch += 4; if (p.knockPitch > tgt) p.knockPitch = tgt; }   // ±4/кадр (ZT)
      else if (p.knockPitch > tgt) { p.knockPitch -= 4; if (p.knockPitch < tgt) p.knockPitch = tgt; } }
    for (auto& a : v) {
        if (!a.active) continue;
        const bool wasEnemy = a.think == AT_ENEMY;
        if (megaScaling() && ztReleaseEffects()) a.beforeMove = {a.x, a.y, a.z, a.floor, a.think};
        const unsigned servicePhase = decorFrame() + unsigned(&a - v.data()) + 1;
        switch (a.think) {
            case AT_BULLET: {
                if (a.state == 1) {  // $13E42: direct damage on stairs/lifts, with recoil XY preserved.
                    transitProjectileImpact(a, cam);
                    break;
                }
                const double nx = a.x + a.vx, ny = a.y + a.vy;
                const int cx = (int)std::floor(nx), cy = (int)std::floor(ny);
                const bool inside = lvl.cellIndex(a.floor, cx, cy) >= 0;
                if (--a.timer > 0 && inside && !projectileStepBlocked(lvl, a.floor, nx, ny)) {
                    a.x = nx; a.y = ny;
                    break;
                }
                if ((nx >= 31 || nx < 0) && faSnipers()) {  // unsigned X comparison at $140A4
                    const uint8_t ct = lvl.cellType(a.floor, (int)std::floor(a.x), (int)std::floor(a.y));
                    if (ct == 0x28 || (ct == 0x27 && a.z > 0.5)) {
                        snip::aimTrigger(0x120); a.active = false; break;
                    }
                }
                if (inside && bulletSkyCellId(lvl, lvl.cellId(a.floor, cx, cy), a.z >= 0.5)) {
                    a.active = false;
                    break;
                }
                if (inside && wallIsSecret(lvl.cellType(a.floor, cx, cy))) requestDestruct(a.floor, cx, cy);
                triggerJuneNicheWalls(lvl, a.floor, (int)a.x, (int)a.y, 2);
                snd::playSfxForce(0x18, 0x32);
                installExplosion(a);  // Impact uses the last committed position and the launch height.
                break;
            }
            case AT_GRENADE: {                           // ФИЗИКА (0x13adc): дуга+гравитация+отскок, фитиль → взрыв
                if (ztReleaseEffects()) {
                    if (releasedThisTick[&a - v.data()]) break;
                    if (a.state == 2) { transitProjectileImpact(a, cam); break; }
                    moveThrownGrenade(a, lvl, cam);
                    if (!a.active) break;
                    a.timer = (a.timer - 1) & 255;
                } else --a.timer;
                // ⭐ТОЛЬКО ФИТИЛЬ (ROM 13adc: proximity-взрывателя НЕТ — баллистика «ложится на цель» расчётом
                // фитиля при броске: с автонаведением фитиль = dist/64+8, без цели = 0x32). Прокс-детект убран.
                if (a.timer <= 0) {
                    // ⭐ФИТИЛЬ-ВЗРЫВ ломает СЕКРЕТ-СТЕНЫ 3×3 (ROM 13bf8: клетки ±0x100 → a6bc). Цепной/прострел (13dcc) — НЕ ломает.
                    int gx = (int)a.x, gy = (int)a.y;
                    for (int oy = -1; oy <= 1; ++oy) for (int ox = -1; ox <= 1; ++ox) {
                        int wx = gx + ox, wy = gy + oy;
                        if (wx >= 0 && wy >= 0 && wx < lvl.W && wy < lvl.H &&
                            wallIsSecret(lvl.cellType(a.floor, wx, wy))) requestDestruct(a.floor, wx, wy);
                    }
                    detonateActor(lvl, a); break;
                }
                if (ztReleaseEffects()) break;
                double nx = a.x + a.vx, ny = a.y + a.vy;   // горизонталь + отскок от стен (reflect+damp, как neg/asr)
                bool bounced = false;
                // ⭐СТЕНА для гранаты = ROM 13d42: класс-1 стена ИЛИ ЗАКРЫТАЯ дверь (класс 6/7 → non-zero → блок).
                // При открытии двери ROM переписывает клетку проходимым celltype (b1c4), поэтому открытую дверь
                // граната пролетает; закрытую — отскок. Порог открытия 0.4 (как LOS/Revenant, doorOpen 0..1).
                auto gBlk = [&](int cx, int cy) { uint8_t gc = lvl.cellType(a.floor, cx, cy);
                    return cellBlocks(gc) || (cellIsDoor(gc) && doorBlocksTrace(a.floor, cx, cy)); };
                if (gBlk((int)nx, (int)a.y)) { a.vx = -a.vx * 0.5; nx = a.x; bounced = true; }
                if (gBlk((int)a.x, (int)ny)) { a.vy = -a.vy * 0.5; ny = a.y; bounced = true; }
                if (nx >= 0 && ny >= 0 && nx < lvl.W && ny < lvl.H) { a.x = nx; a.y = ny; }
                a.vz -= 0.0035; a.z += a.vz;               // гравитация ($2e -= ; $24 += )
                if (a.z <= 0) { a.z = 0; if (a.vz < -0.02) { a.vz = -a.vz * 0.4; a.vx *= 0.7; a.vy *= 0.7; bounced = true; } else a.vz = 0; }  // отскок от пола
                if (bounced && a.floor == cam.floor) snd::playSfx(0x6c);   // РИКОШЕТ гранаты о стену = 0x6c (ZT think 0x13b0a: play 0x6c → neg/asr velocity); тот же «клац», что установка мины
                break;
            }
            case AT_FLAME: {
                if (ztReleaseEffects()) { moveZtFlame(a, lvl, cam, inv); break; }
                a.z += a.vz; a.vz -= 0.006;                                           // всплыв (z-vel вверх) → опад (гравитация +1/кадр)
                double nx = a.x + a.vx, ny = a.y + a.vy;
                int cx = (int)nx, cy = (int)ny;
                bool land = (cx < 0 || cy < 0 || cx >= lvl.W || cy >= lvl.H) ||
                            cellBlocks(lvl.cellType(a.floor, cx, cy)) || a.z <= 0.0 || --a.timer <= 0;  // стена / пол / таймаут
                if (land) {
                    // ⭐УРОН ИМПАКТА (ZT 14300): AoE радиус 0x100=1кл + LOS, урон = 0x400−dist (ZT 15732: d0=0x400−dist, HP−=d0).
                    //   Вблизи ~0x400 (почти макс), к краю ~0x300. РАЗОВЫЙ на импакт (не стрим). Было фикс.урон 2 = слишком мало.
                    for (auto& e : v) if (e.active && e.think == AT_ENEMY && e.floor == a.floor) {
                        double dd = std::hypot(e.x - a.x, e.y - a.y);
                        if (dd < 1.0 && enemyLOS(lvl, a.floor, a.x, a.y, e.x, e.y)) {
                            int raw = 1024 - (int)(dd * 256.0); if (raw < 1) raw = 1;    // 0x400 − dist_units
                            // ⭐СПАЛЁН ОГНЁМ (ZT: receive пишет +0x30 из огонь-флага −$5910; death читает +0x30 → 1b8d8 BURNT REMAINS).
                            //   ГОРЮЧИЕ (органика): Sgt 0x29/FH 0x2A/Imp 0x2B/Hydaca 0x65/Dog 0x68/FH-SF 0x69 (death-путь 1b8d8: 1b4a0/184f2/
                            //   189f2/1565a/19808/19e50). НЕ горят: боссы + Revenant 0x66 (робот). Труп → burnt-remains СПРАЙТ, не перекраска.
                            if (!juneEnemies()) switch (e.srcType) { case 0x29: case 0x2A: case 0x2B: case 0x65: case 0x68: case 0x69: e.burned = true; break; }
                            hitEnemy(e, raw / 100 < 1 ? 1 : raw / 100, a.x, a.y, raw, 13, HitContext::Flame);
                        }
                    }
                    int fx0 = (int)a.x, fy0 = (int)a.y;
                    if (fx0 >= 0 && fy0 >= 0 && fx0 < lvl.W && fy0 < lvl.H && !cellBlocks(lvl.cellType(a.floor, fx0, fy0)))
                        spawnFire(a.x, a.y, a.floor, A_FIRE_LIFE, true);              // НАЗЕМНЫЙ ОГОНЬ = ВИЗУАЛ 16 тиков (ZT 1423a: урона НЕТ, playerSafe)
                    a.active = false; break;
                }
                a.x = nx; a.y = ny;                                                  // в полёте НЕ жжёт (урон — только импакт/наземный огонь)
                break;
            }
            case AT_FIRE: {                              // ОГОНЬ-ОБЪЕКТ (ZT 0x142c6): вечный(карта)/фитиль(огнемёт). ВРАГОВ НЕ жжёт,
                // ИГРОКА жжёт по STEP-ON (updatePlayerStepOnFire, вызов раз/кадр — ZT e662 через e3f8 при СМЕНЕ клетки, НЕ per-frame).
                ++a.frameT;
                if (a.fireCd > 0) { if (--a.fireCd <= 0) a.active = false; break; }  // ЗАТУХАНИЕ от пены: гаснет
                if (a.timer >= 0 && --a.timer <= 0) a.active = false;          // фитиль (огнемёт); карта (timer<0) — вечно
                break;
            }
            case AT_FOAM: {                              // ПЕНА огнетушителя: ПАДАЕТ вниз, ТУШИТ огонь, БЕЗ урона
                for (int fp = 0; fp < 2; ++fp)           // огонь: транзиент в пуле + карта-огни в статик-мире
                 for (auto& e : (fp ? staticActors() : v))
                  if (e.active && (e.think == AT_FIRE || e.think == AT_FLAME) && e.floor == a.floor &&
                                      std::hypot(e.x - a.x, e.y - a.y) < 0.6) {
                    if (e.think == AT_FIRE && e.timer < 0)                       // вечный карта-огонь → запомнить как потушенный
                        fireExtinguished().insert(cellKey(e.floor, (int)e.x, (int)e.y));
                    if (e.think == AT_FIRE && e.fireCd <= 0) e.fireCd = 10;      // СВОЯ АНИМ-ЗАТУХАНИЯ: огонь гаснет ~10 кадров (не мгновенно)
                    else if (e.think == AT_FLAME) e.active = false;             // летящее пламя огнемёта — мгновенно
                }
                a.z += a.vz; a.vz -= 0.012;              // ПАДЕНИЕ вниз (ZT draw смещает пену вниз с возрастом)
                double nx = a.x + a.vx, ny = a.y + a.vy;
                int cx = (int)nx, cy = (int)ny;
                if (cx < 0 || cy < 0 || cx >= lvl.W || cy >= lvl.H ||
                    cellBlocks(lvl.cellType(a.floor, cx, cy)) || --a.timer <= 0) { a.active = false; }
                else { a.x = nx; a.y = ny; a.vx *= 0.9; a.vy *= 0.9; }
                break;
            }
            case AT_EXPLOSION:                            // ⭐BLAST на 2-м тике жизни (ROM 14196: $1e==2 → 16294)
                if (++a.timer == 2 && a.state == 1) { a.state = 0; blastAt(lvl, a.x, a.y, a.floor, cam, a.weaponId); }
                if (a.timer >= static_cast<int>(std::size(A_EXPL_SCALE_SHIFTS))) a.active = false;
                break;
            case AT_SPARK:     if (++a.timer >= A_SPARK_FRAMES) a.active = false; break;
            case AT_DEATH:     if (++a.timer >= A_DEATH_FRAMES) a.active = false; break;
            case AT_BLOOD: {                              // КРОВЬ (ZT think 0x158cc): лёт→гравитация→пятно о стену/пол
                if (a.state != 0) {                       // ПЯТНО (1=стена, 2=пол): АДАПТИВНОЕ испарение (ZT 0x159c6)
                    int liveB = 0; for (auto& b : v) if (b.active && b.think == AT_BLOOD) ++liveB;
                    // возраст += (активных+1)/2 за кадр → байт переполнился (≥256) → исчезло; больше крови = быстрее сохнет
                    // (1 шт ~256 кадров, 16 шт ~32). Пятно на СТЕНЕ сползает вниз: z −= шаг каждые 8 кадров (ZT −1/8тик).
                    if (ztReleaseEffects()) {
                        if (a.state == 1 && ((decorFrame() + (&a - v.data())) & 7) == 0 && a.z > 0.25)
                            a.z = std::max(0.25, a.z - 1.0 / 64);
                    } else if (a.state == 1 && (a.frameT++ & 7) == 0 && a.z > 0.06) a.z -= 0.02;
                    a.timer += (liveB + 1) / 2;
                    if (a.timer >= 256) a.active = false;
                    break;
                }
                bool hitWall = false;
                for (int s = 0; s < 16; ++s) {            // 16 суб-шагов по vel/16 с коллизией (ZT CCD, dbra d7=$f) — не проскочит тонкую стену
                    double nx = a.x + a.vx / 16.0, ny = a.y + a.vy / 16.0;
                    int cx = (int)nx, cy = (int)ny;
                    // ⭐ДИАГОНАЛЬ (ct 0x02-0x05) = ТОНКАЯ ГИПОТЕНУЗА (cellBlockedAt полуплоскость по субкоордам, как ZT think 13d42→13cbc
                    //   и импакт пули traceMiss) — кровь пролетает пустую половину, липнет к грани, а НЕ к квадрату. Полные стены — идентично.
                    if (cx < 0 || cy < 0 || cx >= lvl.W || cy >= lvl.H ||
                        cellBlockedAt(lvl.cellType(a.floor, cx, cy), nx - cx, ny - cy)) {
                        if (ztReleaseEffects() && (lvl.cellIndex(a.floor, cx, cy) < 0 ||
                            lvl.cellType(a.floor, cx, cy) >= 6 ||
                            bulletSkyCellId(lvl, lvl.cellId(a.floor, cx, cy), a.z >= 0.5))) a.active = false;
                        hitWall = true;
                        break;
                    }
                    a.x = nx; a.y = ny;
                }
                if (!a.active) break;
                if (!ztReleaseEffects() || !hitWall) a.z += a.vz;
                a.vz -= 0.03125;            // гравитация (ZT $24 += $2e; $2e -= 2 → /64)
                a.vx *= 0.75; a.vy *= 0.75;              // гориз. трение (ZT vel -= vel>>2 при отсутствии столкновения)
                if (hitWall)        { a.state = 1; a.vx = a.vy = a.vz = 0; a.tile = A_BLOOD_SPLAT; a.timer = 0; a.frameT = 0; }   // пятно о СТЕНУ ($1a=0x16f02)
                else if (a.z <= 0)  { a.z = 0; a.state = 2; a.vx = a.vy = a.vz = 0; a.tile = A_BLOOD_SPLAT; a.timer = 0; }        // пятно на ПОЛУ ($1a=0x16f2c)
                break;
            }
            case AT_MINE: {                              // детонация: враг ИЛИ игрок ближе 1 кл → взрыв + урон
                if (a.timer > 0) { --a.timer; break; }   // АРМИНГ (ZT $1f=0x14): пока инертна — НЕ детонирует (защита ставившего)
                bool trig = a.floor == cam.floor && (ztReleaseEffects()
                    ? playerFighter() != 1 && playerDistance(cam.px, cam.py, a.x, a.y) < 256
                    : gameDist(cam.px - a.x, cam.py - a.y) < 1.0);  // ZT 0x100 = 1 кл (игрок)
                if (!trig) for (auto& e : v) if (e.active && e.think == AT_ENEMY && e.floor == a.floor &&
                                                 gameDist(e.x - a.x, e.y - a.y) < 1.0) { trig = true; break; }  // или враг
                if (trig) detonateActor(lvl, a);
                break;
            }
            case AT_ENEMY: {                             // AI: ДИСПЕТЧ ПО КЛАССУ (по разбору capstone think-функций каждого типа)
                const bool offFloor = (a.floor != cam.floor);
                auto distanceToPlayer = [&] { return playerDistance(cam.px, cam.py, a.x, a.y); };
                auto hitPlayer = [&](int distance) {
                    if (offFloor) return;
                    damagePlayerAtDistance(distance, cam.pitch, cam.px, cam.py, a.x, a.y);
                };
                if (!offFloor && a.gunBurst > 0) {          // ОЧЕРЕДЬ выстрела: 0x68(FM)+0x97(PSG-шум) ×3 через ~120мс (MAME 0.1-0.15с). По времени — think на переменном FPS
                    // ⭐кадровый счётчик (был SDL_GetTicks — привязка к реальному времени): интервал 2 ROM-тика ≈133мс
                    if (a.gunBurstNext == 0) { snd::playSfx(0x68); snd::playSfx(0x97); --a.gunBurst;
                        a.gunBurstNext = (uint32_t)ticks(2); }
                    else --a.gunBurstNext;
                }
                // Sgt → FH-SF: трансформация по истечении таймера $41=50..81 тиков (ZT 1b18a: rnd&0x1f+0x32).
                // ⭐МОРФ — НЕ мгновенный (ZT state6 1b51a: $35++ до 9 = 9 тиков морф-фазы, актёр СТОИТ НА МЕСТЕ,
                // затем подмена think/draw/гфх + $41=0x1e). state=98 = морф-фаза порта.
                if (!juneEnemies() && a.srcType == 0x29 && a.state == 98) {
                    a.vx = a.vy = 0;                                      // замер на месте (ZT: state6 не двигается)
                    if (--a.timer <= 0) {
                        a.srcType = 0x69; a.tile = enemyTileForCt(0x69);  // стал Former Human SF (1b528-1b55a)
                        a.state = 0; a.timer = 0; a.fireCd = ticks(30);   // ROM: после морфа $41=0x1e=30
                    }
                    break;
                }
                if (!juneEnemies() && a.xformT > 0 && !enemiesFrozen()) {
                    if (--a.xformT == 0 && a.srcType == 0x29) { a.state = 98; a.timer = ticks(9); break; }   // → морф-фаза 9 тиков
                }
                EClass ec = enemyClass(a.srcType);
                // BOSS3 ПРИТВОРЯЕТСЯ МЁРТВЫМ (ZT 0x1a3aa: state6, $35=0x19=25 тиков) — лежит неподвижно, затем ВОСКРЕСАЕТ
                // с HP=1000 (1/8, ZT 0x1a40c). state=99 ставится в hitEnemy при первой «смерти» (до этого revived=false).
                if (!juneEnemies() && a.srcType == 0x6A && a.state == 99) {
                    a.vx = a.vy = 0;
                    if (--a.timer <= 0) {                               // 25 тиков истекли → встаёт
                        a.revived = true; a.meleeDamageRemainder = 0; a.hp = enemyHp(0x6A) / 8; a.state = 0; a.timer = 0; a.fireCd = 30;
                        spawnSparkA(a.x, a.y, a.floor);
                    }
                    break;
                }
                if (juneEnemies() && a.juneHitState != 0) {
                    uint8_t pose = a.juneHitState == 5 ? 1 : a.juneHitState == 6 ? 2 : 0;
                    if (a.juneHitState == 5 || a.juneHitState == 6) {
                        a.vx = a.vy = 0; ++a.hitT;
                        if (--a.juneHitTimer > 0) break;
                    } else {
                        // BZT state2: двигаться и делить velocity пополам, пока octagonal speed >= 0x5A.
                        if (gameDist(a.vx, a.vy) >= 0x5A / 256.0) {
                            double nx = a.x + a.vx, ny = a.y + a.vy;
                            if (!enemyBlockedAt(lvl.cellType(a.floor, (int)nx, (int)a.y), a.floor, (int)nx, (int)a.y,
                                                nx - (int)nx, a.y - (int)a.y, false)) a.x = nx;
                            if (!enemyBlockedAt(lvl.cellType(a.floor, (int)a.x, (int)ny), a.floor, (int)a.x, (int)ny,
                                                a.x - (int)a.x, ny - (int)ny, false)) a.y = ny;
                            a.vx *= 0.5; a.vy *= 0.5; ++a.hitT;
                            break;
                        }
                    }
                    if (a.hp < 0) {                                      // BZT checks BMI: HP==0 is still alive
                        int dr = enemyWeaponDrop(a.srcType);
                        a.burned = false;
                        turnIntoCorpse(a, dr, pose);
                        break;
                    }
                    a.juneHitState = 0; a.juneHitTimer = 0; a.hitT = 0;
                    a.vx = a.vy = 0; a.state = 91; a.timer = 0;       // per-archetype retarget in June branch
                    break;
                }
                if (a.hitT > 0) {                                        // СТАГГЕР (ZT state 2, sub_01887a): выход по ЗАТУХАНИЮ скорости
                    // ⭐REVENANT: стаггер = ФИКС 10 тиков (ZT 1afc6: state 0xA, $35=0xA, декремент 1/тик;
                    // НЕ по затуханию скорости) — иначе кадры падения (draw 1adfe) не успевают проиграться.
                    bool revFix = (!juneEnemies() && a.srcType == 0x66);
                    const int vx = units(a.vx), vy = units(a.vy);
                    const bool moving = ztReleaseEffects() ? octagonalUnits(vx, vy) >= 10
                                                          : std::hypot(a.vx, a.vy) >= 0.039;
                    if (revFix ? (a.hitT < ticks(10)) : moving) {
                        if (ztReleaseEffects()) {
                            // Hit uses the same wall margins as walking, including on the fatal step.
                            slideEnemy(lvl, a, vx / 256., vy / 256., ec == EC_DOG || enemyBoss(a.srcType));
                            separateFromPlayer(a, cam, lvl);
                            a.vx = std::floor(vx / 2.0) / 256;
                            a.vy = std::floor(vy / 2.0) / 256;
                        } else {
                            double nx = a.x + a.vx, ny = a.y + a.vy;
                            if (!enemyBlockedAt(lvl.cellType(a.floor, (int)nx, (int)a.y), a.floor, (int)nx, (int)a.y, nx - (int)nx, a.y - (int)a.y)) a.x = nx;
                            if (!enemyBlockedAt(lvl.cellType(a.floor, (int)a.x, (int)ny), a.floor, (int)a.x, (int)ny, a.x - (int)a.x, ny - (int)ny)) a.y = ny;
                            enemyPlayerStandoff(a, cam, lvl);                     // анти-оверлап и в стаггере (не слиться с игроком)
                            a.vx *= 0.5; a.vy *= 0.5;                        // ZT: asr.w (÷2) скорости каждый кадр
                        }
                        ++a.hitT;                                        // кадр анимации стаггера (растёт пока держится)
                        break;
                    }
                    // скорость СЕЛА (ZT $188b2): решаем смерть / восстановление
                    if (a.hp <= 0) {                                     // HP<0 → СМЕРТЬ → труп на месте (ZT $189e4, v уже мала)
                        if (ztReleaseEffects() && a.burned) { enterBurntRemains(a); break; }
                        int dr = enemyWeaponDrop(a.srcType);            // солдаты роняют ствол (невидимо; подбор шагом на труп)
                        if (dr == randomSoldierDrop) {
                            // German $1A07C redirects grenades to laser ammo outside the tower.
                            // In the tower keep the roll pending until the player reaches the body.
                            if (!germanEnemies()) dr = (enemyRng() & 0x10) ? 10 : 7;
                            else if (lvl.area != 1) dr = 10;
                        }
                        if (a.burned) dr = -1;                           // ⭐СОЖЖЁННЫЙ труп оружие НЕ отдаёт (ROM 184f2: tst $30 → 1b8d8, обугленный think БЕЗ state3/выдачи)
                        if (!juneEnemies() && (a.srcType == 0x67 || a.srcType == 0x6A || a.srcType == 0x6B))
                            episodeEndT() = ticks(15);                   // ⭐БОСС УБИТ → конец эпизода (ROM 18e5c/1933c/1a696: -$58dc=0xF, ~1с)
                        turnIntoCorpse(a, dr);
                        break;
                    }
                    a.hitT = 0; a.vx = a.vy = 0;                         // ВЫЖИЛ → восстановление к обычному AI (ZT $34=0)
                    break;                                              // пауза кадр на восстановление
                }
                if (enemiesFrozen()) break;                              // чит: враги замерли
                // ⭐ЭВИКЦИЯ ВРАГА (ROM 16094→14a56, objdef+0xC): каждый 8-й тик — если 2D-октаг. дистанция до игрока
                // ≥ порога, враг «пере-засыпает»: обратно в pendingSpawns СВЕЖИМ маркером в текущей клетке
                // (HP/морф теряются — ROM-верно, маркер состояния не несёт), слот освобождается. Боссы не
                // эвиктятся (фазы/притворство Boss3 нельзя терять; ROM-люфт: они и не уходят от игрока далеко).
                const auto shouldEvict = [&] {
                    const bool lostTarget = offFloor && (servicePhase & 7) == 0;
                    return lostTarget || (!enemyBoss(a.srcType) && distanceToPlayer() >= 0xa00);
                };
                // Bug and soldiers call the target service after moving, and
                // only while their walking countdown is still running.
                const bool walkService = ztReleaseEffects() &&
                    (ec == EC_MELEE || ec == EC_RANGED || ec == EC_GRENADIER);
                if (ztReleaseEffects() && ec == EC_HOPPER) {
                    if (a.fireCd > 0) --a.fireCd;
                    if (a.fireAnimT > 0) --a.fireAnimT;
                    if (advanceCrawler(a, lvl, cam) && shouldEvict()) evictEnemy(lvl, a);
                    break;
                }
                if (ztReleaseEffects()) {
                    if (!walkService && a.hp > 0 && shouldEvict()) {
                        evictEnemy(lvl, a);
                        break;
                    }
                } else if (((s_evTick + unsigned(&a - v.data())) & 7) == 0 && a.hitT == 0 &&
                           (juneEnemies() ? a.hp >= 0 : a.hp > 0) && (juneEnemies() || !enemyBoss(a.srcType)) &&
                           gameDist(a.x - cam.px, a.y - cam.py) >= evictDist) {
                    const int mx = int(a.x), my = int(a.y);
                    if (mx >= 0 && my >= 0 && mx < lvl.W && my < lvl.H) {
                        pendingSpawns().push_back({mx, my, a.floor, a.srcType});
                        a.active = false;
                    }
                    break;
                }
                if (offFloor && !ztReleaseEffects()) {
                    EClass oec = enemyClass(a.srcType);
                    bool engaged = oec == EC_RANGED_FAST ? a.state >= 8 : a.state >= 1;
                    if (!engaged) { a.vx = a.vy = 0; break; }
                    EMove omv = enemyMove(a.srcType);
                    double ovx = (cam.px - a.x) * omv.gain, ovy = (cam.py - a.y) * omv.gain;
                    if (ovx >  omv.vmax) ovx =  omv.vmax; else if (ovx < -omv.vmax) ovx = -omv.vmax;
                    if (ovy >  omv.vmax) ovy =  omv.vmax; else if (ovy < -omv.vmax) ovy = -omv.vmax;
                    double nx = a.x + ovx, ny = a.y + ovy;
                    const bool canOpen = enemyOpensDoors(a.srcType);
                    if (!enemyBlockedAt(lvl.cellType(a.floor, (int)nx, (int)a.y), a.floor, (int)nx, (int)a.y, nx - (int)nx, a.y - (int)a.y, canOpen)) a.x = nx;
                    if (!enemyBlockedAt(lvl.cellType(a.floor, (int)a.x, (int)ny), a.floor, (int)a.x, (int)ny, a.x - (int)a.x, ny - (int)ny, canOpen)) a.y = ny;
                    a.vx = ovx; a.vy = ovy;                              // для walk-анимации по возвращении
                    if (a.fireCd > 0) --a.fireCd;
                    if (--a.timer <= 0) {                                // advance↔окно крутятся (фаза жива к приходу игрока)
                        a.state = (a.state == 1) ? 2 : 1;
                        a.timer = (a.state == 2) ? ticks(10) : ticks(12 + (int)(enemyRng() & 15));
                    }
                    break;
                }
                double rx = cam.px - a.x, ry = cam.py - a.y;
                double de = std::hypot(rx, ry);                              // евклид — ТОЛЬКО для единичного вектора прицела
                double ux = (de > 0.01) ? rx / de : 0.0, uy = (de > 0.01) ? ry / de : 0.0;
                double d = gameDist(rx, ry);                                 // ГЕЙМПЛЕЙНАЯ дистанция (октаг. d7c0) — все пороги/урон ниже
                bool los = !offFloor && enemyLOS(lvl, a.floor, a.x, a.y, cam.px, cam.py);
                // ══ BZT JUNE: пять разных автоматов состояний (13DAA/1479E/14F10/156A6/16068). ══
                // state 90=однотиковая инициализация $CD, 0=движение, 1=10-тиковое окно атаки (кроме RedMan). Специальные hit-state
                // 2/5/6 обрабатываются выше и напрямую выбирают hit/stagger A/stagger B в draw.
                if (juneEnemies()) {
                    const int kind = enemyGfxSlot(a.srcType);     // 0 RedRobo, 1 Purple, 2 Man, 3 RedMan, 4 GrenMan
                    auto walkTicks = [&]() { return kind == 0 ? ticks(15) : kind == 4 ? ticks(10) : ticks(5); };
                    auto juneRetarget = [&]() {
                        const double turn = 2.0 * M_PI / 512.0;
                        double camAng = std::atan2(cam.dirY, cam.dirX);
                        double pvjx = cam.px - juneppx(), pvjy = cam.py - juneppy();
                        switch (kind) {
                            case 0:                               // RedRobo: перехватчик + два фланга пак-роли
                                if (a.juneFlags == 1) {
                                    a.aimX = cam.px + pvjx; a.aimY = cam.py + pvjy;
                                } else {
                                    int da = a.juneFlags == 2 ? 0xA8 : 0x158;
                                    a.aimX = cam.px + std::cos(camAng + da * turn);
                                    a.aimY = cam.py + std::sin(camAng + da * turn);
                                }
                                break;
                            case 1: {                             // Purple 146F4: постоянная орбита + половина скорости игрока
                                if (a.juneAngle == 0) { a.juneAngle = (uint16_t)(enemyRng() & 0x1FF); if (!a.juneAngle) a.juneAngle = 1; }
                                double ang = camAng + a.juneAngle * turn;
                                a.aimX = cam.px + pvjx * 0.5 + std::cos(ang);
                                a.aimY = cam.py + pvjy * 0.5 + std::sin(ang);
                                break;
                            }
                            case 2: {                             // Man 145FA/14678: чередующиеся фланги ±90°, lead 6→1
                                int da = a.juneFlags ? 0x180 : 0x80;
                                double ang = camAng + da * turn;
                                int lead = a.juneLead ? a.juneLead : 1;
                                a.aimX = cam.px + std::cos(ang) * 2.0 + pvjx * 0.5 * lead;
                                a.aimY = cam.py + std::sin(ang) * 2.0 + pvjy * 0.5 * lead;
                                a.juneFlags ^= 1; if (a.juneLead > 1) --a.juneLead;
                                break;
                            }
                            case 3:                               // RedMan 15710: рывок к игроку, после кражи бегство на 4 клетки
                                if (a.juneFlags) {
                                    double ang = camAng + (enemyRng() & 0x1FF) * turn;
                                    a.aimX = cam.px + std::cos(ang) * 4.0;
                                    a.aimY = cam.py + std::sin(ang) * 4.0;
                                    a.juneFlags = 0;
                                } else { a.aimX = cam.px; a.aimY = cam.py; }
                                break;
                            default: {                            // GrenMan 14752: случайная орбита радиусом 2
                                double ang = camAng + (enemyRng() & 0x1FF) * turn;
                                a.aimX = cam.px + std::cos(ang) * 2.0;
                                a.aimY = cam.py + std::sin(ang) * 2.0;
                                break;
                            }
                        }
                    };
                    if (a.state == 91) {                         // восстановление после hit: родная функция пере-цели типа
                        a.state = 0; juneRetarget(); a.timer = walkTicks();
                        break;
                    }
                    if (a.state == 90) {                          // $CD снимается ПЕРВЫМ think, без ожидания (13E00/147F4/14F66/156FE/160C0)
                        const bool nichePair = a.juneNichePair;
                        a.juneNichePair = false;
                        a.state = 0; a.juneLead = 6; a.juneFlags = 0; a.juneAngle = 0;
                        if (!nichePair) { a.aimX = cam.px; a.aimY = cam.py; } // 13C06 уже записал диагональные $3C/$3E
                        a.timer = ticks(20);                      // 92DC: $39=0x14 — это таймер ДВИЖЕНИЯ, не материализации
                        if (kind == 0) {                          // 13E0A: наименее занятая роль RedRobo
                            int c1 = 0, c2 = 0, c3 = 0;
                            for (auto& b : v) if (b.active && b.think == AT_ENEMY && b.srcType == 0x29 && &b != &a) {
                                if (b.juneFlags == 1) ++c1; else if (b.juneFlags == 2) ++c2; else if (b.juneFlags == 3) ++c3; }
                            a.juneFlags = (c2 >= c1) ? 1 : (c3 >= c2 ? 2 : 3);
                        }
                        // Только GrenMan в своём CD-хендлере сразу заменяет стартовую цель орбитой (160C0→14752).
                        // Остальные начинают идти прямо к записанной 92DC позиции игрока.
                        if (kind == 4) juneRetarget();
                        break;
                    }
                    // RedMan 156A6 содержит ниже по листингу копию общего state1/hitscan-блока,
                    // но она мёртвая: 158D2 всегда уходит в 15710. Если актёр остался в state1
                    // от старой версии порта, сразу вернуть его в единственный живой thief-loop.
                    if (kind == 3 && a.state == 1) {
                        a.state = 0; a.fireAnimT = 0; juneRetarget();
                    }
                    // gain=1/8; RedRobo max 0x12, Purple/Man/GrenMan 0x19, RedMan 0x4B.
                    // Purple и Man переходят в attack-handler ДО вызова движения (148A2/15008), GrenMan
                    // явно гасит скорость (16222). RedRobo во время очереди продолжает скольжение; RedMan в очередь не входит.
                    const bool attackStops = a.state == 1 && (kind == 1 || kind == 2 || kind == 4);
                    bool targetSettled = false;
                    bool thiefRetargeted = false;
                    bool thiefBlocked = false;
                    if (!attackStops) {
                        // 17B5C: AI-позиция и цель — 8.8 fixed.  В прошлом варианте это было
                        // float `(aim-pos)/8`, поэтому не совпадали asr #3, пределы скорости и
                        // стоп у стены: враги заметно дёргались на диагоналях и около цели.
                        auto fx = [](double v) { return (int)std::lround(v * 256.0); };
                        auto asr3 = [](int v) { return v >= 0 ? v >> 3 : -(((-v) + 7) >> 3); };
                        int ox = fx(a.x), oy = fx(a.y);
                        int px = ox, py = oy;
                        int vx = asr3(fx(a.aimX) - px), vy = asr3(fx(a.aimY) - py);
                        const int vmax = kind == 0 ? 0x12 : kind == 3 ? 0x4B : 0x19;
                        if (vx > vmax) vx = vmax; else if (vx < -vmax) vx = -vmax;
                        if (vy > vmax) vy = vmax; else if (vy < -vmax) vy = -vmax;
                        auto blocked = [&](int x, int y) {
                            int cx = x >> 8, cy = y >> 8;
                            if (cx < 0 || cy < 0 || cx >= lvl.fw[a.floor] || cy >= lvl.fh[a.floor]) return true;
                            return enemyBlockedAt(lvl.cellType(a.floor, cx, cy), a.floor, cx, cy,
                                                  (x & 0xFF) / 256.0, (y & 0xFF) / 256.0, false);
                        };
                        // 17C3A/17C7E: оси проверяются последовательно. В June обработчик
                        // только тестирует коллизию $1723A, а закрытая дверь остаётся стеной.
                        if (!blocked(px + vx, py)) px += vx;
                        if (!blocked(px, py + vy)) py += vy;
                        // 17CD6..17D3A: после коллизии персонаж остаётся внутри проходящей
                        // части клетки — [0x20,0xDF], а не липнет к самой грани стены.
                        auto neighbourBlocked = [&](int cx, int cy, int sx, int sy) {
                            if (cx < 0 || cy < 0 || cx >= lvl.fw[a.floor] || cy >= lvl.fh[a.floor]) return true;
                            return enemyBlockedAt(lvl.cellType(a.floor, cx, cy), a.floor, cx, cy,
                                                  sx / 256.0, sy / 256.0, false);
                        };
                        int cx = px >> 8, cy = py >> 8, sx = px & 0xFF, sy = py & 0xFF;
                        if (sx < 0x20 && neighbourBlocked(cx - 1, cy, 0xFF, sy)) px = (cx << 8) | 0x20;
                        if (sx > 0xDF && neighbourBlocked(cx + 1, cy, 0x00, sy)) px = (cx << 8) | 0xDF;
                        sx = px & 0xFF;
                        if (sy < 0x20 && neighbourBlocked(cx, cy - 1, sx, 0xFF)) py = (cy << 8) | 0x20;
                        if (sy > 0xDF && neighbourBlocked(cx, cy + 1, sx, 0x00)) py = (cy << 8) | 0xDF;
                        // 17B5C возвращает фактическое смещение после обеих
                        // проверок стен. Ретаргет ниже разрешён только когда
                        // оно нулевое, а не когда до цели осталось < vmax*8:
                        // последнее давало RedRobo новую фланговую цель почти
                        // за полклетки и превращало его движение в дёрганое
                        // кружение вокруг игрока.
                        const int movedX = px - ox, movedY = py - oy;
                        targetSettled = movedX == 0 && movedY == 0;
                        a.x = px / 256.0; a.y = py / 256.0;
                        a.vx = movedX / 256.0; a.vy = movedY / 256.0;
                        thiefBlocked = kind == 3 && px == ox && py == oy;
                        if (kind == 3 && a.state == 0 && gameDist(a.x - cam.px, a.y - cam.py) <= 0x20 / 256.0) {
                            auto& drain = juneDrainInventoryFn();
                            if (drain && drain()) {
                                // 1588A: успешная 15EF8 оставляет $50=$FF; ближайший 15710
                                // выбирает точку отхода радиусом 4 и возвращает, не заходя в стрельбу.
                                a.juneFlags = 1; juneRetarget(); a.timer = walkTicks();
                                a.fireAnimT = 0; thiefRetargeted = true;
                            }
                        }
                        enemyPlayerStandoff(a, cam, lvl);
                        // У 68000 анти-overlap тоже работает над 8.8 координатами; вернуть сетку
                        // после потенциального выталкивания, иначе следующий asr #3 снова даёт шум.
                        a.x = fx(a.x) / 256.0; a.y = fx(a.y) / 256.0;
                    } else a.vx = a.vy = 0;
                    if (a.state == 0) {
                        if (kind == 3) {
                            if (thiefRetargeted) break;
                            // 158A0..158D6: RedMan лишь проверяет, что дошёл до цели, и снова
                            // вызывает 15710. Стоящий вслед за этим fire-код недостижим.
                            auto fx = [](double v) { return (int)std::lround(v * 256.0); };
                            auto asr3 = [](int v) { return v >= 0 ? v >> 3 : -(((-v) + 7) >> 3); };
                            const int nearV = 0x19;
                            bool thiefSettled = std::abs(asr3(fx(a.aimX) - fx(a.x))) <= nearV &&
                                                std::abs(asr3(fx(a.aimY) - fx(a.y))) <= nearV;
                            if (thiefSettled || thiefBlocked || (std::fabs(a.vx) < 1e-9 && std::fabs(a.vy) < 1e-9)) {
                                a.vx = a.vy = 0; juneRetarget(); a.timer = walkTicks();
                            }
                            break;
                        }
                        // После движения 17B5C возвращает нулевое фактическое
                        // смещение — тогда original вызывает per-enemy retarget
                        // (148C8/1502A/158A0 и аналоги).
                        if (targetSettled) { a.vx = a.vy = 0; juneRetarget(); a.timer = walkTicks(); break; }
                        if (--a.timer <= 0) { a.state = 1; a.timer = ticks(10); }
                        break;
                    }
                    --a.timer;
                    int t = a.timer;
                    { int W = ticks(10); if (W < 1) W = 1;
                      a.fireAnimT = (t > 0) ? (t * 10 + W - 1) / W : 0; }
                    if (t <= 0) {
                        juneRetarget(); a.state = 0; a.timer = walkTicks(); a.fireAnimT = 0;
                        break;
                    }
                    if (t == ticks(5)) {
                        if (kind == 4) {
                            if (!los) {                          // 16258: провал sub_1904C → state0 + новая орбита
                                a.state = 0; a.fireAnimT = 0; juneRetarget(); a.timer = walkTicks(); break;
                            }
                            spawnGrenade(a.x, a.y, a.floor, rx, ry, 1, 1.0, true);
                            snd::playSfxPolite(0x1b, 0x0F);
                            break;
                        }
                        if (!los) {                             // 13F72/14964/150EE/15940: сорвать очередь, а не ждать остаток окна
                            a.state = 0; a.fireAnimT = 0; a.timer = walkTicks();
                            if (kind == 0) juneRetarget();       // RedRobo сразу выбирает новую pack-цель; humanoid держит прежнюю
                            break;
                        }
                        if (d >= 4.0) break;
                        int thr = 0x400;
                        bool crouch = player().crouchY < -1.0, dark = (lvl.env(a.floor) != 0);
                        if (crouch) thr = dark ? 0x17B : 0x200; else if (dark) thr = 0x300;
                        bool noticed = (int)(enemyRng() & 0x3FF) < thr;
                        bool shot = !noticed;                       // stealth-miss still makes the t5 shot sound
                        if (noticed && (enemyRng() & 0x300) != 0) {
                            damagePlayer(9, cam.px, cam.py, a.x, a.y); shot = true;
                        }
                        if (shot) { snd::playSfx(0x68); snd::playSfx(0x97); }
                        break;
                    }
                    if (t == ticks(4) || t == ticks(3)) { snd::playSfx(0x68); snd::playSfx(0x97); }
                    break;
                }
                if (a.fireCd > 0) --a.fireCd;
                if (a.fireAnimT > 0) --a.fireAnimT;                      // таймер анимации стрельбы/удара
                auto moveTo = [&](double tx, double ty, double scale) {
                    const int moved = walkEnemy(lvl, cam, a, tx, ty, scale);
                    if (std::hypot(a.vx, a.vy) > 0.004) a.frameT += 2;
                    return moved;
                };

                // ═══ DOG (0x19540): НАСКОК-ОТХОД (hit-and-run). ⭐ПЕРЕПИСАНО 2026-07-15 по дизасму (было «липнет к игроку+кусает
                //   циклично»). ROM: патруль-ДРЕЙФ (текущая поз ±2кл) → ДЕТЕКТ dist<0x300=3кл БЕЗ LOS («чует сквозь стену», 1974e) →
                //   ПОГОНЯ (быстро к игроку, трек раз в 4 тика) → таймер/касание → ОДИН укус (dist<0x80) + ОТХОД к точке СТАРТА
                //   ($48/$4a=поз при детекте) → достиг старта → новый патруль. homeX/homeY = точка старта наскока. ═══
                if (ec == EC_DOG) {
                    double dcx = std::hypot(a.aimX - a.x, a.aimY - a.y);          // дист до текущей цели движения ($38/$3a)
                    auto newWander = [&]{ a.aimX = a.x + ((int)(enemyRng() & 0x3ff) - 512) / 256.0;   // ZT 197c6: текущая поз ± (rnd&0x3ff−0x200)=±2кл
                                          a.aimY = a.y + ((int)(enemyRng() & 0x3ff) - 512) / 256.0; };
                    if (a.state == 0) {                                          // ПАТРУЛЬ-ДРЕЙФ (медленно, vmax ±0x14)
                        const bool waiting = ztReleaseEffects() && a.timer > 0;
                        if (waiting) --a.timer;
                        if (!waiting && d < 3.0) {                               // ДЕТЕКТ dist<0x300 БЕЗ LOS (ZT 19882)
                            a.state = 1; a.timer = ticks((int)(d * 4.0) + 6);   // $35=(dist>>6)+6 ×enemyTimerScale
                            a.homeX = a.x; a.homeY = a.y;                        // $48/$4a = точка старта наскока (поз при детекте)
                            a.aimX = cam.px; a.aimY = cam.py; break;
                        }
                        const int moved = moveTo(a.aimX, a.aimY, 0.28);                            // дрейф (vmax ±0x14/±0x48)
                        if ((ztReleaseEffects() ? moved <= 10 : dcx < 0.06) || (a.aimX == 0 && a.aimY == 0)) newWander();  // достиг точки → новая ±2кл
                        break;
                    }
                    if (a.state == 1) {                                          // ПОГОНЯ (быстро, трек игрока раз в 4 тика — ZT 19598)
                        const bool release = ztReleaseEffects();
                        const bool expired = --a.timer <= 0;
                        int moved = 0;
                        if (!release || !expired) {
                            if (((release ? a.timer : a.frameT) & 3) == 0) {
                                a.aimX = cam.px; a.aimY = cam.py;
                            }
                            moved = moveTo(a.aimX, a.aimY, 1.0);
                        }
                        a.atkPose = (d < 1.0 || a.timer < (release ? 6 : 5)) ? 1 : 0;
                        if (expired || (release ? moved <= 10 : dcx < 0.06 || d < 0.5)) {
                            a.state = 2; a.aimX = a.homeX; a.aimY = a.homeY;
                            const int type = lvl.cellType(cam.floor, int(cam.px), int(cam.py));
                            const int reach = type >= 2 && type <= 5 ? 256 : 128;
                            if (!offFloor && (release ? distanceToPlayer() < reach : d < 0.5)) {
                                if (release) {
                                    // Robodog uses half the vector from the player to its launch point.
                                    int dx = (units(a.homeX) - units(cam.px)) >> 1;
                                    int dy = (units(a.homeY) - units(cam.py)) >> 1;
                                    damagePlayerAtDistance(650, cam.pitch, cam.px, cam.py,
                                                           cam.px + dx / 256.0, cam.py + dy / 256.0);
                                } else damagePlayer(6, cam.px, cam.py, a.x, a.y);
                                a.fireAnimT = 12; snd::playSfxPolite(0x1b, 0x0F);
                                player().knockVx *= 2.0; player().knockVy *= 2.0;
                            }
                            a.timer = ticks(20);
                        }
                        break;
                    }
                    const int moved = moveTo(a.aimX, a.aimY, 1.0);                                 // state2 ОТХОД к точке старта (±0x48)
                    if (ztReleaseEffects() ? moved <= 10 : dcx < 0.06 || --a.timer <= 0) { a.state = 0; newWander(); }   // достиг старта → патруль
                    break;
                }

                // ═══ HYDACA (0x14c2a): живёт на ПОТОЛКЕ (a.z=1, спрайт a5), ОТЦЕПЛЯЕТСЯ и ПАДАЕТ на пол (a.z→0, БЕЗ стены),
                //   на ПОЛУ (a.z=0, спрайт a0) краулит к игроку и БЫСТРО кусает; обратно на потолок — ТОЛЬКО лезя по СТЕНЕ
                //   (вертик. спрайт a1, animSt=4). НЕ умеет «всплыть» с пола без стены. ZT +0x24 высота / wall-check 0x150de. ═══
                if (ec == EC_HOPPER) {
                    if (a.state == 0) { if (los && d < 9.0) { a.state = 1; a.timer = 40; } else break; }   // ОБНАРУЖЕНИЕ
                    if (d > 16.0 && !los && a.vz == 0.0 && a.state < 3) { a.state = 0; a.vx = a.vy = 0; break; }  // потерял (не в лазании/полёте)
                    // ⭐ЦЕЛЬ = WANDER-точка (ZT re-aim 0x14bb4: aim = игрок + rnd±1кл), НЕ прямо к игроку → КРУЖИТ (укус→отворот→снова).
                    auto hydReaim = [&]{
                        a.aimX = cam.px + ((int)((enemyRng() >> 8) & 0xff) - 0x80) / 128.0;  // ±1 кл (ZT 0x14bfa: (byte−0x80)·2)
                        a.aimY = cam.py + ((int)((enemyRng() >> 8) & 0xff) - 0x80) / 128.0;
                        a.timer = (int)(d * 2.0) + (int)(enemyRng() & 0xf);                  // ZT $35 = dist>>7 + rnd&0xf
                    };
                    if (a.aimX == 0.0 && a.aimY == 0.0) hydReaim();
                    auto hydStep = [&](double vx, double vy){                                // латер. шаг с коллизией (без открытия дверей)
                        double nx = a.x + vx, ny = a.y + vy;
                        if (vx != 0 && !enemyBlockedAt(lvl.cellType(a.floor,(int)nx,(int)a.y), a.floor,(int)nx,(int)a.y, nx-(int)nx, a.y-(int)a.y, false)) a.x = nx;
                        if (vy != 0 && !enemyBlockedAt(lvl.cellType(a.floor,(int)a.x,(int)ny), a.floor,(int)a.x,(int)ny, a.x-(int)a.x, ny-(int)ny, false)) a.y = ny;
                        // ⭐КЛАМП-МАРЖА (ZT 152c8, fall-through КАЖДОГО шага 15246): суб-позиция клампится к 0x20/0xdf,
                        // если соседняя клетка блокирована — Hydaca НЕ вкапывается в стену, порог климба ловится на клампе.
                        int cx0 = (int)std::floor(a.x), cy0 = (int)std::floor(a.y);
                        double fx = a.x - cx0, fy = a.y - cy0;
                        const double LO = 0x20 / 256.0, HI = 0xDF / 256.0;
                        auto blockedN = [&](int bx, int by){ return bx < 0 || by < 0 || bx >= lvl.W || by >= lvl.H ||
                            enemyBlockedAt(lvl.cellType(a.floor, bx, by), a.floor, bx, by, 0.5, 0.5, false); };
                        if (fx < LO && blockedN(cx0 - 1, cy0)) a.x = cx0 + LO;
                        else if (fx > HI && blockedN(cx0 + 1, cy0)) a.x = cx0 + HI;
                        if (fy < LO && blockedN(cx0, cy0 - 1)) a.y = cy0 + LO;
                        else if (fy > HI && blockedN(cx0, cy0 + 1)) a.y = cy0 + HI;
                    };
                    // КРАУЛ к aim БЕЗ R-марджина moveTo (иначе Hydaca стоит в 0.26кл от стены и НЕ доходит до края для климба;
                    // ZT move 15246 — вплотную). Скорость как enemyMove, коллизия по клетке → достаёт до грани стены.
                    auto hydCrawl = [&](double scale){
                        const EMove mv = enemyMove(a.srcType);
                        double vmx = mv.vmax * scale;
                        a.vx = goalStep(a.aimX, a.x, mv.gain, vmx);
                        a.vy = goalStep(a.aimY, a.y, mv.gain, vmx);
                        hydStep(a.vx, a.vy);
                        separateFromPlayer(a, cam, lvl);
                    };
                    // ═══ КЛИМБ (states 3-10 = ZT 3-A): ФИКС. латераль ±0x28 вдоль стены + Z ползёт; стена кончилась → СРЫВ с латер.
                    //   пушем ОТ стены (ZT 15086/…). Проба стены на 0x24 в её сторону (ZT 0x1521e = celltype LUT==1). ═══
                    if (a.state >= 3 && a.state <= 10) {
                        static const double CW = 36.0/256.0, CV = 40.0/256.0;               // 0x24 проба, 0x28 скорость
                        struct HC { double wdx, wdy, lvx, lvy, fvx, fvy; };                  // проба-стены / латераль / срыв
                        static const HC C[8] = {
                            {  0,-CW,  CV,  0,   0, CV}, {  0,-CW, -CV,  0,   0, CV},         // 3,4: N стена → E/W, срыв S
                            {  0, CW,  CV,  0,   0,-CV}, {  0, CW, -CV,  0,   0,-CV},         // 5,6: S стена → E/W, срыв N
                            { CW,  0,   0,-CV, -CV,  0}, { CW,  0,   0, CV, -CV,  0},         // 7,8: E стена → N/S, срыв W
                            {-CW,  0,   0,-CV,  CV,  0}, {-CW,  0,   0, CV,  CV,  0},         // 9,10: W стена → N/S, срыв E
                        };
                        const HC& c = C[a.state - 3];
                        a.patrolDir = (uint8_t)((a.state - 3) / 2);                          // сторона стены N/S/E/W (для анимации)
                        bool wall = hydClimbWall(lvl.cellType(a.floor, (int)std::floor(a.x + c.wdx), (int)std::floor(a.y + c.wdy)));  // ZT 1521e (не диагональ)
                        if (!wall) { a.vx = c.fvx; a.vy = c.fvy; a.vz = -0.0001; a.state = 1; a.frameT += 2; break; }  // стена кончилась → СРЫВ (ZT 15086)
                        hydStep(c.lvx, c.lvy);                                               // ползёт вдоль стены (ZT фикс. ±0x28)
                        a.z += a.vz;                                                         // Z ползёт (ZT $24 += $2e)
                        if (a.vz > 0 && a.z >= 1.0) { a.z = 1.0; a.variant = 1; a.state = 1; a.vz = 0; hydReaim(); }        // долез до ПОТОЛКА → st1 (ZT 15052: $35=0 → re-aim, БЕЗ кулдауна)
                        else if (a.vz < 0 && a.z <= 0.0) { a.z = 0.0; a.variant = 0; a.state = 1; a.vz = 0; hydReaim(); }   // спустился на ПОЛ → st1 (ZT 1507a)
                        a.frameT += 2; break;
                    }
                    // ═══ ПАДЕНИЕ (a.vz != 0, ZT state2 0x14ca6): гравитация + ЛАТЕРАЛЬ (15246 move + ½-декей) ═══
                    if (a.vz != 0.0) {
                        a.z += a.vz; a.vz -= 3.0 / 48.0;                 // гравитация (ZT 0x14ca6: $2e−=3)
                        hydStep(a.vx, a.vy); a.vx *= 0.5; a.vy *= 0.5;   // ЛАТЕРАЛЬ вдоль вектора срыва + затухание ×½ (ZT 14cdc move+asr)
                        if (a.z <= 0.0) {                               // ПРИЗЕМЛЕНИЕ на пол (ZT 14cc2-14cd8)
                            a.z = 0.0; a.vz = 0.0; a.variant = 0;
                            if (a.hp <= 0) { turnIntoCorpse(a, -1); break; }
                            hydReaim();                                 // ⭐ROM: bra 14bb4 = НЕМЕДЛЕННЫЙ re-aim (не таймер 60+rnd — ползла в устаревшую точку)
                        }
                        a.frameT += 2; break;
                    }
                    // ═══ КРАУЛ (state 1): вход в климб у стены (1/8/тик) → wander-краул + укус (пол) / отцеп (потолок) ═══
                    int wallDir = hydacaWallDir(lvl, a.floor, a.x, a.y);      // стена вплотную (0=W,1=E,2=N,3=S); −1 нет
                    // ВХОД В КЛИМБ (ZT 150de/клоны): у стены + 1/8 rng → climb-стейт по (сторона стены, латераль к aim), z-vel rnd(2..5).
                    auto tryClimb = [&]() -> bool {
                        if (wallDir < 0 || (enemyRng() & 0xe0) != 0) return false;   // 1/8 шанс/тик (ZT rng&0xe0==0); БЕЗ fireCd-гейта (в ROM нет)
                        // ⭐АНТИ-УГОЛ (ZT 14d8a/14d92 и клоны): frac ВДОЛЬ стены обязан быть в СРЕДНЕЙ половине клетки
                        // [0x40..0xbf] — в углу (обе frac у края) ни одна ветка не проходит → ROM в углах НЕ лезет (нет петли).
                        { double fx = a.x - std::floor(a.x), fy = a.y - std::floor(a.y);
                          double perp = (wallDir <= 1) ? fy : fx;                    // W/E стена → полоса по Y; N/S → по X
                          if (perp < 0x40 / 256.0 || perp > 0xBF / 256.0) return false; }
                        int st;
                        if      (wallDir == 2) st = (a.aimX > a.x) ? 3 : 4;          // N стена → E(3)/W(4) к aim (ZT 1517e)
                        else if (wallDir == 3) st = (a.aimX > a.x) ? 5 : 6;          // S стена → E/W (ZT 151ce)
                        else if (wallDir == 1) st = (a.aimY > a.y) ? 8 : 7;          // E стена → S(8)/N(7) (ZT 1512e)
                        else                   st = (a.aimY > a.y) ? 10 : 9;         // W стена → S(10)/N(9) (ZT 150de)
                        a.state = st;
                        double vz = (2 + (int)(enemyRng() % 4)) / 48.0;             // z-vel rnd(2..5)
                        a.vz = (a.z < 0.5) ? vz : -vz;                             // пол → ВВЕРХ / потолок → ВНИЗ (ZT знак по $24)
                        return true;
                    };
                    if (tryClimb()) { a.frameT += 2; break; }                        // вошёл в климб → в этот тик НЕ двигаемся (ZT rts)
                    if (a.z > 0.5) {                                     // НА ПОТОЛКЕ
                        a.variant = 1;
                        // ⭐ОТЦЕП ДО движения (ZT 14d38-14d46: state=2 + clr vx/vy/vz, rts — падение строго ВНИЗ в этот тик)
                        if ((enemyRng() & 0x7f) == 0) { a.vx = a.vy = 0; a.vz = -0.0001; a.frameT += 2; break; }
                        hydCrawl(1.0);                                   // потолочный краул = ТА ЖЕ скорость (ZT 14e0a общий код)
                        if (--a.timer <= 0) hydReaim();
                    } else {                                            // НА ПОЛУ
                        a.variant = 0;
                        hydCrawl(1.0);
                        if (d < 0.39 && a.fireCd <= 0) {
                            damagePlayer(6, cam.px, cam.py, a.x, a.y);
                            a.fireCd = ticks(10); a.fireAnimT = 10;
                            snd::playSfx(snd::enemyFireSfx(a.srcType));
                        }
                        if (--a.timer <= 0) hydReaim();
                    }
                    a.frameT += 2;
                    break;
                }

                // ═══ REVENANT (0x1a92a): СЕТОЧНЫЙ ПАТРУЛЬ (идёт ПРЯМО в одном из 8 направлений, на клетке поворачивает —
                //   НЕ движется к игроку!) → при ОБНАРУЖЕНИИ (LOS+радиус) РЫВОК к игроку, контакт-урон. ZT нав 0x1ac76
                //   (8 направлений по state, ±0x10, ре-навигация в центре клетки). Юзер: «идёт по линейной траектории». ═══
                if (ec == EC_RANGED_FAST) {
                    // ZT нав 0x1ac76: 8 направлений (N,NW,W,SW,S,SE,E,NE = вектор ±0x10), ДЕТЕРМИНИРОВАННЫЙ патруль —
                    // идёт ПРЯМО пока в центре клетки не упрётся, тогда поворот на СЛЕД. направление (state+1 mod 8), НЕ случайно.
                    static const int RDX[8] = { 0,-1,-1,-1, 0, 1, 1, 1}, RDY[8] = {-1,-1, 0, 1, 1, 1, 0,-1};
                    if (a.state == 0) {                                  // ПАТРУЛЬ
                        // ЗТ детект: dist ≤ 0x12c=1.17кл НАПРЯМУЮ (0x1ac68) ИЛИ ≤ 0x180=1.5кл + LOS (look-ahead 0x1ad72).
                        // Было 2.6кл «по просьбе» → юзер: «несётся втупую издалека» → возвращено к дизасм-значениям.
                        if (d < 1.17 || (los && d < 1.5)) {              // ДЕТЕКТ (проксимити, ZT 0x1ac68/0x1ad72)
                            snd::playSfx(0x71); a.state = 1;
                            // ⭐ПАК-АЛЕРТ (ZT 0x1ab6c): детект ОДНОГО будит ВСЕХ Revenant'ов в 4кл (0x400) → в бой (тот же игрок).
                            // Триггер = ДЕТЕКТ, НЕ попадание: подстреленного издалека (hHit) группа не слышит — можно снять по одному.
                            for (Actor& o : actors()) {
                                if (&o == &a || !o.active || o.think != AT_ENEMY || o.srcType != 0x66 || o.floor != a.floor || o.state >= 8) continue;
                                if (gameDist(o.x - a.x, o.y - a.y) <= 4.0) o.state = 1;  // → revEngage в их think
                            }
                        }
                        else {
                            if (ztReleaseEffects()) {
                                const int dir = a.patrolDir & 7;
                                const double stride = 16.0 / 256 * enemySpeedScale();
                                const double dx = stride * RDX[dir], dy = stride * RDY[dir];
                                const int cx = int(a.x), cy = int(a.y);
                                const bool center = (units(a.x) & 255) == 128 && (units(a.y) & 255) == 128;
                                // Keep the crossing check for off-center saves and closing doors.
                                const int x = center ? cx + RDX[dir] : int(a.x + dx);
                                const int y = center ? cy + RDY[dir] : int(a.y + dy);
                                if (lvl.cellIndex(a.floor, x, y) < 0 ||
                                    enemyBlockedAt(lvl.cellType(a.floor, x, y), a.floor, x, y, .5, .5)) {
                                    a.patrolDir = (dir + 1) & 7;
                                    a.vx = a.vy = 0;
                                } else {
                                    a.x += dx; a.y += dy;
                                    a.vx = 2 * dx; a.vy = 2 * dy;
                                    a.frameT += 2;
                                }
                                break;
                            }
                            double tdx = a.aimX - a.x, tdy = a.aimY - a.y;
                            if ((a.aimX == 0 && a.aimY == 0) || std::hypot(tdx, tdy) < 0.15) {  // достиг клетки → ре-навигация
                                int cx = (int)a.x, cy = (int)a.y;
                                auto walk = [&](int dir){ int tx = cx + RDX[dir], ty = cy + RDY[dir];
                                    uint8_t wct = lvl.cellType(a.floor, tx, ty);
                                    if (cellBlockedAt(wct, 0.5, 0.5)) return false;
                                    if (cellIsDoor(wct) && enemyBlockedAt(wct, a.floor, tx, ty, 0.5, 0.5)) return false;
                                    return true; };
                                int nd = -1;                              // ZT 0x1acfa: продолжай ПРЯМО (patrolDir); упор → поворот +1 mod 8 до проходимого
                                for (int k = 0; k < 8; k++) { int dir = (a.patrolDir + k) & 7; if (walk(dir)) { nd = dir; break; } }
                                if (nd < 0) { a.aimX = a.x; a.aimY = a.y; a.timer = 10; }       // заперт — стоит
                                else { a.patrolDir = (uint8_t)nd; a.aimX = (cx + RDX[nd]) + 0.5; a.aimY = (cy + RDY[nd]) + 0.5; }
                            }
                            moveTo(a.aimX, a.aimY, 0.30);                // медленно ПО ПРЯМОЙ к клетке (линейная траектория)
                            break;
                        }
                    }
                    // ═══ COMBAT (ZT states 8/9): НЕ прямой бег к игроку! engage 1abe0 → рывок к AIM-точке (игрок+упреждение+
                    //   разброс ±1кл), контакт-урон в approach; в aim-окне ОДИН выстрел. Цикл: рывок→прицел→выстрел→ре-engage.
                    //   ⚠ Раз вступил в бой — БОЛЬШЕ НЕ ВОЗВРАЩАЕТСЯ в патруль (ZT: state≥8 не сбрасывается, только смерть/стаггер) →
                    //   держится aggro (виден на радаре), преследует относ. неотвязно (робот). Прежний disengage d>4 = НЕфейтфул, снят. ═══
                    // engage/re-engage (ZT 0x1abe0): новая AIM = игрок + упреждение(скорость) + rnd±0x100(±1кл); state 8, timer=(dist>>7)+rnd&0xf
                    auto revEngage = [&]{
                        uint32_t r1 = enemyRng(), r2 = enemyRng();
                        double ox = ((int)((r1 >> 9) & 0x1ff) - 256) / 256.0;   // ±1 кл (ZT 0x1ac20: &0x1ff −0x100)
                        double oy = ((int)((r2 >> 9) & 0x1ff) - 256) / 256.0;
                        a.aimX = cam.px + pvx * 4.0 + ox;                       // + скорость игрока (упреждение, ZT +$2a/$2c)
                        a.aimY = cam.py + pvy * 4.0 + oy;
                        a.state = 8; a.timer = (int)(d * 2.0) + (int)(enemyRng() & 0xf);  // ZT dist>>7 = d·2(кл) + rnd 0..15
                    };
                    if (a.state == 1) revEngage();                       // только что обнаружен (патруль→бой) → первый engage
                    const int moved = moveTo(a.aimX, a.aimY, 1.0);                          // РЫВОК к AIM-точке (±0x40, ZT 0x1a9aa/0x1a9b0), НЕ к игроку
                    if (a.state == 8) {
                        const bool release = ztReleaseEffects();
                        const bool arrived = release ? moved <= 4 : std::hypot(a.aimX - a.x, a.aimY - a.y) < 0.15;
                        const bool finished = arrived || --a.timer <= 0;
                        if (!offFloor && (!release || !finished) && (release ? distanceToPlayer() <= 64 : d < 0.25)) {
                            if (release) hitPlayer(900);
                            else damagePlayer(2, cam.px, cam.py, a.x, a.y);
                            snd::playSfxPolite(0x1b, 0x0F);
                        }
                        if (!finished) break;
                        a.state = 9; a.timer = 10; a.fireAnimT = 0;
                        if (!release) break;
                    }
                    {
                        int t = --a.timer;                                // 9,8,...,0
                        if (t == 6) {                                     // ZT $35==6 → ВЫСТРЕЛ (hitscan лазер)
                            a.fireAnimT = 12;
                            if (los) {
                                if (ztReleaseEffects()) {
                                    const int distance = 2 * distanceToPlayer();
                                    const bool miss = ztRangedMiss(cam.pitch, lvl.env(a.floor));
                                    if (!miss && distance < 1024) hitPlayer(distance);
                                    if (miss || distance < 1024) snd::playSfxPolite(0x1e, 0);
                                } else {
                                    if (!enemyShotMiss(lvl.env(a.floor)) && d < 2.0)
                                        damagePlayer(std::max(1, 16 - int(d * 8)), cam.px, cam.py, a.x, a.y);
                                    snd::playSfxPolite(0x1e, 0);
                                }
                            }
                        } else if (t == 5 || t == 4) snd::playSfxPolite(0x1e, 0);  // ZT $35==5/4 → заряд-звук 0x1e
                        if (t <= 0) revEngage();                          // aim-окно кончилось → ре-engage (новый рывок к новой aim)
                    }
                    break;
                }

                // ═══ ОБЩАЯ aim-wander (дальние/гренадёр/Imp/боссы) ═══
                bool melee = (ec == EC_MELEE || ec == EC_HOPPER);
                auto reaim = [&]() {                                     // ZT 0x18334: прицел = игрок + (упреждение) + rnd
                    // FH-SF (0x69, ZT 0x19aa2): игрок ДАЛЕКО (dist≥4кл=0x400) → идёт ПРЯМО к нему (aim=игрок, без wander),
                    // $35=0xf (длинный advance) — агрессивное сближение; близко → обычный wander+упреждение.
                    if (a.srcType == 0x69 && d >= 4.0) {
                        a.aimX = cam.px; a.aimY = cam.py; a.state = 1; a.timer = 15; return;
                    }
                    bool boss3 = (a.srcType == 0x6A);                    // Boss3 (ZT 0x1a3cc): aim=игрок+rnd±0x80 (±0.5кл) БЕЗ упреждения — точный чардж в упор
                    uint32_t r1 = enemyRng(), r2 = enemyRng();
                    double mag = (melee || boss3) ? 0.5 : 1.0;          // Imp/Hydaca/Boss3 ±0.5кл; прочие дальние/боссы ±1кл
                    double offx = ((int)((r1 >> 9) & 0x1ff) - 256) / 256.0 * mag;
                    double offy = ((int)((r2 >> 9) & 0x1ff) - 256) / 256.0 * mag;
                    // ⭐УПРЕЖДЕНИЕ per-enemy (2026-07-15 сверка; было унифицир. pvx*6 вперёд для ВСЕХ дальних/боссов = перелёт+неверный знак):
                    //   FH 0x2A: +1×vel вперёд (ZT 18388 add $2a). Sgt 0x29 / FH-SF 0x69: ПЕРПЕНДИКУЛЯР ½vel (перехват стрейфа,
                    //   ∓vy/2,±vx/2 знак по $3e&1; FH-SF +½vel вперёд) (ZT 1b0f4/19af4). Boss1 0x67 / Boss2 0x6B: −1×vel — АНТИ-упреждение,
                    //   целит ПОЗАДИ движения (ZT 190f4/018c6e sub $2a). Boss3 0x6A / Imp 0x2B: без упреждения (только rnd).
                    double lx = 0, ly = 0;
                    int sgn = (a.variant & 1) ? 1 : -1;                  // знак перпендикуляра по $3e&1 (btst#0)
                    switch (a.srcType) {
                        case 0x2A: lx = pvx; ly = pvy; break;                                       // FH: +1× вперёд
                        case 0x29: lx = -pvy * 0.5 * sgn; ly = pvx * 0.5 * sgn; break;              // Sgt: перпендикуляр ½
                        case 0x69: lx = -pvy * 0.5 * sgn + pvx * 0.5; ly = pvx * 0.5 * sgn + pvy * 0.5; break;  // FH-SF: перп ½ + ½ вперёд
                        case 0x67: case 0x6B: lx = -pvx; ly = -pvy; break;                          // Boss1/Boss2: −1× (анти-упреждение)
                        default: break;                                                            // Boss3/Imp: без упреждения
                    }
                    a.aimX = cam.px + lx + offx;
                    a.aimY = cam.py + ly + offy;
                    // advance-таймер ПО ДИСТАНЦИИ (ZT 0x18334 `$35 = dist>>6 + rnd`): чем ДАЛЬШЕ враг, тем дольше
                    // наступает между перецеливаниями; вблизи — чаще. dist>>6 = distКл·4; боссы dist>>7 = distКл·2.
                    // ⚠rnd-МАСКА РАЗНАЯ (2026-07-15 сверка): FH 0x2A / Sgt 0x29 = rnd&0x1f (0..31); Imp 0x2B (188c6) /
                    // FH-SF 0x69 (19ac8) / боссы = rnd&0xf (0..15). Было унифицировано 0x1f для всех не-боссов (Imp/FH-SF вдвое шире).
                    int base, rmax;
                    if (ec == EC_BOSS_MELEE || ec == EC_BOSS_PROJ) { base = (int)(d * 2.0); rmax = 16; }   // ZT dist>>7 + rnd&0xf
                    else { base = (int)(d * 4.0); rmax = (a.srcType == 0x2A || a.srcType == 0x29) ? 32 : 16; }   // FH/Sgt 0x1f; Imp/FH-SF 0xf
                    // ⭐БЕЗ минимума (был кламп ticks(6) — отсебятина): ROM $35=(dist>>6)+rnd, вблизи 0..15 —
                    // атаки чаще; ноль (1/16 в упор) → subq/beq-обёртка = 256 тиков «замер» (ROM-глюк, повторяем).
                    int t35 = base + (int)(enemyRng() % rmax);
                    a.state = 1; a.timer = ticks(t35 == 0 ? 256 : t35);   // ×enemyTimerScale
                };
                // ⭐ГУМАНОИДЫ/БОССЫ: ГЕЙТА ОБНАРУЖЕНИЯ В ROM НЕТ (2026-07-17, спавнер a08e: при спавне из грида
                // $38/$3a=позиция ИГРОКА, $6=$FF119C → охота с ПЕРВОГО тика; FH state0 183aa идёт к цели БЕЗ LOS).
                // LOS/стелс-пороги гейтят ТОЛЬКО выстрел (18452/1a626). Порт-гейт «los && d<8» держал врагов
                // столбами во время боя (напр. вокруг Boss3) — в оригинале все заспавненные сходятся к игроку.
                if (a.state == 0) {
                    // $9B24/$A0C2 already supplied a goal and a 20-tick advance.
                    if (ztReleaseEffects() && a.timer > 0) a.state = 1;
                    else reaim();
                }
                if (!ztReleaseEffects() && d > 14.0 && !los) { a.vx = a.vy = 0; break; }       // дальний след (аналог far-cull 0xA00): замер, не сброс
                // Revenant («робот», ZT 0x1ac68): ВДАЛИ (d>1.2кл = 0x12c) крадётся МЕДЛЕННО (шаг ±0x10), рывок ±0x40
                //   только ВБЛИЗИ → «не несётся издали, атакует только когда близко» (юзер verif. трейсом).
                double mscale = (ec == EC_RANGED_FAST && d > 1.2) ? 0.25 : 1.0;
                // ⭐IMP ВЫПАД-ТЕЛЕГРАФ (ZT 1887a/18992): state1(advance) → state2 = 10 тиков ЗАМЕР в позе выпада
                // (a2), удар ОДИН на суб-тике 5 если d<0x64=0.39кл (X=0x100 → 12 HP, звук 0x94) → re-aim.
                bool impLunge = (ec == EC_MELEE && a.state == 2);
                const int moved = moveTo(a.aimX, a.aimY, mscale);                          // ⭐ПОБАЙТНО (18920/183aa): движение идёт И в окне атаки (Imp в выпаде ДВИЖЕТСЯ — 1887a state1 общий move)
                if (walkService && a.hp > 0 && a.state == 1 && a.timer > 1 && shouldEvict()) {
                    evictEnemy(lvl, a);
                    break;
                }
                bool bossCls = (ec == EC_BOSS_PROJ || ec == EC_BOSS_MELEE);
                if (ztReleaseEffects() && bossCls) {
                    if (advanceBoss(a, lvl, cam, moved, releasedThisTick)) reaim();
                    break;
                }
                if (!offFloor && impLunge && a.timer == ticks(5) && (ztReleaseEffects() ? distanceToPlayer() < 100 : d < 0.39)) {       // удар на середине выпада (ZT $35==5)
                    if (ztReleaseEffects()) hitPlayer(256);
                    else damagePlayer(12, cam.px, cam.py, a.x, a.y);
                    snd::playSfx(0x94);
                }
                if (--a.timer <= 0) {                                    // state1 advance → state2 fire-окно → reaim
                    if (a.state == 1) {
                        a.state = 2; a.timer = ticks(10);
                        if (ztReleaseEffects() && ec == EC_GRENADIER) {
                            // $1B298 / $19C48 choose once on entry, then count 10 down to 9.
                            const int mask = a.srcType == 0x29 ? 7 : 15;
                            // German $19C30 checks the episode after consuming the attack roll.
                            a.atkPose = ((enemyRng() >> 16) & mask) == 0 &&
                                        (!germanEnemies() || lvl.area == 1) && d >= 1.0 && los;
                            --a.timer;
                        }
                    }
                    else reaim();
                }
                // ⭐ГУМАНОИДЫ FH/Sgt/FH-SF — СТРЕЛЬБА НА СУБ-ТИКАХ ОКНА (побайтный аудит 2026-07-21, ROM 18420-184e2):
                // t5 = выстрел (LOS-fail → НЕМЕДЛЕННЫЙ reaim — не палят в стену до конца окна!); ролл-промах ЗВУЧИТ;
                // d≥4кл — тихий; t4/t3 = звуки очереди 0x68+0x97 (18442). Период атаки = advance(dist·4+rnd)+10 =
                // ДИСТАНС-ЗАВИСИМЫЙ (вблизи чаще). Заменяет fireCd=55-фикс (то было осознанным упрощением — снято).
                if ((ec == EC_RANGED || ec == EC_GRENADIER) && a.state == 2) {
                    int t = a.timer;
                    if (ztReleaseEffects() && ec == EC_GRENADIER && a.atkPose) {
                        if (!offFloor && t == ticks(4)) {
                            snd::playSfxPolite(0x1b, 0x0F);
                            if (Actor* grenade = throwSoldierGrenade(a, cam))
                                releasedThisTick.set(grenade - v.data());
                            a.fireAnimT = 12;
                        }
                    } else if (t == ticks(5)) {
                        if (!los) reaim();                               // ZT 1846a: bne 18334
                        else {
                            const bool cm = ztReleaseEffects() ? ztRangedMiss(cam.pitch, lvl.env(a.floor))
                                                               : enemyShotMiss(lvl.env(a.floor));
                            const int distance = distanceToPlayer();
                            int gmask = (a.srcType == 0x29) ? 7 : 15;    // шанс гранаты Sgt 1/8, FH-SF 1/16
                            if (!ztReleaseEffects() && ec == EC_GRENADIER && d >= 1.0 && (enemyRng() & gmask) == 0) {
                                spawnGrenade(a.x, a.y, a.floor, rx, ry, 1, 1.0, true);
                                a.fireAnimT = 12; a.atkPose = 1; snd::playSfxPolite(0x1b, 0x0F);
                            } else if (ztReleaseEffects() ? distance < 1024 : d < 4.0) {
                                if (!cm) {
                                    if (ztReleaseEffects()) hitPlayer(distance);
                                    else damagePlayer(zdamage(d), cam.px, cam.py, a.x, a.y);
                                }
                                a.fireAnimT = 12; a.atkPose = 0;
                                snd::playSfx(0x68); snd::playSfx(0x97);  // выстрел (и промах звучит — ZT 184ce)
                            }
                        }
                    } else if ((t == ticks(4) || t == ticks(3)) && !a.atkPose) {   // очередь: звуки 2-го/3-го выстрела (граната → без очереди, ROM state5)
                        snd::playSfx(0x68); snd::playSfx(0x97);
                    }
                }
                // Other releases retain their previous attack rules.
                if (!ztReleaseEffects() && bossCls && a.state == 2 && los) {
                    int t = a.timer;                                     // 10..0 (суб-тик fire-окна)
                    bool bmiss = enemyShotMiss(lvl.env(a.floor));
                    if (ec == EC_BOSS_PROJ) {                            // Boss1: ОДИН снаряд на $35==5 (ZT 19250)
                        if (t == 5 && d < 12.0) {
                            double sa = ((int)(enemyRng() & 7) - 4) * (6.283185307 / 512.0);
                            double cs = std::cos(sa), sn = std::sin(sa);
                            Actor& shot = allocActor();
                            shot.think = AT_ENEMY_SHOT; shot.state = 1; shot.floor = a.floor;
                            shot.x = a.x; shot.y = a.y; shot.z = 8;
                            shot.vx = (ux * cs - uy * sn) * 0.25 * simDt();
                            shot.vy = (ux * sn + uy * cs) * 0.25 * simDt();
                            shot.tile = A_SPARK_SEQ[0]; shot.timer = 80;
                            shot.vz = int(enemyRng() & 7) - 4;
                            a.fireAnimT = 12; a.atkPose = 1; snd::playSfx(snd::enemyFireSfx(a.srcType)); }  // atkPose=1 → выстрел-вспышка a2
                    } else if (a.srcType == 0x6B) {                      // Boss2: ЗАЛП до 3 hitscan (тики 6/5/4), d0=0x1f4→9 (ZT 018db4)
                        if ((t == 6 || t == 5 || t == 4) && d < 4.0) { if (!bmiss) damagePlayer(9, cam.px, cam.py, a.x, a.y); a.fireAnimT = 12; a.atkPose = 1; snd::playSfx(snd::enemyFireSfx(a.srcType)); }  // atkPose=1 → удар a6
                    } else {
                        if (t == 5) {
                            bool melee3 = (a.hp < 20) && (enemyRng() & 0x80) && d < 0.5;
                            if (melee3) { if (!bmiss) damagePlayer(12, cam.px, cam.py, a.x, a.y); a.fireAnimT = 12; a.atkPose = 0; snd::playSfxPolite(0x1b, 0x0F); }   // ближний a2
                            else if (d < 4.0) { if (!bmiss) damagePlayer(9, cam.px, cam.py, a.x, a.y); a.fireAnimT = 12; a.atkPose = 1; snd::playSfxPolite(0x1e, 0); }   // hitscan a4 (промах/выстрел 0x1E)
                        }
                    }
                }
                if (!ztReleaseEffects() && a.fireCd <= 0 && los) {
                    bool crouchMiss = enemyShotMiss(lvl.env(a.floor));  // стелс-гейт ZT: присед+тьма снижают шанс попадания
                    int fa0 = a.fireAnimT;                       // для детекции «только что выстрелил» (fireAnimT→12)
                    switch (ec) {
                        // EC_MELEE (Imp): удар ПЕРЕНЕСЁН в выпад-телеграф state2 выше (ZT 18992: один удар на суб-тике 5,
                        // НЕ контакт-по-кулдауну — Imp сперва ЗАМИРАЕТ в позе выпада на 10 тиков = юзер видит замах).
                        case EC_RANGED_FAST:                             // Revenant: контакт-рывок ≤1.6кл (ZT engage 0x12c)
                            if (d < 1.6 && !crouchMiss) { damagePlayer(zdamage(d), cam.px, cam.py, a.x, a.y); a.fireAnimT = 12; a.fireCd = ticks(30); } break;
                        // EC_RANGED (FH) / EC_GRENADIER (Sgt/FH-SF): атака ПЕРЕНЕСЕНА на суб-тики окна state2 выше
                        // (побайтный аудит 2026-07-21: ROM-цикл дистанс-зависимый, выстрел t5 + очередь t4/t3, БЕЗ fireCd).
                        // EC_BOSS_PROJ/EC_BOSS_MELEE: атака ПЕРЕНЕСЕНА в fire-окно (state2 суб-тики) выше — залп-серия, не одиночный fireCd.
                        default: break;
                    }
                    if (a.fireAnimT > fa0 && a.floor == cam.floor &&        // ВРАГ ТОЛЬКО ЧТО ВЫСТРЕЛИЛ/УДАРИЛ → звук атаки врага
                        (ec == EC_RANGED_FAST || ec == EC_BOSS_PROJ || ec == EC_BOSS_MELEE))  // FH(RANGED)/FH-SF/Sgt(GRENADIER) hitscan МОЛЧИТ (был только 0x68+0x97 на попадании); граната-бросок звучит выше
                        snd::playSfx(snd::enemyFireSfx(a.srcType));
                }
                break;
            }
            case AT_ENEMY_SHOT: {                        // снаряд врага (Boss1 прямой / FH-SF граната): летит → урон / искра
                if (ztReleaseEffects() && a.state != 2) {
                    if (!releasedThisTick[&a - v.data()]) moveSpaceShot(a, lvl, cam);
                    break;
                }
                // Boss1-снаряд (state 1) ЛЕТИТ ПО ПРЯМОЙ: ZT 0x15f6e не пересчитывает скорость $2a/$2c (задана при
                // спавне) — «самонаведение» было ошибкой разбора; снаряд УКЛОНЯЕМ. state 2 = граната FH-SF (дуга).
                if (a.state == 2) {                                     // ГРАНАТА (FH-SF): дуга — z вверх + гравитация
                    a.z += a.vz; a.vz -= 0.004; if (a.z < 0) a.z = 0;
                } else {                                                // Boss1-снаряд: Z-дрейф ±0x1c (ROM 15f6e 15f72-15f90)
                    a.z += a.vz; if (a.z > 28.0) a.z = 28.0; else if (a.z < -28.0) a.z = -28.0;
                }
                if (a.floor == cam.floor && gameDist(cam.px - a.x, cam.py - a.y) < 0.25) {    // достал игрока (октаг. ≤0x40=0.25кл, ZT 15fda; было 0.5 = вдвое толще)
                    // ⭐ВЕРТИКАЛЬНЫЙ ДОЖ (ROM 15ff4-16012): низкий снаряд (Z<−8) ПЕРЕПРЫГИВАЕШЬ (питч>0=прыжок);
                    // высокий (Z>+8) ПОДНЫРИВАЕШЬ (питч<0=присед); Z∈[−8,+8] или стойка (питч≈0) → попадание всегда.
                    bool dodged = (a.state != 2) &&
                                  ((a.z < -8.0 && cam.pitch > 8.0) || (a.z > 8.0 && cam.pitch < -8.0));
                    if (!dodged) { damagePlayer(9, cam.px, cam.py, a.x, a.y); a.active = false; break; }  // попал → урон 9 + ранение 0x68
                    // увернулся — снаряд летит дальше (не гасим, пролетит мимо/в стену)
                }
                double nx = a.x + a.vx, ny = a.y + a.vy;
                int cx = (int)nx, cy = (int)ny;
                uint8_t sct = (cx >= 0 && cy >= 0 && cx < lvl.W && cy < lvl.H) ? lvl.cellType(a.floor, cx, cy) : 1;
                if (cx < 0 || cy < 0 || cx >= lvl.W || cy >= lvl.H ||
                    cellBlockedAt(sct, nx - cx, ny - cy) || cellIsDoor(sct) || --a.timer <= 0) {  // дверь тоже останавливает
                    spawnSparkA(a.x, a.y, a.floor); a.active = false;
                } else { a.x = nx; a.y = ny; }
                break;
            }
            case AT_CORPSE: {                            // труп СКОЛЬЗИТ от смертельного отлёта, затухает, упирается в стены
                ++a.frameT;                                          // тик анимации трупа (FH мерцает по LUT, Hydaca «ножки» RNG)
                // ⭐ЭВИКЦИЯ ТРУПА (ROM 16094→14454: даль ≥10 кл → труп-celltype (+0x47) штампуется в грид, актёр free):
                // порт-эквивалент — труп переезжает в СТАТИК-мир (лежит на месте гибели, застывший кадр; пул свободен).
                // Вблизи труп остаётся актёром — дёргается/простреливается/пинается, как в ROM до эвикции.
                if (ztReleaseEffects()) {
                    // $186B8 / $19FD2: damp toward zero BEFORE moving the corpse.
                    a.vx = (units(a.vx) / 2) / 256.;
                    a.vy = (units(a.vy) / 2) / 256.;
                    if (a.vx || a.vy) {
                        slideEnemy(lvl, a, a.vx, a.vy, !a.burned && a.srcType == 0x68);
                        separateFromPlayer(a, cam, lvl);
                    }
                    if ((a.floor != cam.floor && (servicePhase & 3) == 0) ||
                        playerDistance(cam.px, cam.py, a.x, a.y) >= 0x600) {
                        evictCorpse(lvl, a);
                        break;
                    }
                } else if (((s_evTick + unsigned(&a - v.data())) & 7) == 0 &&
                           gameDist(a.x - cam.px, a.y - cam.py) >= evictDist) {
                    staticActors().push_back(a);
                    a.active = false; break;
                } else if (a.timer > 0 && std::abs(a.vx) + std::abs(a.vy) > 0.004) {
                    double nx = a.x + a.vx, ny = a.y + a.vy;
                    if (!enemyBlockedAt(lvl.cellType(a.floor, (int)nx, (int)a.y), a.floor, (int)nx, (int)a.y, nx - (int)nx, a.y - (int)a.y)) a.x = nx;
                    if (!enemyBlockedAt(lvl.cellType(a.floor, (int)a.x, (int)ny), a.floor, (int)a.x, (int)ny, a.x - (int)a.x, ny - (int)ny)) a.y = ny;
                    a.vx *= 0.5; a.vy *= 0.5; --a.timer;
                }
                // ⭐ТРУП В ЗАКРЫВШЕЙСЯ ДВЕРИ [VERIFIED 160e8/1628a, 2026-07-28]: corpse-think раз в 4 тика
                // проверяет клетку под собой; открытая дверь = клетка 0x2D/2E (не триггерит), но когда дверь
                // ДОЗАКРЫЛАСЬ (b43c вернул исходный cellID → celltype снова 6/7/0x83/0x84) — труп ВЫТАЛКИВАЕТСЯ
                // из створки: суб-координата поперёк двери клампится к 0x40/0xC0 (=0.25/0.75), звук 0x36
                // («шлепок», PCM type2, d740 = слышен на этаже игрока).
                if (((s_evTick + (uint32_t)(&a - v.data())) & 3) == 0) {
                    int dcx = (int)a.x, dcy = (int)a.y;
                    if (dcx >= 0 && dcy >= 0 && dcx < lvl.W && dcy < lvl.H) {
                        uint8_t dct = lvl.cellType(a.floor, dcx, dcy);
                        bool horiz = (dct == 6 || dct == 0x83), vert = (dct == 7 || dct == 0x84);
                        if ((horiz || vert) && doorOpen(a.floor, dcx, dcy) < 1e-3) {   // дверь ЗАКРЫТА (иначе клетка «открытая створка»)
                            double sub = horiz ? (a.y - dcy) : (a.x - dcx);
                            double ns = sub;
                            if (sub < 0.5) { if (sub > 0.25) ns = 0.25; }              // 16160/16186: кламп 0x40
                            else           { if (sub < 0.75) ns = 0.75; }              // кламп 0xC0
                            if (ns != sub) {
                                if (horiz) a.y = dcy + ns; else a.x = dcx + ns;
                                if (a.floor == cam.floor) snd::playSfx(0x36);          // 1628a: d740 (этаж игрока)
                            }
                        }
                    }
                }
                break;
            }
            default: break;
        }
        // Publish the opening before the next actor moves. $B35C tests
        // occupancy after movement, even on the last tick of closing.
        if (wasEnemy && (a.think == AT_CORPSE || (!a.active && a.hp <= 0))) enemyDied = true;
        if (ztReleaseEffects()) updateEnemyDoor(lvl, a, cam.floor);
    }

    // ОБСЛУЖИВАНИЕ СТАТИК-МИРА: огни мерцают (frameT) и гаснут от пены (fireCd); трупы застывшие (кадр не тикает).
    for (Actor& sa : staticActors()) if (sa.active && sa.think == AT_FIRE) {
        ++sa.frameT;
        if (sa.fireCd > 0 && --sa.fireCd <= 0) sa.active = false;   // затухание после пены
    }

    // ОЧЕРЕДЬ СПРАЙТОВ: каждый актёр (пул + статик-мир) → билборд в worldFx (drawDecorBillboards, z-тест по стенам).
    auto& fx = worldFx(); fx.clear();
    // $1BB6A increments walk phase only for actors admitted to the render
    // heap. The main loop applies this tick's camera bob after updateActors.
    Camera spriteEye = cam;
    if (ztReleaseEffects()) {
        rcTickWalkingView(spriteEye);
        spriteEye = rcWalkingView(spriteEye);
        if (faCamBack()) rcOffsetEye(spriteEye);
    }
    for (auto& camera : alarmCams()) {
        if (camera.destructionPhase >= AlarmCam::destructionEnd) continue;
        const int phase = camera.destructionPhase++;
        if (camera.floor != cam.floor) continue;
        // $15DD0: Z starts at 16 and loses 0, 1, 2, ... units on successive ticks.
        const int z = 16 - phase * (phase - 1) / 2;
        WorldFx fireball{camera.x + 0.5, camera.y + 0.5, camera.floor, A_EXPL_TILE, 0, 0, 0};
        fireball.zlift = (z + 32) / 64.0f;
        // $15DFC: height = depth >> (phase / 2). The shared fireball renderer starts at 2 * depth.
        fireball.explosionShift = 1 + phase / 2;
        fireball.variant = (ztReleaseEffects() ? decorFrame() : s_evTick) & 1;
        fx.push_back(fireball);
    }
    // ⭐СТАТУИ СПЯЩИХ МАРКЕРОВ (ROM 9a6a: клетка спящего врага рендерится СТАТИЧНЫМ биллбордом врага
    // через 1131e — враги НЕ «появляются из ниоткуда»; оживают при dist<0x800=8 кл, эвикция обратно 10).
    // Стоячая поза 0 фронтом к камере; вариант/потолок — той же формулой, что даст будущий спавн.
    // Не добавляем дальние маркеры: стеновой проход и обычный декор отсекают тот же квадрат drawDist.
    // Иначе на больших BZT-картах в очередь/сортировку попадал ВЕСЬ этаж (до 193 статуй), хотя эти
    // объекты не могут попасть в кадр. Это давало именно визуальные фризы при движении, не меняя AI.
    const int markerDrawDist = (faDrawDist() > 0) ? faDrawDist() : drawDistForEnv(lvl.env(cam.floor));
    const int markerCamX = (int)cam.px, markerCamY = (int)cam.py;
    for (auto& m : pendingSpawns()) {
        if (m.floor != cam.floor) continue;
        if (std::abs(m.x - markerCamX) > markerDrawDist || std::abs(m.y - markerCamY) > markerDrawDist) continue;
        const uint8_t ct = enemySpawnType(m.ct ? m.ct : lvl.cellType(m.floor, m.x, m.y));
        // BZT имеет другие ID Man/GrenMan (08/09/27); единственный источник истины — таблица графических слотов.
        int slot = enemyGfxSlot(ct);
        if (slot < 0 || slot >= 16 || !g_enemyAnim[slot].ok) continue;
        EnemyAnimSet& A = g_enemyAnim[slot];
        double mx = m.x + 0.5, my = m.y + 0.5;
        uint8_t variant = 0; double z = 0.0;
        if (ct == 0x65) { bool onCeil = ((m.x * 5 + m.y * 3) & 1); z = onCeil ? 1.0 : 0.0; variant = onCeil ? 1 : 0; }
        else if (ct == 0x2A) variant = (uint8_t)((m.x * 5 + m.y * 3) & 1);
        uint8_t dir = (uint8_t)enemyDirIndex(cam.px - mx, cam.py - my, cam.px - mx, cam.py - my, A.directions(0));  // «идёт» на камеру = фронт
        fx.push_back({mx, my, cam.floor, 0, (int8_t)-8, 16, 7, slot, 0, false, (float)z, dir,
                      (uint8_t)(!juneEnemies() && ct == 0x65 && variant ? 5 : 0), variant});
        fx.back().mapMarker = true;
    }
    for (int pass = 0; pass < 2; ++pass)
    for (Actor& a : (pass ? staticActors() : v)) {       // non-const: walkFrame аккумулирует walkAcc (ROM $3c)
        if (!a.active) continue;
        if (ztReleaseEffects()) {
            unsigned slot = static_cast<unsigned>(&a - (pass ? staticActors() : v).data());
            if (queueZtEffect(a, decorFrame(), slot, fx)) continue;
            if (a.think == AT_CORPSE && a.burned) {
                WorldFx remains{a.x, a.y, a.floor, 0, 0, 0, 0};
                remains.sprId = 0;
                remains.burned = true;
                remains.mapMarker = pass != 0;
                remains.zlift = static_cast<float>(a.z);
                remains.efr = pass ? 2 : (((decorFrame() + slot) >> 2) & 1) + 3 * (a.state & 1);
                fx.push_back(remains);
                continue;
            }
        }
        switch (a.think) {
            case AT_BULLET:
            case AT_EXPLOSION: {
                a.timer = std::max(0, a.timer);  // A projectile may have detonated after its think this tick.
                WorldFx blast{a.x, a.y, a.floor, A_EXPL_TILE, 0, 0, 0};
                blast.explosionShift = a.think == AT_BULLET ? 2 : A_EXPL_SCALE_SHIFTS[a.timer];
                blast.zlift = static_cast<float>(a.z);
                blast.variant = (ztReleaseEffects() ? decorFrame() : s_evTick) & 1;
                fx.push_back(blast);
                break;
            }
            case AT_DEATH: {
                int t = a.timer, sz = (t < 2) ? (4 + t * 4) : (12 - (t - 2) * 2); if (sz < 2) sz = 2;
                int c = (int)(8 - a.z * 16);               // ВЫСОТА очага: z=0 пол (низ экрана) … z=0.5 ур.глаз (горизонт)
                fx.push_back({a.x, a.y, a.floor, a.tile, (int8_t)(c - sz/2), (uint8_t)sz, (uint8_t)sz}); break; }
            case AT_SPARK: { uint8_t t = A_SPARK_SEQ[a.timer / 2 < 3 ? a.timer / 2 : 2];               // анимация 63→64→65
                int sz = 3 + a.timer; fx.push_back({a.x, a.y, a.floor, t, (int8_t)(-sz/2), (uint8_t)sz, (uint8_t)sz}); break; }  // мелкая, квадрат
            case AT_BLOOD: {                                // КРОВЬ (ZT draw 0x159fe): размеры в 1/16 S (frac16 = 16·пиксель/d5, где d5=scale=S).
                // eda0: d0=высота, d4=ширина (пиксели). ⭐СВЕРЕНО 2026-07-14: было base=4 квадратом (в 2–4× крупнее+не тот аспект).
                if (a.state == 0) {                            // ЛЁТ (0x15a9e): W=d5/8→frac16 2, H=d5/4→frac16 4 — капля ВЕРТИКАЛЬНАЯ 1:2
                    int c = (int)(8 - a.z * 16);
                    WorldFx wf{a.x, a.y, a.floor, A_BLOOD_FLY, (int8_t)(c - 2), 4, 2};        // h=4, w=2; центр по обеим осям (d2/d1 -= half)
                    wf.variant = a.variant; fx.push_back(wf); }
                else {
                    int age = a.timer; if (age > 255) age = 255;    // возраст $35 = 0..255
                    int w, h, top;
                    int c = (a.state == 2) ? 8 : (int)(8 - a.z * 16);   // пол: на полу (c=8); стена: на высоте z (сползает)
                    if (a.state == 2) {                             // ПОЛ (0x15a2c): W=(age+0x80)/64 растёт (лужа шире), H=(0x100−age)/256 площится
                        w = (128 + age) / 64;                       // frac16: age0=2 → age255≈6
                        h = (256 - age) / 256;                      // frac16: age0=1 → ~0 (ПЛОСКАЯ)
                        if (w < 1) w = 1; if (h < 1) h = 1;
                        top = c - h / 2;                            // ЦЕНТР по вертикали (ZT 15a2c: d2 -= h/2)
                    } else {                                        // СТЕНА (0x15a68): H=(age+0x100)/128 тянется вниз (потёк), W=(0x100−age)/256 сужается
                        h = (256 + age) / 128;                      // frac16: age0=2 → age255≈4
                        w = (256 - age) / 256;                      // frac16: age0=1 → ~0 (УЗКИЙ)
                        if (w < 1) w = 1; if (h < 1) h = 1;
                        top = c;                                    // ⭐ЯКОРЬ ВЕРХА у раны, тянется ВНИЗ (ZT 15a68: d2 НЕ трогается — только d1 -= w/2)
                    }
                    WorldFx wf{a.x, a.y, a.floor, A_BLOOD_SPLAT, (int8_t)top, (uint8_t)h, (uint8_t)w};
                    wf.variant = a.variant; fx.push_back(wf); }
                break; }
            case AT_FLAME: {                               // ⭐РАЗМЕР по дизасму (ROM draw 14150): height=s/2, width=s/4 (s=дист.scale),
                // на экране КВАДРАТ ~s/2 (дисплей растягивает X ×2). ФИКСИРОВАННЫЙ (по дистанции, НЕ по возрасту/lifetime!).
                // Было sz=3+timer/3, а timer=lifetime(255) → sz≈88 = ОГРОМНАЯ частица, перекрывала экран. Мерцание = hflip (ROM @14170 tick&1).
                int hF = 8, wF = 4;                        // frac16: hF·0.0625·Sd=Sd/2, wF·0.0625·cwd(2Sd)=Sd/2 → квадрат s/2 на экране
                int c = (int)(8 - a.z * 16);               // экранная высота по Z: арка из ствола (z≈0.45) вниз к полу (z=0)
                WorldFx wf{a.x, a.y, a.floor, a.tile, (int8_t)(c - hF/2), (uint8_t)hF, (uint8_t)wF};
                wf.wide = true; wf.variant = (uint8_t)(a.timer & 1); fx.push_back(wf); break; }  // wide=cwd; variant&1 → hflip-мерцание (ZT 14170)
            case AT_FIRE: {                                // ОГОНЬ на полу: МЕРЦАЕТ КАЖДЫЙ кадр. ⭐РАЗМЕР по дизасму (2026-07-15):
                int frame = a.frameT & 1;                 // тайл N / N+1 по (tick&1)
                uint8_t t = frame ? (uint8_t)(A_FIRE_TILE + 1) : A_FIRE_TILE;
                int hF, wF;
                if (a.timer < 0) { hF = 16; wF = 10; }    // КАРТА-хазард (вечный, ZT 115a0): height=s (ПОЛНАЯ клетка!), width=5s/8. Было sz~8 = крохотный
                else {                                    // ОГНЕМЁТ-огонь (ZT 14272): height=sc=s·(0x10−age)/16 → hF=timer(16→0), width=height/2
                    hF = a.timer < A_FIRE_LIFE ? a.timer : A_FIRE_LIFE; wF = hF / 2;
                }
                if (a.fireCd > 0) { hF = hF * a.fireCd / 10; wF = wF * a.fireCd / 10; }   // ЗАТУХАНИЕ от пены
                if (hF < 1) hF = 1; if (wF < 1) wF = 1;
                int8_t topOff = (int8_t)(8 - hF);         // НИЗ на полу (ZT d2 -= height)
                // wide=cwd (ширина ×2 дисплея): карта-огонь h=s/w=5s/8, огнемёт h=sc/w=sc/2 → на экране ШИРЕ (было квадрат Sd = вытянут вертикально).
                // overlay УБРАН: огонь клипится стеной (wallCloser) как всё → НЕ виден сквозь стены (юзер: в оригинале не просвечивает).
                WorldFx wf{a.x, a.y, a.floor, t, topOff, (uint8_t)hF, (uint8_t)wF}; wf.wide = true; fx.push_back(wf); break; }
            case AT_FOAM: {                                // ПЕНА: ФОРМА декор-тайла 0 (ZT draw 0x14272), но СИНЕ-БЕЛАЯ палитра (ZT
                int sz = 3 + a.timer / 2; if (sz > 9) sz = 9; if (sz < 2) sz = 2;   // line 0x20d2 — не огненная 0x20f2); сжимается с возрастом
                int c = (int)(7 - a.z * 16);                                        // ПАДАЕТ: z↓ → ниже по экрану
                WorldFx wf{a.x, a.y, a.floor, 0, (int8_t)(c - sz/2), (uint8_t)sz, (uint8_t)sz};
                wf.foam = true; fx.push_back(wf); break; }                          // foam=true → рендер тайла 0 в пене-палитре
            case AT_ENEMY_SHOT:                          // снаряд врага: граната (state2) — крупнее + дуга по z; иначе мелкий
                if (a.state == 2) { int sz = 5, c = (int)(2 - a.z * 16);
                    fx.push_back({a.x, a.y, a.floor, a.tile, (int8_t)(c - sz/2), (uint8_t)sz, (uint8_t)sz}); }
                else { int c = (int)(-2 - a.z * 0.25);   // Boss1: экранная высота по Z-полосе (высокий Z=выше → перепрыгнуть/поднырнуть видно)
                       fx.push_back({a.x, a.y, a.floor, a.tile, (int8_t)c, 3, 3}); }
                break;
            case AT_GRENADE: { int c = (int)(8 - a.z * 16);   // граната летит по дуге (выше при z>0); ZT draw 0x13f3e: тайл 16, ~d5/4
                fx.push_back({a.x, a.y, a.floor, a.tile, (int8_t)(c - 2), 5, 5}); break; }   // ~0.3кл квадрат (был тайл13 sz6 — неверно)
            case AT_MINE: {                              // МИНА на полу: ZT draw 0x1402e = декор-тайл 8↔9 АНИМАЦИЯ (мигает),
                uint8_t mt = (uint8_t)(8 + ((decorFrame() >> 2) & 1));  // bit1 счётчика -$7149 → чередование 8/9
                fx.push_back({a.x, a.y, a.floor, mt, (int8_t)6, 3, 6}); break; }  // ПЛОСКАЯ 2:1 на полу (ZT_OBJECT_ASPECT мина=2:1, было «вытянуто вверх»)
            case AT_ENEMY:
            case AT_CORPSE: {
                const int slot = enemyGfxSlot(a.srcType);
                if (slot < 0 || !g_enemyAnim[slot].ok) {
                    if (a.think == AT_ENEMY) fx.push_back({a.x, a.y, a.floor, a.tile, -8, 16, 7});
                    break;
                }
                if (a.floor != cam.floor) break;
                const auto& bank = a.variant && g_enemyAnimVar2[slot].ok ? g_enemyAnimVar2[slot] : g_enemyAnim[slot];
                const unsigned tick = s_evTick + (unsigned)(&a - (pass ? staticActors() : v).data());
                const bool corpse = a.think == AT_CORPSE;
                const EnemyPose pose = juneEnemies() ? juneEnemyPose(a, slot)
                    : corpse ? ztCorpsePose(a, slot, tick) : ztEnemyPose(a, cam, tick);
                const int dirs = bank.directions(pose.animation);
                if (!dirs) break;
                // Rev A views share a frame count. Advance the phase once here and
                // select the direction later from the actual (offset) render eye.
                int dir = ztReleaseEffects() ? 0
                    : juneEnemies() ? enemyDirIndex(a.vx, a.vy, cam.px - a.x, cam.py - a.y, dirs)
                    : ztEnemyView(std::lround((a.x-cam.px)*256), std::lround((a.y-cam.py)*256),
                                  std::lround(a.vx*256), std::lround(a.vy*256), dirs);
                const auto& frames = bank.frames(pose.animation, dir);
                int frame = pose.frame;
                if (frame < 0) {
                    const bool advance = !ztReleaseEffects() || projectEnemy(spriteEye, a.x, a.y).forward != 0;
                    frame = walkFrame(a, (int)frames.size(), advance);
                }
                fx.push_back({a.x, a.y, a.floor, 0, -8, 16, 7, slot, (uint8_t)frame, false,
                              (float)a.z, (uint8_t)dir, (uint8_t)pose.animation, a.variant, false, corpse && a.burned});
                if (ztReleaseEffects()) {
                    fx.back().mapMarker = pass != 0 && corpse;
                    fx.back().velocityX = std::lround(a.vx * 256);
                    fx.back().velocityY = std::lround(a.vy * 256);
                    if (megaScaling() && !pass) spriteStep(fx.back(), a);
                }
                break;
            }
            default: break;
        }
    }
    juneppx() = cam.px; juneppy() = cam.py;   // ⭐June 145BE: прошлотиковая поза игрока (перехват = игрок + скорость)
    return enemyDied;
}

// $57E0C includes dormant markers on the clearance frontier, even before its first visit.
bool& hudCurrentFloor() {
    static bool enabled = false;
    return enabled;
}

int ztHudEnemyCount(const Level& level, int currentFloor, uint32_t visited, bool enemiesOn,
                    int progressCount) {
    if (hudCurrentFloor()) return ztEnemiesRemaining(level, currentFloor, visited, enemiesOn);
    // Preserve the original HUD update cadence, including ZTU's periodic recount.
    if (progressCount >= 0) return progressCount;
    return ztEnemiesRemaining(level, pwProgressFloor(), visited, enemiesOn);
}

int ztEnemiesRemaining(const Level& level, int floor, uint32_t visited, bool enemiesOn) {
    if (floor < 0 || floor >= level.floors) return 0;
    int count = aliveEnemies(floor);
    if (visited & (1u << floor)) return std::min(99, count + pendingOnFloor(floor));
    if (enemiesOn) {
        for (int y = 0; y < level.fh[floor]; ++y) {
            for (int x = 0; x < level.fw[floor]; ++x) {
                const int type = level.cellType(floor, x, y);
                if ((type >= 0x29 && type <= 0x2b) || (type >= 0x65 && type <= 0x6b)) ++count;
            }
        }
    }
    return std::min(99, count);
}
