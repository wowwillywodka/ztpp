// ztpp — src/rom/background.cpp: декод панорам из ROM (раз на билд, не горячий путь).
#include "background.hpp"
#include "zt_random.hpp"
#include "gfx.hpp"

Panorama decodePanorama(const Rom& rom, size_t gfx, size_t nt,
                        int base, int W, int H, size_t palAddr, size_t nightAddr) {
    Panorama p; p.mapAddress = nt; p.w = W * 8; p.h = H * 8; p.px.assign((size_t)p.w * p.h, 0xFF000000u);
    Palette pal = readPalette(rom, palAddr);
    if (nightAddr) {
        p.nightPalette = readPalette(rom, nightAddr);
        p.indices.resize(p.px.size());
    }
    for (int ty = 0; ty < H; ++ty)
        for (int tx = 0; tx < W; ++tx) {
            uint16_t e = rom.u16(nt + (size_t)(ty * W + tx) * 2);
            int idx = (e & 0x7FF) - base;
            if (idx < 0) continue;
            size_t taddr = gfx + (size_t)idx * 32;          // 32 б/тайл
            bool hflip = (e & 0x800) != 0, vflip = (e & 0x1000) != 0;
            for (int r = 0; r < 8; ++r)
                for (int c = 0; c < 8; ++c) {
                    uint8_t byte = rom.u8(taddr + r * 4 + (c >> 1));
                    uint8_t pix = (c & 1) ? (byte & 0xF) : (byte >> 4);  // hi-ниббл = левый
                    int dx = tx * 8 + (hflip ? 7 - c : c);
                    int dy = ty * 8 + (vflip ? 7 - r : r);
                    const size_t i = (size_t)dy * p.w + dx;
                    p.px[i] = pal.c[pix];
                    if (nightAddr) p.indices[i] = pix;
                }
        }
    return p;
}

Panorama loadZtBackground(const Rom& rom, int sel, size_t shift) {
    if (sel == 1) return decodePanorama(rom, 0x154406 - shift, 0x1553E6 - shift, 0x141, 128, 16, 0x2232, 0x21b2); // космос
    return decodePanorama(rom, 0x14F046 - shift, 0x153106 - shift, 0x141, 128, 16, 0x2132, 0x20b2);              // город
}

void CityPanoramaAnimation::reset(const Rom& rom, Panorama& city) {
    // Pattern numbers from the three pairs of VRAM destinations at 22BE.
    static constexpr int patterns[3][2] = {{0x14b,0x14c}, {0x172,0x173}, {0x182,0x1e8}};
    *this = CityPanoramaAnimation{};
    if (city.w != 1024 || city.h != 128 || !city.valid()) return;
    for (int i = 0; i < 128 * 16; ++i) {
        const uint16_t entry = rom.u16(city.mapAddress + 2 * i);
        for (int g = 0; g < 3; ++g)
            for (int p = 0; p < 2; ++p)
                if ((entry & 0x7ff) == patterns[g][p])
                    groups[g].copies[p].push_back({i % 128 * 8, i / 128 * 8,
                        bool(entry & 0x800), bool(entry & 0x1000)});
    }
}

void CityPanoramaAnimation::tick(const Rom& rom, Panorama& city) {
    const int index = next;
    next = (next + 1) % 3;
    Group& group = groups[index];
    if (group.remaining == 0) {
        group.remaining = 8;
        group.frame = (group.frame + 1) & 3;
        group.order = (ztRandomNext() >> 16) & 0x38;
    }
    --group.remaining;
    const int offset = rom.u8(0x2382 + group.order + group.remaining);
    if (offset > 28 || city.w != 1024 || city.h != 128 || !city.valid()) return;
    const int row = offset / 4;
    const Palette palette = readPalette(rom, 0x2132);
    for (int p = 0; p < 2; ++p) {
        const size_t addr = city.mapAddress + 0x1000 + index * 256 + group.frame * 64 + p * 32 + offset;
        const uint32_t pixels = rom.u32(addr);
        for (const Tile& tile : group.copies[p]) {
            const int y = tile.y + (tile.flipY ? 7 - row : row);
            for (int x = 0; x < 8; ++x) {
                const int u = tile.x + (tile.flipX ? 7 - x : x);
                const int i = y * city.w + u;
                const uint8_t index = (pixels >> (28 - x * 4)) & 15;
                city.px[i] = palette.c[index];
                if (!city.indices.empty()) city.indices[i] = index;
            }
        }
    }
}
