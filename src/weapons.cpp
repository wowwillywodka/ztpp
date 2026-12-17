// ztpp — src/weapons.cpp: холодные не-шаблонные функции оружия/инвентаря (стрельба/подбор/HUD).
// Шаблоны отрисовки в руках (template<class Put>) и мелкие хелперы — в weapons.hpp.
#include "weapons.hpp"
#include "transit_view.hpp"
#include "sniper_overlay.hpp"   // фоновый снайпер: хвост конуса 167b0 (убийство по X-центру)

// Переключить выбранный слот (dir −1 пред. / +1 след.) по кольцу carried — карусель (центр = текущий).
// ⭐ZT-смена ДВУХФАЗНАЯ (VERIFIED 11c2c): pending=$FF1051 заказ; слайд $FF1058 += 8/кадр до 0x20 (УБИРАНИЕ старого,
// 4 кадра) → в нижней точке ФАКТИЧЕСКАЯ смена слота → слайд −= 8/кадр до 0 (ДОСТАВАНИЕ нового, 4 кадра).
// Карусель HUD (1125e) ротируется сразу; заказ того же оружия (11c58) = отмена БЕЗ анимации.
void cycleWeapon(Inventory& inv, int dir) {
    int n = (int)inv.ring().size();                          // кольцо: unlim=несомые+кулаки · 5-слот=5 позиций (с пустыми)
    if (n <= 0) { inv.sel = 0; inv.current = -1; return; }
    inv.sel = ((inv.sel + dir) % n + n) % n;                 // HUD-карусель — мгновенно (ZT 1125e ротация массива)
    if (ztReleaseEffects()) { inv.switching = 1; return; }
    int tgt = inv.ring()[inv.sel];
    if (tgt == inv.current) { inv.switching = 0; return; }   // тот же слот → отмена заказа (ZT 11c58 beq)
    inv.switching = 1;                                       // фаза УБИРАНИЯ (current остаётся старым до нижней точки)
}
// Анимация выезда/боба/выстрела: вызывать раз в игр.кадр. speed = фактическая скорость игрока (кл/кадр) — боб
// масштабируется по ней (быстрее идёшь → чаще/сильнее качается; стоишь → гаснет). 0 = покой.
void startZtMelee(Inventory& inv, bool up, bool down, bool right) {
    const int mode = 3 + 2 * int(up) - 2 * int(down) - int(right);
    inv.punchSide = mode & 1;
    inv.punchVariant = mode < 2 ? 2 : mode >= 4 ? 1 : 0;
    inv.fire = 1;
    inv.fireEnd = mode < 2 ? 6 : 4;
    inv.meleeImpactAt = 2;
    snd::playSfxForce(0x1b, 0x0f);
}

void updateZtLighting(Inventory& inv, int tick) {
    // $13182. Night vision suspends flashlight use. The two drains have distinct phases.
    const int phase = tick & 127;
    if (phase == 0 && inv.has(9) && --inv.ammo[9] <= 0) inv.dropItem(9);
    if (phase == 112 && !inv.has(9) && inv.has(6) && --inv.ammo[6] <= 0) inv.dropItem(6);
}

int laserWallScale(const Camera& cam, const Level& level, const std::vector<double>& depth) {
    if (!ztReleaseEffects()) {
        const double d = laserAimDepth(level, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY);
        return int(256.0 / std::max(0.05, d));
    }
    // $12662 reads FF61A6 + 4*bobX, in the same depth buffer used to clip sprites.
    const int column = std::clamp(64 + cam.bob.offsetX(2), 0, 127);
    if (depth.empty()) return 0;
    const double d = depth[depth.size() * column / 128];
    return d > 0 ? int(std::lround(64.0 / d)) : 0;
}

void updateHeld(Inventory& inv, double speed) {
    // ⭐СЛАЙД-СМЕНА (ZT 11c2c): fire-анимация ПАУЗИТ слайд (11c46 tst -$6fa6 → bne skip)
    inv.heldBankUpload = false;
    if (ztReleaseEffects()) {
        if (inv.switching == 1) {
            if (inv.fire == 0) {
                int selected = inv.ring()[inv.sel];
                int held = itemIsWeapon(selected) ? selected : -1;
                if (held == inv.current) inv.switching = 0;
                else {
                    inv.slide = std::min(1.0, inv.slide + 0.25);
                    if (inv.slide == 1.0) {
                        inv.current = held;
                        inv.switching = 0;
                        inv.heldBankUpload = true;
                    }
                }
            }
        } else if (inv.slide > 0) inv.slide = std::max(0.0, inv.slide - 0.25);
    } else if (inv.fire == 0) {
        if (inv.switching == 1) {                            // СТАРЫЙ уходит вниз (+8/кадр до 0x20 = 4 кадра)
            inv.slide += 0.25; if (inv.slide >= 1.0) {       // нижняя точка → ФАКТИЧЕСКАЯ смена слота (ZT 11c6a-92)
                inv.slide = 1.0;
                inv.syncCurrent();                           // current = ring()[sel] (последний заказ при прокликах)
                inv.switching = 2;                           // фаза 2: новый выезжает вверх
            }
        } else if (inv.switching == 2 || inv.slide > 0) {    // НОВЫЙ выезжает вверх (−8/кадр до 0 = 4 кадра, ZT 11cdc)
            inv.slide -= 0.25; if (inv.slide <= 0) { inv.slide = 0; inv.switching = 0; }
        }
    }
    inv.heldRenderFire = (inv.current == 7 && !ztReleaseEffects()) ? 0 : inv.fire;
    if (inv.fire > 0)  { ++inv.fire; if (inv.fire >= inv.fireEnd) {
        inv.fire = 0; inv.fireEnd = 5; inv.meleeImpactAt = 0; inv.projectileShotAt = 0; inv.projectileShotItem = -1;
    } }
    if (ztReleaseEffects()) return; // Rev A uses the rendered camera's EC1C offsets.
    double sp = speed; if (sp > 0.20) sp = 0.20;             // нормировка к макс. скорости
    double t = sp / 0.156;                                   // доля от обычной ходьбы (1.0 = норма)
    if (sp > 0.004) { inv.bobPhase += 0.42 * t; inv.bobAmt += (t - inv.bobAmt) * 0.18; }  // фаза/амплитуда по скорости
    else            { inv.bobAmt += (0.0 - inv.bobAmt) * 0.12; }
    if (inv.bobAmt > 1.2) inv.bobAmt = 1.2;
    if (inv.bobPhase > 6.28318530718) inv.bobPhase -= 6.28318530718;
}

// ⭐УБИЙСТВО ФОНОВОГО СНАЙПЕРА (хвост 167b0 @16862): исполняется при КАЖДОМ вызове конус-наведения
// (кулак/граната/огнемёт/hitscan — ROM: хвост внутри 167b0). Условия: этаж 0 (-$6fd8==0), игрок в
// ct 0x28 (любой pitch) или 0x27 с pitch≥−5 (из глубокого приседа НЕ пострелять — укрытие в обе
// стороны), снайпер активен, |X_прицела(центр 0x120) − X_снайпера| ≤ 3 → фаза 0x20 → 0x24 → жизнь−1.
// Звука убийства в ROM НЕТ (только link-пакет 29ba).
static void snipTryAimKill(const Level& lvl, const Camera& cam) {
    if (!faSnipers() || cam.floor != 0) return;                      // 1685a
    int cx = (int)cam.px, cy = (int)cam.py;
    if (cx < 0 || cy < 0 || cx >= lvl.W || cy >= lvl.H) return;
    uint8_t ct = lvl.cellType(cam.floor, cx, cy);
    double camH = player().crouchY + player().knockPitch;            // -71e6 (полный питч)
    if (!(ct == 0x28 || (ct == 0x27 && camH >= -5.0))) return;       // 16878/1687e
    snip::aimKill();
}

int rcTryPickup(Inventory& inv, const Level& lvl, int floor, double px, double py) {
    int x = (int)px, y = (int)py;
    if (lvl.cellIndex(floor, x, y) < 0) return -1;
    const int k = pickKey(floor, x, y);
    if (ztReleaseEffects()) {
        // A lethal hit can precede the first increment of the death counter.
        if (player().dead || player().hp <= 1) return -1;
        if (k == inv.pickupCell && !inv.pickupRetry) return -1;
        inv.pickupCell = k;
        inv.pickupRetry = false;
    }
    const uint8_t ct = lvl.cellType(floor, x, y);
    if (pickedSet().count(k)) return -1;             // уже подобрано
    if (ct == 0x25) {                                // МЕДПАК (+HP, не инвентарь)
        if (player().hp >= player().maxHp) return -1;   // полное HP → не подбирать (ZT 0x11b7c)
        pickedSet().insert(k);
        healPlayer(ztReleaseEffects() && playerFighter() == 2 ? 40 : 20);
        return PICK_MEDKIT;
    }
    int idx = pickupItemIdx(ct);
    if (idx < 1 || idx >= 15) return -1;
    // ⭐ЕДИНАЯ логика (applyPickup): кап-блок (полный → НЕ брать), руки-vs-слот, мигание. false → клетку НЕ гасим (остаётся на полу).
    if (!applyPickup(inv, idx)) return -1;           // инвентарь полон / кап-блок (ammo>=cap) → предмет остаётся в мире
    pickedSet().insert(k);                           // взято → гасим клетку
    return idx;
}

// $187C8 and related receive-hit callbacks keep HP in ROM units and use DIVS
// followed by ASR for recoil. Carry the fractional damage across successive hits.
static void ztActorHit(Actor& actor, double x, double y, int raw, int weapon = -1) {
    const bool corpse = actor.think == AT_CORPSE;
    if (corpse) {
        corpseHit(actor, x, y, raw);
    } else {
        hitEnemy(actor, ztDamageUnits(actor, raw), x, y, raw, weapon);
        if (!actor.hitT) return; // callback installed its own movement state
    }
    const int dx = std::lround((actor.x - x) * 256), dy = std::lround((actor.y - y) * 256);
    const int divisor = enemyOctagonal(dx, dy) + 1;
    const int force = raw >> (corpse ? 4 : 3);
    actor.vx = (((dx * 256 / divisor) * force) >> 8) / 256.0;
    actor.vy = (((dy * 256 / divisor) * force) >> 8) / 256.0;
}

// $12000 selects the nearest eligible actor first. A closer target outside
// the punch arc still consumes the attempt.
static void ztMeleeContact(const Inventory& inv, Level& level, const Camera& body) {
    const Camera view = rcWalkingView(body);
    const int pitch = std::lround(view.pitch + view.cabin);
    const int mask = pitch < 0 ? 8 : pitch > 0 ? 0x80 : 0x40;
    const int px = std::lround(view.px * 256), py = std::lround(view.py * 256);
    int nearest = 0xffff, dx = 0, dy = 0, camera = -1;
    Actor* target = nullptr;
    auto consider = [&](double x, double y, Actor* actor, int cameraIndex) {
        const int ax = int(std::lround(x * 256)) - px, ay = int(std::lround(y * 256)) - py;
        const int distance = enemyOctagonal(ax, ay);
        if (distance < nearest) {
            nearest = distance; dx = ax; dy = ay; target = actor; camera = cameraIndex;
        }
    };
    for (Actor& a : actors()) {
        if (!a.active || a.floor != view.floor) continue;
        if (a.think != AT_ENEMY && a.think != AT_CORPSE && a.think != AT_MINE &&
            a.think != AT_BULLET && a.think != AT_GRENADE) continue;
        if (actorStanceBits(a, view.px, view.py) & mask) consider(a.x, a.y, &a, -1);
    }
    if (mask == 0x80) for (int i = 0; i < int(alarmCams().size()); ++i) {
        const auto& c = alarmCams()[i];
        if (!c.dead && c.floor == view.floor) consider(c.x + 0.5, c.y + 0.5, nullptr, i);
    }
    const int vx = std::lround(view.dirX * 256), vy = std::lround(view.dirY * 256);
    const int forward = (dx * vx + dy * vy) >> 6;
    const int fighter = playerFighter();
    if (forward >= 2) {
        const int scale = 65536 / forward;
        if (scale > (fighter == 3 ? 100 : 160) && std::abs((dy * vx - dx * vy) / forward) <= scale / 8) {
            const int sign = inv.punchSide ? 1 : -1;
            const double x = (px + ((-vy * sign) >> 2)) / 256.0;
            const double y = (py + ((vx * sign) >> 2)) / 256.0;
            const int raw = 1024 - (fighter == 3 ? 200 : fighter == 4 ? 500 : 768);
            if (camera >= 0) destroyAlarmCam(camera);
            else if (target->think == AT_CORPSE || target->think == AT_ENEMY) ztActorHit(*target, x, y, raw);
            else if (raw > 512) detonateActor(level, *target);
            snd::playSfxForce(inv.punchVariant == 2 ? 0x1a : 0x17, 0x0f);
            return;
        }
    }
    const int wx = px + (vx >> 2), wy = py + (vy >> 2);
    const int cx = wx >> 8, cy = wy >> 8;
    if (level.cellIndex(view.floor, cx, cy) < 0) return;
    if (projectileStepBlocked(level, view.floor, wx / 256.0, wy / 256.0) &&
        !bulletSkyCellId(level, level.cellId(view.floor, cx, cy), pitch >= 0))
        snd::playSfxForce(0x1c, 0x0f);
}

// $10B00 and $12528 use 8.8 charge. Only the displayed count rounds up.
static int ztCharge(const Inventory& inv, int id) {
    const int used = id == 10 ? inv.laserUsed : id == 13 ? inv.flameUsed : 0;
    return inv.ammo[id] * 256 - used;
}

// $E78/$EB6 restore occupied slots in physical order, then $F2A grants
// the replacement's kit. Only the integer byte of each 8.8 charge survives.
void syncArmorCharges(Inventory& inv) {
    if (!inv.has(3)) return;
    inv.ammo[3] = player().armor / 10;
    if (!inv.ammo[3]) inv.dropItem(3);
}

void inheritZtInventory(Inventory& inv, const GameData& gd, int fighter, int episode, int floor) {
    Inventory next;
    next.unlimited = inv.unlimited;
    next.capacity = inv.capacity;
    for (int id : inv.carried) {
        if (id <= 0 || id >= 15) continue;
        // A zero override requests the item's normal pickup amount.
        grantPickup(next, id, std::max(0, ztCharge(inv, id)) / 256);
    }
    if (fighter >= 0 && fighter < 5 && !(episode == 1 && floor == 15)) {
        const auto& kit = gd.startInv[fighter];
        for (int i = 0; i < 4 && kit[i]; i += 2)
            grantPickup(next, kit[i], kit[i + 1] >> 8);
    }
    // No pickup flash or pending action from the previous fighter.
    std::fill(std::begin(next.blink), std::end(next.blink), 0);
    next.switching = 0;
    next.syncCurrent();
    player().armor = next.ammo[3] * 10;
    inv = std::move(next);
}

static void consumeZtCharge(Inventory& inv, int id, int amount) {
    const int left = std::max(0, ztCharge(inv, id) - amount);
    inv.ammo[id] = (left + 255) / 256;
    const int used = inv.ammo[id] * 256 - left;
    if (id == 10) inv.laserUsed = used;
    if (id == 13) inv.flameUsed = used;
    if (!left && inv.has(id)) inv.dropItem(id);
}

// Only the full charge on a button edge can trigger the warning.
bool ztAmmoLow(const Inventory& inv, int id) {
    const int charge = ztCharge(inv, id);
    return charge >= 0x200 && charge < 0x300;
}

bool ztFlameFuelLow(const Inventory& inv) {
    return ztAmmoLow(inv, 13);
}

bool beginZtFlame(Inventory& inv) {
    if (inv.current != 13 || inv.fire || inv.slide > 0 || inv.switching ||
        inv.ammo[13] <= 0 || player().dead) return false;
    inv.fire = 1;
    inv.fireEnd = 5;
    consumeZtCharge(inv, 13, 256);
    return true;
}

// $1282E runs after the actor pass. Phase 3 emits once more on release or depletion.
void updateZtFlame(Inventory& inv, Level& level, const Camera& camera, bool held) {
    const int phase = inv.heldRenderFire;
    if (inv.current != 13 || player().dead || phase < 1 || phase > 3) return;
    if (phase == 1) snd::ev(snd::SFX_FLAME);
    if (phase == 3 && held) {
        consumeZtCharge(inv, 13, 64);
        inv.fire = inv.ammo[13] > 0 ? 3 : 4;
    }
    fireSpawn(inv, level, camera);
}

static void spawnZtFlame(Level& level, const Camera& camera) {
    Actor* flame = allocActorPtr();
    if (!flame) return;
    const Camera view = rcWalkingView(camera);
    Camera eye = view;
    rcOffsetEye(eye);
    const int px = std::lround(view.px * 256), py = std::lround(view.py * 256);
    const int pitch = std::lround(view.pitch + view.cabin);
    const int mask = pitch < 0 ? 0x08 : pitch > 0 ? 0x80 : 0x40;
    const int target = coneTargetEnemy(level, view.floor, view.px, view.py, view.dirX, view.dirY,
                                      8, transit::centerWallScale(eye, level), view.bob.yaw, mask);
    snipTryAimKill(level, view);
    flame->timer = 255;
    if (target >= 0) {
        const Actor& t = actors()[target];
        const int dx = std::lround(t.x * 256) + 4 * std::lround(t.vx * 256) - px;
        const int dy = std::lround(t.y * 256) + 4 * std::lround(t.vy * 256) - py;
        flame->timer = ((enemyOctagonal(dx, dy) >> 7) + 1) & 255;
    }
    // $1299C adds jitter to the velocity only. One RandomNext result supplies both axes.
    const uint32_t seed = ztRandomNext();
    const int dx = int(std::lround(view.dirX * 256)) >> 2;
    const int dy = int(std::lround(view.dirY * 256)) >> 2;
    flame->think = AT_FLAME;
    flame->floor = view.floor;
    flame->tile = A_FLAME_TILE;
    flame->weaponId = 13;
    flame->x = (px + dx) / 256.0;
    flame->y = (py + dy) / 256.0;
    flame->vx = (dx + int((seed >> 8) & 31) - 16) / 256.0;
    flame->vy = (dy + int((seed >> 16) & 31) - 16) / 256.0;
    flame->z = (32 + std::lround(view.pitch) - 12) / 64.0;
    flame->vz = 2.0 / 64;
    flame->state = transitNoImpactCell(level.cellType(view.floor, px >> 8, py >> 8));
}

static void fireHitscan(int id, Level& lvl, const Camera& body, int widthOverride, bool sustained) {
    const bool release = ztReleaseEffects();
    const Camera cam = release ? rcWalkingView(body) : body;
    int width = widthOverride >= 0 ? widthOverride : coneWidth(id);
    int wallScale, yaw = 0, mask = 0;
    if (release) {
        Camera eye = cam;
        rcOffsetEye(eye);
        wallScale = transit::centerWallScale(eye, lvl);
        const int pitch = std::lround(cam.pitch + cam.cabin);
        mask = pitch < 0 ? 8 : pitch > 0 ? 0x80 : 0x40;
        yaw = cam.bob.yaw * (id == 10 ? 2 : 1);
        if (sustained && playerFighter() == 0) width = 5;
    } else {
        wallScale = aimWallScale(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY);
    }
    const int ti = coneTargetEnemy(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY,
                                   width, wallScale, yaw, mask);
    snipTryAimKill(lvl, cam);            // хвост 167b0 — и при попадании в актёра тоже (ROM: хвост безусловен)
    if (ti >= 0) {
        Actor& a = actors()[ti];
        const int dx = std::lround(a.x * 256) - std::lround(cam.px * 256);
        const int dy = std::lround(a.y * 256) - std::lround(cam.py * 256);
        const double dd = release && gameDistOctagonal() ? enemyOctagonal(dx, dy) / 256.0
                                                          : gameDist(a.x - cam.px, a.y - cam.py);
        const int raw = playerWeaponRawDamage(id, dd, sustained);
        if (release) {
            // A selected but out-of-range target never takes the no-target wall path.
            if (!raw) return;
            if (a.think == AT_ENEMY || a.think == AT_CORPSE) ztActorHit(a, cam.px, cam.py, raw, id);
            else if (raw > 0x200) detonateActor(lvl, a);
            return;
        }
        // ⭐ВЫСТРЕЛ ВО ВЗРЫВЧАТКУ (ROM receive 13ad2: d0<0x200 → детонация 13dcc). raw = 0x400−d0 → условие raw>0x200.
        // Мина отфильтрована стойкой ещё в конусе (flags 0x8 → только присед); граната/ракета — из любой стойки.
        if (a.think == AT_MINE || a.think == AT_BULLET || a.think == AT_GRENADE) {
            if (raw > 0x200) { detonateActor(lvl, a); return; }
        } else if (raw > 0) {
            if (a.think == AT_CORPSE) { corpseHit(a, cam.px, cam.py, raw); return; }   // ТРУП (в конусе из приседа) → отлёт ПО ОРУЖИЮ
            int dmg = raw / 100 < 1 ? 1 : raw / 100; hitEnemy(a, dmg, cam.px, cam.py, raw, id); return;
        }
    }
    // ⭐КАМЕРА-ТРЕВОГА (0x26): сбивается ТОЛЬКО В ПРЫЖКЕ (целясь ВВЕРХ — ROM стойка-маска 0x80 vs флаг камеры 0x84).
    if (playerStanceMask() == 0x80 && traceCameraHit(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY)) return;
    traceMiss(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY);   // нет цели в конусе / вне дальности → импакт у стены (сквозь труп)
}

// $11C2C dispatches the button edge and the held view in the same actor
// state. Only the view can continue a laser shot without another edge.
bool updateZtHitscan(Inventory& inv, Level& level, const Camera& camera, bool held, bool pressed) {
    const int id = inv.current;
    const bool ready = !player().dead && !inv.switching && inv.slide == 0 && inv.ammo[id] > 0;
    bool low = false;
    if (ready && held && pressed) {
        inv.fire = 1;
        inv.fireEnd = 5;
        if (id == 10 || id == 14)
            snd::playZtEnergyShot(id == 14 ? snd::SFX_PULSE : snd::SFX_LASER, snd::EnergyCue::Press);
        else
            snd::ev(id == 8 ? snd::SFX_HANDGUN : snd::SFX_SHOTGUN);
        consumeZtCharge(inv, id, 256);
        low = ztAmmoLow(inv, id);
        fireHitscan(id, level, camera, -1, false);
    }
    updateHeld(inv);
    // $1238C only replays the sound on the pulse gun's advanced phases.
    if (id == 14 && inv.fire >= 2 && inv.fire <= 4)
        snd::playZtEnergyShot(snd::SFX_PULSE, snd::EnergyCue::Repeat);
    if (id != 10 || !ready || !held || (inv.fire != 2 && inv.fire != 3)) return low;

    // $1247A. The icon rounds up, but a remaining quarter alone cannot hit.
    snd::playZtEnergyShot(snd::SFX_LASER, snd::EnergyCue::Repeat);
    consumeZtCharge(inv, 10, 64);
    if (!inv.ammo[10]) return low;
    if (inv.fire == 3) inv.fire = 1;
    fireHitscan(id, level, camera, -1, true);
    return low;
}

void fireSpawn(const Inventory& inv, Level& lvl, const Camera& cam, bool meleeSwing, bool juneBuild,
               int coneWidthOverride) {
    int id = inv.current;
    int kind = heldDisplayKind(id);
    if (kind == 0 && ztReleaseEffects()) {
        if (meleeSwing) snd::playSfxForce(0x1b, 0x0f);
        ztMeleeContact(inv, lvl, cam);
        return;
    }
    // Каждый стрелковый handler June сначала вызывает 131AA у игрока (r=1),
    // а 12A16 повторяет его у точки попадания. Кулаки в эту ветку не входят.
    if (juneBuild && kind != 0 && id != 4) triggerJuneNicheWalls(lvl, cam.floor, (int)cam.px, (int)cam.py);
    if (kind == 0) {                                            // ⭐КУЛАЧНЫЙ БОЙ (ZT 11f3c, verified): мили-КОНУС (d1=0),
        // БЛИЗКАЯ дальность (scale>0xa0 ≈ <0.4кл; БОЕЦ3 >0x64 ≈ <0.64кл — длиннее рука). Урон X→(0x400−X): база 0x300
        // (dmg 256); БОЕЦ3 X=0xc8 (dmg 824, силач, ≥0x338=с кровью); БОЕЦ4 X=0x1f4 (dmg 524). Кулаки НАНОСЯТ урон
        // (заблуждение «кулаки безвредны» — неверно; урон в анимации на кадре контакта). Руки чередуются (punchSide).
        int fg = playerFighter();
        if (meleeSwing) snd::playSfxForce(0x1b, 0x0F);          // ЗАМАХ на КАЖДЫЙ удар (ZT 12bac→12bca: ФОРС-сайт оружия, arm 0xF)
        int reachScale = (fg == 3) ? 100 : 160;                 // порог ближней дальности (0x64 / 0xa0)
        int ti = coneTargetEnemy(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY, 0, reachScale);
        snipTryAimKill(lvl, cam);        // хвост 167b0 — исполняется и на кулачном конусе (ROM)
        if (ti >= 0) {
            int X = (fg == 3) ? 0xc8 : (fg == 4) ? 0x1f4 : 0x300;   // X по бойцу (12118/12124/12130)
            int raw = 0x400 - X;                                     // урон = 0x400 − X (187c8)
            Actor& a = actors()[ti];
            // June 11F20 передаёт hHit не центр игрока, а точку четверть
            // клетки вбок от него: (-dirY, dirX), знак — младший бит режима
            // удара. От этой точки зависит направление нокбэка и разлёта крови.
            double hitFromX = cam.px, hitFromY = cam.py;
            if (juneBuild) {
                double sx = -cam.dirY, sy = cam.dirX;
                if ((inv.junePunchMode & 1) == 0) { sx = -sx; sy = -sy; }
                hitFromX += sx * 0.25; hitFromY += sy * 0.25;
            }
            if (a.think == AT_CORPSE) corpseHit(a, hitFromX, hitFromY, raw); // удар трупа → лёгкий отлёт
            else { int dmg = raw / 100 < 1 ? 1 : raw / 100; hitEnemy(a, dmg, hitFromX, hitFromY, raw, -1); }
            snd::playSfxForce(inv.punchVariant >= 2 ? 0x1a : 0x17, 0x0F);   // КОНТАКТ по врагу: кик-вниз(вар2)=0x1a / удар=0x17 (ZT 12146→12158: ФОРС, arm 0xF)
        } else {                                                     // промах: удар в стену вплотную → 0x1c; в воздух → только замах 0x1b (ZT 12178 beq)
            int cx = (int)(cam.px + cam.dirX * 0.5), cy = (int)(cam.py + cam.dirY * 0.5);
            if (cx >= 0 && cy >= 0 && cx < lvl.W && cy < lvl.H &&
                cellBlockedAt(lvl.cellType(cam.floor, cx, cy), 0.5, 0.5)) snd::playSfxForce(0x1c, 0x0F);   // ZT 12186→12192: ФОРС, arm 0xF
        }
        return;
    }
    if (id == 2)  {                                             // МИНА — ПРЯМО ПЕРЕД игроком (ZT 0x12bfe: forward/16 ×8 ≈ ½ кл)
        double mx = cam.px, my = cam.py;
        for (int i = 0; i < 8; ++i) {                           // мелкий шаг (½/16 ≈ 0.03 кл) до стены — итог ~0.5 кл
            double nx = mx + cam.dirX * 0.0625, ny = my + cam.dirY * 0.0625;
            if (cellBlocks(lvl.cellType(cam.floor, (int)nx, (int)ny))) break;
            mx = nx; my = ny;
        }
        spawnMine(mx, my, cam.floor); return;
    }
    if (id == 13 && ztReleaseEffects()) { spawnZtFlame(lvl, cam); return; }
    if (id == 13) {                                            // ⭐ОГНЕМЁТ: конус-наведение (ZT 167b0 в 12946, d1=8) → короткий
        int ti = coneTargetEnemy(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY, 8);  //   lifetime к врагу → AoE-импакт достаёт.
        snipTryAimKill(lvl, cam);                                                         // хвост 167b0 (конус 12946)
        double td = (ti >= 0) ? gameDist(actors()[ti].x - cam.px, actors()[ti].y - cam.py) : -1.0;
        const double muzzle = juneBuild ? 0.25 : 0.4;
        spawnFlameP(cam.px + cam.dirX * muzzle, cam.py + cam.dirY * muzzle, cam.floor, cam.dirX, cam.dirY, td); return;                     // ~1 частица/кадр (ZT ~0.75; было 2 = слишком плотно)
    }
    if (id == 4 && ztReleaseEffects()) {
        const int target = coneTargetEnemy(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY, 8,
                                           aimWallScale(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY));
        if (target >= 0) {
            Actor& a = actors()[target];
            if (enemyOctagonal(std::lround((a.x - cam.px) * 256), std::lround((a.y - cam.py) * 256)) < 300) {
                if (a.think == AT_CORPSE) corpseHit(a, cam.px, cam.py, 24);
                if (a.think == AT_ENEMY) hitEnemy(a, 1, cam.px, cam.py, 24, id);
            }
        }
        // $012D68 probes the view cell, then a point half a cell ahead of the body.
        const bool indexed = zAngLUTok() && cam.angI >= 0;
        const int dx = indexed ? zAngLUT()[cam.angI * 2] : std::lround(cam.dirX * 256);
        const int dy = indexed ? zAngLUT()[cam.angI * 2 + 1] : std::lround(cam.dirY * 256);
        const int px = std::lround(cam.px * 256), py = std::lround(cam.py * 256);
        const int probeX[] = {px - (faCamBack() ? (dx >> 3) : 0), px + (dx >> 1)};
        const int probeY[] = {py - (faCamBack() ? (dy >> 3) : 0), py + (dy >> 1)};
        for (int i = 0; i < 2; ++i) {
            int x = probeX[i] >> 8, y = probeY[i] >> 8;
            if (lvl.cellIndex(cam.floor, x, y) < 0 || lvl.cellType(cam.floor, x, y) != 0x18 ||
                fireExtinguished().count(cellKey(cam.floor, x, y))) continue;
            lvl.setCell(cam.floor, x, y, 0);
            fireExtinguished().insert(cellKey(cam.floor, x, y));
            for (Actor& a : staticActors())
                if (a.active && a.think == AT_FIRE && a.floor == cam.floor &&
                    int(a.x) == x && int(a.y) == y) a.active = false;
            if (Actor* fx = allocActorPtr()) {
                fx->think = AT_FIRE; fx->floor = cam.floor;
                fx->x = x + 0.5; fx->y = y + 0.5; fx->tile = A_FIRE_TILE;
                fx->timer = 16; fx->state = 1;
            }
            break;
        }
        return;
    }
    if (id == 4 && juneBuild) {
        // June sub_12C50 проверяет огонь под игроком, затем в полуклетке перед
        // ним. Найденная клетка 0x18 очищается (12D1E), после чего ROM заводит
        // короткий собственный эффект 17764/1779C. Это НЕ ZT-актёр AT_FOAM:
        // его перерисовка тайлом огня в сине-белой палитре и была лишним
        // «бело-синим огнём» в порте. Оставляем привычное плавное затухание
        // карты-огня, но не создаём отдельный мировой спрайт.
        // Врагов огнетушитель не повреждает.
        int fx = (int)cam.px, fy = (int)cam.py;
        if (lvl.cellType(cam.floor, fx, fy) != 0x18) {
            fx = (int)(cam.px + cam.dirX * 0.5);
            fy = (int)(cam.py + cam.dirY * 0.5);
        }
        if (fx >= 0 && fy >= 0 && fx < lvl.W && fy < lvl.H &&
            lvl.cellType(cam.floor, fx, fy) == 0x18) {
            fireExtinguished().insert(cellKey(cam.floor, fx, fy));
            for (Actor& a : staticActors()) {
                if (a.active && a.think == AT_FIRE && a.floor == cam.floor &&
                    (int)a.x == fx && (int)a.y == fy && a.fireCd <= 0)
                    a.fireCd = 10;
            }
        }
        return;
    }
    if (id == 4)  {                                            // ОГНЕТУШИТЕЛЬ ZT/ZTU: один летящий спрайт пены без разброса
        double mx = cam.px + cam.dirX * 0.35, my = cam.py + cam.dirY * 0.35;
        spawnFoam(mx, my, cam.floor, cam.dirX, cam.dirY);
        return;
    }
    if (id == 7 && ztReleaseEffects()) {
        Actor* grenade = allocActorPtr();
        if (!grenade) return;
        // $16C2..$16E6: the held handler runs with walking bob applied. The
        // scene has restored player XY; only its wall depths use the offset eye.
        const Camera view = rcWalkingView(cam);
        Camera eye = view;
        rcOffsetEye(eye);
        const int px = std::lround(cam.px * 256), py = std::lround(cam.py * 256);
        const int vx = int(std::lround(view.dirX * 256)) >> 2;
        const int vy = int(std::lround(view.dirY * 256)) >> 2;
        int fuse = 50;
        const int wall = transit::centerWallScale(eye, lvl);
        const int aimYaw = ((view.angI - cam.angI + 256) & 511) - 256;
        // RenderScene has added TransitViewOffset back to the wall-render pitch.
        const int pitch = std::lround(view.pitch + view.cabin);
        const int mask = pitch < 0 ? 0x08 : pitch > 0 ? 0x80 : 0x40;
        const int target = coneTargetEnemy(lvl, view.floor, view.px, view.py, view.dirX, view.dirY,
                                           16, wall, aimYaw, mask);
        snipTryAimKill(lvl, view);
        if (target >= 0) {
            Actor& t = actors()[target];
            const int tx = std::lround(t.vx * 256), ty = std::lround(t.vy * 256);
            const int dx = std::abs(int(std::lround(t.x * 256)) + 4 * tx - px);
            const int dy = std::abs(int(std::lround(t.y * 256)) + 4 * ty - py);
            const int distance = std::max(dx, dy) + std::min(dx, dy) / 2;
            fuse = (distance / 64 + 8) & 255;
            // $11E44..$11E5C writes back to the traced actor (A1).
            t.vx = ((distance * tx) >> 11) / 256.0;
            t.vy = ((distance * ty) >> 11) / 256.0;
        }
        const bool fastThrow = playerFighter() == 1;
        grenade->think = AT_GRENADE;
        grenade->weaponId = id;
        grenade->floor = cam.floor;
        grenade->tile = 16;
        grenade->x = (px + vx) / 256.0;
        grenade->y = (py + vy) / 256.0;
        grenade->vx = vx * (fastThrow ? 2 : 1) / 256.0;
        grenade->vy = vy * (fastThrow ? 2 : 1) / 256.0;
        grenade->z = (std::lround(view.pitch) - 6 + 32) / 64.0;
        grenade->vz = 8.0 / 64;
        grenade->timer = fastThrow ? uint8_t(int8_t(fuse + 1) >> 1) : fuse;
        grenade->state = transitNoImpactCell(lvl.cellType(eye.floor, int(std::floor(eye.px)), int(std::floor(eye.py)))) ? 2 : 0;
        return;
    }
    if (id == 7)  {                                            // ГРАНАТА
        double gx = cam.px + cam.dirX * (juneBuild ? 0.25 : 0.3), gy = cam.py + cam.dirY * (juneBuild ? 0.25 : 0.3);
        int gt = coneTargetEnemy(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY, 8);
        snipTryAimKill(lvl, cam);        // хвост 167b0 (конус 11e64)
        if (juneBuild) {
            // June 11938..11A54: снаряд всегда летит по направлению взгляда с
            // velocity=dir/4. Найденная в конусе цель влияет только на фитиль:
            // её позиция берётся с упреждением velocity×4, distance/64 + 8.
            int fuse = 50;
            if (gt >= 0 && actors()[gt].think == AT_ENEMY) {
                const Actor& t = actors()[gt];
                double tx = t.x + t.vx * 4.0, ty = t.y + t.vy * 4.0;
                fuse = (int)(gameDist(tx - cam.px, ty - cam.py) * 4.0) + 8;
            }
            double speed = 0.25;
            if (playerFighter() == 1) {                         // 11A3A: velocity×2; (fuse+1)>>1
                speed *= 2.0;
                fuse = (fuse + 1) >> 1;
            }
            spawnGrenadeAimed(gx, gy, cam.floor, cam.dirX * speed, cam.dirY * speed, fuse);
        } else if (gt >= 0 && actors()[gt].think == AT_ENEMY) {
            // ZT/ZTU: прежняя ветка порта с наведением на упреждённую цель.
            Actor& t = actors()[gt];
            double lx = t.x + t.vx * 4.0, ly = t.y + t.vy * 4.0;   // упреждение цель+vel×4 (11e2c)
            double dd = gameDist(lx - cam.px, ly - cam.py);
            int fuse = (int)(dd * 4.0) + 8;                         // dist/64 units = dd·4 тиков
            if (playerFighter() == 1) { fuse /= 2; if (fuse < 1) fuse = 1; }   // боец1: vel×2 / фитиль÷2 (11ea4)
            spawnGrenadeAimed(gx, gy, cam.floor, (lx - gx) / fuse, (ly - gy) / fuse, fuse);
        } else spawnGrenade(gx, gy, cam.floor, cam.dirX, cam.dirY, 0,
                            playerFighter() == 1 ? 2.0 : 1.0);      // без цели (БОЕЦ1: дальность ×2, ZT 12e7c)
        return; }
    if (id == 11) {
        Actor* rocket = allocActorPtr();
        if (!rocket) return;
        const int wallScale = aimWallScale(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY);
        const int target = coneTargetEnemy(lvl, cam.floor, cam.px, cam.py, cam.dirX, cam.dirY, 8, wallScale);
        snipTryAimKill(lvl, cam);
        rocket->timer = 255;
        if (target >= 0) {
            const Actor& t = actors()[target];
            const double dx = t.x + 4 * t.vx - cam.px, dy = t.y + 4 * t.vy - cam.py;
            rocket->timer = static_cast<int>(gameDist(dx, dy) * 2) + 1;
        }
        // $12792: signed shifts of the 8.8 view vector for velocity and muzzle offset.
        const int dx = std::lround(cam.dirX * 256), dy = std::lround(cam.dirY * 256);
        rocket->think = AT_BULLET;
        rocket->tile = A_EXPL_TILE;
        rocket->weaponId = id;
        rocket->floor = cam.floor;
        rocket->vx = (dx >> 1) / 256.0;
        rocket->vy = (dy >> 1) / 256.0;
        rocket->x = (std::lround(cam.px * 256) + (dx >> 2)) / 256.0;
        rocket->y = (std::lround(cam.py * 256) + (dy >> 2)) / 256.0;
        rocket->z = (std::lround(cam.pitch) - 12 + 32) / 64.0;
        rocket->state = transitNoImpactCell(lvl.cellType(cam.floor, (int)cam.px, (int)cam.py));
        return;
    }
    fireHitscan(id, lvl, cam, coneWidthOverride, false);
}

void drawInventoryHud(uint32_t* frame, int FW, int FH, const GameData& gd, const Inventory& inv) {
    std::vector<int> r = inv.ring();                      // кольцо: значения слотов (−1 = пусто/кулаки)
    int n = (int)r.size();
    if (gd.hudIcons.empty() || n == 0) return;
    static const int SLOT_X[5] = {40, 88, 144, 200, 248};
    const int SLOT_Y = 3;
    auto px = [&](int x, int y, uint32_t c) { if (x >= 0 && x < FW && y >= 0 && y < FH) frame[(size_t)y * FW + x] = c; };
    uint8_t ip[32 * 32];
    for (int k = 0; k < 5; ++k) {
        int j = inv.sel + (k - 2);                       // центр (k=2) = текущий
        if (n >= 5) j = ((j % n) + n) % n;               // карусель-обмотка (окно 5 вокруг текущего)
        else if (j < 0 || j >= n) continue;              // <5 слотов: пустые края
        int id = r[j];
        if (id < 0) continue;                            // пустой слот / кулаки — иконки нет
        if (!inv.iconVisible(id)) continue;              // ⭐МИГАНИЕ после подбора (ZT 0108d6): иконка скрыта на blink T=3/1
        int icon = gd.iconForId(id);
        if (icon < 0) continue;
        gd.decodeIcon(icon, ip);
        int bx = SLOT_X[k];
        if (usesZtGameplay(gd.build)) {
            // $10A94 replaces bytes 104..127 of the first tile column.
            // Percentage icons already contain the trailing zero and percent sign.
            int units = std::clamp(inv.ammo[id], 0, 99);
            for (int y = 0; y < 6; ++y) for (int x = 0; x < 8; ++x) {
                uint8_t digit = 0;
                if (x >= 4 || units >= 10)
                    digit = gd.digitPx(x < 4 ? units / 10 : units % 10, x & 3, y);
                ip[(26 + y) * 32 + x] = digit;
            }
        }
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) { uint8_t i = ip[y * 32 + x]; if (i) px(bx + x, SLOT_Y + y, gd.hudIconPal.c[i]); }
        // боезапас — маленький номер ZT-шрифтом в НИЗ-ЛЕВО углу (FUN_1DF54). Оружие-счётчик (кап 99) = count;
        // расходники (кап 10 @0x11240: сканер/жилет/огнетуш/костюм/фонарь/ночник/огнемёт) = ПРОЦЕНТ 0..100 (ammo·100/cap).
        if (!usesZtGameplay(gd.build) && id >= 1 && id < 15) {
            bool pct = ITEMS[id].ammoCap <= 10;                       // расходник → % / оружие → count
            int cap = ITEMS[id].ammoCap > 0 ? ITEMS[id].ammoCap : 1;
            int a = pct ? (inv.ammo[id] * 100 / cap) : inv.ammo[id];
            // расходник: ПОЛНЫЙ заряд = 100% (юзер: у процентных айтемов есть 100%). len=3 → плашка/знак % ниже
            // берут ширину из len, поэтому «100%» размещается корректно. Оружие-счётчик держим в 2 цифрах (кап 99).
            if (pct) { if (a > 100) a = 100; } else if (a > 99) a = 99;
            if (a < 0) a = 0;
            char b[8]; int len = std::snprintf(b, sizeof b, "%d", a);
            int glyphs = len + (pct ? 1 : 0);                          // +1 клетка под знак '%'
            int dx = bx + 1, dy = SLOT_Y + 25;                         // низ-лев. угол иконки
            for (int yy = -1; yy < 7; ++yy) for (int xx = -1; xx < glyphs * 4; ++xx) px(dx + xx, dy + yy, 0xFF000000u);  // плашка-тайл
            uint32_t dcol = 0xFFFFFF00u;                                // цвет цифр (реальный берём из ZT-шрифта ниже)
            for (int c = 0; c < len; ++c) {
                int d = b[c] - '0';
                for (int ry = 0; ry < 6; ++ry) for (int rx = 0; rx < 4; ++rx) {
                    uint8_t pi = gd.digitPx(d, rx, ry);
                    if (pi) { dcol = gd.heldPal.c[pi]; px(dx + c * 4 + rx, dy + ry, dcol); }
                }
            }
            if (pct) {                                                 // знак '%' у расходников (порт-подача 0..100%)
                static const uint8_t PCT[6] = {0x8, 0x9, 0x2, 0x4, 0x9, 0x1};   // 4x6, col0=bit3 .. col3=bit0
                int gx = dx + len * 4;
                for (int ry = 0; ry < 6; ++ry) for (int rx = 0; rx < 4; ++rx)
                    if (PCT[ry] & (0x8 >> rx)) px(gx + rx, dy + ry, dcol);
            }
        }
    }
    // подсветка ТЕКУЩЕГО (центральная панель): тонкая рамка
    if (usesZtGameplay(gd.build)) return;
    int rx = SLOT_X[2] - 1, ry = SLOT_Y - 1, rw = 34, rh = 34;
    for (int x = 0; x < rw; ++x) { px(rx + x, ry, 0xFF80FF80u); px(rx + x, ry + rh - 1, 0xFF80FF80u); }
    for (int y = 0; y < rh; ++y) { px(rx, ry + y, 0xFF80FF80u); px(rx + rw - 1, ry + y, 0xFF80FF80u); }
}
