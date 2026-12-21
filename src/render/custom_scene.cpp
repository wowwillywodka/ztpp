#include "custom_scene.hpp"
#include "raycaster.hpp"
#include <cmath>

namespace custom {
namespace {
double clamp(double t) { return std::clamp(t,0.,1.); }
double curve(double t,int type) {
    t=clamp(t);
    return type==2 ? t*t*(3-2*t) : type==1 ? t*t : t;
}
uint32_t rgb(double r,double g,double b) {
    auto c=[](double v){return uint32_t(std::clamp(v+.5,0.,255.));};
    return 0xff000000u | c(r)<<16 | c(g)<<8 | c(b);
}
int red(uint32_t c) { return (c>>16)&255; }
int green(uint32_t c) { return (c>>8)&255; }
int blue(uint32_t c) { return c&255; }
}

uint32_t mix(uint32_t a,uint32_t b,double t) {
    t=clamp(t);
    return rgb(red(a)*(1-t)+red(b)*t,green(a)*(1-t)+green(b)*t,blue(a)*(1-t)+blue(b)*t);
}

Scene::Scene(const Settings& settings,const Camera& eye,const Palette& pal,int atmosphere,
             int width,int height,double x,double y)
    : s(settings),env(atmosphere),w(width),h(height),fx(x),fy(y),
      night(nvActive()),torch(flActive()&&!night),horizon(pal.c[env==2 ? 2 : 15]) {
    // Express the scaled map in a camera basis aligned to the gameplay aim ray.
    double dx=eye.dirX, dy=eye.dirY;
    forwardScale=std::max(.01,std::hypot(dx*s.world_x,dy*s.world_y));
    lateralScale=s.world_x*s.world_y/forwardScale;
    shear=dx*dy*(s.world_y*s.world_y-s.world_x*s.world_x)/forwardScale;
    if (!s.fire_light) return;
    const double time=decorFrame()*.18;
    for (const auto& fx:worldFx()) {
        if (fx.floor!=eye.floor || count==int(lights.size())) continue;
        if (fx.effect!=EffectSprite::MapFire && !fx.flameParticle) continue;
        double vx=fx.wx-eye.px, vy=fx.wy-eye.py, l=dx*vy-dy*vx;
        lights[count++]={(dx*vx+dy*vy)*forwardScale+shear*l,l*lateralScale,
                         .36+.08*std::sin(time*4+vx*5)};
    }
}

transit::Segment Scene::transform(transit::Segment seg,bool door,double inset) const {
    auto& a=seg.a;
    auto& b=seg.b;
    double df=b.forward-a.forward, dl=b.lateral-a.lateral;
    double d=std::max(1.,std::hypot(df,dl));
    const double extra=door ? std::max(2*s.wall_offset,s.opening-1) : 2*std::abs(inset);
    auto change=[&](transit::Endpoint& p,double t) {
        const double along=extra*(t-.5);
        const double normal=door ? 0 : 65536*inset/d;
        const double f=p.forward+along*df+normal*dl;
        const double l=p.lateral+along*dl-normal*df;
        p.forward=int(std::lround(f*forwardScale+l*shear));
        p.lateral=int(std::lround(l*lateralScale));
    };
    change(a,0); change(b,1);
    return seg;
}

gameview::Shading Scene::shading(Surface target) const {
    using gameview::Shading;
    if (!(target==Surface::Wall ? s.effects_walls : s.effects_objects)) return Shading::Original;
    switch (int(s.shade_mode)) {
    case 0: return Shading::Original;
    case 1: case 2: case 3: return Shading::Smooth;
    case 4: return Shading::RealGecko;
    case 10: return Shading::Distance;
    case originalSmooth: return Shading::OriginalSmooth;
    default: return Shading::Off;
    }
}

Tone Scene::tone(Surface target,double depth,double lateral,double sampleDepth) const {
    Tone t;
    if (night) return t;
    bool floor=target==Surface::Floor, ceiling=target==Surface::Ceiling;
    if (!(floor?s.effects_floor:ceiling?s.effects_ceiling:target==Surface::Wall?s.effects_walls:s.effects_objects)) return t;
    const double n=s.atmosphere_steps-1;
    // A strip shares its lighting depth. Smooth CLUT samples each column or row instead.
    const double clutDepth=s.smooth_clut && sampleDepth>=0 ? sampleDepth : depth;
    auto amount=[&](double at,double start,double end,bool smooth) {
        double a=curve((at-start)/std::max(.01,end-start),s.distance_curve);
        // On a uniform ramp, interpolating adjacent levels gives the unrounded amount.
        return smooth ? a : std::round(a*n)/n;
    };
    t.mode=int(s.shade_mode);
    // Haze already has its own ROM ramps. Avoid adding a second layer by default.
    t.mist=t.mode==originalSmooth && !s.rom_extra_fog ? 0 : int(s.fog_mode);
    if (t.mist==1 && (env==0 || env==3)) t.mist=0;
    if (t.mist) {
        t.tint=t.mist==1 ? horizon : !s.fog_linked && floor ? s.floor_fog_color :
            !s.fog_linked && ceiling ? s.ceiling_fog_color : s.fog_color;
        const bool smooth=t.mist==2 && s.smooth_clut;
        t.fog=s.fog_strength*amount(smooth ? clutDepth : depth,s.fog_start,s.fog_end,smooth);
    }
    for (int i=0;i<count;++i) {
        double f=depth-lights[i].f,l=lateral-lights[i].l;
        t.glow+=lights[i].power*std::max(0.,1.-(f*f+l*l)/4.);
    }
    return t;
}
double Scene::beam(int x,int y) const {
    if (!torch || s.flashlight==0) return 0;
    double dx=(x-w*.5)/(fx*.22),dy=(y-h*.5)/(fy*.46);
    double r=s.flashlight==1 ? std::abs(dx) : std::sqrt(dx*dx+dy*dy);
    return curve((1-r)*1.9,2);
}
uint32_t Scene::illuminated(uint32_t c,uint32_t bright,int x,int y) const {
    double light=beam(x,y);
    return light>0 ? mix(c,bright,light) : c;
}
uint32_t Scene::apply(const Tone& t,uint32_t c,int x,int y) const {
    if (t.mode==3) c=(c&0xfff8f8f8u)|((c>>5)&0x070707);
    if (t.glow>0) c=mix(c,0xffffb454,t.glow);
    if (t.fog>0 && !(t.mist==3 && ((x+y)&1)))
        c=mix(c,t.tint,t.mist==4 ? t.fog*.5 : t.fog);
    return c;
}
} // namespace custom
