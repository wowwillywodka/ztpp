// ztpp — src/rom/enemy_sprites.cpp: декод дерева спрайтов врагов из ROM (раз при старте).
#include "enemy_sprites.hpp"
#include "camera.hpp"

#include <unordered_map>

EnemyProjection projectMapObject(const Camera& eye, double x, double y) {
    // $1329A divides the signed lateral component before adding the screen centre.
    const int dx = std::lround(x * 256) - std::lround(eye.px * 256);
    const int dy = std::lround(y * 256) - std::lround(eye.py * 256);
    const int sine = std::lround(eye.dirX * 256), cosine = std::lround(eye.dirY * 256);
    const int forward = (dx * sine + dy * cosine) >> 6;
    if (forward < 2 || 65536 / forward > 32767) return {};
    const int offset = (dy * sine - dx * cosine) / forward;
    if (offset < -32768 || offset > 32767) return {};
    return {forward, offset, dx, dy};
}

EnemyProjection projectEnemy(const Camera& eye, double x, double y) {
    const auto p = projectMapObject(eye, x, y);
    return enemyOctagonal(p.dx, p.dy) > 0xc00 ? EnemyProjection{} : p;
}

void SpriteClut::load(const Rom& rom, size_t base) {
    if (base == 0) {                                   // билд без вскрытого CLUT (June) → identity (без шейда)
        for (int b = 0; b < 12; ++b) for (int i = 0; i < 256; ++i) band[b][i] = (uint8_t)i;
        ok = true; return;
    }
    if (base + 12 * 0x100 > rom.size()) return;
    for (int b = 0; b < 12; ++b)
        for (int i = 0; i < 256; ++i) band[b][i] = rom.u8(base + (size_t)b * 0x100 + i);
    ok = true;
}

void SpriteClut::set(const std::vector<uint8_t>& src) {
    if (src.size() < 12u * 0x100u) return;
    for (int b = 0; b < 12; ++b)
        for (int i = 0; i < 256; ++i)
            band[b][i] = src[(size_t)b * 0x100 + i];
    ok = true;
}

static EnemySprite decodeEnemyFrame(const Rom& rom, size_t tileBase, size_t fr, const Palette& pal, bool june) {
    EnemySprite s;
    s.anchorX = rom.u8(fr); s.anchorY = rom.u8(fr + 1);
    int W = rom.u8(fr + 4), H = rom.u8(fr + 5);
    if (W < 1 || W > 4 || H < 1 || H > 4) return s;
    s.drawW = rom.u8(fr + 2); s.drawH = rom.u8(fr + 3);    // on-screen scale: W=drawW·scale>>5, H=drawH·scale>>4
    if (s.drawW < 1) s.drawW = W * 6; if (s.drawH < 1) s.drawH = H * 6;
    s.w = W * 32; s.h = H * 32; s.argb.assign((size_t)s.w * s.h, 0u);
    s.tiles.resize(W * H);
    for (int r = 0; r < H; ++r)
        for (int c = 0; c < W; ++c) {
            uint16_t idx = june ? rom.u16(fr + 0x16 + (size_t)r * 8 + (size_t)c * 2)
                                          : rom.u8(fr + 0x16 + (size_t)r * 4 + c);
            bool   flip  = rom.u8(fr + 0x06 + (size_t)r * 4 + c) != 0;
            size_t ta = tileBase + (size_t)idx * 512;
            if (ta + 512 > rom.size()) continue;
            auto& tile = s.tiles[r * W + c];
            for (int col = 0; col < 16; ++col)
                for (int row = 0; row <= 32; ++row) {
                    uint8_t b = rom.u8(ta + (size_t)col * 32 + row);
                    const int x = flip ? 15 - col : col;
                    if (flip) b = uint8_t((b << 4) | (b >> 4));
                    tile.pairs[row][x] = b;
                    if (row == 32) continue;
                    const int i = (r * 32 + row) * s.w + c * 32 + x * 2;
                    if (b >> 4) s.argb[i] = pal.c[b >> 4];
                    if (b & 15) s.argb[i + 1] = pal.c[b & 15];
                }
        }
    s.ok = true; return s;
}

static EnemyAnimSet decodeEnemyBank(const Rom& rom, size_t bank, const Palette& pal, bool june) {
    EnemyAnimSet set;
    if (!bank || bank + 4 > rom.size()) return set;
    const int count = rom.u16(bank);
    if (!count || count > 32) return set;
    const size_t base = bank + 2, tiles = base + rom.u16(base);
    if (tiles > rom.size()) return set;
    const size_t stride = june ? 0x36 : 0x26;
    std::unordered_map<size_t, size_t> shared;
    set.animations.resize(count);
    for (int anim = 0; anim < count; ++anim) {
        size_t block = base + rom.u16(base + 2 + anim * 2);
        int dirs = rom.u16(block);
        if (dirs < 1 || dirs > 8) continue;
        for (int d = 0; d < dirs; ++d) {
            size_t view = block + rom.u16(block + 2 + 2 * d);
            auto [entry, fresh] = shared.emplace(view, set.views.size());
            set.animations[anim].push_back(entry->second);
            if (!fresh) continue;
            auto& frames = set.views.emplace_back();
            const int n = 1 + rom.u16(view);  // $1BB58 accepts the last index inclusively.
            if (view + 2 + n * stride > tiles) continue;
            for (int f = 0; f < n; ++f)
                frames.push_back(decodeEnemyFrame(rom, tiles, view + 2 + f * stride, pal, june));
        }
    }
    set.ok = !set.frames(0).empty() && set.frames(0).front().ok;
    return set;
}

void decodeEnemySprites(const Rom& rom, const Palette& pal, const size_t* gfxOverride, size_t altFH, size_t clutBase,
                        bool bztFmt, size_t burntBank) {
    g_spriteClut().load(rom, clutBase);
    static const size_t GFX_ZT[10] = {0x1B7B38, 0x16EC58, 0x1A7828, 0x1ACC72, 0x18D078,
                                      0x183B94, 0x1784F2, 0x17BA80, 0x193F00, 0x19D50C};
    const size_t* banks = gfxOverride ? gfxOverride : GFX_ZT;
    for (int i = 0; i < 10; ++i) {
        g_enemyAnim[i] = decodeEnemyBank(rom, banks[i], pal, bztFmt);
        g_enemyWalk[i] = g_enemyAnim[i].frames(0);
    }
    g_enemyAnimVar2[1] = decodeEnemyBank(rom, altFH, pal, bztFmt);
    g_burntRemains.clear();
    if (burntBank) g_burntRemains = decodeEnemyBank(rom, burntBank, pal, false).frames(0);
}
