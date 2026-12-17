// ztpp — src/mapview.cpp: top-down виды карт (celltype/textured/atlas/пауза-карта/радар/миникарта).
// Вынесено из main.cpp. Публичные функции — в mapview.hpp; приватные блиттеры — static тут.
#include "mapview.hpp"
#include "weapons.hpp"
#include <chrono>
#include <cmath>

namespace {

// The original has one packed 0x2000-byte buffer covering an episode.  A byte per cell is
// sufficient here: the representation is private, while its nibble values and lifetime exactly
// match $54C4.  Keeping floors separate also accommodates June's variable-size maps.
struct BztPauseSeen {
    const Level* level = nullptr;
    std::vector<std::vector<uint8_t>> cells;
};

BztPauseSeen& bztPauseSeen() { static BztPauseSeen s; return s; }

void ensureBztPauseSeen(const Level& lvl) {
    BztPauseSeen& s = bztPauseSeen();
    if (s.level == &lvl && (int)s.cells.size() == lvl.floors) return;
    s.level = &lvl;
    s.cells.clear();
    s.cells.resize(lvl.floors);
    for (int f = 0; f < lvl.floors; ++f)
        s.cells[f].assign((size_t)lvl.fw[f] * lvl.fh[f], 0);
}

void markBztPauseSeen(const Level& lvl, int floor, int x, int y, uint8_t value) {
    ensureBztPauseSeen(lvl);
    BztPauseSeen& s = bztPauseSeen();
    if (floor < 0 || floor >= lvl.floors || x < 0 || y < 0 || x >= lvl.fw[floor] || y >= lvl.fh[floor]) return;
    s.cells[floor][(size_t)y * lvl.fw[floor] + x] |= value & 15;  // C296 uses OR, not assignment.
}

// C296 stores only the classes emitted by the wall renderer.  C2DA is the special
// path for the lift/secret-wall family and writes the ordinary-wall class (1), while
// C316 deliberately clears the post-destruction 0x7A state.  This is also the exact
// data that a full-reveal cheat has to place into $54C4; copying raw cell IDs would
// make items/enemies appear as walls and differs from the original map format.
uint8_t bztMapSourceNibble(const Level& lvl, int floor, int x, int y) {
    if (floor < 0 || floor >= lvl.floors || x < 0 || y < 0 || x >= lvl.fw[floor] || y >= lvl.fh[floor]) return 0;
    const uint8_t ct = lvl.cellType(floor, x, y);
    if (ct == 0x7A) return 0;  // C316: an already removed secret wall clears its nibble.
    if (ct == 0x30 || (ct >= 0x79 && ct <= 0x80)) return 1;  // C2DA.
    return (ct < 0x16 && cellRenderWall(ct)) ? (ct & 15) : 0;  // C296.
}

} // namespace

void resetBztPauseMapSeen() {
    BztPauseSeen& s = bztPauseSeen();
    s.level = nullptr;
    s.cells.clear();
}

uint8_t bztPauseMapSeenNibble(const Level& lvl, int floor, int x, int y) {
    ensureBztPauseSeen(lvl);
    const BztPauseSeen& s = bztPauseSeen();
    if (floor < 0 || floor >= lvl.floors || x < 0 || y < 0 || x >= lvl.fw[floor] || y >= lvl.fh[floor]) return 0;
    return s.cells[floor][(size_t)y * lvl.fw[floor] + x] & 15;
}

uint8_t bztPauseMapDisplayNibble(const Level& lvl, int floor, int x, int y) {
    return bztRevealAllMaps() ? bztMapSourceNibble(lvl, floor, x, y)
                              : bztPauseMapSeenNibble(lvl, floor, x, y);
}

void revealBztPauseMaps(const Level& lvl) {
    ensureBztPauseSeen(lvl);
    BztPauseSeen& s = bztPauseSeen();
    for (int floor = 0; floor < lvl.floors; ++floor)
        for (int y = 0; y < lvl.fh[floor]; ++y)
            for (int x = 0; x < lvl.fw[floor]; ++x)
                s.cells[floor][(size_t)y * lvl.fw[floor] + x] = bztMapSourceNibble(lvl, floor, x, y);
}

void clearBztPauseMapSeenCell(const Level& lvl, int floor, int x, int y) {
    BztPauseSeen& s = bztPauseSeen();
    // Do not instantiate an automap for ZT/ZTU destruction; its state exists only after June's
    // renderer has used this particular level.
    if (s.level != &lvl || floor < 0 || floor >= lvl.floors || x < 0 || y < 0 ||
        x >= lvl.fw[floor] || y >= lvl.fh[floor]) return;
    s.cells[floor][(size_t)y * lvl.fw[floor] + x] = 0;
}

std::string bztPauseMapSeenHex(const Level& lvl, int floor) {
    ensureBztPauseSeen(lvl);
    if (floor < 0 || floor >= lvl.floors) return {};
    static constexpr char HEX[] = "0123456789abcdef";
    const std::vector<uint8_t>& cells = bztPauseSeen().cells[floor];
    std::string out; out.reserve(cells.size());
    for (uint8_t v : cells) out.push_back(HEX[v & 15]);
    return out;
}

void loadBztPauseMapSeenHex(const Level& lvl, int floor, const std::string& hex) {
    ensureBztPauseSeen(lvl);
    if (floor < 0 || floor >= lvl.floors) return;
    std::vector<uint8_t>& cells = bztPauseSeen().cells[floor];
    if (hex.size() < cells.size()) return;  // old/incomplete save: retain the freshly cleared ROM state.
    auto nibble = [](char c) -> uint8_t {
        return c >= '0' && c <= '9' ? (uint8_t)(c - '0')
             : c >= 'a' && c <= 'f' ? (uint8_t)(c - 'a' + 10)
             : c >= 'A' && c <= 'F' ? (uint8_t)(c - 'A' + 10) : 0;
    };
    for (size_t i = 0; i < cells.size(); ++i) cells[i] = nibble(hex[i]);
}

void bztPauseMapMarkVisible(const Level& lvl, const Camera& cam, double hStretch, int drawDistance) {
    const int floor = cam.floor;
    if (floor < 0 || floor >= lvl.floors || lvl.fw[floor] == 0 || lvl.fh[floor] == 0) return;
    ensureBztPauseSeen(lvl);

    // C296 is called by the wall-face renderer, not by the level loader.  Trace the same first
    // visible face per screen column, including doors and diagonal walls, then preserve only
    // the source's celltype < 0x16 / low-nibble rule.
    constexpr int COLUMNS = 128;
    const int maxDistance = drawDistance > 0 ? drawDistance : 256;
    const int maxSteps = maxDistance * 3 + 8;
    const double hs = hStretch > 0.001 ? hStretch : 1.0;
    const int cx = (int)cam.px, cy = (int)cam.py;
    for (int column = 0; column < COLUMNS; ++column) {
        const double cameraX = (2.0 * (column + 0.5) / COLUMNS - 1.0) / hs;
        const double rayX = cam.dirX + cam.planeX * cameraX;
        const double rayY = cam.dirY + cam.planeY * cameraX;
        int mapX = cx, mapY = cy;
        const double deltaX = rayX == 0.0 ? 1e30 : std::fabs(1.0 / rayX);
        const double deltaY = rayY == 0.0 ? 1e30 : std::fabs(1.0 / rayY);
        int stepX, stepY;
        double sideX, sideY;
        if (rayX < 0.0) { stepX = -1; sideX = (cam.px - mapX) * deltaX; }
        else            { stepX =  1; sideX = (mapX + 1.0 - cam.px) * deltaX; }
        if (rayY < 0.0) { stepY = -1; sideY = (cam.py - mapY) * deltaY; }
        else            { stepY =  1; sideY = (mapY + 1.0 - cam.py) * deltaY; }

        for (int step = 0; step < maxSteps; ++step) {
            if (sideX < sideY) { sideX += deltaX; mapX += stepX; }
            else               { sideY += deltaY; mapY += stepY; }
            if (mapX < 0 || mapY < 0 || mapX >= lvl.fw[floor] || mapY >= lvl.fh[floor]) break;
            if (std::abs(mapX - cx) > maxDistance || std::abs(mapY - cy) > maxDistance) break;

            const uint8_t ct = lvl.cellType(floor, mapX, mapY);
            bool renderedFace = false;
            if (cellRendersDoor(ct)) {
                const bool horiz = doorIsHoriz(ct);
                const double denom = horiz ? rayY : rayX;
                if (std::fabs(denom) > 1e-9) {
                    const double at = horiz ? (mapY + 0.5 - cam.py) / denom
                                            : (mapX + 0.5 - cam.px) / denom;
                    if (at > 1e-4) {
                        const double along = horiz ? cam.px + rayX * at - mapX
                                                   : cam.py + rayY * at - mapY;
                        const double halfGap = doorOpen(floor, mapX, mapY) * 0.5;
                        renderedFace = along >= 0.0 && along <= 1.0 &&
                                       !(along > 0.5 - halfGap && along < 0.5 + halfGap);
                    }
                }
            } else if (ct >= 2 && ct <= 5) {
                const bool backslash = ct == 2 || ct == 4;
                const double denom = backslash ? rayX - rayY : rayX + rayY;
                if (std::fabs(denom) > 1e-9) {
                    const double at = backslash ? ((mapX - mapY) - (cam.px - cam.py)) / denom
                                                : ((mapX + mapY + 1) - (cam.px + cam.py)) / denom;
                    if (at > 1e-4) {
                        const double lx = cam.px + rayX * at - mapX;
                        const double ly = cam.py + rayY * at - mapY;
                        renderedFace = lx >= -1e-6 && lx <= 1.0 + 1e-6 && ly >= -1e-6 && ly <= 1.0 + 1e-6;
                    }
                }
            } else {
                renderedFace = cellRenderWall(ct);
            }
            if (renderedFace) {
                // Most faces go through C296.  The extended secret/elevator handlers call
                // C2DA instead and deliberately put the ordinary-wall class (1) in the map;
                // the 0x7A render handler C316 is the complementary explicit clear.
                if (ct == 0x7A) clearBztPauseMapSeenCell(lvl, floor, mapX, mapY);
                else if (ct < 0x16) markBztPauseSeen(lvl, floor, mapX, mapY, ct);
                else if (ct == 0x30 || (ct >= 0x79 && ct <= 0x80))
                    markBztPauseSeen(lvl, floor, mapX, mapY, 1);
                break;
            }
        }
    }
}

static uint32_t celltypeColor(uint8_t ct) {
    switch (cellIcon(ct)) {
        case 0:  return 0xFF222A33u;                                   // empty floor
        case 1: case 2: case 3: case 4: case 5: return 0xFFA8A8B0u;    // wall/corners
        case 6: case 7:  return 0xFF6A8CD0u;                           // door
        case 8:  return 0xFF2868FFu;                                   // player start
        case 9:  return 0xFFD83434u;                                   // enemy
        case 10: return 0xFFF0C020u;                                   // weapon
        case 11: return 0xFF32C832u;                                   // item
        case 12: return 0xFF8B5A2Bu;                                   // spc_wall
        case 13: return 0xFF2E4A6Eu;                                   // spc_cell/trigger
        case 14: return 0xFFB044C4u;                                   // sht_wall (destructible)
        case 15: return 0xFF50C0A0u;                                   // decor
        default: return 0xFFA8A8B0u;
    }
}
// «Открытая» (НЕ стена) — в режиме textured рисуем текстуру только для стен.

static void blitTile(FB& fb, const uint8_t idx[32 * 32], const Palette& pal,
                     int dx, int dy, int cellpx, bool transparent0) {
    for (int yy = 0; yy < cellpx; ++yy) {
        int sy = yy * 32 / cellpx;
        for (int xx = 0; xx < cellpx; ++xx) {
            int sx = xx * 32 / cellpx;
            uint8_t i = idx[sy * 32 + sx];
            if (transparent0 && i == 0) continue;
            fb.put(dx + xx, dy + yy, pal.c[i]);
        }
    }
}

// ===== Режимы карты (top-down) =====
// Значок клетки (16×16 из mapres) масштабированный в size×size, nearest.
static void blitMapIcon(FB& fb, int ic, int dx, int dy, int size) {
    if (ic < 0 || ic >= MAP_ICON_COUNT) ic = 1;             // дефолт — стена
    const uint32_t* px = MAP_ICON_PX[ic];
    for (int yy = 0; yy < size; ++yy)
        for (int xx = 0; xx < size; ++xx)
            fb.put(dx + xx, dy + yy, px[(yy * MAP_ICON_H / size) * MAP_ICON_W + (xx * MAP_ICON_W / size)]);
}
// 2-значный hex cell-ID поверх значка (белый с чёрной подложкой для читаемости).
static void drawCellId(FB& fb, int dx, int dy, int size, uint8_t cid) {
    char s[4]; std::snprintf(s, sizeof(s), "%02X", cid);
    int tx = dx + (size - 16) / 2, ty = dy + (size - 8) / 2;  // центр (8x8 шрифт ×... size 1 = 16px на 2 символа)
    drawText(fb, tx + 1, ty + 1, s, 0xFF000000u, 1);          // тень
    drawText(fb, tx,     ty,     s, 0xFFFFFFFFu, 1);          // текст
}
void renderMap(FB& fb, const Level& lvl, const Palette& wallPal, const WallBank& wall,
                      int floor, int mode, bool grid) {
    fb.clear(0xFF0A0A0Eu);
    const int cellpx = FBW / lvl.W; // 20
    uint8_t tile[32 * 32];
    for (int y = 0; y < lvl.H; ++y) {
        for (int x = 0; x < lvl.W; ++x) {
            int dx = x * cellpx, dy = y * cellpx;
            uint8_t cell = lvl.cellId(floor, x, y);
            uint8_t ct   = lvl.cellType(floor, x, y);
            if (mode == 1 && !isOpen(ct)) {                  // textured: реальные тайлы стен
                uint16_t meta    = lvl.texorder(cell, 0);
                uint16_t tileNum = lvl.texdef(meta, 0);
                if (tileNum < (uint16_t)wall.count) {
                    wall.decode(tileNum, tile);
                    blitTile(fb, tile, wallPal, dx, dy, cellpx, false);
                } else {
                    fb.rect(dx, dy, cellpx, cellpx, 0xFFA8A8B0u);
                }
            } else {                                         // celltype: ЗНАЧОК по типу клетки (как ztextractor «Карты»)
                blitMapIcon(fb, cellIcon(ct), dx, dy, cellpx);
            }
            if (grid) {
                for (int i = 0; i < cellpx; ++i) {
                    fb.put(dx + i, dy, 0xFF000000u);
                    fb.put(dx, dy + i, 0xFF000000u);
                }
            }
            if (mapShowIds()) drawCellId(fb, dx, dy, cellpx, cell);   // cell ID поверх (тумблер в настройках)
        }
    }
    (void)celltypeColor;
}

// ПАУЗА-КАРТА (по TAB, как меню паузы ZT — НЕ радар): полная карта уровня + позиция/направление игрока.
// ── ПЛОСКАЯ ПОЛНАЯ КАРТА (меню настроек «full map»): только автокарта этажа + позиция, без хедера ──
void drawFullMap(FB& fb, const GameData& gd, int ep, int floor, const Camera& cam) {
    renderMap(fb, gd.levels[ep], gd.wallPal, gd.wall, floor, 0, true);
    const int cellpx = FBW / gd.levels[ep].W;
    int px = (int)(cam.px * cellpx), py = (int)(cam.py * cellpx);
    for (int dy = -3; dy <= 3; ++dy) for (int dx = -3; dx <= 3; ++dx)
        if (dx*dx + dy*dy <= 10) fb.put(px + dx, py + dy, 0xFF40FF40u);
    for (int i = 0; i < 12; ++i) fb.put(px + (int)(cam.dirX*i), py + (int)(cam.dirY*i), 0xFFFFFF00u);
}

static void putNative(FB& fb, int vpX, int vpY, double sc, int nx, int ny, uint32_t col) {
    int x0 = vpX + (int)(nx * sc), y0 = vpY + (int)(ny * sc);
    int x1 = vpX + (int)((nx + 1) * sc), y1 = vpY + (int)((ny + 1) * sc);
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) fb.put(x, y, col);
}

static void blitMapSprite(FB& fb, const std::array<uint8_t, 64>& spr, const Palette& pal,
                              int vpX, int vpY, double sc, int nx, int ny) {
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c) {
            uint8_t idx = spr[(size_t)r * 8 + c] & 15;
            if (!idx) continue;
            putNative(fb, vpX, vpY, sc, nx + c, ny + r, pal.c[idx]);
        }
}

static void blitJunePauseInventoryIcon(FB& fb, const GameData& gd, const Inventory* inv,
                                       int vpX, int vpY, double sc, int id, int nx, int ny) {
    if (!inv || !inv->has(id) || !inv->iconVisible(id)) return;
    uint8_t pix[32 * 32];
    gd.decodeIcon(gd.iconForId(id), pix);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            // sub_0106cc copies the icon in two pieces and writes the charge between them.
            // The six rows at byte 0x68 are tile (0, 3), pixels (0..7, 24..29).
            // Keep them transparent here: the percent suffix immediately to their right is
            // part of the icon and remains in place, while the original code fills 1–2 digits.
            if (x < 8 && y >= 24 && y < 30) continue;
            uint8_t idx = pix[y * 32 + x] & 15;
            if (idx) putNative(fb, vpX, vpY, sc, nx + x, ny + y, gd.hudIconPal.c[idx]);
        }

    // June sub_01acba: inventory charge is 8.8 fixed-point in the ROM and is rendered
    // as its integer part (1..10). ztpp stores that same value directly; the icon
    // provides the percent suffix, so a full 10-unit charge displays as "10%".
    int charge = inv->ammo[id];
    int cap = ITEMS[id].ammoCap > 0 ? ITEMS[id].ammoCap : 10;
    if (charge < 0) charge = 0;
    if (charge > cap) charge = cap;
    auto digit = [&](int d, int ox) {
        for (int y = 0; y < 6; ++y)
            for (int x = 0; x < 4; ++x) {
                uint8_t idx = gd.digitPx(d, x, y);
                if (idx) putNative(fb, vpX, vpY, sc, nx + ox + x, ny + 24 + y, gd.hudIconPal.c[idx]);
            }
    };
    if (charge >= 10) digit(charge / 10, 0);   // ROM leaves the tens blank below ten.
    digit(charge % 10, 4);
}

static void drawBztJunePauseMap(FB& fb, const GameData& gd, int ep, int floor, const Camera& cam,
                                const std::vector<std::string>* lines, const Inventory* inv) {
    const Level& lvl = gd.levels[ep];
    if (lvl.floors <= 0) return;
    int fl = floor; if (fl < 0) fl = 0; if (fl >= lvl.floors) fl = lvl.floors - 1;

    fb.clear(0xFF000000u);
    double sc = (double)FBW / 320.0; { double sy = (double)FBH / 224.0; if (sy < sc) sc = sy; }
    int vpW = (int)(320 * sc), vpH = (int)(224 * sc), vpX = (FBW - vpW) / 2, vpY = (FBH - vpH) / 2;
    if (!gd.bztMapBg.empty()) {
        for (int y = 0; y < vpH; ++y) {
            int ny = (int)(y / sc); if (ny > 223) ny = 223;
            const uint32_t* src = &gd.bztMapBg[(size_t)ny * 320];
            for (int x = 0; x < vpW; ++x) {
                int nx = (int)(x / sc); if (nx > 319) nx = 319;
                fb.put(vpX + x, vpY + y, src[nx]);
            }
        }
    }

    // 2B9E loaded the static pause tilemap at E000; 2D40 subsequently prints the
    // two floor digits into cells E026/E028 (columns 19–20).  The extracted backdrop
    // misses those opaque Plane-B black tiles, so restore the 16×16 native panel before
    // drawing the glyphs.  It is a background plate, not a text shadow.
    for (int y = 0; y < 16; ++y)
        for (int x = 152; x < 168; ++x)
            putNative(fb, vpX, vpY, sc, x, y, 0xFF000000u);

    const int fw = lvl.fw[fl], fh = lvl.fh[fl];
    int sx = bztPauseMapBaseX(lvl, fl, cam.px) + bztPauseMapScrollX();
    int sy = bztPauseMapBaseY(lvl, fl, cam.py) + bztPauseMapScrollY();
    if (fw <= 32) sx = 0; else { if (sx < 0) sx = 0; if (sx > fw - 32) sx = fw - 32; }
    if (fh <= 32) sy = 0; else { if (sy < 0) sy = 0; if (sy > fh - 32) sy = fh - 32; }

    // sub_003000 divides the packed seen-map address by two.  Thus an odd horizontal scroll
    // value leaves the map's left pair unchanged until the following tick; the player sprite
    // uses the same even-aligned displacement in 2e4a.
    const int mapSx = sx & ~1;

    auto nib = [&](int x, int y) -> uint8_t {
        if (x < 0 || y < 0 || x >= fw || y >= fh) return 0;
        uint8_t seen = bztPauseMapDisplayNibble(lvl, fl, x, y);
        uint8_t v = gd.bztMapLut[(size_t)seen];
        return (v < 8) ? v : 0;
    };

    static constexpr int MAP_X = 96;  // nametable fill starts at VRAM 0xC198: col 12, row 3.
    static constexpr int MAP_Y = 24;
    const Palette& mapPal = gd.hudIconPal; // map attrs are 0xE341+ (priority + palette line 3).
    const Palette& textPal = gd.pauseTextPal; // title printer uses 0x42xx attrs after CRAM load @0x54222.
    for (int ty = 0; ty < 16; ++ty)
        for (int tx = 0; tx < 16; ++tx) {
            uint8_t ids[4] = {
                nib(mapSx + tx * 2,     sy + ty * 2),
                nib(mapSx + tx * 2 + 1, sy + ty * 2),
                nib(mapSx + tx * 2,     sy + ty * 2 + 1),
                nib(mapSx + tx * 2 + 1, sy + ty * 2 + 1),
            };
            for (int q = 0; q < 4; ++q) {
                const auto& br = gd.bztMapBrick[(size_t)ids[q]];
                int ox = MAP_X + tx * 8 + (q & 1) * 4;
                int oy = MAP_Y + ty * 8 + (q >= 2 ? 4 : 0);
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c) {
                        uint8_t idx = br[(size_t)r * 4 + c] & 15;
                        if (!idx) continue;
                        putNative(fb, vpX, vpY, sc, ox + c, oy + r, mapPal.c[idx]);
                    }
            }
        }

    const int playerX = (int)((cam.px - mapSx) * 4.0);
    const int playerY = (int)((cam.py - sy) * 4.0);
    const auto ticks60 = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count() * 60 / 1000;
    // 2e16: the marker is submitted only while VBlank counter bit 4 is set.
    if ((ticks60 & 0x10) != 0 && playerX > 0 && playerX < 128 && playerY > 0 && playerY < 128)
        // SAT output in 2e6c/2e84: screen top = X 93 + localX, Y 25 + localY.
        blitMapSprite(fb, gd.bztMapPlayerMark, mapPal, vpX, vpY, sc, MAP_X - 3 + playerX, MAP_Y + 1 + playerY);

    // June sub_0104de/010554/0105c2: fixed pause-menu sprites, each 4×4 tiles from VRAM tile 1.
    // SAT coordinates include the MD +128 bias: vest (274,33), scanner (274,81), flashlight (274,129).
    blitJunePauseInventoryIcon(fb, gd, inv, vpX, vpY, sc, 3, 274, 33);
    blitJunePauseInventoryIcon(fb, gd, inv, vpX, vpY, sc, 1, 274, 81);
    blitJunePauseInventoryIcon(fb, gd, inv, vpX, vpY, sc, 6, 274, 129);

    // 2d40 prints the two-character floor number at E000 (row 0), while 5d11c owns the
    // three status rows EB00/EC00/ED00.  This is not the ZT password list or a level title.
    int textScale = (int)(sc + 0.5); if (textScale < 1) textScale = 1;
    char floorNo[4]; std::snprintf(floorNo, sizeof(floorNo), "%02d", fl + 1);
    drawTextBigC(fb, vpX + (int)(160 * sc), vpY, floorNo, 0, textScale, false, textPal.c.data());
    if (lines) {
        for (int i = 0; i < 3 && i < (int)lines->size(); ++i) {
            const std::string& line = (*lines)[i];
            if (!line.empty()) drawTextBigC(fb, vpX + (int)(160 * sc), vpY + (int)((176 + i * 16) * sc),
                                             line.c_str(), 0, textScale, false, textPal.c.data());
        }
    }
}

void PauseMapState::open(int progress) {
    selected = last = std::clamp(progress, 0, 15);
    repeatAt[0] = repeatAt[1] = 0;
}

bool PauseMapState::move(int delta, uint64_t frame, bool pressed, bool held) {
    auto& next = repeatAt[delta > 0];
    if (!pressed && !held) { next = 0; return false; }
    if (!pressed && (!next || frame < next)) return false;
    // The ROM decrements 16 (then 4) until the counter reaches 1.
    next = pressed ? frame + 15 : next + 3;
    if (selected + delta < 0 || selected + delta > last) {
        next = 0;
        return false;
    }
    selected += delta;
    return true;
}

std::vector<std::string> PauseMapState::lines(const GameData& gd, int episode, bool secured,
                                              const std::vector<std::string>& passwords,
                                              const std::string& episodePassword) const {
    const auto& map = gd.pauseMap;
    std::vector<std::string> rows(3);
    auto field = [](std::string pass) {
        pass.resize(9, ' ');
        return pass + "    ";
    };
    for (int i = 0; i < 3; ++i) {
        const int f = selected + i - 1;
        if (f < 0) {
            if (!episodePassword.empty())
                rows[i] = map.episodeLabels[episode == 1 ? 0 : 1] + field(episodePassword);
        } else if (f <= last && episode >= 0 && episode < 3) {
            rows[i] = map.labels[episode * 16 + f];
            if (f == last) rows[i] += map.status[secured];
            else if (f < int(passwords.size()) && passwords[f] != "*SECURED*") rows[i] += field(passwords[f]);
            else rows[i] += map.status[1];
        }
    }
    return rows;
}

void drawPauseMap(FB& fb, const GameData& gd, int ep, int floor, const Camera& cam,
                  const std::vector<std::string>* lines, const Inventory* inv, bool showPlayer) {
    if (gd.build == Build::BZT_June && !gd.bztMapBg.empty()) {
        drawBztJunePauseMap(fb, gd, ep, floor, cam, lines, inv);
        return;
    }
    fb.clear(0xff000000u);
    if (ep < 0 || ep >= int(gd.levels.size()) || floor < 0 || floor >= gd.levels[ep].floors) return;
    const auto& lvl = gd.levels[ep];
    const auto& map = gd.pauseMap;
    const double scale = std::min(FBW / 320.0, FBH / 224.0);
    const int left = (FBW - int(320 * scale)) / 2, top = (FBH - int(224 * scale)) / 2;
    auto pixel = [&](int x, int y, uint32_t color) {
        putNative(fb, left, top, scale, x, y, color);
    };
    if (!gd.pauseBg.empty()) {
        for (int y = 0; y < 224; ++y)
            for (int x = 0; x < 320; ++x)
                pixel(x, y, gd.pauseBg[y * 320 + x]);
    }
    // PrintVramString clears two tile rows and centers in whole 8-pixel cells.
    for (int row = 0; lines && row < 3 && row < int(lines->size()); ++row) {
        const auto& text = (*lines)[row];
        int x = (20 - int(text.size() / 2)) * 8;
        for (unsigned char ch : text) {
            if (ch < 128 && gd.fontBig.supported[ch]) {
                for (int r = 0; r < 16; ++r)
                    for (int c = 0; c < 8; ++c) {
                        const auto idx = gd.fontBig.pix[ch][r][c];
                        if (idx) pixel(x + c, 8 + row * 16 + r, gd.pauseTextPal.c[idx]);
                    }
            }
            x += 8;
        }
    }
    // $C518 and $CD18 are on the scrolled plane (VSRAM -4). The sprite
    // and the status rows use screen coordinates without this offset.
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
        const auto type = map.collision[lvl.cellType(floor, x, y)];
        if (type >= map.cells.size()) continue;
        for (int i = 0; i < 16; ++i) {
            const auto idx = map.cells[type][i];
            if (idx) pixel(96 + 4 * x + i % 4, 84 + 4 * y + i / 4, map.palette.c[idx]);
        }
    }
    const int id = ep * 16 + floor;
    if (id < int(map.captions.size())) {
        int x = 96;
        for (char ch : map.captions[id]) {
            int tile = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'A' && ch <= 'Z' ? ch - 'A' + 10 : -1;
            if (tile >= 0) blitMapSprite(fb, map.smallFont[tile], map.palette, left, top, scale, x, 212);
            x += 8;
        }
    }
    if (showPlayer)
        blitMapSprite(fb, map.marker, map.palette, left, top, scale,
                      93 + int(std::floor(4 * cam.px)), 81 + int(std::floor(4 * cam.py)));
}

void renderAtlas(FB& fb, const WallBank& wall, const Palette& wallPal) {
    fb.clear(0xFF101018u);
    const int cols = FBW / 32; // 20
    uint8_t tile[32 * 32];
    for (int t = 0; t < wall.count; ++t) {
        int cx = (t % cols) * 32, cy = (t / cols) * 32;
        if (cy + 32 > FBH) break;
        wall.decode(t, tile);
        blitTile(fb, tile, wallPal, cx, cy, 32, false);
    }
}

// ===== Миникарта поверх FPS-вида =====
void drawMinimap(FB& fb, const Level& lvl, const Camera& cam) {
    const int s = 5, ox = 8, oy = 8;
    fb.rect(ox - 2, oy - 2, lvl.W * s + 4, lvl.H * s + 4, 0xFF000000u);
    for (int y = 0; y < lvl.H; ++y)
        for (int x = 0; x < lvl.W; ++x) {
            uint8_t ct = lvl.cellType(cam.floor, x, y);
            uint32_t c = cellBlocks(ct) ? 0xFF707080u
                       : (cellIsDoor(ct) ? 0xFF6A8CD0u : 0xFF222A33u);
            fb.rect(ox + x * s, oy + y * s, s - 1, s - 1, c);
        }
    int cxp = ox + (int)(cam.px * s), cyp = oy + (int)(cam.py * s);
    for (int i = 0; i < 12; ++i)
        fb.put(cxp + (int)(cam.dirX * i), cyp + (int)(cam.dirY * i), 0xFFFFFF00u);
    fb.rect(cxp - 1, cyp - 1, 3, 3, 0xFF20FF20u);
}

// Та же миникарта, но в ПРОИЗВОЛЬНЫЙ буфер и прямоугольник (для радар-области HUD в референс-режиме).
// Карта (32×32 клетки) вписывается с центрированием; масштаб = max целое, влезающее в прямоугольник.
void drawMinimapRect(uint32_t* buf, int bw, int bh, int rx, int ry, int rw, int rh,
                            const Level& lvl, const Camera& cam) {
    auto put = [&](int x, int y, uint32_t c) {
        if (x >= 0 && x < bw && y >= 0 && y < bh) buf[(size_t)y * bw + x] = c;
    };
    int s = std::min(rw / lvl.W, rh / lvl.H); if (s < 1) s = 1;
    int mw = lvl.W * s, mh = lvl.H * s;
    int ox = rx + (rw - mw) / 2, oy = ry + (rh - mh) / 2;
    for (int y = ry; y < ry + rh; ++y)                       // тёмная подложка на всю область радара
        for (int x = rx; x < rx + rw; ++x) put(x, y, 0xFF000000u);
    for (int y = 0; y < lvl.H; ++y)
        for (int x = 0; x < lvl.W; ++x) {
            uint8_t ct = lvl.cellType(cam.floor, x, y);
            uint32_t c = cellBlocks(ct) ? 0xFF707080u
                       : (cellIsDoor(ct) ? 0xFF6A8CD0u : 0xFF222A33u);
            for (int dy = 0; dy < s; ++dy)
                for (int dx = 0; dx < s; ++dx) put(ox + x * s + dx, oy + y * s + dy, c);
        }
    int cxp = ox + (int)(cam.px * s), cyp = oy + (int)(cam.py * s);
    for (int i = 0; i < 8; ++i)                              // вектор направления
        put(cxp + (int)(cam.dirX * i), cyp + (int)(cam.dirY * i), 0xFFFFFF00u);
    for (int dy = -1; dy <= 1; ++dy)                         // маркер игрока
        for (int dx = -1; dx <= 1; ++dx) put(cxp + dx, cyp + dy, 0xFF20FF20u);
}

// (Враги: размер drawW/drawH, анимация ходьбы g_enemyWalk, hit-отлёт+труп, нокдаун игрока — actors.hpp/raycaster.hpp.)
// Тумблер карты: true = игровая (10×10 вокруг игрока, как ZT FUN_e816), false = классическая (вся 32×32).

// ── Тонкий 3×5 шрифт для hex на маленьком радаре (16 глифов 0-F, по 5 строк × 3 бита) ──
static const uint8_t TINY_HEX[16][5] = {
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},
    {7,5,7,5,7},{7,5,7,1,7},{2,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,6,4,7},{7,4,6,4,4}
};
static inline void putBuf(uint32_t* b, int bw, int bh, int x, int y, uint32_t c) {
    if (x >= 0 && x < bw && y >= 0 && y < bh) b[(size_t)y * bw + x] = c;
}
static void drawTinyDigit(uint32_t* b, int bw, int bh, int x, int y, int d, uint32_t col) {
    if (d < 0 || d > 15) return;
    for (int r = 0; r < 5; ++r) for (int c = 0; c < 3; ++c)
        if (TINY_HEX[d][r] & (4 >> c)) putBuf(b, bw, bh, x + c, y + r, col);
}
// 2-значный hex (0..255) тонким шрифтом 3×5, с чёрной тенью (+1,+1) для читаемости поверх значка.
static void drawTinyHexByte(uint32_t* b, int bw, int bh, int x, int y, uint8_t v, uint32_t col) {
    drawTinyDigit(b, bw, bh, x + 1, y + 1, v >> 4,  0xFF000000u);
    drawTinyDigit(b, bw, bh, x + 5, y + 1, v & 0xF, 0xFF000000u);
    drawTinyDigit(b, bw, bh, x,     y,     v >> 4,  col);
    drawTinyDigit(b, bw, bh, x + 4, y,     v & 0xF, col);
}
// Значок карты (16×16) масштаб в size×size в произвольный буфер (для радара).
static void blitIconBuf(uint32_t* b, int bw, int bh, int ic, int dx, int dy, int size) {
    if (ic < 0 || ic >= MAP_ICON_COUNT) ic = 1;
    const uint32_t* px = MAP_ICON_PX[ic];
    for (int yy = 0; yy < size; ++yy) for (int xx = 0; xx < size; ++xx)
        putBuf(b, bw, bh, dx + xx, dy + yy, px[(yy * MAP_ICON_H / size) * MAP_ICON_W + (xx * MAP_ICON_W / size)]);
}

// РАДАР КОКПИТА (ZT FUN_0000e816) — РЕАЛЬНЫЙ ГРИД-ТАЙЛСЕТ (геймплей-дамп VRAM): окно 10×10 клеток ВОКРУГ игрока
// (скролл, центр=игрок, клам 5..27), каждая клетка = тайл 0x347+icon (icon = celltype→LUT 0xe23e = mapres::ICON):
// пол=чёрный квадрат с жёлто-оранж. РАМКОЙ-СЕТКОЙ, стена=сплошной жёлтый, диагонали=треугольники, двери=бары.
// Палитра radarres (CRAM линия 3 геймплея): idx7=жёлтый, idx6=оранж, idx4=коричн, idx15=чёрный, idx0=прозрачно.
// Маркер игрока = тайл 0x351 (маленький «+», жёлтый/оранж), НЕ стрелка. Враги (aggro / все со сканером) = крас.«+».
void drawGameMap(uint32_t* buf, int bw, int bh, int rx, int ry, int rw, int rh,
                        const Level& lvl, const Camera& cam, const GameData& gd, bool hasScanner) {
    auto put = [&](int x, int y, uint32_t c) { if (x >= 0 && x < bw && y >= 0 && y < bh) buf[(size_t)y * bw + x] = c; };
    const int N = 10, s = rw / N;                                    // 10×10 окно, s px/клетка (=8·scale)
    const int bp = (s / 8 < 1) ? 1 : s / 8;                          // блок на 1 пиксель тайла 8×8
    for (int y = ry; y < ry + rh; ++y) for (int x = rx; x < rx + rw; ++x) put(x, y, radarres::PAL[15]);  // фон = чёрный
    const int mapW = (cam.floor >= 0 && cam.floor < lvl.floors && lvl.fw[cam.floor] > 0) ? lvl.fw[cam.floor] : lvl.W;
    const int mapH = (cam.floor >= 0 && cam.floor < lvl.floors && lvl.fh[cam.floor] > 0) ? lvl.fh[cam.floor] : lvl.H;
    int pcx = (int)cam.px, pcy = (int)cam.py;                        // клетка игрока
    int ox = pcx - N / 2, oy = pcy - N / 2;                          // окно центрировано на игроке…
    if (ox < 0) ox = 0; if (ox > mapW - N) ox = std::max(0, mapW - N); // …с кламом к фактическим границам этажа
    if (oy < 0) oy = 0; if (oy > mapH - N) oy = std::max(0, mapH - N);
    for (int gy = 0; gy < N; ++gy)
        for (int gx = 0; gx < N; ++gx) {
            int mx = ox + gx, my = oy + gy;
            if (mx < 0 || my < 0 || mx >= mapW || my >= mapH) continue;
            uint8_t ct = lvl.cellType(cam.floor, mx, my);
            int px0 = rx + gx * s, py0 = ry + gy * s;
            if (mapShowIds()) {                                      // ДЕВ-РЕЖИМ: значок клетки + cell ID тонким шрифтом
                blitIconBuf(buf, bw, bh, cellIcon(ct), px0, py0, s);
                drawTinyHexByte(buf, bw, bh, px0 + (s - 7) / 2, py0 + (s - 5) / 2, lvl.cellId(cam.floor, mx, my), 0xFFFFFFFFu);
                continue;
            }
            // June E48E..E50C writes a tile for every one of the 10×10 cells.  The
            // source nibble from $54C4 goes through DC2A first: zero deliberately
            // selects tile 0, i.e. the empty floor *with its grid*.  Only walls/doors
            // replace that grid as they become visible; fog is not a black rectangle.
            uint8_t ic;
            if (gd.build == Build::BZT_June) {
                const uint8_t seen = bztPauseMapDisplayNibble(lvl, cam.floor, mx, my);
                ic = gd.bztMapLut[(size_t)seen];
            } else {
                ic = mapres::ICON[ct];                              // celltype → иконка 0..7
            }
            if (ic >= 8) ic = 0;
            // ОТКРЫТАЯ ДВЕРЬ → иконка ПОЛА (ZT: при открытии celltype 6/7 → 0x2D/0x2E → icon0; тайл радара
            // меняется с бара на клетку-пол, пока дверь открыта). Открытость в doorMap() (0..1).
            if ((ic == 6 || ic == 7) && doorOpen(cam.floor, mx, my) > 0.01) ic = 0;
            const uint8_t* t = radarres::TILE[ic];                   // реальный радар-тайл 8×8 (0x347+ic)
            for (int tr = 0; tr < 8; ++tr) for (int tc = 0; tc < 8; ++tc) {
                uint8_t idx = t[tr * 8 + tc]; if (idx == 0) continue;  // idx0 = прозрачно
                uint32_t col = radarres::PAL[idx & 15];
                for (int yy = 0; yy < bp; ++yy) for (int xx = 0; xx < bp; ++xx)
                    put(px0 + tc * bp + xx, py0 + tr * bp + yy, col);
            }
        }
    // ZT $E930 / ZTU $EDA8: AnimateWalls advances the world tick once per game
    // update. Both scanner modes use its low three bits and show dots on odd ticks.
    const int tick = decorFrame();
    const int pf = radarres::PING[tick & 7];
    const bool blink = (tick & 1) != 0;
    // Блит тайла-маркера (8×8), центр «+» = тайл-коорд (2,2) → на экранной точке (scx,scy). idx0 прозрачно.
    auto blitTileM = [&](const uint8_t* tile, int scx, int scy) {
        int mx0 = scx - 2 * bp, my0 = scy - 2 * bp;
        for (int tr = 0; tr < 8; ++tr) for (int tc = 0; tc < 8; ++tc) {
            uint8_t idx = tile[tr * 8 + tc]; if (idx == 0) continue;
            uint32_t col = radarres::PAL[idx & 15];
            for (int yy = 0; yy < bp; ++yy) for (int xx = 0; xx < bp; ++xx)
                put(mx0 + tc * bp + xx, my0 + tr * bp + yy, col);
        }
    };
    // БЛИПЫ ВРАГОВ (ZT eb5a): показывает ВСЕХ активных врагов в радиусе окна — флаг 0x10 стоит при СПАВНЕ (objdef 0xdc),
    // НЕ по aggro/state (юзер: патрульный Revenant/Dog видны и без сканера). BIO SCANNER — ДОПОЛНИТЕЛЬНО дормантные (ещё не
    // заспавненные) маркеры этажа. Маркер = КРАСНЫЙ пульсирующий «+» (ZT тайл 0x354+). Живой = hp>0 (hp≤0 = труп/Boss3-претворство).
    auto blip = [&](double wx, double wy) {
        double gxp = (wx - ox), gyp = (wy - oy);
        if (gxp < 0 || gyp < 0 || gxp >= N || gyp >= N) return;
        blitTileM(radarres::ENEMY[pf], rx + (int)(gxp * s), ry + (int)(gyp * s));
    };
    for (const Actor& a : actors()) {
        if (!a.active || a.think != AT_ENEMY || a.floor != cam.floor || a.hp <= 0) continue;
        blip(a.x, a.y);                                              // все заспавненные/патрулирующие враги (без aggro-гейта)
    }
    if (hasScanner) for (const auto& m : pendingSpawns()) if (m.floor == cam.floor) blip(m.x + 0.5, m.y + 0.5);  // сканер: + дормантные маркеры ЭТОГО этажа
    // ИГРОК: пульсирующий «+» (0x34f-0x353) + МИГАЮЩИЙ ТРЕЙЛ направления — 3 крестика (тайл 0x34f) впереди по взгляду
    // на 0.5/1.0/1.5 клетки (ZT e9a8: dir·k/64, dir=cos/sin амплитуда 256 → 0.5кл·k). БЕЗ стрелки.
    double cxpF = (cam.px - ox) * s, cypF = (cam.py - oy) * s;
    if (blink) for (int k = 1; k <= 3; ++k)
        blitTileM(radarres::PULSE[0], rx + (int)(cxpF + cam.dirX * 0.5 * k * s),
                                      ry + (int)(cypF + cam.dirY * 0.5 * k * s));
    blitTileM(radarres::PULSE[pf], rx + (int)cxpF, ry + (int)cypF);    // сам маркер игрока (пульс)
}
