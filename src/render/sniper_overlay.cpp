#include "sniper_overlay.hpp"
#include <algorithm>

namespace snip {
// Блит спрайта w×h тайлов (column-major, как MD SAT) в буфер вьюпорта; SAT-коорд (офсет 128),
// вьюпорт = экран MD (32,40)-(288,120): vx = satX−160, vy = satY−168.
template <class TileArr>
inline void blitSprite(TileArr tiles, int nTiles, int base, int satX, int satY,
                       int w, int h, bool hf, bool vf) {
    const Palette& pal = nvActive() ? gfx().night : gfx().city;
    auto& layer=lowLayer();
    for (int tc = 0; tc < w; ++tc)
        for (int tr = 0; tr < h; ++tr) {
            int ti = base + tc * h + tr;
            if (ti < 0 || ti >= nTiles) continue;
            int ox = (hf ? (w - 1 - tc) : tc) * 8, oy = (vf ? (h - 1 - tr) : tr) * 8;
            for (int r = 0; r < 8; ++r)
                for (int c = 0; c < 8; ++c) {
                    uint32_t px = tiles[ti][(vf ? 7 - r : r) * 8 + (hf ? 7 - c : c)];
                    if (!px) continue;
                    int vx = satX - 160 + ox + c, vy = satY - 168 + oy + r;
                    vx+=layer.padX;
                    vy+=layer.padY;
                    if (vx<0 || vx>=layer.width || vy<0 || vy>=layer.height) continue;
                    layer.pixels[vy*layer.width+vx] = pal.c[px];
                }
        }
}

// 2404: построение оверлея на кадр. cityBg = городская панорама (гейт ed3e: -$58e6==0).
// angRam = МД-угол (-$71fc, 0..511), pyRam = -$7212 (Y·256), cabin = $FF116E (−64..64).
void buildFrame(bool cityBg,int angRam,int pyRam,int floorNo,int cabin,
                int sceneWidth,int sceneHeight,int scrollFraction) {
    State& s = st(); Gfx& g = gfx();
    ovOn() = false;
    if (!cityBg || !g.ok) { s.scrX = 0; return; }
    const bool expanded=sceneWidth>0;
    auto& layer=lowLayer();
    layer.padX=std::max(0,(sceneWidth+3)/4-128);
    layer.padY=std::max(0,(sceneHeight+3)/4-40);
    layer.width=256+2*layer.padX;
    layer.height=80+2*layer.padY;
    layer.pixels.assign(layer.width*layer.height,0);
    ovOn() = true;
    s.lastPyRam = pyRam;
    int d2 = (int)((uint16_t)(-(int)(int16_t)angRam * 2 + 0x210 - (pyRam >> 6)) & 0x3FF);
    // Preserve the ROM visibility gate for hitscan and tracer locks. The
    // extended picture can show the facade earlier without changing aim.
    const bool nativeVisible=d2!=0 && d2<0x1a0;
    if (nativeVisible) s.scrX=s.active ? s.window+0x10+d2 : 0;
    if (!nativeVisible && !expanded) return;
    int d3=0x13;
    if (expanded) {
        // Centre the 160-pixel building on the nearest turn of the panorama.
        // Use all five 32-pixel columns, including across the 1024-pixel seam.
        d2=((d2-scrollFraction+304)&1023)-304;
    }
    int bx=d2;
    if (!expanded) {
        if (d2<0xa0) { d3=d2>>3; bx=(d2&7)+0x98; }
        else if (d2>0x100) d3=(0x1a0-d2)>>3;
    }
    int d5 = 0xCF - floorNo * 8 - (cabin >> 4);       // 24ba: Y первого ряда (этаж+кабина лифта)
    int rowIdx = 0;
    while (d5<=0x98-layer.padY && rowIdx<46) { d5+=16; ++rowIdx; }
    while (d5<0xf8+layer.padY && rowIdx<47) {
        // After row 14 the table contains copies of the roof. Continue
        // the last window band below the part visible on the console.
        const int row=expanded && rowIdx>14 && d5>=0xf8 ? 14 : rowIdx;
        uint16_t rowAttr=g.roof[row];
        ++rowIdx;
        int col = d3 * 6, x = bx;                     // 24aa: слот = d3·12 байт (lsl#2 + lsl#1 каскадом) = 6 слов
        while (col < 120 && g.slot[col] >= 0) {
            int size = g.slot[col++];
            int w = ((size >> 10) & 3) + 1, h = ((size >> 8) & 3) + 1;
            blitSprite(g.bld, 48, (rowAttr & 0x7FF) - 0x515, x, d5, w, h,
                       (rowAttr & 0x800) != 0, (rowAttr & 0x1000) != 0);
            x += 0x20;
        }
        d5 += 0x10;
    }
    // СНАЙПЕР (244e): один 8×8, Y=0xC9, X=окно+0x10+d2 — поверх здания
    if (s.active) {
        int satX = s.window + 0x10 + d2;
        int fi = (s.phase & ~1) >> 1; if (fi > 17) fi = 17;    // @265E: 18 слов (фазы 0..0x23)
        uint16_t a = g.snipTile[fi];
        blitSprite(g.bank, 46, (a & 0x7FF) - 0x545, satX, 0xC9, 1, 1,
                   (a & 0x800) != 0, (a & 0x1000) != 0);
    }
    // ТРАССЕР (2948..2976): один спрайт из @297A по timer&7 — поверх всего low-слоя
    if (s.tracerT && nativeVisible) {
        const int16_t* t = g.trac[s.tracerT & 7];
        int size = (uint16_t)t[1];
        int w = ((size >> 10) & 3) + 1, h = ((size >> 8) & 3) + 1;
        uint16_t a = (uint16_t)t[2];
        blitSprite(g.bank, 46, (a & 0x7FF) - 0x545, s.aimX + t[3], s.aimY + t[0], w, h,
                   (a & 0x800) != 0, (a & 0x1000) != 0);
    }
}

} // namespace snip
