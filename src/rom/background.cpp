// ztpp — src/rom/background.cpp: декод панорам из ROM (раз на билд, не горячий путь).
#include "background.hpp"
#include "zt_random.hpp"
#include "gfx.hpp"
#include <algorithm>
#include <cmath>
#include <random>

Panorama decodePanorama(const Rom& rom, size_t gfx, size_t nt,
                        int base, int W, int H, size_t palAddr, size_t nightAddr) {
    Panorama p; p.mapAddress = nt; p.w = W * 8; p.h = H * 8; p.px.assign((size_t)p.w * p.h, 0xFF000000u);
    p.palette = readPalette(rom, palAddr);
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
                    p.px[i] = p.palette.c[pix];
                    if (nightAddr) p.indices[i] = pix;
                }
        }
    return p;
}

namespace {
// The tallest automatic viewport at the minimum supported aspect (1:2)
// can expose over 180 source rows above the horizon.
constexpr int skyRows=256;

struct Disc { double cx=0,cy=0,radius=0; };

Disc extendPlanet(Panorama& p) {
    std::minstd_rand rng(0x4d415253);
    // The planet uses the warm ramp 10..15. Locate the chord where the
    // disc meets the map edge. Modified skies may have no such chord.
    int start=0, length=0, run=0;
    for (int x=0;x<p.w;++x) {
        run=p.indices[x]>=10 ? run+1 : 0;
        if (run>length) { length=run; start=x-run+1; }
    }
    if (length<64 || length>160) return {};
    const double cx=start+(length-1)*.5;
    const double half=length*.5, radius=half*1.06;
    const double cy=std::sqrt(radius*radius-half*half);
    for (int y=1;y+cy<radius;++y) {
        const double v=(y+cy)/radius;
        for (int x=start;x<start+length;++x) {
            const double u=(x-cx)/radius;
            const double z2=1-u*u-v*v;
            if (z2<=0) continue;
            // A light from the right, with coarser mottling near the limb
            // and the alternating shade pattern of the existing artwork.
            const double z=std::sqrt(z2);
            const double grain=(int(rng()%1024)-512)/512.;
            const double dust=.2*std::sin(23*u+12*v+4*std::sin(11*v))+
                              .13*std::sin(51*v-17*u)+grain*(.65-.5*z);
            double tone=10.85+4.35*z+2.1*u-.65*(v-.33)+dust;
            if (y<7) {
                // Ease into the actual colours at the join, including the
                // small markings that cross the top edge of the ROM image.
                int adjacent=p.indices[x+(y&1)*p.w];
                if (adjacent>=10) tone+=(adjacent-tone)*(7-y)/8.;
            }
            tone+=((x+y)&1) ? -.24 : .24;
            int ink=std::min(15,int(std::lround(tone)));
            p.upperSky[(y-1)*p.w+x]=ink<10 ? 0 : ink;
        }
    }
    return {cx,cy,radius};
}

// Private seeds keep the sky fixed across frames without consuming game RNG.
void scatterStars(std::vector<uint8_t>& field,int width,bool space,Disc planet,unsigned seed) {
    std::minstd_rand rng(seed);
    const int dark=space ? 0 : 15;
    auto pixel=[&](int x,int y) -> uint8_t& {
        return field[y*width+(x+width)%width];
    };
    // The two horizons use different star densities and palette ramps.
    for (int i=0;i<(space ? 1160 : 320);++i) {
        int x=int(rng()%width), size=int(rng()%100);
        int radius=space ? (size<3 ? 7 : size<7 ? 4 : size<20 ? 2 : 0) : (size<25 ? 2 : 0);
        int y=radius+int(rng()%(skyRows-2*radius));
        if (planet.radius && std::hypot(x-planet.cx,y+1+planet.cy)<planet.radius+radius+3) continue;
        if (pixel(x,y)!=dark) continue;
        if (!radius) {
            constexpr int blue[]={1,1,3,5,5,9}, city[]={8,12,14};
            pixel(x,y)=space ? blue[rng()%6] : city[rng()%3];
            continue;
        }
        constexpr int cityRay[]={1,9,13};
        for (int d=0;d<=radius;++d) {
            int ink=!space ? cityRay[d] : radius==2 ? 2+3*d : radius==4 ? 1+2*d : 1+d;
            pixel(x-d,y)=pixel(x+d,y)=pixel(x,y-d)=pixel(x,y+d)=ink;
        }
        if (radius>=4) for (int dx : {-1,1}) for (int dy : {-1,1})
            pixel(x+dx,y+dy)=radius==7 ? 5 : 9;
    }
}

void extendCity(Panorama& p) {
    // Continue each tile column at the cadence of the last visible floors.
    // The skyline mixes narrow two-pixel windows and much taller glass bays.
    for (int x=0;x<p.w;x+=8) {
        int period=4,best=1000;
        for (int step : {4,3,6,8,5,7,9,10,11,12}) {
            int error=0;
            for (int y=p.h-10;y<p.h;++y)
                for (int u=0;u<8;++u) {
                    const int i=y*p.w+x+u;
                    error+=p.indices[i]!=p.indices[i-step*p.w];
                }
            if (error<best) { best=error; period=step; }
        }
        for (int y=0;y<skyRows;++y) {
            const int src=(p.h-period+y%period)*p.w+x;
            std::copy_n(p.indices.data()+src,8,p.lowerSky.data()+y*p.w+x);
        }
    }

    // Stagger the nearer roofs to break up repeated lights and signs.
    // Every strip wraps horizontally, including individual windows.
    std::minstd_rand rng(0x43495459);
    for (int base=8;base<skyRows;base+=48) {
        int offset=int(rng()%p.w);
        for (int left=0;left<p.w;) {
            const int width=std::min(p.w-left,24+int(rng()%6)*8);
            const int top=base+int(rng()%30);
            const int end=std::min(skyRows,base+48+30);
            const int pitch=4+int(rng()%4), stride=3+int(rng()%3);
            const int side=width/5, face=(rng()&1) ? 13 : 15;
            auto pixel=[&](int x,int y) -> uint8_t& {
                return p.lowerSky[y*p.w+(offset+left+x)%p.w];
            };
            for (int y=top;y<end;++y) for (int x=0;x<width;++x) {
                const bool ledge=(y-top)%pitch==0;
                pixel(x,y)=x<side ? (ledge ? 13 : 15) : ledge ? 11 : face;
            }
            for (int y=top+2;y<end;y+=pitch) {
                for (int x=side+1;x+stride<=width;x+=stride) {
                    const int light=int(rng()%12);
                    const int ink=light<7 ? 15 : light<10 ? 11 : light==10 ? 9 : 8;
                    for (int v=0;v<pitch-3 && y+v<end;++v)
                        for (int u=0;u<stride-1;++u)
                            pixel(x+u,y+v)=ink==8 && v==1 ? 12 : ink;
                }
            }
            left+=width;
        }
    }
}

void extendSky(Panorama& p,bool space) {
    p.upperSky.assign(size_t(skyRows)*p.w,space ? 0 : 15);
    const Disc planet=space ? extendPlanet(p) : Disc{};
    scatterStars(p.upperSky,p.w,space,planet,space ? 0x524544 : 0x43495459);

    p.lowerStart=p.h;
    p.lowerSky.resize(size_t(skyRows)*p.w);
    if (space) {
        // The space map ends with 48 blank rows. Preserve any extra
        // artwork a modified map has placed there.
        while (p.lowerStart>80) {
            const auto end=p.indices.begin()+p.lowerStart*p.w;
            if (!std::all_of(end-p.w,end,[](uint8_t c){ return c==0; })) break;
            --p.lowerStart;
        }
        scatterStars(p.lowerSky,p.w,true,{},0x53504143);
    } else {
        extendCity(p);
    }
}
} // namespace

uint32_t Panorama::sampleExpanded(int x,int y,bool night) const {
    const auto& field=y<0 ? upperSky : lowerSky;
    if (field.empty() || (y>=0 && y<lowerStart)) return sample(x,y,night);
    if (y < -skyRows || y>=lowerStart+skyRows) return 0xff000000u;
    x%=w;
    if (x<0) x+=w;
    const int row=y<0 ? -1-y : y-lowerStart;
    const auto index=field[size_t(row)*w+x];
    return (night ? nightPalette : palette).c[index];
}

Panorama loadZtBackground(const Rom& rom, int sel, size_t shift) {
    auto p=sel==1 ? decodePanorama(rom, 0x154406 - shift, 0x1553E6 - shift, 0x141, 128, 16, 0x2232, 0x21b2)
                  : decodePanorama(rom, 0x14F046 - shift, 0x153106 - shift, 0x141, 128, 16, 0x2132, 0x20b2);
    extendSky(p,sel==1);
    return p;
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
