// ztpp — src/rom/enemy_sprites.hpp: СПРАЙТЫ ВРАГОВ (декод из ROM + рантайм-выбор направления/шейда).
// Дерево state→dir→frame по дизасму. Вынесено из gamedata.hpp. Заголовок = структуры + глобалы +
// ГОРЯЧИЕ хелперы (enemyDirIndex/enemyGfxSlot — на врага/кадр); тяжёлый декод (раз при старте) — в .cpp.
#pragma once
#include "rom.hpp"
#include "gfx.hpp"
#include "../tuning.hpp"   // juneEnemies() (June-ветка enemyGfxSlot)
#include <vector>
#include <algorithm>
#include <cstdint>
#include <cmath>

struct Camera;
struct EnemyProjection {
    int forward = 0; // 1024 units per cell. Zero means rejected by $1329A.
    int offset = 0;  // signed byte columns from the viewport centre
    int dx = 0, dy = 0; // relative to the render eye in 8.8 coordinates
};
EnemyProjection projectMapObject(const Camera& eye, double x, double y);
EnemyProjection projectEnemy(const Camera& eye, double x, double y);

// $F104 can carry into byte 32 of a column on the last visible scanline.
// Store that byte explicitly, including the ROM byte following the last column.
struct EnemyTile { uint8_t pairs[33][16]{}; };
struct EnemySprite {
    int w = 0, h = 0, drawW = 0, drawH = 0;
    uint8_t anchorX = 1, anchorY = 2;
    std::vector<uint32_t> argb;
    std::vector<EnemyTile> tiles;
    bool ok = false;
};
// КАДРЫ ХОДЬБЫ (front, dir0) по слоту enemyGfxSlot (0..9) — совместимость; = g_enemyAnim[slot].frames(0).
inline std::vector<EnemySprite> g_enemyWalk[16];

// ── НАБОР АНИМАЦИЙ ВРАГА (draw-селекторы objdef+0x1c → таблица 0x1690E): ходьба по НАПРАВЛЕНИЯМ +
//    стрельба/удар + смерть. Направление по углу facing(скорость)↔игрок (ZT 0x1BA08). hflip запечён. ──
struct EnemyAnimSet {
    // animations[ROM index][direction] points to a shared list of frame descriptors.
    std::vector<std::vector<size_t>> animations;
    std::vector<std::vector<EnemySprite>> views;
    int directions(int animation) const {
        return (unsigned)animation < animations.size() ? (int)animations[animation].size() : 0;
    }
    const std::vector<EnemySprite>& frames(int animation, int dir = 0) const {
        static const std::vector<EnemySprite> empty;
        if ((unsigned)dir >= (unsigned)directions(animation)) return empty;
        return views[animations[animation][dir]];
    }
    bool ok = false;
};
inline EnemyAnimSet g_enemyAnim[16];
inline EnemyAnimSet g_enemyAnimVar2[16];          // полный альт-набор по слоту (FH вар2); .ok=false если нет
// ⭐BURNT REMAINS (ZT 0x1b8d8 → спрайт-банк 0x1cb96a, draw 1b952): труп СПАЛЁННОГО огнём врага = отдельный анимированный
// спрайт (1×1 тайл, 4 кадра: 0/1 мерцание, 3 простреленный). Заменяет обычный труп у горючих врагов (НЕ роботов-camera).
inline std::vector<EnemySprite> g_burntRemains;   // 5 кадров burnt-remains (пусто если не декодирован)

// Направление для June и спящих маркеров: U=(self−player), V=скорость(facing); d3=256·cos∠(U,V); cross=U×V.
//   ПРИБЛИЖЕНИЕ (V≈к игроку = −U) → d3≈−256 → **dir0 = ФРОНТ**. Бегство → d3≈+256 → dir1=спина.
inline int enemyDirIndex(double vx, double vy, double rx, double ry, int dirCount) {
    if (dirCount <= 1) return 0;
    double vl = std::hypot(vx, vy);
    if (vl < 1e-4) return 0;                              // стоит → dir0 (фронт)
    double ux = -rx, uy = -ry, ul = std::hypot(ux, uy);  // U = self−player
    double dot = ux * vx + uy * vy;                       // (self−player)·V
    if (dirCount == 2) return (dot >= 0) ? 1 : 0;         // ZT d7==2: dot≥0 (бегство)→dir1, иначе dir0(фронт)
    double d3 = 256.0 * dot / (ul * vl + 1e-6);           // 256·cos∠(U,V)
    // cross = ROM d4 (1ba9e): (posY−camY)·velX − (posX−camX)·velY = uy·vx − ux·vy. БЫЛО ux·vy−uy·vx = −d4 → лево/право
    // виды (dir2/3, dir4/5) ЗЕРКАЛИЛИСЬ (Revenant вбок смотрел не туда = «задом»). Теперь знак как в ROM.
    double cross = uy * vx - ux * vy;
    if (dirCount == 4) {                                  // ZT d7==4
        if (d3 >= 0x9b) return 1;                         // бегство → спина
        if (d3 <= -0x9b) return 0;                        // приближение → ФРОНТ
        return (cross < 0) ? 2 : 3;                       // бок
    }
    if (d3 >= 0x9b) return 1;                             // ZT d7==6: спина
    if (d3 <= -0xC8) return 0;                            // ФРОНТ (приближение, d3≤−200)
    if (d3 >= -0x5A) return (cross < 0) ? 2 : 3;          // бок (−90..155)
    return (cross < 0) ? 4 : 5;                           // боко-фронт (−200..−90)
}
// $1BA2A: two signed integer divisions, both normalized by OctagonalDistance + 1.
inline int enemyOctagonal(int x, int y) {
    x = std::abs(x); y = std::abs(y);
    return std::max(x, y) + std::min(x, y) / 2;
}
inline int ztEnemyView(int x, int y, int vx, int vy, int directions) {
    if (directions <= 1) return 0;
    const int dot = x * vx + y * vy;
    if (directions == 2) return dot >= 0 ? 1 : 0;
    const int projection = (dot / (enemyOctagonal(x, y) + 1)) * 256 / (enemyOctagonal(vx, vy) + 1);
    if (projection >= (directions == 8 ? 200 : 155)) return 1;
    if (projection <= (directions == 4 ? -155 : -200)) return 0;
    const int side = y * vx - x * vy < 0 ? 0 : 1;
    if (directions != 4 && projection < -90) return 4 + side;
    if (directions == 8 && projection > 90) return 6 + side;
    return 2 + side;
}

struct JuneEnemyAnimations { int fire, hit, staggerA, staggerB, death, corpse; };
inline constexpr JuneEnemyAnimations JUNE_ANIMATIONS[] = {
    {1,2,5,6,4,3}, {2,7,6,3,5,4}, {1,6,4,4,3,2}, {1,6,4,4,3,2}, {1,6,4,4,3,2}
};
inline constexpr uint8_t ZT_CORPSE_ANIMATION[] = {11,4,6,9,7,6,6,4,9,4};

// celltype → слот (порядок: Sgt/FH/Imp/Hydaca/Revenant/Boss1/dog/FH-SF/Boss3/Boss2).
inline int enemyGfxSlot(uint8_t ct) {
    // ⭐June [VERIFIED рендер-таблица @0x8A20]: 5 типов; Man покрывает ct 09/27/66/68/69/6A.
    if (juneEnemies()) {
        switch (ct) { case 0x29: return 0;                                   // RedRobo
            case 0x2A: return 1;                                             // Purple
            case 0x09: case 0x27: case 0x66: case 0x68: case 0x69: case 0x6A: return 2;   // Man
            case 0x65: return 3;                                             // RedMan
            case 0x08: return 4;                                             // GrenMan
            default: return -1; }
    }
    switch (ct) { case 0x29: return 0; case 0x2A: return 1; case 0x2B: return 2; case 0x65: return 3;
        case 0x66: return 4; case 0x67: return 5; case 0x68: return 6; case 0x69: return 7;
        case 0x6A: return 8; case 0x6B: return 9; default: return -1; }
}
// ⭐celltype-ДЕКОР-ТРУП (статичный труп ВРАГА на карте как декорация; ZT хендлеры 0x11788/0x1179c-0x11854 → jmp 1bd72
// = рендер corpse-anim врага; VERIFIED таблица 0x113f4). Возвращает gfx-slot (рисуется death/corpse-anim этого врага).
// ⚠В ZT-картах реально размещён только BURNT (0x35, см. decorBurntCt); трупы врагов — в движке, но не на уровнях.
inline int decorCorpseSlot(uint8_t ct) {
    switch (ct) { case 0x2C: return 0; case 0x6C: return 1; case 0x6D: return 2; case 0x6E: return 3;
        case 0x6F: return 4; case 0x70: return 5; case 0x71: return 6; case 0x72: return 7;
        case 0x73: return 8; case 0x74: return 9; default: return -1; }
}
inline bool decorBurntCt(uint8_t ct) { return ct == 0x35; }   // 0x35 = BURNT REMAINS декор (ZT хендлер 0x11772 → банк 0x1cb96a)

// ⭐CLUT-ШЕЙД СПРАЙТОВ (eda0/скейлер 0xf6xx: `move.b (a3,d1.w),(a0)`, a3 = 0x10d1be + band·0x100). 12 бандов
// × 256 б: индекс = байт (2 текселя 4bpp), выход = шейд-байт. ТОТ ЖЕ приём, что стены (CLUT 0x3392).
struct SpriteClut {
    uint8_t band[12][256] = {};
    bool ok = false;
    void load(const Rom& rom, size_t base = 0x10d1be);   // enemy_sprites.cpp; ZTU 0xDEB66 (контент бит-в-бит)
    // BZT June keeps the same 12×256-byte sprite remap in every episode descriptor.
    // Unlike ZT it is switched together with the episode palette, so the renderer must be
    // able to replace an already loaded table without decoding all enemy frames again.
    void set(const std::vector<uint8_t>& src);
};
inline SpriteClut& g_spriteClut() { static SpriteClut c; return c; }

// Наполнить g_enemyAnim/g_enemyAnimVar2/g_enemyWalk + CLUT спрайтов из ROM (дерево 0x1B7B38…, пал 0x20F2).
// gfx — 10 банков спрайтов по слотам (nullptr = ZT-дефолт); altFH — альт-банк FH (0 = нет); clutBase — CLUT спрайтов.
// bztFmt: формат кадра BZT (June/July) — стрид 0x36, тайлы СЛОВАМИ @+0x16+row*8+col*2 (ZT: 0x26, байты, row*4+col).
void decodeEnemySprites(const Rom& rom, const Palette& pal,
                        const size_t* gfx = nullptr, size_t altFH = 0x1C258A, size_t clutBase = 0x10d1be,
                        bool bztFmt = false, size_t burntBank = 0x1cb96a);
