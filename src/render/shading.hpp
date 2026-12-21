#pragma once

#include "gfx.hpp"
#include <array>

namespace gameview {
enum class Shading { RealGecko, Original, Smooth, Distance, Off, OriginalSmooth };

// One colour for each nibble position of the 16 palette entries. Entry zero
// stays transparent. The ninth stop is the unmodified near texture.
struct OriginalRamps {
    using Colors = std::array<uint32_t,32>;
    std::array<Colors,9> stops{};
    double width;
    OriginalRamps(const uint8_t tables[][256],const Palette&,double smoothness,double dither);
    Colors column(double scale) const;
};
double spriteLevel(double scale,double smoothness);
enum class Background { Smooth, Dither, Extended, Flat };

struct Style {
    Shading shading = Shading::RealGecko;
    Background background = Background::Smooth;
};

// Index -1 is the unshaded palette, followed by 8 wall or 12 sprite tables.
// Keep channels unclipped until after interpolation between two transforms.
class FittedRamp {
    using Colors = std::array<std::array<float,3>,16>;
    std::array<Colors,13> stops;
    int count;
public:
    FittedRamp(const uint8_t tables[][256], int count, const Palette&);
    Palette at(double index) const;
};

double wallBand(double scale);
}

// A ROM table maps a pair of texels, not just a single palette index.
// Interpolate the two resulting RGB colours, leaving texture sampling intact.
struct TexelLight {
    const uint8_t* first = nullptr;
    const uint8_t* second = nullptr;
    int weight = 0; // 0..256
    bool black = false;
    bool dither = false;
    const Palette* fitted = nullptr;

    static TexelLight distance(double depth);
    static TexelLight bands(const uint8_t tables[][256], int count, double index);

    uint32_t color(const Palette& pal, uint8_t pair, int shift, uint32_t transparent, int x=0, int y=0) const {
        if (fitted) return fitted->c[(pair >> shift) & 15];
        auto sample = [&](const uint8_t* table) {
            const unsigned i = ((table ? table[pair] : pair) >> shift) & 15;
            return i ? pal.c[i] : transparent;
        };
        const uint32_t a = sample(first);
        if (!weight || !a) return a;
        const uint32_t b = black ? 0xff000000u : sample(second);
        if (dither) {
            constexpr int matrix[] = {0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
            return weight>matrix[(y&3)*4+(x&3)]*16+8 ? b : a;
        }
        return blend(a,b,weight);
    }

    static uint32_t blend(uint32_t a,uint32_t b,int weight) {
        constexpr uint32_t rb = 0x00ff00ff, g = 0x0000ff00;
        const unsigned t = weight, s = 256-t;
        return 0xff000000u | ((((a & rb)*s + (b & rb)*t + 0x800080) >> 8) & rb)
                           | ((((a & g)*s + (b & g)*t + 0x8000) >> 8) & g);
    }
};
