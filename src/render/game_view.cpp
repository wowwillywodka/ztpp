#include "game_view.hpp"
#include "custom_scene.hpp"
#include <optional>
#include "raycaster.hpp"
#include "sniper_overlay.hpp"
#include <array>
#include <cmath>

namespace gameview {
namespace {
constexpr int panelWidth=840, panelHeight=118;
constexpr int focalX = 256, focalY = 128;

// The ROM flashes CRAM 63 around the viewport. With the cockpit removed,
// carry that same colour in from the edges, behind the hand and instruments.
struct CockpitFlash {
    int width, height, band;
    uint32_t tint;
    std::array<int,160> ramp;

    CockpitFlash(int w,int h,uint32_t color) : width(w),height(h) {
        // Hits fade through red. During death red stays at full intensity
        // while green and blue fall from white. Use red as coverage so the
        // final dark steps never leave a black border.
        const int intensity=(color>>16)&255;
        tint=color | 0xff0000u;
        band=intensity ? std::min(int(ramp.size()),std::min(w,h)/4) : 0;
        for (int i=0;i<band;++i) {
            const int d=band-i;
            ramp[i]=intensity*d*d/(band*band);
        }
    }

    void apply(uint32_t* row,int y) const {
        const int dy=std::min(y,height-1-y);
        const int vertical=dy<band ? ramp[dy] : 0;
        // Mirror the falloff and the 2x2 dither at opposite edges.
        const int count=vertical ? (width+1)/2 : band;
        constexpr int threshold[]={2,10,14,6};
        for (int x=0;x<count;++x) {
            const int horizontal=x<band ? ramp[x] : 0;
            const int coverage=(3*std::max(horizontal,vertical)+std::min(horizontal,vertical))/4;
            const int weight=(coverage+threshold[(dy&2)|((x>>1)&1)])&~15;
            if (!weight) continue;
            row[x]=TexelLight::blend(row[x],tint,weight);
            const int other=width-1-x;
            if (other!=x) row[other]=TexelLight::blend(row[other],tint,weight);
        }
    }
};

// Clip at the eye before projection. Texture and stair coordinates share the
// perspective-correct distance along the original (unclipped) face.
template<class Draw>
void columns(const transit::Segment& segment, int width, double focalX, Draw draw) {
    const auto [a,b] = segment;
    constexpr double nearPlane = 256;
    if (a.forward < nearPlane && b.forward < nearPlane) return;
    double z = a.forward, dz = b.forward - z;
    double u = a.lateral, du = b.lateral - u;
    auto screen = [&](double t) { return width*.5 + focalX*(u+t*du)/(z+t*dz); };
    auto clip = [&](double x) { return int(std::clamp(std::ceil(x-.5),0.,double(width))); };
    int first = clip(screen(z < nearPlane ? (nearPlane-z)/dz : 0));
    int end = clip(screen(b.forward < nearPlane ? (nearPlane-z)/dz : 1));
    for (int x=first; x<end; ++x) {
        const double slope = (x+.5-width*.5)/focalX;
        double t = (slope*z-u)/(du-slope*dz);
        if (t >= 0 && t <= 1) draw(x,t,(z+t*dz)/65536.);
    }
}

// Average the ROM's four-pixel dither pattern and soften the resulting
// colour bands. Empty rows must stay transparent for the panorama.
struct Gradient {
    using RGB = std::array<double,3>;
    std::array<RGB,80> colors{};
    std::array<bool,80> solid{};
    std::array<int,80> sourceRow{};

    Gradient(const FloorCeil& fc, const Palette& pal, int pitch) {
        std::array<RGB,80> rows{};
        for (int r=0; r<80; ++r) {
            int row = pitch < 0 ? 79-fcRowD4A6(79-r,-pitch) : fcRowD4A6(r,pitch);
            sourceRow[r] = row;
            int count = 0;
            for (int x=0; x<4; ++x) {
                int index = fcIndexExact(fc,x,row);
                if (!index) continue;
                ++count;
                for (int i=0; i<3; ++i) rows[r][i] += (pal.c[index] >> (i*8)) & 255;
            }
            solid[r] = count > 0;
            if (count) for (auto& channel : rows[r]) channel /= count;
        }
        for (int r=0; r<80; ++r) if (solid[r]) {
            int sum = 0;
            for (int q=std::max(0,r-3); q<=std::min(79,r+3); ++q) if (solid[q]) {
                int weight = 4-std::abs(r-q);
                sum += weight;
                for (int i=0; i<3; ++i) colors[r][i] += weight*rows[q][i];
            }
            for (auto& channel : colors[r]) channel /= sum;
        }
    }

    uint32_t sample(double y) const {
        y = std::clamp(y,0.,79.999);
        int row = int(y);
        if (!solid[row]) return 0;
        const double offset = y - row - .5;
        int next = std::clamp(row + (offset > 0 ? 1 : -1),0,79);
        if (!solid[next]) next = row;
        uint32_t c = 0xff000000;
        for (int i=0; i<3; ++i) {
            const double v = colors[row][i] + std::abs(offset)*(colors[next][i]-colors[row][i]);
            c |= uint32_t(std::lround(v)) << (8*i);
        }
        return c;
    }
};

// Walls with transparent texels and the open sky use the same 2x projection.
// Round down on both sides of row zero so the first added row is two pixels tall.
uint32_t skyPixel(const Panorama& sky,const PanoramaView& view,int x,int y) {
    if (auto overlay=snip::sampleExpanded(x,y)) return overlay;
    return sky.sampleExpanded(int(std::floor(view.left+x*.5)),
                              int(std::floor(view.top+y*.5)),view.night);
}

void background(FB& scene, const Camera& eye, const Level& level,
                const Palette& pal, MetaCache& meta, int env, Background mode, const custom::Scene* sceneFx) {
    static FloorCeil fc;
    fc.build(meta.fcTemplateData,pal,env,meta.assetRevision);
    const int w = scene.width, h = scene.height;
    const int pitch = int(std::lround(eye.pitch +
        (level.cellType(eye.floor,int(eye.px),int(eye.py)) >= 6 ? eye.cabin : 0)));
    const auto* sky = activeBg();
    const PanoramaView panorama(eye);
    const Gradient gradient(fc,pal,pitch);
    for (int y=0; y<h; ++y) {
        double sy = y-h/2+80;
        if (sceneFx) {
            const auto& s=sceneFx->s;
            bool bottom=y>=h/2;
            const auto shift=bottom ? s.floor_gradient_shift : -s.ceiling_gradient_shift;
            const auto scale=bottom ? s.floor_dither_scale : s.ceiling_dither_scale;
            const double center=y+.5-h/2;
            double pos=center*.5;
            if (s.background==2) pos=center*80/h;
            if (s.background==4) pos=std::copysign(40*std::pow(std::abs(center)*2/h,.72),center);
            if (s.background==6) pos=std::floor(center*16/h)*5+2.5;
            sy=2*std::clamp(40+pos/scale+shift,bottom?40.:0.,bottom?79.99:39.99)-.5;
        }
        auto* line = scene.px.data() + y*w;
        const int row = std::clamp(int((sy+.5)/2),0,79);
        if (mode != Background::Dither) {
            double r = (sy+.5)/2;
            if (mode == Background::Extended && !sceneFx) r = (y+.5)*80/h;
            if (mode == Background::Flat && gradient.solid[row])
                r = gradient.sourceRow[row] < 40 ? .5 : 79.5;
            if (uint32_t color = gradient.sample(r)) {
                std::fill_n(line,w,color);
                continue;
            }
        }
        for (int x=0; x<w; ++x) {
            const int sx = x-w/2+256;
            uint32_t c = 0;
            if (mode == Background::Dither) {
                int pattern=((sx+2048)/2)&3;
                if (sceneFx) {
                    const auto& s=sceneFx->s;
                    const double density=y>=h/2 ? s.floor_dither_density : s.ceiling_dither_density;
                    const bool fine=s.background==5;
                    pattern=int(std::floor((sx-256)*density*(fine?1.:.5)))&3;
                    if (fine && (y&1)) pattern^=2;
                    if (!density) c=gradient.sample((sy+.5)/2);
                }
                if (!c) c=floorCeilColorExact(pal,fc,pattern,gradient.sourceRow[row]);
            }
            const int skyY=y-h/2+80;
            if (!c && sky && sky->valid()) c=skyPixel(*sky,panorama,sx,skyY);
            line[x] = c ? c : 0xff000000;
        }
    }
}

// Intersect the viewing ray with each horizontal plane. The camera and wall
// projection share a scaled map basis, so textures stay fixed under rotation.
void planes(FB& scene,const custom::Scene& fx,const Camera& eye,const Palette& pal,MetaCache& meta,
            const OriginalRamps* rom) {
    const auto& s=fx.s;
    const double dx=eye.dirX*s.world_x/fx.forwardScale, dy=eye.dirY*s.world_y/fx.forwardScale;
    for (int y=0;y<fx.h;++y) {
        const bool floor=y>=fx.h/2;
        const int mode=int(floor?s.floor_mode:s.ceiling_mode);
        if (!floor && fx.env==3 && !mode) continue;
        const double altitude=s.eye_height+eye.pitch/64.;
        const double rise=floor ? altitude : s.wall_height-altitude;
        if (rise<=0) continue;
        const double z=fx.fy*rise/std::abs(y+.5-fx.h*.5);
        const int band=int(s.plane_band_height)*2;
        const int origin=floor ? fx.h/2 : 0;
        const int first=origin+(y-origin)/band*band;
        const int last=std::min(first+band,floor ? fx.h : fx.h/2)-1;
        const double center=(first+last+1)*.5;
        const double depth=fx.fy*rise/std::max(.5,std::abs(center-fx.h*.5));
        auto target=floor?custom::Surface::Floor:custom::Surface::Ceiling;
        auto tone=fx.tone(target,depth,0,z);
        if (!mode && !tone.fog && !tone.glow && !fx.count && tone.mode!=3) continue;
        const auto fill=uint32_t(floor?s.floor_solid_color:s.ceiling_solid_color)|0xff000000u;
        const auto tint=pal.c[int(floor?s.floor_gradient_color:s.ceiling_gradient_color)];
        int id=int(floor?s.floor_texture:s.ceiling_texture);
        const uint8_t* tex=mode>=2 && id>=0 ? meta.get(id) : nullptr;
        // Gradients already include ROM lighting. Only raw indexed textures
        // have a palette index that can be shaded like a wall.
        std::optional<OriginalRamps::Colors> planeColors;
        if (rom && mode==2 && tex && (floor?s.effects_floor:s.effects_ceiling))
            planeColors=rom->column(64./z*s.rom_range/100.);
        const double size=floor?s.floor_tile_size:s.ceiling_tile_size;
        auto* row=scene.px.data()+y*fx.w;
        for (int x=0;x<fx.w;++x) {
            const double l=z*(x+.5-fx.w*.5)/fx.fx;
            uint32_t c=mode==1 ? fill : row[x];
            if (mode>=2) {
                int u=int(std::floor((eye.px*s.world_x+dx*z-dy*l)*128/size))&127;
                int v=int(std::floor((eye.py*s.world_y+dy*z+dx*l)*128/size))&127;
                const int index=tex ? tex[(v/2)*128+u]&15 : 0;
                uint32_t source=tex ? pal.c[index] : custom::texturePixel(floor,u,v);
                if (planeColors && index) source=(*planeColors)[index+16*(u&1)];
                if (mode==2) c=source ? source : c;
                else if (source) {
                    double intensity=((source>>16&255)*.3+(source>>8&255)*.59+(source&255)*.11)/255;
                    c=custom::mix(0xff000000,mode==3 ? c : tint,.2+.8*intensity);
                }
            }
            if (fx.count) tone.glow=fx.tone(target,z,l).glow;
            row[x]=fx.apply(tone,c,x,y);
        }
    }
}

TexelLight wallLight(Shading mode, const ShadeRamps& ramps, bool shaded, double depth) {
    if (mode == Shading::Distance) return TexelLight::distance(depth);
    if (!shaded || !ramps.source || mode == Shading::Off) return {};
    const double scale = 64./depth;
    if (mode == Shading::Original)
        return {scale <= 40 ? ramps.full[bandForHeight(int(scale))] : nullptr};

    return TexelLight::bands(ramps.full,8,wallBand(scale));
}
}

Layout layoutFor(GameView view, int outputWidth, int outputHeight) {
    if (view == GameView::Classic) return {}; // original 320x224 compositor
    // Bound software-rendering costs even when the host reports a minimized window.
    const double aspect = std::clamp(double(std::max(outputWidth,1))/std::max(outputHeight,1),.5,4.);
    const int height = 640, width = int(std::lround(height*aspect));
    const bool editable = view==GameView::Customizable;
    const auto& s = custom::current();
    const double hud = editable ? s.hud_scale : 1;
    const double requested=hud*std::max(1.,double(height)/std::max(1,outputHeight));
    const double scale=std::min(requested,double(width)/panelWidth);
    // Keep the bar tall enough on narrow windows even when the slots shrink.
    const double barScale=std::min(requested,1.28*scale);
    const int top = std::max(120,height - int(std::lround(panelHeight*barScale)));
    const double tangent = std::max(1.,aspect*.75);
    const int w = 2*int(std::lround(focalX*tangent));
    if (editable) {
        const int sw=s.width ? int(s.width)*2 : w;
        const int sh=s.height ? int(s.height)*2 : 2*int(std::lround(.5*w*top/width));
        const double fx=focalX*s.projection_x*s.stretch_x, fy=focalY*s.projection_y*s.stretch_y;
        const double angle=std::atan(.5*sw/fx)*256/3.141592653589793;
        int fan=std::min(127,int(std::ceil(angle))+2);
        if (s.world_x!=s.world_y || s.wall_offset!=0 || s.opening!=1) fan=127;
        return {width,height,top,sw,sh,scale,fan,true,fx,fy};
    }
    return {width,height,top,w,2*int(std::lround(.5*w*top/width)),scale,
            int(std::ceil(std::atan(tangent)*256/3.141592653589793))};
}

Radar Layout::radar() const {
    const auto& s=custom::current();
    const int corner=int(s.radar_corner);
    const int gap=std::max(6,int(std::lround(16*hudScale)));
    // Size the radar independently of the inventory. Reserve the centre for aiming.
    const double base=std::min({120.,width*.14,height*.1875});
    const int size=std::min(int(std::lround(base*s.radar_size/100.)),panelTop/2-gap-1);
    return {(corner&1) ? width-gap-size : gap, (corner&2) ? panelTop-gap-size : gap,
            size,int(std::lround((100-s.radar_transparency)*2.56))};
}

void Output::resize(Layout next) {
    layout = next;
    if (scene.width != next.sceneWidth || scene.height != next.sceneHeight)
        scene = FB(next.sceneWidth,next.sceneHeight);
    if (frame.width != next.width || frame.height != next.height)
        frame = FB(next.width,next.height);
}

void Output::drawWorld(const Camera& camera, const Level& level,
                       const Palette& pal, MetaCache& meta, int env, Style style) {
    Camera eye = camera;
    if (faCamBack()) rcOffsetEye(eye);
    const auto& cfg=custom::current();
    if (nvActive() && env != 3) env = 0;
    const int distance = faDrawDist() > 0 ? faDrawDist() : drawDistForEnv(env);
    const int w = scene.width, h = scene.height;
    std::optional<custom::Scene> effects;
    if (layout.custom) {
        effects.emplace(cfg,eye,pal,env,w,h,layout.fx,layout.fy);
        style.background=cfg.background==5 ? Background::Dither :
                         cfg.background>=4 ? Background::Smooth : Background(int(cfg.background));
    }
    const auto wallMode = effects ? effects->shading(custom::Surface::Wall) : style.shading;
    const auto spriteMode = effects ? effects->shading(custom::Surface::Object) : style.shading;
    background(scene,eye,level,pal,meta,env,style.background,effects ? &*effects : nullptr);
    static ShadeRamps ramps;
    ramps.build(meta.shadeRampData,env,meta.assetRevision);
    const bool shade = env && !nvActive();
    // The standalone Smooth option also interpolates between sprite levels.
    // Custom MD Soft and Dithered keep the original two-pixel ROM lookups.
    auto fitted = [&](Shading mode) {
        return mode==Shading::RealGecko || (!effects && mode==Shading::Smooth);
    };
    std::optional<FittedRamp> wallRamp, spriteRamp;
    if (fitted(wallMode) && shade && meta.shadeRampData)
        wallRamp.emplace(ramps.full,8,pal);
    if (fitted(spriteMode) && !nvActive() && g_spriteClut().ok)
        spriteRamp.emplace(g_spriteClut().band,12,pal);
    std::optional<OriginalRamps> rom;
    if (effects && cfg.shade_mode==custom::originalSmooth && shade && meta.shadeRampData)
        rom.emplace(ramps.full,pal,cfg.rom_smoothness/100.,cfg.rom_dither/100.);
    if (effects) planes(scene,*effects,eye,pal,meta,rom ? &*rom : nullptr);
    depth.assign(w,1e9);
    transit::Geometry geometry;
    if (!faNoWalls()) geometry.traceWalls(eye,level,distance,env,layout.halfAngle,layout.custom);
    // The original visibility fan stops at the first solid cell. Moving an
    // edge can expose a return face it never visited. Include the exposed
    // faces of ordinary walls in the same radius for the visual pass only.
    if (effects && !faNoWalls() && (cfg.wall_offset!=0 || cfg.opening!=1)) {
        const int cx=int(eye.px), cy=int(eye.py);
        for (int y=std::max(0,cy-distance);y<=std::min(level.H-1,cy+distance);++y)
            for (int x=std::max(0,cx-distance);x<=std::min(level.W-1,cx+distance);++x) {
                int type=level.cellType(eye.floor,x,y);
                if (type<1 || type>5) continue;
                auto add=[&](int side,int nx,int ny) {
                    if (level.cellIndex(eye.floor,nx,ny)<0 || level.cellType(eye.floor,nx,ny)==1) return;
                    geometry.discoverWall(eye,level,x,y,side,0,0,type);
                };
                if (eye.px<x) add(1,x-1,y);
                if (eye.px>x+1) add(2,x+1,y);
                if (eye.py<y) add(0,x,y-1);
                if (eye.py>y+1) add(3,x,y+1);
            }
    }
    const auto* sky = activeBg();
    const PanoramaView panorama(eye);
    constexpr int sides[] = {0,1,2,3,3,0,0,3};
    // Keep untouched sky/gradient pixels for windows and moving door leaves.
    static thread_local std::vector<uint32_t> back;
    back = scene.px;
    for (const auto& face : geometry.walls) {
        bool door = cellRendersDoor(level.cellType(eye.floor,face.x,face.y));
        int opening = face.leaf < 0 ? 0 : int(std::lround(128*doorOpen(eye.floor,face.x,face.y)));
        auto segment = transit::cameraSegment(eye,face.x,face.y,face.side,door,face.leaf,opening);
        int id = door ? DOOR_METATEX : level.texorder(level.cellId(eye.floor,face.x,face.y),sides[face.side]);
        double inset=cfg.wall_offset;
        if (effects) {
            if (!door && face.side<4 && cfg.opening>1) {
                static constexpr int dx[]={0,-1,1,0}, dy[]={-1,0,0,1};
                int ax=face.x+dx[face.side], ay=face.y+dy[face.side];
                if (level.cellIndex(eye.floor,ax,ay)>=0 && cellRendersDoor(level.cellType(eye.floor,ax,ay)))
                    inset=std::max(inset,.5*(cfg.opening-1));
            }
            segment=effects->transform(segment,door,inset);
        }
        const double slide=effects && door ? doorOpen(eye.floor,face.x,face.y)*.5 : 0;
        columns(segment,w,layout.fx,[&](int x,double t,double f) {
            if (f > depth[x]) return;
            double texU=t;
            int texture=id;
            if (effects && door) {
                // Keep the jambs when a narrow door is fully open. Clip each
                // moving leaf to its own opening, including during interpolation.
                double position=(t-.5)*std::max(cfg.opening,1+2*cfg.wall_offset);
                texU=position/cfg.opening+.5;
                if (texU<0 || texU>1) {
                    static constexpr int dx[]={-1,0,0,1}, dy[]={0,1,-1,0};
                    int sign=position<0 ? -1 : 1;
                    int ax=face.x+sign*dx[face.side],ay=face.y+sign*dy[face.side];
                    texture=level.cellIndex(eye.floor,ax,ay)<0 ? 0 :
                        level.texorder(level.cellId(eye.floor,ax,ay),face.side);
                    texU=position+.5;
                } else {
                    if (std::abs(texU-.5)<slide || slide>=.5) return;
                    texU+=texU<.5 ? slide : -slide;
                }
            } else if (effects && inset) {
                texU=(t-.5)*(1+2*std::abs(inset))+.5;
                texU-=std::floor(texU);
            } else if (face.leaf >= 0) texU=(face.leaf+t)*.5;
            depth[x] = f;
            const int u = std::clamp(int(128*texU),0,127);
            const uint8_t* tex = meta.get(texture&255) + (u & ~1);
            const double height = layout.fy/f;
            const double pitch = eye.pitch + face.first + t*(face.last-face.first);
            const double wall=effects ? cfg.wall_height : 1;
            const double top = h*.5 + height*(pitch/64.+(effects ? cfg.eye_height : .5)-wall);
            const bool lit = flActive() && (!effects || !cfg.flashlight) && std::abs(x-w/2)<layout.fx/8;
            TexelLight light;
            Palette column;
            std::optional<OriginalRamps::Colors> colors;
            if (!lit && !nvActive()) {
                if (wallRamp) {
                    column=wallRamp->at(wallBand(64./f));
                    light.fitted=&column;
                } else if (wallMode==Shading::OriginalSmooth) {
                    if (rom && cfg.rom_smoothness) colors=rom->column(64./f*cfg.rom_range/100.);
                    else if (rom) light=wallLight(Shading::Original,ramps,shade,f*100./cfg.rom_range);
                } else light=wallLight(wallMode,ramps,shade,f);
            }
            light.dither = effects && cfg.shade_mode==2;
            custom::Tone tone;
            if (effects) tone=effects->tone(custom::Surface::Wall,f,(x-w*.5)*f/layout.fx);
            const bool shaft = face.shaft || face.first || face.last;
            for (int y=0; y<h; ++y) {
                const int p = y*w+x;
                const double v = (y+.5-top)/height;
                if (v < 0 || v >= wall) {
                    scene.px[p] = shaft ? pal.c[1] : back[p];
                    continue;
                }
                const double uv = effects && cfg.repeat_texture ? v-std::floor(v) : v/wall;
                const uint8_t* pair = tex + 128*std::min(63,int(64*uv));
                const int bits = pair[0]*16 + pair[1];
                const int shift=(u&1) ? 0 : 4;
                auto color=colors ? (*colors)[((bits>>shift)&15)+16*(u&1)] :
                                   light.color(pal,bits,shift,0,x,y);
                if (color && effects) {
                    if (!lit) color=effects->apply(tone,color,x,y);
                    color=effects->illuminated(color,pal.c[(bits>>shift)&15],x,y);
                }
                if (color) scene.px[p] = color;
                else {
                    scene.px[p] = sky && sky->valid() ?
                        skyPixel(*sky,panorama,x-w/2+256,y-h/2+80) : back[p];
                }
            }
        });
    }
    for (const auto& edge : geometry.edges) {
        auto segment = transit::cameraSegment(eye,edge.x,edge.y,edge.side,false,-1,0);
        if (effects) segment=effects->transform(segment,false,0);
        columns(segment,w,layout.fx,[&](int x,double,double f) {
            if (f > depth[x]) return;
            const double height = layout.fy/f, mid = h*.5 + height*(eye.pitch/64.+(effects?cfg.eye_height-cfg.wall_height*.5:0.));
            for (int y=0; y<h; ++y) if (std::abs(y+.5-mid) >= height*.5*(effects?cfg.wall_height:1))
                scene.px[y*w+x] = edge.mode == 1 ? pal.c[1] : back[y*w+x];
        });
    }
    auto put = [&](int x,int y,uint32_t c) { scene.put(x,y,c); };
    if (faDecor() && !faWallsOnly() && meta.obj && meta.obj->count > 0)
        drawDecorBillboards(w,h,level,rcSpriteEye(eye,camera),*meta.obj,pal,ramps,shade,distance,put,
            [&](int x,double f) { return x>=0 && x<w && depth[x]+.001 < f; },
            [&](double f,double l) { return w*.5 + layout.fx*l/f; },
            [&](double f) { return layout.fy/f; },layout.halfAngle,
            spriteMode, effects ? &*effects : nullptr, spriteRamp ? &*spriteRamp : nullptr);
    snip::drawHi(put,w/2-256,h/2-80,512,160);
}

// The native frame holds the live instruments and a transparent weapon layer.
// The 3D scene uses its own projection, independent of the panel layout.
void Output::compose(const FB& hud, int left, int top) {
    const int w = frame.width, h = frame.height, bottom = layout.panelTop;
    auto read = [&](int x, int y) { return hud.px[(top + 2*y)*hud.width + left + 2*x]; };
    const auto& settings=custom::current();
    const int weaponWidth = layout.custom ? int(std::lround(w*settings.weapon_scale)) : w;
    const int weaponHeight = int(std::lround(weaponWidth*80./256));
    const int weaponTop = bottom-weaponHeight+int(layout.custom ? settings.weapon_lower*weaponHeight : 0);
    const int weaponLeft = (w-weaponWidth)/2;
    const CockpitFlash flash(w,bottom,cockpitFlash);
    static thread_local std::vector<int> sceneX;
    sceneX.resize(w);
    for (int x=0; x<w; ++x) sceneX[x] = int((x+.5)*scene.width/w);
    for (int y=0; y<bottom; ++y) {
        auto* row = frame.px.data()+y*w;
        const auto* src = scene.px.data()+int((y+.5)*scene.height/bottom)*scene.width;
        for (int x=0; x<w; ++x) row[x] = src[sceneX[x]];
        if (flash.band) flash.apply(row,y);
        if (y < weaponTop) continue;
        int v = 40 + int((y+.5-weaponTop)*80/weaponHeight);
        for (int x=std::max(0,weaponLeft); x<std::min(w,weaponLeft+weaponWidth); ++x) {
            uint32_t c = read(32+int((x-weaponLeft+.5)*256/weaponWidth),v);
            if (c>>24) row[x] = c;
        }
    }
    uint32_t light = read(1,124), shadow = read(2,124), edge = read(27,124);
    uint32_t body = 0xff000000u | (((light>>1)&0x7f7f7f) + ((shadow>>1)&0x7f7f7f));
    const double s = layout.hudScale;
    auto px=[&](int units) { return int(std::lround(units*s)); };
    const int mid=(bottom+h)/2, bevel=std::max(1,px(2));
    std::fill(frame.px.begin()+bottom*w,frame.px.end(),body);
    frame.rect(0,bottom,w,bevel,edge);
    frame.rect(0,h-bevel,w,bevel,shadow);

    auto recess=[&](int x,int y,int width,int height) {
        frame.rect(x-bevel,y-bevel,width+2*bevel,height+2*bevel,shadow);
        frame.rect(x+width,y,bevel,height+bevel,edge);
        frame.rect(x,y+height,width,bevel,edge);
    };
    auto blit=[&](int x,int y,int width,int height,int sw,int sh,auto sample) {
        for (int j=0;j<height;++j) {
            int v=(2*j+1)*sh/(2*height);
            for (int i=0;i<width;++i) {
                int u=(2*i+1)*sw/(2*width);
                frame.put(x+i,y+j,sample(u,v));
            }
        }
    };

    // Anchor the active slot on the view centre even at fractional HUD scales.
    constexpr int slots[]={38,86,142,198,246};
    const int slot=px(80), rowY=mid-slot/2;
    for (int i=0;i<5;++i) {
        const int x0=(w-slot)/2+px((i-2)*90);
        recess(x0,rowY,slot,slot);
        blit(x0,rowY,slot,slot,36,36,[&](int u,int v) { return read(slots[i]+u,1+v); });
    }

    // Sample the full 2x radar, including scanner blips and the player marker.
    // Blend the trim and map together so the frame also disappears at 100%.
    const auto map=layout.radar();
    if (map.opacity) {
        const int trim=std::max(1,px(2)), inner=map.size-2*trim;
        for (int y=0;y<map.size;++y) {
            auto* dst=frame.px.data()+(map.y+y)*w+map.x;
            for (int x=0;x<map.size;++x) {
                const int border=std::min({x,y,map.size-1-x,map.size-1-y});
                uint32_t color;
                if (border<trim) color=border==0 ? 0xff000000u : edge;
                else {
                    const int u=left+2*HUD_RX+(2*(x-trim)+1)*HUD_RW/inner;
                    const int v=top+2*HUD_RY+(2*(y-trim)+1)*HUD_RH/inner;
                    color=hud.px[v*hud.width+u];
                }
                dst[x]=TexelLight::blend(dst[x],color,map.opacity);
            }
        }
    }

    // Copy each complete cockpit gauge, including its own bezel and live digits.
    const int height=px(16*3);
    auto gauge=[&](int x,int source,int columns) {
        blit(x,mid-height/2,px(columns*3),height,columns,16,
             [&](int u,int v) { return read(source+u,68+v); });
    };
    gauge(px(16),1,30);
    gauge(w-px(16)-px(24*3),292,24);
}
} // namespace gameview
