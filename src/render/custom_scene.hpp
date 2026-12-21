#pragma once
#include "custom_view.hpp"
#include "transit_view.hpp"
#include "shading.hpp"
#include <array>

struct Camera;
namespace custom {
enum class Surface { Wall, Object, Floor, Ceiling };

struct Tone {
    double fog=0, glow=0;
    uint32_t tint=0;
    int mode=0, mist=0;
};
struct Scene {
    const Settings& s;
    int env, w, h;
    double fx,fy,forwardScale,lateralScale,shear;
    bool night,torch;
    uint32_t horizon;
    struct Light { double f,l,power; };
    std::array<Light,24> lights{};
    int count=0;

    Scene(const Settings& settings,const Camera&,const Palette&,int env,int w,int h,
          double fx,double fy);
    transit::Segment transform(transit::Segment segment, bool door, double inset) const;
    gameview::Shading shading(Surface target) const;
    Tone tone(Surface target, double depth, double lateral=0, double sampleDepth=-1) const;
    uint32_t apply(const Tone&,uint32_t color,int x,int y) const;
    double beam(int x,int y) const;
    uint32_t illuminated(uint32_t color,uint32_t bright,int x,int y) const;
};
uint32_t mix(uint32_t a,uint32_t b,double t);
} // namespace custom
