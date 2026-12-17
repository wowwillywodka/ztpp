// ztpp — ИНВЕНТАРЬ / ОРУЖИЕ / ПОДБОР / ОТОБРАЖЕНИЕ В РУКАХ (FPS-вид).
//
// Данные ZT (подтверждено по ROM):
//  • Предметы/оружие = celltype'ы карты (отдельной таблицы позиций НЕТ): celltype 0x19..0x26 →
//    индекс предмета = ct−0x18 (таблица из 15). Оружие = idx{2,7,8,10,11,12,13,14}.
//    Разбросанные клетки одного оружия = пикапы боезапаса (1-й раз = получить ствол, далее патроны).
//  • Held-графика «в руках» — VDP-спрайты 8×8 COLUMN-MAJOR (порт WeaponViewer из mdgfx/gui.py).
//    Таблица @0x11C98 (15 лонгов, id→графика) → 9 блоков по 672 б = 21 тайл (тело 12 + выстрел 9).
//    Палитра 0x2112. У ракетницы (блок 6) тело 4×3, у остальных 3×4.
//
// Этот заголовок включается в main.cpp ПОСЛЕ struct FB и ui.hpp (использует FB и gd.heldGfx/heldPal).
#pragma once
#include "gamedata.hpp"
#include "level.hpp"
#include "cells.hpp"
#include "framebuffer.hpp"   // FB (draw-функции инвентаря/HUD рисуют в framebuffer)
#include "raycaster.hpp"     // pickupHiddenFn — хук «пикап подобран» для рендера билбордов
#include "actors.hpp"        // система актёров: снаряды/эффекты/враги + урон (damageRay)
#include <vector>
#include <array>
#include <cstdint>
#include <unordered_set>

// ── Пикапы ZT (idx = celltype − 0x18) — ИМЕНА ПО ГРАФИКЕ объект-банка (game-true из дизасма
// диспетча 0x113F4), НЕ по таблице редактора (она известно-неверна: idx13 = аптечка, не «огнемёт»).
// Флаг weapon — по классификации cells.hpp (icon 10=оружие): оружие ZT = idx {2,7,8,10,11,12}
// (ct 0x1A,0x1F,0x20,0x22,0x23,0x24). Предметы (icon11) = {1,3,4,5,6,9,13}. idx0/14 — не пикапы (icon13).
// Тайлы графики (см. itemBillboardForCt): 8=ящик(мина),14=пистолет,13=граната,12=дробовик,18=АПТЕЧКА…
// ammoPickup/ammoCap — ТОЧНО из ZT-таблиц @0x11222 (дефолт подбора) / @0x11240 (кап), ÷0x100 (8.8 fixed):
// предметы (сканер/жилет/огнетуш/костюм/фонарик/ноч.зрение) = заряд 10/кап 10; оружие = кап 99.
struct ItemDef { const char* name; bool weapon; int ammoPickup; int ammoCap; };
static const ItemDef ITEMS[15] = {
    {"FIRE",          false,  1,  1},   // idx0  ct0x18 — не пикап (огонь/триггер)
    {"BIO SCANNER",   false, 10, 10},   // idx1  ct0x19 предмет (зелёный сканер)
    {"MINE",          true,   2, 99},   // idx2  ct0x1A оружие (ящик-мина)
    {"VEST",          false, 10, 10},   // idx3  ct0x1B предмет (бронежилет)
    {"FIRE EXT.",     true,  10, 10},   // idx4  ct0x1C — ОГНЕТУШИТЕЛЬ: fire-хендлер 0x12cfe (урон 8, тушит ct0x18)
    {"FIRE SUIT",     false, 10, 10},   // idx5  ct0x1D предмет (огнезащ. костюм)
    {"FLASHLIGHT",    false, 10, 10},   // idx6  ct0x1E предмет (фонарик)
    {"GRENADE",       true,   4, 99},   // idx7  ct0x1F оружие (граната)
    {"HANDGUN",       true,   6, 99},   // idx8  ct0x20 оружие (пистолет) ✓
    {"NIGHT VISION",  false, 10, 10},   // idx9  ct0x21 предмет (очки)
    {"LASER GUN",     true,  10, 99},   // idx10 ct0x22 = LASER AIMED GUN (ПП с прицелом, tile5, held block1)
    {"ROCKET",        true,   4, 99},   // idx11 ct0x23 оружие (ракетница)
    {"SHOTGUN",       true,   6, 99},   // idx12 ct0x24 оружие (дробовик) ✓
    {"FLAMETHROWER",  true,  10, 10},   // idx13 = ОГНЕМЁТ (held block8, авто+пламя); кап 10=100% (ROM @0x11240 = 0x0a00, было 99 — БАГ)
    {"PULSE LASER",   true,   6, 99},   // idx14 = PULSE LASER (лазерн. ВИНТОВКА, held block7); ПИКАП = ct0x36
};
inline bool itemIsWeapon(int idx) { return idx >= 0 && idx < 15 && ITEMS[idx].weapon; }

// ── ИНВЕНТАРЬ ИГРОКА ──────────────────────────────────────────────────────────────────────────
// Модель ZT: до 5 НЕСОМЫХ предметов (round-robin слотов $FF904A-904E) — карусель, текущий по центру
// верхних 5 панелей кокпита (дисплей FUN_0108d6). Тут — carried[] (упорядоченные слоты, idx 1..14),
// sel = индекс выбранного (центр карусели), current = разрешённый id (carried[sel] или −1 кулаки).
// Ёмкость capacity=5 (как в игре); флаг unlimited снимает лимит (карусель окном из 5 вокруг текущего).
// owned[]/ammo[] — «есть предмет» + боезапас (счётчик на иконке). slide — выезд ствола при смене (1→0).
struct Inventory {
    bool   owned[15] = {false};
    int    ammo[15]  = {0};
    int    blink[15] = {0};             // ⭐таймер МИГАНИЯ иконки слота после подбора (ZT $FF1052, старт=3): дисплей 0108d6
                                        //   T=3→скрыта, 2→показана, 1→скрыта, 0→постоянно. Декремент 1/тик (updateInvBlink).
    std::vector<int> carried;           // упорядоченные слоты-предметы (idx 1..14), длина ≤ capacity (или ∞)
    // BZT June sub_010c14: три пассивных предмета живут НЕ в пяти HUD-записях
    // -$6FA6+{0x14,0x18,0x1C}: flashlight(6), bio scanner(1), vest(3).
    // Они не участвуют в оружейной карусели, но показываются своими спрайтами на паузе.
    bool juneSeparateItems = false;
    std::array<int, 3> juneSpecial{};
    int    sel       = 0;               // индекс выбранного слота в carried (центр карусели)
    int    capacity  = 5;               // макс. слотов (ZT = 5); см. unlimited
    bool   unlimited = false;           // снять лимит ёмкости (неогранич. инвентарь)
    int    current   = -1;              // РАЗРЕШЁННЫЙ id выбранного (carried[sel], или −1 = кулаки)
    double slide     = 0.0;             // выезд ствола при смене: 0 на месте … 1 убран вниз (ZT $FF1058 0x20↔0)
    int pickupCell = -1;        // Last processed floor and cell, independent of fire/step triggers.
    bool pickupRetry = false;   // Slot consumption allows one more attempt without moving.
    int    laserUsed = 0;               // Rev A charge = ammo[10] * 256 - laserUsed
    int    flameUsed = 0;               // Rev A 8.8 fuel = ammo[13] * 256 - flameUsed
    int    switching = 0;               // фаза смены: 0 нет · 1 уходит ВНИЗ (старый) · 2 выезжает ВВЕРХ (новый)
    bool   heldBankUpload = false;  // 11C7E queues DMA and omits the held sprite this tick
    int    fire      = 0;               // счётчик анимации выстрела ($FF105A): 0 покой, 1..N кадров
    int    fireEnd   = 5;               // первый номер ПОСЛЕ последнего кадра; June-кулаки: 4/8, прочие handler'ы имеют свои длины
    int    punchSide = 0;               // ZT: 0 = левая сторона, 1 = правая (бит 0 варианта)
    int    punchVariant = 0;            // тип удара (ZT -$6fa4): 0 обычный / 1 верхний (UP) / 2 нога-кик (DOWN)
    int    junePunchMode = 3;           // June -$6F74: 0/1 = кик (Down[+Right]), 2 = удар справа, 3 = удар слева
    int    meleeImpactAt = 0;           // held phase on entry to the contact handler
    int    projectileShotAt = 0;              // значение fire ПОСЛЕ updateHeld, в котором display-хендлер создаёт снаряд
    int    projectileShotItem = -1;           // id отложенного снаряда (не теряем последний патрон до запуска)
    int    spentItem = -1;           // последний снаряд: убрать из инвентаря только после показа всей анимации
    int    heldRenderFire = 0;          // фаза отдачи, с которой экранный handler начал этот кадр
    double bobPhase  = 0.0;             // фаза покачивания ствола при ходьбе (ZT 0x11286: чередование вида -$58e6)
    double bobAmt    = 0.0;             // текущая амплитуда боба (плавно нарастает при движении, гаснет в покое)

    // КАРУСЕЛЬ-КОЛЬЦО (как ZT round-robin 5 слотов, дизасм 0x1125e): значения слотов, −1 = пусто/кулаки.
    //  • unlimited → все несомые + ВСЕГДА кулаки (−1) в конце (юзер: кулаки всегда выбираемы);
    //  • 5-слотов (ZT) → РОВНО capacity позиций: несомые + пустые(−1) до 5, перебираются даже пустые.
    std::vector<int> ring() const {
        std::vector<int> r;
        if (unlimited) {
            r = carried;
            if (ztReleaseEffects()) r.resize(std::max(r.size(), size_t(capacity)), -1);
            if (std::find(r.begin(), r.end(), -1) == r.end()) r.push_back(-1);
        }
        else for (int i = 0; i < capacity; ++i) r.push_back(i < (int)carried.size() ? carried[i] : -1);
        return r;
    }
    void syncCurrent() {
        std::vector<int> r = ring(); int n = (int)r.size();
        if (n == 0) { sel = 0; current = -1; return; }
        if (sel < 0) sel = 0; if (sel >= n) sel = n - 1;
        current = ztReleaseEffects() && !itemIsWeapon(r[sel]) ? -1 : r[sel];
    }
    static int juneSpecialSlot(int idx) {
        if (idx == 6) return 0;  // record +0x14
        if (idx == 1) return 1;  // record +0x18
        if (idx == 3) return 2;  // record +0x1C
        return -1;
    }
    bool has(int idx) const {
        int special = juneSpecialSlot(idx);
        if (juneSeparateItems && special >= 0) return juneSpecial[(size_t)special] == idx;
        for (int c : carried) if (c == idx) return true;
        return false;
    }
    void tickBlink() { for (int i = 1; i < 15; ++i) if (blink[i] > 0) --blink[i]; }               // ⭐мигание: 1/тик (ZT 0108d6)
    bool iconVisible(int idx) const { int t = (idx >= 1 && idx < 15) ? blink[idx] : 0; return t != 3 && t != 1; }  // ZT паттерн: скрыта при T=3/1
    // Убрать предмет из инвентаря (боезапас кончился — как ZT FUN_10b00: слот очищается, переключение).
    // Освобождает слот; выбор сдвигается на оставшееся (или кулаки). Re-pickup вернёт его (has()→false).
    void dropItem(int idx) {
        int special = juneSpecialSlot(idx);
        if (juneSeparateItems && special >= 0) {
            if (juneSpecial[(size_t)special] != idx) return;
            juneSpecial[(size_t)special] = 0;
            owned[idx] = false; ammo[idx] = 0; blink[idx] = 0;
            return;
        }
        int p = -1; for (size_t i = 0; i < carried.size(); ++i) if (carried[i] == idx) { p = (int)i; break; }
        if (p < 0) return;
        if (ztReleaseEffects()) {
            if (idx == 10) laserUsed = 0;
            if (idx == 13) flameUsed = 0;
            carried[p] = -1;
            pickupRetry = true;
            owned[idx] = false;
            ammo[idx] = blink[idx] = 0;
            if (p == sel) switching = 1;
            return;
        }
        carried.erase(carried.begin() + p);
        owned[idx] = false; ammo[idx] = 0;
        if (carried.empty()) { sel = 0; current = -1; }
        else { if (sel > p || sel >= (int)carried.size()) sel = (sel > 0 ? sel - 1 : 0); syncCurrent(); }
        fire = 0; fireEnd = 5; meleeImpactAt = 0; projectileShotAt = 0; projectileShotItem = -1; spentItem = -1; heldRenderFire = 0; slide = 1.0; // сброс выстрела + анимация смены ствола
    }
    // Подобрать предмет в слот. true — добавлен НОВЫЙ слот; false — уже несём ИЛИ нет места (full).
    bool addItem(int idx) {
        if (idx < 1 || idx >= 15) return false;
        if (has(idx)) return false;                                       // уже в инвентаре
        int special = juneSpecialSlot(idx);
        if (juneSeparateItems && special >= 0) {
            juneSpecial[(size_t)special] = idx;
            owned[idx] = true;
            return true;
        }
        if (ztReleaseEffects()) {
            size_t count = unlimited ? carried.size() : std::min(carried.size(), size_t(capacity));
            auto end = carried.begin() + count;
            auto free = std::find(carried.begin(), end, -1);
            if (free != end) { *free = idx; owned[idx] = true; return true; }
        }
        if (!unlimited && (int)carried.size() >= capacity) return false; // слотов нет
        carried.push_back(idx); owned[idx] = true; return true;
    }
    void reset() { bool june = juneSeparateItems; *this = Inventory{}; juneSeparateItems = june; }
};

// BZT June RedMan (15EF8): выбирает случайный непустой из пяти слотов и снимает
// примерно четверть заряда, но никогда не забирает последнюю единицу предмета.
inline bool drainRandomInventory(Inventory& inv) {
    int candidates[5], count = 0;
    for (int id : inv.carried) {
        if (count >= 5) break;
        // 15EF8 сначала выбирает среди всех непустых HUD-слотов и лишь ПОТОМ
        // отказывается трогать выбранный слот, если в нём осталась одна единица.
        if (id > 0 && id < 15 && inv.ammo[id] > 0) candidates[count++] = id;
    }
    if (count == 0) return false;
    int id = candidates[enemyRng() % (uint32_t)count];
    if (inv.ammo[id] <= 1) return false;
    int loss = inv.ammo[id] / 4; if (loss < 1) loss = 1;
    inv.ammo[id] -= loss; if (inv.ammo[id] < 1) inv.ammo[id] = 1;
    return true;
}

// Отдача тела по кадру выстрела (таблица ZT @0x12828, индекс 905a): сдвиг Y вниз. 4-кадровая анимация.
static const int FIRE_RECOIL[6] = {0, 4, 7, 6, 3, 0};
inline int fireRecoil(int fire) { return (fire >= 0 && fire <= 5) ? FIRE_RECOIL[fire] : 0; }

// $11F14, indexed by the phase on entry to DrawHeldGrenade.
struct GrenadePose { int x, y, tile; };
constexpr GrenadePose grenadePoses[] = {
    {180,104,0}, {200,104,0}, {180,93,0}, {160,88,0}, {140,96,12}, {120,107,12}
};
// Дульная вспышка (тайл 0x50c) — ТОЛЬКО у пуле-/энергостволов (дизасм дисплей-хендлеров): пистолет/лазер/
// ракета/дробовик/пульс. Метательные (мина 2, граната 7) — бросок; огнемёт (13) — пламя (не вспышка).
inline bool fireHasFlash(int id) { return id == 8 || id == 10 || id == 11 || id == 12 || id == 14; }
// Rev A continues the laser and flamethrower in their held handlers.
inline bool fireAuto(int id) { return !ztReleaseEffects() && (id == 10 || id == 13 || id == 4); }
bool ztAmmoLow(const Inventory& inv, int id);
// Advances the held view once. Returns true when the HUD should warn about ammo.
bool updateZtHitscan(Inventory& inv, Level& level, const Camera& camera, bool held, bool pressed);
// Огнемёт (13) — непрерывная струя пламени вместо дульной вспышки/пули.
inline bool fireIsFlame(int id) { return id == 13; }
// Метательное (летящий снаряд по дуге/прямой): мина 2, граната 7, ракета 11.
inline bool fireIsProjectile(int id) { return id == 2 || id == 7 || id == 11; }

// Per-weapon экранные офсеты дисплея (Yoff,Xoff от дизасм-хендлеров; база ≈ 0). Хэндган-ссылка (0xd9,0x114).
// Используется для X-смещения (граната правее) — Y держим у низа (в нашем виде без кокпита спрайт целиком).
inline void heldOffset(int id, int& yoff, int& xoff) {
    yoff = 0xd9; xoff = 0x114;                       // дефолт (пистолет/лазер/дробовик/пульс/огнемёт)
    switch (id) {
        case 7:  yoff = 0xe8; xoff = 0x134; break;   // граната — правее
        case 11: yoff = 0xe1; xoff = 0x120; break;   // ракетница — чуть правее
        case 10: xoff = ztReleaseEffects() ? 0x118 - 3 : 0x118; break; // 125E6
        default: break;
    }
}

bool beginZtFlame(Inventory& inv);
bool ztFlameFuelLow(const Inventory& inv);
void updateZtFlame(Inventory& inv, Level& level, const Camera& camera, bool held);
void cycleWeapon(Inventory& inv, int dir);
void startZtMelee(Inventory& inv, bool up, bool down, bool right);
void updateHeld(Inventory& inv, double speed = 0.0);
void updateZtLighting(Inventory& inv, int tick);
int laserWallScale(const Camera& cam, const Level& level, const std::vector<double>& depth);

// ── ПОДБОР ПИКАПОВ (по аналогии с doorMap: множество «погашенных» клеток floor*1024+y*32+x) ──
inline std::unordered_set<int>& pickedSet() { static std::unordered_set<int> s; return s; }
inline void rcResetPickups() { pickedSet().clear(); }
inline int  pickKey(int f, int x, int y) { return cellKey(f, x, y); }
// idx предмета-в-инвентарь по celltype (icon 10 оружие / 11 предмет → idx = ct−0x18). Возвращает idx или −1.
// ⚠ ct0x25 = МЕДПАК (+HP, НЕ инвентарь) → −1 (обрабатывается в rcTryPickup отдельно). ОГНЕМЁТ-оружие
// (weapon-id 13) = пикап ct0x82 (НЕ ct0x25!). Лазерн. ВИНТОВКА = ct0x36 → 14 (НЕ laser-aimed-gun ct0x22=10).
inline int pickupItemIdx(uint8_t ct) {
    if (ct == 0x25) return -1;          // медпак — не инвентарный предмет (см. rcTryPickup)
    if (ct == 0x36) return 14;          // PULSE LASER (лазерн. винтовка, held block7), графика мира tile17
    if (ct == 0x82) return 13;          // FLAME THROWER (weapon-id 13, held block8) — ПИКАП ct0x82
    int ic = cellIcon(ct);
    if (ic != 10 && ic != 11) return -1;
    int idx = (int)ct - 0x18;
    if (idx >= 0 && idx < 15) return idx;
    return -1;
}
// Скрыт ли пикап-билборд (подобран) — для рендера в мире. main() ставит его в pickupHiddenFn (raycaster).
inline bool pickupIsConsumed(int f, int x, int y) { return pickedSet().count(pickKey(f, x, y)) > 0; }

// Спец-код возврата rcTryPickup для медпака (ct0x25): не инвентарный предмет, мгновенный +HP.
static const int PICK_MEDKIT = -2;

// Подобрать пикап под игроком. Возвращает подобранный idx (или −1; PICK_MEDKIT для медпака).
//  • МЕДПАК (ct0x25): +20 HP, Вольф в Rev A +40 HP (кап 100), не в инвентарь; не брать при полном HP (как ZT 0x11b7c).
//  • уже несём → добор боезапаса (consume).
//  • новый + есть слот → занять слот + боезапас + авто-выбор нового ствола (consume).
//  • новый + инвентарь ПОЛОН (5, не unlimited) → НЕ подбирать (оставить в мире, return −1).
void syncArmorCharges(Inventory& inv);
void inheritZtInventory(Inventory& inv, const GameData& gd, int fighter, int episode, int floor);
int rcTryPickup(Inventory& inv, const Level& lvl, int floor, double px, double py);   // weapons.cpp

// ⭐ЕДИНАЯ логика подбора в инвентарь (ZT addItem 0x11084). Возвращает true=ВЗЯТО (гасить клетку), false=НЕ брать
// (оставить на полу): инвентарь полон ИЛИ кап-блок (count==cap). Правки 2026-07-15 по дизасму (агент):
//   • КАП-БЛОК (ZT 110e6 `count==cap→d7=-1`): полностью заполнен (ammo>=cap) → НЕ подбирать (тактич.момент, ждёт пока станет меньше).
//   • РУКИ-vs-СЛОТ (ZT 11c02 читает $FF104A[0]): новое оружие → в РУКИ только если руки ПУСТЫ (кулаки, current==-1); иначе в слот.
//   • МИГАНИЕ (ZT $FF1052=3): blink[idx]=3 при подборе.
// amount: 0 = штатное кол-во из таблицы пикапа (ROM @0x11222); >0 = ОВЕРРАЙД (ROM -$6fcc @110cc:
// трофей с трупа солдата приходит с 2-3 ед., а не полным пикапом — corpse-give 1872e RNG-бит).
inline bool applyPickup(Inventory& inv, int idx, int amount = 0) {
    if (idx < 1 || idx >= 15) return false;
    bool firstTime = !inv.has(idx);
    bool handsEmpty = (inv.current == -1);                       // руки пусты (кулаки) ДО подбора
    if (firstTime) { if (!inv.addItem(idx)) return false; }      // новый + инвентарь полон (5) → на полу
    else if (inv.ammo[idx] >= ITEMS[idx].ammoCap && !(idx == 10 && inv.laserUsed) && !(idx == 13 && inv.flameUsed)) return false;  // ⭐КАП-БЛОК: полный → НЕ подбирать (остаётся на полу)
    inv.ammo[idx] += (amount > 0 ? amount : ITEMS[idx].ammoPickup);
    if (inv.ammo[idx] > ITEMS[idx].ammoCap) {
        inv.ammo[idx] = ITEMS[idx].ammoCap;
        if (idx == 10) inv.laserUsed = 0;
        if (idx == 13) inv.flameUsed = 0;
    }
    inv.blink[idx] = 3;                                          // ⭐мигание иконки (ZT $FF1052)
    if (ztReleaseEffects()) {
        if (firstTime) inv.switching = 1;
        return true;
    }
    if (firstTime && ITEMS[idx].weapon && handsEmpty) {          // ⭐новое оружие В РУКИ только при пустых руках
        for (size_t i = 0; i < inv.carried.size(); ++i) if (inv.carried[i] == idx) { inv.sel = (int)i; break; }
        inv.syncCurrent(); inv.slide = 1.0;
    } else inv.syncCurrent();                                    // руки заняты → новое падает в слот, sel не меняется
    return true;
}
// Выдать оружие/предмет в инвентарь (дроп с трупов). true = взято.
inline bool grantPickup(Inventory& inv, int idx, int amount = 0) { return applyPickup(inv, idx, amount); }
// Подбор оружия при шаге на труп. ⭐ROM 1872e/11084: трофей = 2-3 ед. боезапаса (RNG-бит → -$6fcc=0x200|0x300),
// НЕ полный пикап (пистолет 6/лазер 10 давали «слишком дофига»). Возвращает id или −1.
inline int rcTryCorpsePickup(Inventory& inv, const Camera& cam) {
    if (ztReleaseEffects() && (player().dead || player().hp <= 1)) return -1;
    int got = -1;
    corpsePickup(cam, [&](int wid) -> bool {
        const auto roll = enemyRng();
        if (wid == randomSoldierDrop) wid = (roll & 0x10) ? 10 : 7;
        const int amt = germanEnemies() ? (wid == 7 ? 1 : 2) + int((roll >> 16) & 1)
                                        : 2 + int((roll >> 8) & 1);
        if (grantPickup(inv, wid, amt)) { got = wid; return true; } return false; });
    return got;
}

// Тип ОТОБРАЖЕНИЯ оружия в руках (как jump-таблица дисплея 0x11d0c): 0=кулаки(два) / 1=ничего(мина) /
// 2=граната(бросок) / 3=тело(ствол/огнетушитель). Пассивные предметы (карта/сканер/жилет/костюм/фонарик/
// ноч.зрение) используют КУЛАКИ (их дисплей-хендлер = 0x11f3c).
inline int heldDisplayKind(int id) {
    if (id < 0) return 0;
    switch (id) {
        case 0: case 1: case 3: case 5: case 6: case 9: return 0;   // пассивные предметы → кулаки
        case 2: return 1;                                           // мина → ничего (display 0x11d48 rts)
        case 7: return 2;                                           // граната → бросок (display 0x11d4a)
        default: return 3;                                          // оружие + огнетушитель → тело
    }
}

// Урон hit-scan-оружия — D1 из фаер-хендлеров ZT (12eac/12f62/1303c/130de/12cfe): пистолет 1, лазер 3,
// дробовик 8, пульс 8, огнетушитель 8 (в ZT ×больше при заряде -0x6fd0 — пока не моделируем). Остальное 1.
inline int weaponDamage(int id) {
    switch (id) { case 8: return 1; case 10: return 3; case 12: return 8; case 14: return 8; case 4: return 8; default: return 1; }
}

// Полуширина КОНУСА автонаведения d1 (ZT fire-хендлеры): handgun 1 (боец0/2 = 4), laser 3, shotgun 8 (боец0 = 12),
// pulse 8 (боец0 = 12), foam 8. Больше d1 = шире авто-захват цели.
inline int coneWidth(int id) {
    int fg = playerFighter();
    switch (id) {
        case 8:  return (fg == 0 || fg == 2) ? 4 : 1;   // HANDGUN
        case 10: return 3;                               // LASER
        case 12: return (fg == 0) ? 12 : 8;             // SHOTGUN
        case 14: return (fg == 0) ? 12 : 8;             // PULSE
        case 4:  return 8;                               // FIRE EXT (пена)
        default: return 8;
    }
}
// Промах hit-scan — общий хвост fire-функций ROM (12f4e-паттерн): `jsr a8b6; bne → без импакта;
// bsr 12ad4 (импакт); jsr a5d4 (слом секретки) ВСЕГДА`.
// ⚠ ROM 12ad4 актёров НЕ проверяет — луч ПРОХОДИТ СКВОЗЬ ТРУПЫ (и живых) прямо к стене; трупы выстрел НЕ
// задевают/не стопают (фидбэк юзера: «выстрелы задевают трупы — неверно» + «нет импакта по стене за трупом»).
// ⭐«НЕБЕСНЫЕ» СТЕНЫ (12b18→13c36, 2026-07-22): окна станции / парапеты крыши (bulletSkyCellId по СЫРОМУ
// cellID) — выстрел уходит «в небо», импакт-СПРАЙТ не спавнится. Из приседа парапеты 03/A2/06..08 твёрдые.
// Дальность ИСКРЫ = 4 клетки (12af0: 32 шага × d5/8 = ⅛ кл; прежний коммент «31 кл» читал d7=0x1F как клетки).
// ⭐СЛОМ СЕКРЕТ-СТЕНЫ = ОТДЕЛЬНЫЙ луч a5d4 (VERIFIED 2026-07-22): 9 шагов × ¼ кл = 2.25 клетки,
// БЕЗ sky-фильтра (A2=ct7B на крыше ломается стоя, хотя импакта нет!), ломает ТОЛЬКО 0x79/0x7B/0x7F —
// 0x7D пулей НЕ ломается (только взрыв a6bc: ракета 14114/граната 13c16).
// ⭐Гейт a8b6/@a8cc: игрок СТОИТ на клетке лестницы/лифта → импакт-спрайт не рисуется (слом работает).
inline bool transitNoImpactCell(uint8_t ct) {                     // ненулевые записи таблицы @a8cc
    return (ct >= 0x12 && ct <= 0x17) || (ct >= 0x32 && ct <= 0x34) || (ct >= 0x3C && ct <= 0x3F) ||
           (ct >= 0x44 && ct <= 0x47) || (ct >= 0x4C && ct <= 0x4F) || (ct >= 0x51 && ct <= 0x53) ||
           (ct >= 0x55 && ct <= 0x57) || (ct >= 0x59 && ct <= 0x5B);
}
inline void traceMiss(Level& lvl, int floor, double px, double py, double dx, double dy) {
    const bool high = playerAimHigh();
    int pcx = (int)px, pcy = (int)py;
    const bool noImpact = (pcx >= 0 && pcy >= 0 && pcx < lvl.W && pcy < lvl.H) &&
                          transitNoImpactCell(lvl.cellType(floor, pcx, pcy));
    double x = px, y = py;
    for (int i = 0; i < 600; ++i) {
        double nx = x + dx * 0.06, ny = y + dy * 0.06; int cx = (int)nx, cy = (int)ny;
        if (cx < 0 || cy < 0 || cx >= lvl.W || cy >= lvl.H) return;
        uint8_t ct = lvl.cellType(floor, cx, cy);
        if (cellBlockedAt(ct, nx - cx, ny - cy)) {                // 1-я солидная клетка (13d48, диагональ-полуплоскость)
            const double hitD2 = (nx - px) * (nx - px) + (ny - py) * (ny - py);
            if (wallIsShootable(ct) && hitD2 <= SHOOTABLE_WALL_RANGE * SHOOTABLE_WALL_RANGE)
                requestDestruct(floor, cx, cy);                   // a5d4: слом БЕЗ sky-гейта, ≤2.25 кл
            // BZT June 12A16: попадание в стену вызывает 131AA с r=1 ещё до
            // визуального импакта.  Он может завести нишу в квадрате 3×3.
            triggerJuneNicheWalls(lvl, floor, cx, cy);
            // June 12A16 проверяет СЛЕДУЮЩИЙ шаг (d3+d5/d4+d6), но при
            // столкновении снимает сохранённый d3 со стека и создаёт актёра
            // по прежней позиции.  Эффект остаётся перед плоскостью стены,
            // а не оказывается внутри неё — особенно важно на косом угле.
            const double fxD2 = (x - px) * (x - px) + (y - py) * (y - py);
            if (!noImpact && fxD2 <= 16.0 &&
                !bulletSkyCellId(lvl, lvl.cellId(floor, cx, cy), high))
                spawnSparkA(x, y, floor);                          // ИМПАКТ ≤4 кл (12ad4 → актёр 15ad6, банк 0x1167be)
            return;
        }
        if ((nx - px) * (nx - px) + (ny - py) * (ny - py) > 31.0 * 31.0) return;
        x = nx; y = ny;
    }
}

// Legacy aim ray for the other builds.
inline double laserAimDepth(const Level& lvl, int floor, double px, double py, double dx, double dy) {
    const bool high = playerAimHigh();
    double x = px, y = py;
    for (int i = 0; i < 600; ++i) {
        double nx = x + dx * 0.06, ny = y + dy * 0.06; int cx = (int)nx, cy = (int)ny;
        if (cx < 0 || cy < 0 || cx >= lvl.W || cy >= lvl.H) return 1e9;
        if (cellBlockedAt(lvl.cellType(floor, cx, cy), nx - cx, ny - cy) &&
            !bulletSkyCellId(lvl, lvl.cellId(floor, cx, cy), high))
            return std::hypot(nx - px, ny - py);
        x = nx; y = ny;
    }
    return 1e9;
}

// ── ВЫСТРЕЛ (спавн актёров) ─────────────────────────────────────────────────────
// По типу оружия: hit-scan (пистолет 8 / ПП-лазер 10 / дробовик 12 / пульс 14 / огнетушитель 4) — МГНОВЕННО
// рейкаст-урон D1 (damageRay) → искра у стены ТОЛЬКО при промахе (как ZT: 0x12ad4 спавнит трассер лишь когда
// враг не задет; на попадании урон применяется напрямую). Ракета/граната — летящий снаряд → взрыв. Огнемёт —
// пламя. Мина — ставится ВПЕРЁД по трассе (до 8 клеток, ZT 12bfe). Пассивные предметы/кулаки — удар (melee).
void fireSpawn(const Inventory& inv, Level& lvl, const Camera& cam, bool meleeSwing = true,
               bool juneBuild = false, int coneWidthOverride = -1);   // weapons.cpp

// ── ДЕКОД held-графики: 8×8 4bpp тайлы в COLUMN-MAJOR блоке (порт _colmajor_block) ──
// tile(col,row) = startTile + col*H + row; каждый тайл — стандартный MD 8×8 (4 б/строка, hi-ниббл=левый).
inline void decode8(const uint8_t* s, uint8_t out[64]) {
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 4; ++c) { uint8_t b = s[r * 4 + c]; out[r * 8 + c * 2] = b >> 4; out[r * 8 + c * 2 + 1] = b & 0x0F; }
}
inline std::vector<uint8_t> decodeColMajor(const uint8_t* blockBase, int startTile, int ntiles, int W,
                                           int& outW, int& outH) {
    int H = (ntiles + W - 1) / W;
    outW = W * 8; outH = H * 8;
    std::vector<uint8_t> buf((size_t)outW * outH, 0);
    uint8_t t[64];
    for (int col = 0; col < W; ++col)
        for (int row = 0; row < H; ++row) {
            int k = col * H + row;
            if (k >= ntiles) continue;
            decode8(blockBase + (size_t)(startTile + k) * 32, t);
            for (int yy = 0; yy < 8; ++yy)
                for (int xx = 0; xx < 8; ++xx)
                    buf[(size_t)(row * 8 + yy) * outW + col * 8 + xx] = t[yy * 8 + xx];
        }
    return buf;
}

// ── РЕНДЕР ОРУЖИЯ В РУКАХ (низ-центр заданного РЕГИОНА вида) ──
// КАК В ИГРЕ (дизасм хендлеров 0x11f3c кулаки / 0x12404 пистолет и т.п.): held — аппаратный
// VDP-спрайт фикс. размера, пишется ПРЯМО в SAT: размер-байт 0x0B = 3 тайла×4 = 24×32 px (ракетница
// 4×3 = 32×24), тайл 0x500 = VRAM 0xA000, рисуется 1:1 БЕЗ масштабирования на экране 320×224, по
// центру-низу 3D-вида (Y=base+slide; slide 0..0x20=32px вниз при смене). Поэтому экранный масштаб =
// «нативные пиксели» (scale задаёт вызывающий = ширина_кадра/320). Спрайты пошире (ракетница) выходят
// шире при ТОМ ЖЕ scale — как в игре. Низом у низа региона, по центру; slide → вниз. Прозрачный idx 0.
inline double& weaponScale() { static double v = 1.0; return v; }   // тюнинг размера ствола (дефолт 1.0 = как в игре)

// Одно размещение спрайта: левый-верх (ox,oy) + зеркало.
template<class Put>
inline void blitHeld(Put put, const uint8_t* body, int sw, int sh, int scale,
                     int ox, int oy, bool hflip, int rx, int ry, int rw, int rh, const Palette& pal) {
    int dstW = sw * scale, dstH = sh * scale;
    for (int y = 0; y < dstH; ++y) {
        int fy = oy + y; if (fy < ry || fy >= ry + rh) continue;
        int sy = y / scale;
        for (int x = 0; x < dstW; ++x) {
            int fx = ox + x; if (fx < rx || fx >= rx + rw) continue;
            int sx = x / scale; if (hflip) sx = sw - 1 - sx;
            uint8_t i = body[(size_t)sy * sw + sx];
            if (i == 0) continue;                       // прозрачный
            put(fx, fy, pal.c[i]);
        }
    }
}

template<class Put>
inline void drawHeldRegion(Put put, int rx, int ry, int rw, int rh,
                           const GameData& gd, const Inventory& inv, int scale, WalkingBob bob) {
    if (inv.heldBankUpload || gd.heldGfx.empty() || gd.heldBlocks <= 0) return;
    const size_t HELD_BLOCK = 672;
    int id = inv.current;                               // −1 → кулаки
    if (id >= 0 && heldDisplayKind(id) == 0) id = -1;   // пассивный предмет → те же КУЛАКИ (ROM display 0x11f3c)
    int block = (id < 0) ? gd.heldBlockForId[0] : gd.heldBlockForId[id];
    if (block < 0 || block >= gd.heldBlocks) block = 0;
    const uint8_t* base = gd.heldGfx.data() + (size_t)block * HELD_BLOCK;
    int bw = (block == 6) ? 4 : 3;                      // ракетница: тело 4×3
    int nt = 12;
    if (juneEnemies()) { bw = (id < 0 || id == 11) ? 4 : 3; if (id < 0) nt = 16; }   // ⭐June: кулак = спрайт 4×4 (1208E, 0xF00), стволы 3×4 (118E0, 0xB00)
    int sw = 0, sh = 0;
    std::vector<uint8_t> body = decodeColMajor(base, 0, nt, bw, sw, sh);

    if (scale < 1) scale = 1;
    int dstW = sw * scale, dstH = sh * scale;
    const bool laser = usesZtGameplay(gd.build) && id == 10;
    int rec = fireRecoil(id == 11 || (usesZtGameplay(gd.build) && isZtHitscan(id)) ? inv.heldRenderFire : inv.fire);
    const int bobY = usesZtGameplay(gd.build) ? bob.pitch * scale
        : int(std::fabs(std::sin(inv.bobPhase)) * inv.bobAmt * 3.0 * scale);
    const int bobX = usesZtGameplay(gd.build) ? bob.offsetX(2 * scale)
        : int(std::sin(inv.bobPhase * 0.5) * inv.bobAmt * 3.0 * scale);
    int oy0 = ry + rh - dstH + (int)(inv.slide * (usesZtGameplay(gd.build) ? 32 * scale : dstH)) + bobY; // низом у низа региона; slide → вниз; +боб (вниз)
    const Palette& pal = gd.heldPal;
    if (id < 0) {
        // КУЛАКИ (хендлер 0x11f3c): статика — ДВА кулака у низа (сдвиг 0x58 нат.px). УДАР (дизасм 0x1219a):
        // бьёт ОДНА рука (правая/левая по punchSide — чередуется), тянется вверх-внутрь (пик кадр 2), второй
        // кулак на месте. Полный спрайт (клип к региону). Хит — на кадре 3 (рейкаст 16388, melee).
        int off = (int)(0x58 * scale);
        int x1 = rx + (rw - (off + dstW)) / 2 + bobX;      // левый кулак (+боб по X)
        int x2 = x1 + off;
        const int rightY = usesZtGameplay(gd.build) ? oy0 - 2 * bobY : oy0;                                 // правый кулак
        int up = rec * 4 * scale, conv = rec * 2 * scale;  // джеб бьющей руки (вверх+к центру)
        bool punchRight = (inv.punchSide == 0);
        // левый кулак (без флипа)
        if (punchRight) blitHeld(put, body.data(), sw, sh, scale, x1, oy0, false, rx, ry, rw, rh, pal);
        else            blitHeld(put, body.data(), sw, sh, scale, x1 + conv, oy0 - up, false, rx, ry, rw, rh, pal);
        // правый кулак (hflip)
        if (punchRight) blitHeld(put, body.data(), sw, sh, scale, x2 - conv, rightY - up, true, rx, ry, rw, rh, pal);
        else            blitHeld(put, body.data(), sw, sh, scale, x2, rightY, true, rx, ry, rw, rh, pal);
    } else {
        int yoff, xoff; heldOffset(id, yoff, xoff);
        int dx = (xoff - 0x114) * scale;                // per-weapon гориз. смещение (граната/ракета правее)
        int raise = (yoff - 0xd9) * scale;              // нативно низкие (граната/ракета) ПОДНИМАЕМ: в нашем
                                                        // виде нет кокпита, режущего низ → показываем целиком
        bool gun = fireHasFlash(id), flame = fireIsFlame(id), thrown = (id == 2 || id == 7);
        int oy = oy0 - raise + (thrown ? -rec * 2 * scale : rec * scale);  // ствол/огнемёт — отдача вниз; бросок — вверх
        int ox = rx + (rw - dstW) / 2 + dx + bobX;      // один спрайт, со смещением (+боб по X)
        if (usesZtGameplay(gd.build) && id == 7 && inv.heldRenderFire > 0) {
            const auto pose = grenadePoses[std::min(inv.heldRenderFire, 5)];
            ox += (pose.x - grenadePoses[0].x) * scale - bobX;
            oy = oy0 - raise - bobY + (pose.y - grenadePoses[0].y) * scale;
            if (pose.tile) {
                body = decodeColMajor(base, pose.tile, 9, 3, sw, sh);
            }
        } else if (id == 11) ox += rec * scale;
        blitHeld(put, body.data(), sw, sh, scale, ox, oy, false, rx, ry, rw, rh, pal);
        // ВСПЫШКА/ПЛАМЯ (тайлы 12-20 = 3×3): у стволов — дульная вспышка на кадре 2; у ОГНЕМЁТА — непрерывное
        // пламя пока стреляем (fire>0), как в игре (0x1282e рисует струю всё время удержания). Выше дула.
        if ((gun && inv.fire == 2) || (flame && inv.fire > 0)) {
            int fw = 0, fh = 0;
            std::vector<uint8_t> flash = decodeColMajor(base, 12, 9, 3, fw, fh);
            int fox = ox + (id == 11 ? -5 * scale : laser ? -2 * scale : usesZtGameplay(gd.build) && id == 8 ? -scale : (dstW - fw * scale) / 2);
            int foy = oy - (id == 11 ? 8 : laser ? 7 : 9) * scale;
            blitHeld(put, flash.data(), fw, fh, scale, fox, foy, false, rx, ry, rw, rh, pal);
        }
    }
}

// Экранный масштаб ствола: нативный спрайт рисуется 1:1 на экране 320px → scale = ширина_кадра/320.
inline int heldScaleFor(int frameW) {
    int s = (int)((double)frameW / 320.0 * weaponScale() + 0.5);
    return s < 1 ? 1 : s;
}

// Главный вид: ствол на весь FB (низ-центр).
template<class Put>
inline void drawHeldNative(Put put, int vx, int vy, int vw, int vh, const GameData& gd, const Inventory& inv, WalkingBob bob);
inline void drawHeldWeapon(FB& fb, int vw, int vh, const GameData& gd, const Inventory& inv, WalkingBob bob) {
    if (usesZtGameplay(gd.build)) {
        const int scale = heldScaleFor(vw);
        drawHeldNative([&](int x, int y, uint32_t color) {
            fb.rect(vw / 2 + (x - 160) * scale, vh + (y - HUD_VY - HUD_VH) * scale,
                    scale, scale, color);
        }, HUD_VX, HUD_VY, HUD_VW, HUD_VH, gd, inv, bob);
        return;
    }
    drawHeldRegion([&](int x, int y, uint32_t c) { fb.put(x, y, c); }, 0, 0, vw, vh, gd, inv,
                   heldScaleFor(vw), bob);
}

// ── ЛАЗЕРНЫЙ ПРИЦЕЛ laser aimed gun (id 10) — ⭐VERIFIED дизасм 12632-1268e ────────────────────────
// Точка НЕ трассируется лучом: это 8×8 спрайт у ЦЕНТРА окна. X = центр + 4·sway (покачивание ходьбы;
// sway подмешан и в угол камеры — точка честно следит за прицелом), Y = центр − 2·recoil (подброс при
// выстреле, таблица 12828). РАЗМЕР = 5 ступеней (тайлы 0x354..0x358) от scale = 0x10000/dist центральной
// колонны z-буфера. Точка использует ту же линию CRAM, что и оружие.
template<class Put>
inline void drawLaserSight(Put put, int vx, int vy, int vw, int vh, const GameData& gd, const Inventory& inv,
                           int scale, WalkingBob bob) {
    if (inv.heldBankUpload || inv.current != 10) return;
    int sz = scale >> 4; if (sz > 4) sz = 4;             // ступень размера 0..4 (ZT 1266a-12682)
    int us = vw / 320; if (us < 1) us = 1;               // масштаб региона (нативный px тайла)
    if (usesZtGameplay(gd.build)) {
        // $12632: SAT origin (157,78) relative to viewport center (160,80).
        const int x = vx + vw / 2 + bob.offsetX(4 * us) - 3 * us;
        const int y = vy + vh / 2 - (2 + 2 * fireRecoil(inv.heldRenderFire)) * us;
        blitHeld(put, gd.laserDots[sz].data(), 8, 8, us, x, y, false, vx, vy, vw, vh, nvActive() ? gd.nvHeldPal : gd.heldPal);
        return;
    }
    const int bx = int(std::sin(inv.bobPhase * 0.5) * inv.bobAmt * 4.0);
    int cx = vx + vw / 2 + bx * us, cy = vy + vh / 2 - 2 * fireRecoil(inv.fire) * us;
    const uint32_t CORE = 0xFFFF2424u, RIM = 0xFF6D2400u;   // CRAM 0x022E ярко-красный / 0x0026 тёмный
    auto plot = [&](int gx, int gy, uint32_t c) {           // «пиксель тайла» = квадрат us×us
        for (int yy = 0; yy < us; ++yy) for (int xx = 0; xx < us; ++xx)
            put(cx + gx * us + xx, cy + gy * us + yy, c);
    };
    switch (sz) {
        case 0:                                             // далеко: 1px ядро + крестик-кайма (тайл 0x354)
            plot(0, 0, CORE); plot(-1, 0, RIM); plot(1, 0, RIM); plot(0, -1, RIM); plot(0, 1, RIM); break;
        case 1: case 2:                                     // 3×3 квадрат (0x355 тусклее / 0x356 ярче)
            for (int gy = -1; gy <= 1; ++gy) for (int gx = -1; gx <= 1; ++gx)
                plot(gx, gy, ((gx == 0 && gy == 0) || sz == 2) ? CORE : RIM);
            break;
        case 3:                                             // 5×5 ромб (0x357)
            for (int gy = -2; gy <= 2; ++gy) for (int gx = -2; gx <= 2; ++gx) {
                int m = std::abs(gx) + std::abs(gy); if (m > 2) continue;
                plot(gx, gy, m <= 1 ? CORE : RIM);
            }
            break;
        default:                                            // в упор: 5×5 плотный (0x358)
            for (int gy = -2; gy <= 2; ++gy) for (int gx = -2; gx <= 2; ++gx)
                plot(gx, gy, (std::abs(gx) == 2 && std::abs(gy) == 2) ? RIM : CORE);
            break;
    }
}

// ⭐ПОЗЫ КУЛАКОВ (АВТОГЕН из ROM таблицы 0x1219a): [вариант 0=обычный/1=верхний/2=нога][рука 0=L/1=R][фаза 0-2] →
// 1-2 VDP-спрайта. ТОЧНЫЕ размеры/тайлы/позиции (SAT из фрейм-таблицы). Обычный=кулак 3×4; верхний=2 кулака
// (3×4 + предплечье 3×3 tile+12); нога=замах/возврат 4×1 (tile+16 боот) + удар 4×4 (tile+0, выпад). Экран=raw−0x80.
struct FistSpr { int tileOff, w, h, x, y; bool hflip; };
struct FistPose { FistSpr s[2]; int n; };
static const FistPose FIST_POSE[3][2][3] = {
  { // NORMAL (idle-блок 0x16c2b8, кулак 3×4)
    { {{{0,3,4,116,96,0},{0,0,0,0,0,0}},1}, {{{0,3,4,128,88,0},{0,0,0,0,0,0}},1}, {{{0,3,4,116,96,0},{0,0,0,0,0,0}},1} },
    { {{{0,3,4,180,96,1},{0,0,0,0,0,0}},1}, {{{0,3,4,168,88,1},{0,0,0,0,0,0}},1}, {{{0,3,4,180,96,1},{0,0,0,0,0,0}},1} },
  },
  { // UPPER (idle-блок, кулак 3×4 + предплечье 3×3 tile+12 НИЖЕ, 2-й спрайт @rs+0x30)
    { {{{0,3,4,119,84,0},{12,3,3,119,116,0}},2}, {{{0,3,4,134,64,0},{12,3,3,134,96,0}},2}, {{{0,3,4,119,84,0},{12,3,3,119,116,0}},2} },
    { {{{0,3,4,177,84,1},{12,3,3,177,116,1}},2}, {{{0,3,4,162,64,1},{12,3,3,162,96,1}},2}, {{{0,3,4,177,84,1},{12,3,3,177,116,1}},2} },
  },
  { // KICK (action-блок 0x16c038: замах/возврат нога 4×1 tile+16, удар выпад 4×4 tile+0)
    { {{{16,4,1,112,112,1},{0,0,0,0,0,0}},1}, {{{0,4,4,128,88,1},{0,0,0,0,0,0}},1}, {{{16,4,1,148,112,1},{0,0,0,0,0,0}},1} },
    { {{{16,4,1,176,112,0},{0,0,0,0,0,0}},1}, {{{0,4,4,160,88,0},{0,0,0,0,0,0}},1}, {{{16,4,1,140,112,0},{0,0,0,0,0,0}},1} },
  },
};

// ── BZT June: SAT-анимации оружия в руках ───────────────────────────────────
// В June графика лежит в VRAM с базового тайла 0x4EF. Таблицы 11AAA и
// 1205E..120CE содержат готовые записи SAT: Y, размер, атрибут/тайл, X.
// Рисуем их напрямую, а не применяем ZT-таблицы FIST_POSE и условную отдачу.
struct JuneHeldSpr { int y, size, attr, x; };

inline int juneHeldSprW(int size) { return ((size >> 2) & 3) + 1; }
inline int juneHeldSprH(int size) { return (size & 3) + 1; }

template<class Put>
inline void blitJuneHeldSpr(Put put, int vx, int vy, int vw, int vh, const Palette& pal,
                            const uint8_t* vram, size_t vramBytes, const JuneHeldSpr& s, int bobX, int bobY) {
    const int w = juneHeldSprW(s.size), h = juneHeldSprH(s.size);
    const int tile = (s.attr & 0x7FF) - 0x4EF;
    if (!vram || tile < 0 || tile + w * h > (int)vramBytes / 32) return;
    int ow = 0, oh = 0;
    std::vector<uint8_t> pixels = decodeColMajor(vram, tile, w * h, w, ow, oh);
    const bool hflip = (s.attr & 0x0800) != 0, vflip = (s.attr & 0x1000) != 0;
    const int ox = s.x - 0x80 + bobX, oy = s.y - 0x80 + bobY;
    for (int y = 0; y < oh; ++y) {
        const int fy = oy + y; if (fy < vy || fy >= vy + vh) continue;
        const int sy = vflip ? oh - 1 - y : y;
        for (int x = 0; x < ow; ++x) {
            const int fx = ox + x; if (fx < vx || fx >= vx + vw) continue;
            const int sx = hflip ? ow - 1 - x : x;
            const uint8_t i = pixels[(size_t)sy * ow + sx];
            if (i) put(fx, fy, pal.c[i]);
        }
    }
}

template<class Put>
inline void drawHeldNativeJune(Put put, int vx, int vy, int vw, int vh, const GameData& gd, const Inventory& inv) {
    if (inv.heldBankUpload || gd.heldGfx.empty() || gd.heldBlocks <= 0) return;
    const Palette& pal = gd.heldPal;
    const int bobY = (int)(std::fabs(std::sin(inv.bobPhase)) * inv.bobAmt * 2.5) + (int)(inv.slide * 40.0);
    const int bobX = (int)(std::sin(inv.bobPhase * 0.5) * inv.bobAmt * 3.0);
    auto sprRaw = [&](const uint8_t* bank, size_t bytes, int y, int size, int attr, int x) {
        blitJuneHeldSpr(put, vx, vy, vw, vh, pal, bank, bytes, {y, size, attr, x}, bobX, bobY);
    };
    auto spr = [&](const std::vector<uint8_t>& bank, int y, int size, int attr, int x) {
        sprRaw(bank.data(), bank.size(), y, size, attr, x);
    };
    auto weaponBank = [&](int id) -> const uint8_t* {
        if (id < 0 || id >= 15) return nullptr;
        int block = gd.heldBlockForId[id];
        if (block < 0 || block >= gd.heldBlocks) return nullptr;
        return gd.heldGfx.data() + (size_t)block * 672;
    };

    const int id = inv.current;
    const int kind = heldDisplayKind(id);
    if (kind == 1) return;  // мина: дисплейный обработчик June — rts

    if (kind == 0) {
        if (gd.juneHandsGfx.empty()) return;
        static const JuneHeldSpr IDLE[2] = {
            {0xE9, 0x0F, 0xA4EF, 0x0DA}, {0xE9, 0x0F, 0xACEF, 0x146},
        };
        static const JuneHeldSpr PUNCH2[7][2] = {
            {{0xF0,0x0F,0xA4EF,0x0E3},{0,0,0,0}}, {{0xE8,0x0F,0xA4EF,0x0E8},{0,0,0,0}},
            {{0xE8,0x0E,0xACFF,0x0F7},{0xE8,0x0A,0xAD0B,0x0DF}}, {{0xE0,0x0E,0xACFF,0x101},{0xE0,0x0A,0xAD0B,0x0E9}},
            {{0xE8,0x0E,0xACFF,0x0F7},{0xE8,0x0A,0xAD0B,0x0DF}}, {{0xE8,0x0F,0xA4EF,0x0E8},{0,0,0,0}},
            {{0xF0,0x0F,0xA4EF,0x0E3},{0,0,0,0}},
        };
        static const JuneHeldSpr PUNCH3[7][2] = {
            {{0xF0,0x0F,0xACEF,0x145},{0,0,0,0}}, {{0xE8,0x0F,0xACEF,0x140},{0,0,0,0}},
            {{0xE8,0x0E,0xA4FF,0x131},{0xE8,0x0A,0xA50B,0x151}}, {{0xE0,0x0E,0xA4FF,0x127},{0xE0,0x0A,0xA50B,0x147}},
            {{0xE8,0x0E,0xA4FF,0x131},{0xE8,0x0A,0xA50B,0x151}}, {{0xE8,0x0F,0xACEF,0x140},{0,0,0,0}},
            {{0xF0,0x0F,0xACEF,0x145},{0,0,0,0}},
        };
        // loc_11E70 / unk_120CE.  В таблице ТРИ записи на режим (mode*24),
        // а не общий набор фаз: 0 = Down+Right, 1 = Down.
        static const JuneHeldSpr KICK[2][3] = {
            {{0xF0,0x0C,0xACFF,0x0F0}, {0x0D8,0x0F,0xACEF,0x100}, {0x0F0,0x0C,0xACFF,0x114}},
            {{0xF0,0x0C,0xA4FF,0x130}, {0x0D8,0x0F,0xA4EF,0x120}, {0xF0,0x0C,0xA4FF,0x10C}},
        };
        // 11AD2/11E70 сначала используют текущий $6F76 для SAT, а затем
        // инкрементируют его. heldRenderFire сохраняет эту фазу, в том числе
        // завершающую f=3 кика / f=7 удара, уже после сброса inv.fire.
        const int frame = inv.heldRenderFire;
        if (frame == 0) { for (const JuneHeldSpr& s : IDLE) spr(gd.juneHandsGfx, s.y, s.size, s.attr, s.x); return; }
        const int mode = (inv.junePunchMode >= 0 && inv.junePunchMode <= 3) ? inv.junePunchMode : 3;
        if (mode < 2) {
            // f=1 загружает kick-графику без SAT-позы; f=2/3 — две позы ноги.
            if (frame <= 1 || frame >= 4 || gd.juneLegKickGfx.empty()) return;
            const JuneHeldSpr& s = KICK[mode][frame - 2];
            spr(gd.juneLegKickGfx, s.y, s.size, s.attr, s.x);
        } else {
            const JuneHeldSpr* pose = (mode == 2 ? PUNCH2 : PUNCH3)[frame > 7 ? 6 : frame - 1];
            for (int i = 0; i < 2; ++i) if (pose[i].size) spr(gd.juneHandsGfx, pose[i].y, pose[i].size, pose[i].attr, pose[i].x);
        }
        return;
    }

    const uint8_t* bank = weaponBank(id);
    if (!bank) return;
    // См. комментарий выше у кулаков: f — значение до port-side инкремента.
    const int f = inv.heldRenderFire > 0 ? inv.heldRenderFire
                                         : (inv.fire > 1 ? inv.fire - 1 : inv.fire);
    if (id == 7) {  // граната: шесть записей SAT 11AAA, последняя фаза — отпускание
        static const JuneHeldSpr GREN[5] = {
            {0x0E8,0x0B,0xA4EF,0x148}, {0x0DD,0x0B,0xA4EF,0x134}, {0x0D8,0x0B,0xA4EF,0x120},
            {0x0E0,0x0A,0xA4FB,0x10C}, {0x0EB,0x0A,0xA4FB,0x0F8},
        };
        if (f == 0) sprRaw(bank, 672, 0x0E8, 0x0B, 0xA4EF, 0x134);
        else { const JuneHeldSpr& s = GREN[f > 5 ? 4 : f - 1]; sprRaw(bank, 672, s.y, s.size, s.attr, s.x); }
        return;
    }

    // Общая таблица off_1276A = {0,4,7,6,3,0}. В June она смещает экранный Y;
    // у gunrock (id 11) то же смещение применяется ещё и к X.
    static const int RECOIL[5] = {0, 4, 7, 6, 3};
    int rawY = 0x0D9, rawX = 0x114, size = 0x0B;
    if (id == 10) rawX = 0x118 - 3;
    else if (id == 11) { rawY = 0x0E1; rawX = 0x120; size = 0x0E; }
    const int recoil = (f > 0 && f < 5) ? RECOIL[f] : 0;
    rawY += recoil; if (id == 11) rawX += recoil;
    sprRaw(bank, 672, rawY, size, 0xA4EF, rawX);

    // Вспышки — отдельный 3×3 спрайт с tile 0x4FB. Они показаны только в первом
    // активном кадре: обработчик уже инкрементировал $6F76 и сравнивает с 2.
    if (f == 1) {
        if (id == 8)       sprRaw(bank, 672, rawY - 9, 0x0A, 0xA4FB, rawX - 1);
        else if (id == 10) sprRaw(bank, 672, rawY - 7, 0x0A, 0xA4FB, rawX - 2); // 12526: X=$118−5, тело=$118−3
        else if (id == 11) sprRaw(bank, 672, rawY - 8, 0x0A, 0xA4FB, rawX - 5);
        else if (id == 12 || id == 14) sprRaw(bank, 672, rawY - 5, 0x0A, 0xA4FB, rawX - 1);
    }
    // Огнетушитель не использует вспышку: его струя — движущийся 3×3 блок на каждом
    // кадре 1218E. Огнемёт (13) в June выводит только основной спрайт; пламя — актёр мира.
    if (id == 4 && f > 0 && f < 4) sprRaw(bank, 672, rawY - 29 + 8 * (f + 1), 0x0A, 0xA4FB, rawX - 10);
}

// ── ПИКСЕЛЬ-В-ПИКСЕЛЬ оружие в руках для REFERENCE (нативный экран 320×224, scale 1) ──────────────
// Координаты — ТОЧНО из дизасм-хендлеров (SAT), put(x,y,c) пишет в кадр 320×224, клип к 3D-окну
// [vx..vx+vw]×[vy..vy+vh] (как кокпит режет низ оружия в оригинале). Анимации: отдача (0x12828), вспышка
// (0x50c), бросок гранаты (table 0x11f14), удар кулаков (table 0x1219a — рука+предплечье, одна сторона).
template<class Put>
inline void drawHeldNative(Put put, int vx, int vy, int vw, int vh, const GameData& gd, const Inventory& inv, WalkingBob bob) {
    if (inv.heldBankUpload || gd.heldGfx.empty() || gd.heldBlocks <= 0) return;
    if (gd.build == Build::BZT_June) { drawHeldNativeJune(put, vx, vy, vw, vh, gd, inv); return; }
    const Palette& pal = usesZtGameplay(gd.build) && nvActive() ? gd.nvHeldPal : gd.heldPal;
    const int bobY = usesZtGameplay(gd.build) ? bob.pitch + int(inv.slide * 32)
        : int(std::fabs(std::sin(inv.bobPhase)) * inv.bobAmt * 2.5) + int(inv.slide * 40);
    const int bobX = usesZtGameplay(gd.build) ? bob.offsetX(2)
        : int(std::sin(inv.bobPhase * 0.5) * inv.bobAmt * 3);
    // блит блока (startTile..+ntiles, ширина W) в нативные экранные (sx,sy), клип к окну, прозрачный idx0.
    auto blit = [&](int block, int startTile, int ntiles, int W, int sx, int sy, bool hflip, bool action = false, bool vflip = false) {
        const uint8_t* bp;
        if (action) { if (gd.fistAction.empty()) return; bp = gd.fistAction.data(); }   // блок ДЕЙСТВИЯ кулаков (0x16c038)
        else { if (block < 0 || block >= gd.heldBlocks) return; bp = gd.heldGfx.data() + (size_t)block * 672; }
        int ow = 0, oh = 0;
        std::vector<uint8_t> buf = decodeColMajor(bp, startTile, ntiles, W, ow, oh);
        for (int y = 0; y < oh; ++y) {
            int fy = sy + y + bobY; if (fy < vy || fy >= vy + vh) continue;
            for (int x = 0; x < ow; ++x) {
                int fx = sx + x + bobX; if (fx < vx || fx >= vx + vw) continue;
                int xx = hflip ? ow - 1 - x : x;
                uint8_t i = buf[(size_t)(vflip ? oh - 1 - y : y) * ow + xx]; if (!i) continue;
                put(fx, fy, pal.c[i]);
            }
        }
    };
    int id = inv.current, f = inv.fire;
    int kind = heldDisplayKind(id);
    if (kind == 1) return;                                 // МИНА — в руках ничего (просто ставится)
    if (kind == 0) {                                       // КУЛАКИ (и пассивные предметы: сканер/жилет/костюм…)
        const bool release = usesZtGameplay(gd.build);
        if (release) f = inv.heldRenderFire;
        if (f == 0) {                                      // статика: два кулака (block0 3×4) X104/X192 Y107
            blit(0, 0, 12, 3, 104, 107, false);
            blit(0, 0, 12, 3, 192, usesZtGameplay(gd.build) ? 107 - 2 * bob.pitch : 107, true);
        } else {                                           // ⭐УДАР (ZT table 0x1219a): 5 вариантов, ТОЧНЫЕ спрайты FIST_POSE
            const bool kick = release && inv.punchVariant == 2;
            if (kick && (f == 1 || f == 5)) return; // DMA-only visits
            const int fr = std::clamp(f - (kick ? 2 : 1), 0, 2);
            int side = (inv.punchSide != 0) ? 1 : 0;                  // рука (0=L / 1=R)
            int var  = (inv.punchVariant >= 0 && inv.punchVariant <= 2) ? inv.punchVariant : 0;
            const FistPose& po = FIST_POSE[var][side][fr];
            // ⭐БЛОК ГРАФИКИ: ТОЛЬКО КИК (-$6fa4<2) DMA-свапит action-блок 0x16c038 (ZT 11f3c: cmpi #2,-$6fa4;bcc);
            // обычный/верхний БЕЗ свапа → idle-блок 0x16c2b8 (heldBlock0). Оттого кик читался из idle = мусор.
            bool useAction = (var == 2);
            for (int i = 0; i < po.n; ++i) {                          // 1-2 спрайта (верхний = 2), точный размер w×h/тайл
                const FistSpr& s = po.s[i];
                blit(0, s.tileOff, s.w * s.h, s.w, s.x - (release ? bobX : 0),
                     s.y - (release ? bobY : 0), s.hflip, useAction);
            }
        }
        return;
    }
    int block = (id >= 0 && id < 15) ? gd.heldBlockForId[id] : 0;
    int bw = (block == 6) ? 4 : 3;
    int yoff, xoff; heldOffset(id, yoff, xoff);
    int sx = xoff - 0x80, sy = yoff - 0x80;                // нативная экранная позиция тела
    if (kind == 2) {                                       // ГРАНАТА: статика или бросок (table 0x11f14)
        const int phase = usesZtGameplay(gd.build) ? inv.heldRenderFire : f;
        if (phase <= 0) { blit(block, 0, 12, 3, sx, sy, false); return; }
        const auto pose = grenadePoses[std::min(phase, 5)];
        // Active SAT records use absolute coordinates, independent of walking bob.
        const bool absolute = usesZtGameplay(gd.build);
        blit(block, pose.tile, pose.tile ? 9 : 12, 3, pose.x - (absolute ? bobX : 0),
             pose.y - (absolute ? bobY : 0), false);
        return;
    }
    const bool release = usesZtGameplay(gd.build);
    const int rec = fireRecoil(release || id == 11 ? inv.heldRenderFire : f);
    sy += rec;
    if (id == 11) sx += rec;
    if (release) {
        // Earlier SAT entries win. Paint the second sprite first, using the updated phase.
        if (id == 4 && f >= 2 && f <= 4)
            blit(block, 12, 9, 3, sx - 10, sy - 29 + 8 * f, f & 1, false, f & 2);
        if (fireHasFlash(id) && f == 2) {
            const int dx = id == 11 ? 5 : id == 10 ? 2 : 1;
            const int dy = id == 11 ? 8 : id == 10 ? 7 : id == 8 ? 9 : 5;
            blit(block, 12, 9, 3, sx - dx, sy - dy, false);
        }
    }
    blit(block, 0, 12, bw, sx, sy, false);
    if (!release && ((fireHasFlash(id) && f == 2) || (fireIsFlame(id) && f > 0)))
        blit(block, 12, 9, 3, sx - (id == 11 ? 5 : 1), sy - (id == 11 ? 8 : 9), false);
}

// ── HUD ИНВЕНТАРЯ (REFERENCE): карусель иконок в 5 верхних панелях кокпита + счётчик боезапаса ────
// Дисплей FUN_0108d6: 5 слотов на экр. X = 40/88/144/200/248 (= sprite 0xa8/0xd8/0x110/0x148/0x178),
// Y≈3 (верх). Центр (X=144) = ТЕКУЩИЙ (карусель: carried[sel] по центру, соседи вокруг, обмотка при ≥5).
// Иконка 32×32 (имя+картинка+ammo запечены) рисуется поверх панели (прозрачный idx0 → видна сетка).
// Боезапас оружия — МАЛЕНЬКИЙ номер ZT-шрифтом (4×6) в НИЗ-ЛЕВО иконки (как FUN_1DF54: тайл 3 = низ-лев.
// угол, VRAM 0x9600+slot·0x200+0x68), НЕ широкая полоса (та перекрывала ствол). Неогранич.: окно 5 вокруг sel.
void drawInventoryHud(uint32_t* frame, int FW, int FH, const GameData& gd, const Inventory& inv);   // weapons.cpp

// Цвет HP-числа по ZT (d98e: спрайт-палитра 0x20D2 индексы 7/6/5 по HP) — ЖЁЛТ→ОРАНЖ→КРАСН (НЕ зелёный!).
// Пороги масок: HP>80 idx7, >40 idx6, иначе idx5 (предупр. текст.asm d952<50/d970<15).
inline uint32_t hpColor(int hp) { return (hp > 60) ? 0xFFFCFC24u : (hp > 20 ? 0xFFD86C24u : 0xFFFC2424u); }

// Общий вывод N цифр значения val шрифтом Numbers ZT (fontNum 0x16E618, как d98e/1e00e) в кадр кокпита
// 320×224; 2-тон дизер (cHi/cLo по чётности rx+ry). x/y — левый-верхний угол первой цифры, sc — масштаб (ZT=1).
// bgHi/bgLo != 0 → ЗАЛИВАТЬ плитку (ZT d98e: font|mask — фон плитки в цвет, штрих цифры контрастный);
// 0 → прозрачный фон (штрих в cHi/cLo, как счётчик врагов 1e00e). Дизер по чётности rx+ry.
inline void drawHudDigits(uint32_t* frame, int FW, int FH, const ZtFont& f, int x, int y, int sc,
                          int val, int ndig, uint32_t cHi, uint32_t cLo, uint32_t bgHi = 0, uint32_t bgLo = 0) {
    if (!f.have) return;
    bool fill = (bgHi != 0 || bgLo != 0);
    for (int di = 0; di < ndig; ++di) {
        int place = 1; for (int k = 0; k < ndig - 1 - di; ++k) place *= 10;
        int a = '0' + (val / place) % 10; if (a < 0 || a >= 128 || !f.supported[a]) continue;
        for (int ry = 0; ry < 8; ++ry) { uint8_t row = f.glyph[a][ry];
            for (int rx = 0; rx < 8; ++rx) {
                bool on = row & (1 << rx);
                if (!on && !fill) continue;                          // прозрачный фон
                uint32_t c = on ? (((rx + ry) & 1) ? cHi  : cLo)     // штрих цифры
                                : (((rx + ry) & 1) ? bgHi : bgLo);   // фон плитки (health-тинт)
                for (int yy = 0; yy < sc; ++yy) for (int xx = 0; xx < sc; ++xx) {
                    int fx = x + (di * 8 + rx) * sc + xx, fy = y + ry * sc + yy;
                    if (fx >= 0 && fx < FW && fy >= 0 && fy < FH) frame[(size_t)fy * FW + fx] = c;
                }
            } }
    }
}
// HP-ИНДИКАТОР (REFERENCE, ZT d98e): 2 цифры Plane A @VRAM 0xC4CA = кол 37, ряд 9 = ЭКРАН (296,72), 8×8 тайлы —
// в ЖЁЛТОМ LCD-слоте справа сверху кокпита. Цвет по HP (спрайт-палитра 0x20D2 idx 7/6/5, дизер 0x77→0x55).
// (Прежняя позиция (254,104) sc=2 была неверна — не совпадала со слотом кокпита.)
inline void drawHpHud(uint32_t* frame, int FW, int FH, const GameData& gd) {
    const PlayerState& p = player();
    int hp = usesZtGameplay(gd.build) ? ztHudHealth(p.hp) : std::clamp(p.hp, 0, 99);
    int hi, lo;                                                         // дизер-индексы спрайт-палитры по HP (маски d98e)
    if      (hp > 80) { hi = lo = 7; }                                  // 0x77 жёлтый
    else if (hp > 60) { hi = 7; lo = 6; }                              // 0x76
    else if (hp > 40) { hi = lo = 6; }                                  // 0x66 оранжевый
    else if (hp > 20) { hi = 6; lo = 5; }                              // 0x65
    else              { hi = lo = 5; }                                  // 0x55 красный
    // ZT d98e (font|mask): ШТРИХ цифры = health-цвет idx 7/6/5 (ЖЁЛТ→ОРАНЖ→КРАСН по HP), ФОН плитки = idx 0xF (#000000).
    const Palette& pal = usesZtGameplay(gd.build) ? gd.hudIconPal : gd.heldPal;
    uint32_t black = pal.c[0xF];
    if (usesZtGameplay(gd.build)) std::swap(hi, lo); // $DA2E: even scanline starts with the high nibble
    drawHudDigits(frame, FW, FH, gd.fontNum, 296, 72, 1, hp, 2, pal.c[hi], pal.c[lo], black, black);
}
// СЧЁТЧИК НЕУБИТЫХ ВРАГОВ (REFERENCE, ZT 1e00e): 2 цифры Plane A @VRAM 0xC482 = кол 1, ряд 9 = ЭКРАН (8,72),
// 8×8 тайлы — в БЕЛОМ readout-слоте слева сверху кокпита (палитра 3). Значение = enemyCountRemaining (кламп 99).
inline void drawEnemyCountHud(uint32_t* frame, int FW, int FH, const GameData& gd, int n) {
    const Palette& pal = usesZtGameplay(gd.build) ? gd.hudIconPal : gd.heldPal;
    uint32_t yellow = pal.c[7], black = pal.c[0xF];      // ЖЁЛТЫЕ штрихи на чёрной плитке (как HP полн., idx 7 #FCFC24)
    // PrintTwoDigits selects patterns $58E..$597 from the HUD lettering bank.
    const ZtFont& font = usesZtGameplay(gd.build) ? gd.font : gd.fontNum;
    drawHudDigits(frame, FW, FH, font, 8, 72, 1, n, 2, yellow, yellow, black, black);
}

// ⭐ВСПЫШКА УРОНА/СМЕРТИ — ИСТИНА (VBlank 0xB12, перечитан 2026-07-18): $FF1072 = СЫРОЕ CRAM-слово, каждый
// кадр пишется в CRAM-слот 63 (@0x7E = линия 3, цвет 15) = ЧЁРНЫЙ ФОН КОКПИТА. 3D-сцена НЕ перекрашивается!
// Урон (d87c): 15−(X>>7) ∈ 8..15 (красная рампа R=4..7), max-update. Смерть (1756): 0xFFF (белый) →
// −0x110/кадр (B и G гаснут, 15 кадров до 0x00F = чистый красный) → −1/кадр до чёрного (ровно 30 кадров =
// death-цикл 0x1e). Реализация: player().flashCram + перекраска чёрного фона кокпита в renderReference (main).
// (Прежние applyDamageFlash*/ztFlashRecolor удалены — были основаны на неверном чтении d98e: 0x16e618 на
//  самом деле ШРИФТ ЦИФР, d98e = отрисовка HP-цифр font|mask, НЕ вспышка.)
