// ztpp — фоны-панорамы (небо/город/космос): ДЕКОД из ROM. Рантайм-хелперы рендера
// (скролл/градиент/сэмпл по камере) вынесены в src/render/background_fx.hpp.
//
// Механика (по дизасму ZT):
//  - Фон = ПАНОРАМА 1024×128 px (128×16 тайлов 8×8 4bpp), собранная по MD-nametable.
//    Город: gfx 0x14F046, nt 0x153106, base 0x141, пал 0x2132 (флаг -$58e6==0).
//    Космос: gfx 0x154406, nt 0x1553E6, base 0x141, пал 0x2232 (флаг -$58e6==1).
//  - Это отдельный VDP-план ЗА стенами; виден над стенами (в уровнях без потолка) и сквозь
//    прозрачные тексели стен (MD цвет-индекс 0).
#pragma once
#include "gfx.hpp"
#include <vector>
#include <cstdint>

struct Panorama {
    int w = 0, h = 0;                 // px (1024×128)
    std::vector<uint32_t> px;         // ARGB
    std::vector<uint8_t> indices;     // line 2, shared by both Rev A palettes
    Palette palette, nightPalette;
    // Indexed extensions used only in expanded views, starting at -1 and lowerStart.
    std::vector<uint8_t> upperSky, lowerSky;
    int lowerStart = 0;
    uint32_t sampleExpanded(int x,int y,bool night=false) const;
    size_t mapAddress = 0x153106; // City animation reads the map and tiles immediately following it.
    bool valid() const { return w > 0 && !px.empty(); }
    // Сэмпл с гориз. заворотом (панорама циклична на 360°). Горячий — inline.
    uint32_t sample(int bx, int by, bool night = false) const {
        bx %= w; if (bx < 0) bx += w;
        if (by < 0) by = 0; else if (by >= h) by = h - 1;
        const size_t i = (size_t)by * w + bx;
        return night && !indices.empty() ? nightPalette.c[indices[i]] : px[i];
    }
};

// Декод панорамы: 8×8 4bpp MD-тайлы (gfx) по nametable (W×H слов: idx&0x7FF − base,
// hflip b11, vflip b12), палитра-линия 16 цветов @palAddr (CRAM 3-бит).  → background.cpp
Panorama decodePanorama(const Rom& rom, size_t gfx, size_t nt, int base, int W, int H, size_t palAddr, size_t nightAddr = 0);

// Два фона ZT-релиза. sel: 0=Город, 1=Космос (флаг -$58e6).  → background.cpp
Panorama loadZtBackground(const Rom& rom, int sel, size_t shift = 0);

// Rev A changes one row of two city tiles per gameplay tick (ROM 22BE).
class CityPanoramaAnimation {
public:
    void reset(const Rom& rom, Panorama& city);
    void tick(const Rom& rom, Panorama& city);

private:
    struct Tile { int x, y; bool flipX, flipY; };
    struct Group {
        std::vector<Tile> copies[2];
        int remaining = 0, frame = 0, order = 0;
    };
    Group groups[3];
    int next = 2;
};
