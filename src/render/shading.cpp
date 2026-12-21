#include "shading.hpp"
#include <algorithm>
#include <cmath>

namespace gameview {
// Each ROM entry describes two texels. Fit one affine RGB transform to
// both halves of every pair so the result never depends on column parity
// or on the neighbouring texel. Only 15 opaque source colours are needed.
FittedRamp::FittedRamp(const uint8_t tables[][256], int n, const Palette& pal) : count(n) {
    for (int i=1;i<16;++i)
        for (int c=0;c<3;++c) stops[0][i][c]=float((pal.c[i]>>(8*c))&255);
    for (int band=0;band<n;++band) {
        int hits[16]{}, sums[16][3]{};
        for (int pair=1;pair<256;++pair) {
            for (int shift : {0,4}) {
                const int from=(pair>>shift)&15, to=(tables[band][pair]>>shift)&15;
                if (!from || !to) continue;
                ++hits[from];
                for (int c=0;c<3;++c) sums[from][c]+=int(stops[0][to][c]);
            }
        }
        // Solve the regularized normal equations for all three channels
        // together. The diagonal term also covers monochrome palettes.
        double m[4][7]{};
        for (int j=0;j<4;++j) m[j][j]=.001;
        for (int i=1;i<16;++i) {
            const auto& rgb=stops[0][i];
            const double v[]={rgb[0],rgb[1],rgb[2],1};
            for (int j=0;j<4;++j) {
                for (int k=0;k<4;++k) m[j][k]+=hits[i]*v[j]*v[k];
                for (int c=0;c<3;++c) m[j][4+c]+=v[j]*sums[i][c];
            }
        }
        for (int j=0;j<4;++j) {
            const double divisor=m[j][j];
            for (int k=j;k<7;++k) m[j][k]/=divisor;
            for (int i=0;i<4;++i) if (i!=j) {
                const double factor=m[i][j];
                for (int k=j;k<7;++k) m[i][k]-=factor*m[j][k];
            }
        }
        for (int i=1;i<16;++i) {
            const auto& rgb=stops[0][i];
            for (int c=0;c<3;++c)
                stops[band+1][i][c]=float(m[3][4+c]+rgb[0]*m[0][4+c]+rgb[1]*m[1][4+c]+rgb[2]*m[2][4+c]);
        }
    }
}

Palette FittedRamp::at(double index) const {
    const double level=std::clamp(index+1.,0.,double(count));
    const int a=int(level), b=std::min(a+1,count);
    const float t=float(level-a);
    Palette out{};
    for (int i=1;i<16;++i) {
        uint32_t color=0xff000000u;
        for (int c=0;c<3;++c) {
            const float v=stops[a][i][c]+(stops[b][i][c]-stops[a][i][c])*t;
            color|=uint32_t(std::clamp(v,0.f,255.f)+.5f)<<(8*c);
        }
        out.c[i]=color;
    }
    return out;
}

double wallBand(double scale) {
    constexpr double centres[]={6,13,19,24,28,32,36,40,44};
    if (scale<2) return -1;
    if (scale<=centres[0]) return 7;
    for (int i=0;i<8;++i)
        if (scale<centres[i+1]) return 7-i-(scale-centres[i])/(centres[i+1]-centres[i]);
    return -1;
}

namespace {
// Keep the half-way colour at the original threshold, even where adjacent
// scale intervals differ. At full width neighbouring transitions meet.
double transition(double scale,double edge,double left,double right,double width) {
    if (!width) return scale>=edge ? 1. : 0.;
    double half=(scale<edge ? left : right)*width;
    return std::clamp(.5+.5*(scale-edge)/half,0.,1.);
}
}

OriginalRamps::OriginalRamps(const uint8_t tables[][256],const Palette& pal,
                             double smoothness,double dither) : width(smoothness) {
    // The ROM alternates two shades for a solid texel. Resolve both phases
    // of that same index, without ever mixing neighbouring texture pixels.
    const int cross=int(std::lround(128*width*(1-dither)));
    for (int i=1;i<16;++i) {
        stops[8][i]=stops[8][16+i]=pal.c[i];
        for (int j=0;j<8;++j) {
            const uint8_t pair=tables[7-j][i*17];
            auto hi=pal.c[pair>>4], lo=pal.c[pair&15];
            stops[j][i]=TexelLight::blend(hi,lo,cross);
            stops[j][16+i]=TexelLight::blend(lo,hi,cross);
        }
    }
}

OriginalRamps::Colors OriginalRamps::column(double scale) const {
    // bandForHeight in increasing native height order, then unshaded.
    constexpr double edge[]={10,16,22,26,30,34,38,40};
    constexpr double centre[]={7,13,19,24,28,32,36,39,41};
    if (!width && scale==40) return stops[7];
    for (int i=0;i<8;++i) {
        if (scale>=centre[i+1]) continue;
        const double t=transition(scale,edge[i],edge[i]-centre[i],centre[i+1]-edge[i],width);
        const int weight=int(std::lround(t*256));
        if (!weight) return stops[i];
        if (weight==256) return stops[i+1];
        Colors out{};
        for (int k=1;k<32;++k)
            if (k!=16) out[k]=TexelLight::blend(stops[i][k],stops[i+1][k],weight);
        return out;
    }
    return stops[8];
}

double spriteLevel(double scale,double smoothness) {
    // The sprite scaler uses a separate set of four equally spaced edges.
    for (int i=0;i<4;++i) {
        double edge=40-8*i;
        if (scale>=edge-4) return i+1-transition(scale,edge,4,4,smoothness);
    }
    return 4;
}
} // namespace gameview

TexelLight TexelLight::distance(double depth) {
    // Full brightness for the first cell. Use the same falloff for wall
    // columns and objects, including on floors without a ROM shade ramp.
    const double darkness = std::clamp((depth - 1.) / (depth + 3.), 0., .875);
    return {nullptr, nullptr, int(std::lround(darkness * 256)), true};
}

TexelLight TexelLight::bands(const uint8_t tables[][256], int count, double index) {
    // -1 is the unmodified texture, the step before the brightest table.
    const double band = std::clamp(index, -1., double(count-1));
    int i = int(std::floor(band));
    return {i < 0 ? nullptr : tables[i], tables[std::min(i+1,count-1)],
            int(std::lround((band-i)*256))};
}
