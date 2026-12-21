// Rev A frames captured in BlastEm before the actor compositor (1329A).
#undef NDEBUG
#include <cassert>
#include "faithful.hpp"
#include "game_view.hpp"
#include "custom_view.hpp"
#include "zt_random.hpp"

static void checkLighting() {
    using namespace gameview;
    assert(Style{}.shading==Shading::RealGecko);
    assert(wallBand(1)==-1 && wallBand(6)==7 && wallBand(9.5)==6.5);
    assert(wallBand(40)==0 && wallBand(42)==-.5 && wallBand(44)==-1);
    Palette pal{};
    pal.c[1] = 0xffff0000;
    pal.c[2] = 0xff0000ff;
    uint8_t tables[2][256]{};
    tables[0][0x12] = 0x12;
    tables[1][0x12] = 0x21;
    // A solid patch of index 1 would alternate red and blue in the ROM.
    // Both phases and different neighbours must give a single fitted colour.
    uint8_t alternating[1][256]{};
    for (int i=0;i<256;++i) alternating[0][i]=0x12;
    const FittedRamp ramp(alternating,1,pal);
    const auto fitted=ramp.at(0);
    TexelLight direct;
    direct.fitted=&fitted;
    const auto solid=direct.color(pal,0x11,4,0);
    assert(solid==0xff800080);
    assert(direct.color(pal,0x11,0,0)==solid);
    assert(direct.color(pal,0x21,0,0)==solid);
    assert(direct.color(pal,0x12,4,0)==solid);
    assert(direct.color(pal,0x01,4,0)==0);
    assert(ramp.at(-1).c[1]==pal.c[1]);
    assert(ramp.at(-.5).c[1]==0xffbf0040);
    const auto halfway = TexelLight::bands(tables,2,.5);
    assert(halfway.color(pal,0x12,4,0) == 0xff800080);
    assert(halfway.color(pal,0x12,0,0) == 0xff800080);
    assert(halfway.color(pal,0,0,0) == 0);
    assert(TexelLight::distance(1).color(pal,0x12,4,0) == pal.c[1]);
    assert(TexelLight::distance(5).color(pal,0x12,4,0) == 0xff800000);
}

static void checkOriginalSmooth() {
    using namespace gameview;
    Palette pal{};
    pal.c[1]=0xffff0000;
    pal.c[2]=0xff0000ff;
    uint8_t tables[8][256]{};
    for (int i=0;i<8;++i) tables[i][0x11]=i<4 ? 0x11 : 0x22;
    OriginalRamps full(tables,pal,1,0), half(tables,pal,.5,0), hard(tables,pal,0,0);
    assert(hard.column(25.99)[1]==pal.c[2]);
    assert(hard.column(26)[1]==pal.c[1]);
    assert(half.column(25)[1]==pal.c[2]);
    assert(full.column(25)[1]==0xff4000bf);
    assert(full.column(26)[1]==0xff800080);
    assert(full.column(27)[1]==0xffbf0040);
    assert(full.column(28)[1]==pal.c[1]);
    tables[0][0x11]=0x12;
    OriginalRamps averaged(tables,pal,1,0), striped(tables,pal,1,1);
    auto solid=averaged.column(39);
    assert(!solid[0] && !solid[16]);
    assert(solid[1]==0xff800080 && solid[1]==solid[17]);
    assert(striped.column(39)[1]==pal.c[1] && striped.column(39)[17]==pal.c[2]);
    assert(averaged.column(41)[17]==pal.c[1]);
    for (int i=0;i<4;++i) {
        double edge=40-i*8;
        assert(spriteLevel(edge,0)==i && spriteLevel(edge-.01,0)==i+1);
        assert(spriteLevel(edge,1)==i+.5 && spriteLevel(edge+2,1)==i+.25);
        assert(spriteLevel(edge+2,.5)==i);
    }
    custom::Settings settings;
    Camera eye;
    custom::Scene scene(settings,eye,pal,2,512,320,256,128);
    assert(scene.shading(custom::Surface::Wall)==Shading::OriginalSmooth);
    assert(scene.tone(custom::Surface::Wall,8).fog==0);
    settings.shade_mode=4;
    assert(scene.shading(custom::Surface::Wall)==Shading::RealGecko);
    assert(scene.shading(custom::Surface::Object)==Shading::RealGecko);
    settings.shade_mode=custom::originalSmooth;
    settings.rom_extra_fog=1;
    assert(scene.tone(custom::Surface::Wall,8).fog>0);
    settings.effects_objects=0;
    assert(scene.shading(custom::Surface::Object)==Shading::Original);
}

static void checkEnvironment() {
    using namespace custom;
    Camera eye;
    Palette pal{};
    pal.c[2]=0xff345774;
    Settings settings;
    settings.shade_mode=1;
    settings.fog_strength=1;
    Scene haze(settings,eye,pal,2,512,320,256,128);
    const uint32_t source=0xffee8833;
    assert(haze.apply(haze.tone(Surface::Wall,1),source,0,0)==source);
    assert(haze.apply(haze.tone(Surface::Object,8),source,0,0)==pal.c[2]);
    settings.effects_objects=false;
    assert(haze.apply(haze.tone(Surface::Object,8),source,0,0)==source);
    settings.fog_mode=2;
    settings.fog_linked=false;
    assert(haze.apply(haze.tone(Surface::Floor,8),source,0,0)==0xff241611);
    assert(haze.apply(haze.tone(Surface::Ceiling,8),source,0,0)==0xff161125);
    settings.flashlight=2;
    haze.torch=true;
    assert(haze.beam(256,160)==1 && haze.beam(256,40)==0);
}

static void checkImportedFog() {
    using namespace custom;
    Camera eye;
    Palette pal{};
    Settings s;
    s.atmosphere_steps=2;
    s.distance_curve=0;
    s.shade_mode=9;
    s.fog_mode=2;
    s.fog_start=0;
    s.fog_end=4;
    s.fog_strength=1;
    s.fog_color=0;
    Scene scene(s,eye,pal,1,512,320,256,128);
    constexpr uint32_t white=0xffffffff, black=0xff000000;
    auto sample=[&](Surface target,double depth,double exact=-1.) {
        return scene.apply(scene.tone(target,depth,0,exact),white,0,0);
    };
    assert(sample(Surface::Wall,1,3)==white);
    assert(sample(Surface::Wall,3)==black);
    s.smooth_clut=1;
    assert(sample(Surface::Floor,4,1)==0xffbfbfbf);
    assert(sample(Surface::Ceiling,4,2)==0xff808080);
    s.effects_objects=0;
    assert(sample(Surface::Object,2)==white);
    scene.night=true;
    assert(sample(Surface::Wall,2)==white);
}

static void checkGameView() {
    gameview::Output output;
    FB hud;
    hud.clear(0);
    constexpr uint32_t hand = 0xffff0000u, radar = 0xff00ff00u, sky = 0xff0000ffu;
    hud.rect(2*HUD_VX, 96+2*HUD_VY, 2*HUD_VW, 2*HUD_VH, hand);
    hud.rect(204,96+270,168,166,radar);
    constexpr uint32_t enemies=0xffeeee01, hp=0xffaa0011, removed=0xff45cafe;
    constexpr uint32_t leftBezel=0xffacacce, rightBezel=0xff005734;
    hud.rect(2,96+136,60,32,leftBezel);
    hud.rect(584,96+136,48,32,rightBezel);
    hud.rect(16,96+144,32,16,enemies);
    hud.rect(592,96+144,32,16,hp);
    hud.rect(32,96+320,144,64,removed);
    hud.rect(384,96+256,256,192,removed);
    for (auto size : {std::pair{640,480}, {1280,720}, {3440,1440}, {480,800}}) {
        auto plan = gameview::layoutFor(GameView::RealGecko, size.first,size.second);
        output.resize(plan);
        assert(plan.sceneWidth >= 512 && plan.panelTop > 0 && plan.panelTop < plan.height);
        assert((plan.halfAngle > 64) == (size.first*3 > size.second*4));
        output.scene.clear(sky);
        output.compose(hud,0,96);
        const auto& pixels = output.frame.px;
        assert(pixels.front() == sky && pixels[plan.width-1] == sky);
        auto panel = pixels.begin() + plan.panelTop*plan.width;
        assert(panel[-1] == hand && panel[-plan.width] == hand);
        assert(std::find(panel,pixels.end(),radar) == pixels.end());
        assert(std::find(pixels.begin(),panel,radar) != panel);
        assert(std::find(panel,pixels.end(),removed)==pixels.end());
        for (auto bezel : {leftBezel,rightBezel})
            assert(std::find(panel,pixels.end(),bezel)!=pixels.end());
        for (auto digits : {enemies,hp}) {
            auto area=std::count(panel,pixels.end(),digits);
            const double scale=3*plan.hudScale;
            assert(area>=int(16*scale)*int(8*scale));
            assert(area<=std::ceil(16*scale+1)*std::ceil(8*scale+1));
        }
        for (auto it=panel;it!=pixels.end();++it) {
            const int x=int(it-panel)%plan.width;
            if (*it==enemies) assert(x<plan.width/5);
            if (*it==hp) assert(x>=plan.width*4/5);
        }
    }
}

static void checkExpandedHud() {
    FB hud;
    hud.clear(0);
    constexpr uint32_t mapColor=0xfffca522u, background=0xff223344u, weapon=0xfffefebbu;
    hud.rect(2*HUD_RX,96+2*HUD_RY,2*HUD_RW,2*HUD_RH,mapColor);
    hud.rect(2*142,96+2,2*36,2*36,weapon);
    gameview::Output output;
    auto& s=custom::current();
    for (auto mode : {GameView::RealGecko,GameView::Customizable})
    for (auto viewport : {std::pair{320,640}, {1280,720}, {3440,1440}}) {
        s.hud_scale=1.25;
        const auto plan=gameview::layoutFor(mode,viewport.first,viewport.second);
        output.resize(plan);
        output.scene.clear(background);
        const int w=plan.width,h=plan.panelTop;
        const auto& pixels=output.frame.px;
        s.radar_size=100;
        const int normal=plan.radar().size;
        s.radar_size=50;
        assert(plan.radar().size<normal);
        s.radar_size=200;
        assert(plan.radar().size>normal);
        for (int corner=0;corner<4;++corner) {
            s.radar_corner=corner;
            s.radar_transparency=0;
            output.compose(hud,0,96);
            const auto map=plan.radar();
            assert(map.x>0 && map.y>0 && map.x+map.size<w && map.y+map.size<h);
            assert((map.x>w/2)==bool(corner&1) && (map.y>h/2)==bool(corner&2));
            const int p=(map.y+map.size/2)*w+map.x+map.size/2;
            assert(pixels[p]==mapColor);
            const auto mid=pixels.begin()+((h+plan.height)/2)*w;
            const auto start=std::find(mid,mid+w,weapon);
            const auto end=std::find_if(start,mid+w,[](auto c){ return c!=weapon; });
            assert(start!=mid+w && std::abs((start-mid)+(end-mid)-w)<=1);
            s.radar_transparency=50;
            output.compose(hud,0,96);
            assert(pixels[p]==TexelLight::blend(background,mapColor,128));
            s.radar_transparency=100;
            output.compose(hud,0,96);
            assert(std::all_of(pixels.begin(),pixels.begin()+w*h,[](auto c){ return c==background; }));
        }
    }
    custom::reset();
}

static void checkCockpitFlash() {
    gameview::Output output;
    FB hud;
    hud.clear(0);
    constexpr uint32_t hand=0xff344557, black=0xff000000;
    hud.rect(2*156,96+2*116,16,8,hand);
    for (auto mode : {GameView::RealGecko,GameView::Customizable}) {
        for (auto size : {std::pair{1280,720}, {3440,1440}, {480,800}}) {
            const auto plan=gameview::layoutFor(mode,size.first,size.second);
            output.resize(plan);
            output.scene.clear(black);
            auto draw=[&](int cram) {
                output.cockpitFlash=cramToArgb(cram);
                output.compose(hud,0,96);
            };
            draw(0);
            const auto baseline=output.frame.px;
            const auto& pixels=output.frame.px;
            const int w=plan.width,h=plan.panelTop;
            assert(baseline[(h-1)*w+w/2]==hand);
            draw(15);
            const auto peak=pixels;
            assert(peak.front()==0xffff0000 && peak[w-1]==peak.front());
            assert(peak[(h-1)*w]==peak.front() && peak[h*w-1]==peak.front());
            assert(peak[(h/2)*w]!=black && peak[w/2]!=black);
            assert(peak[(h/2)*w+w/2]==black && peak[(h-1)*w+w/2]==hand);
            // The panel already contains its own ROM colour changes.
            assert(std::equal(peak.begin()+h*w,peak.end(),baseline.begin()+h*w));
            draw(8);
            assert(pixels.front()>black && pixels.front()<peak.front());
            draw(0xfff);
            assert(pixels.front()==0xffffffff && pixels[(h/2)*w+w/2]==black);
            draw(15);
            assert(pixels==peak);
            draw(1); // CRAM ignores the low bit. No lingering tint.
            assert(pixels==baseline);
        }
    }
}

static void checkWalls(GameData& gd) {
    Level& level = gd.levels[0];
    MetaCache meta;
    meta.wall = &gd.wall;
    meta.shadeRampData = gd.shadeRamps.data();
    meta.fcTemplateData = gd.fcTemplates.data();
    meta.reset(&level);
    Palette pal{};
    for (int i = 0; i < 16; ++i) pal.c[i] = 0xff000000u | i;
    faDecor() = false;
    faHStretch() = 1;
    activeBg() = nullptr;

    // FNV-1a of 256 x 80 unpacked palette indices followed by 128 big-endian
    // depth words from wall-pixels, wall-clipping and wall-door-geometry.
    struct Case { int x, y, yaw, env, cellId, phase; uint32_t expected; };
    const Case cases[] = {
        {4224,4256,  0,1,31, -1,0x4bb6ff4e},
        {4160,3776, 65,1,31, -1,0x45038d7c},
        {4160,3648,193,3,32, -1,0x45038d7c},
        {4288,3648,321,3,33, -1,0x45038d7c},
        {4288,3776,449,3,34, -1,0x45038d7c},
        {4224,4212,  0,1,10, 32,0x68d6b164},
        {4320,3872,  0,1,10, 32,0x4d702ecd},
        {4224,4256,  0,3,10,  0,0x786c29c0},
        {4224,4256,  0,3,10,128,0xda2759c5},
        {4256,4224,384,3,11, 64,0xdfa359c0},
        {3168,4224,128,3,11, 32,0x790843d0}
    };
    for (const auto& test : cases) {
        Camera camera;
        const auto* dir = zAngLUT() + 2 * test.yaw;
        camera.angI = test.yaw;
        camera.dirX = dir[0] / 256.;
        camera.dirY = dir[1] / 256.;
        camera.px = (test.x + (dir[0] >> 3)) / 256.;
        camera.py = (test.y + (dir[1] >> 3)) / 256.;
        const bool verticalDoor = test.cellId == 11;
        const int x = verticalDoor ? 14 : 16, y = verticalDoor ? 16 : 14;
        std::fill_n(level.mapT.begin(), 1024, 0);
        level.setCell(0, x, y, test.cellId);
        level.envT[0] = test.env;
        doorMap().clear();
        if (test.phase >= 0) doorMap()[doorKey(0,x,y)] = test.phase / 128.;
        uint8_t pixels[256 * 80]{};
        std::vector<double> depth;
        renderFaithful([&](int u, int v, uint32_t c) { pixels[v * 256 + u] = uint8_t(c); },
                       256, 80, level, pal, meta, camera, depth, test.env, 128, 80);
        gameview::Output wide;
        wide.resize(gameview::layoutFor(GameView::RealGecko, 1280,720));
        wide.drawWorld(camera,level,pal,meta,test.env);
        if (test.yaw == 0 && test.phase == 0) assert(wide.depth[wide.scene.width/2] < 3.);
        if (test.yaw == 0 && test.phase == 128) assert(wide.depth[wide.scene.width/2] > 100.);
        auto& settings=custom::current();
        settings.opening=.6;
        settings.wall_offset=.1;
        settings.width=128;
        settings.height=64;
        settings.floor_mode=2;
        settings.ceiling_mode=4;
        settings.shade_mode=3;
        settings.fog_mode=2;
        wide.resize(gameview::layoutFor(GameView::Customizable,1280,720));
        wide.drawWorld(camera,level,pal,meta,test.env);
        assert(wide.scene.width==256 && wide.scene.height==128);
        if (test.yaw==0 && test.phase==0) assert(wide.depth[128]<3);
        if (test.yaw==0 && test.phase==128) assert(wide.depth[128]>100);
        custom::reset();
        uint32_t hash = 2166136261u;
        auto add = [&](uint8_t v) { hash = (hash ^ v) * 16777619u; };
        for (auto v : pixels) add(v);
        for (int i = 0; i < 256; i += 2) {
            const int scale = int(std::lround(64 / depth[i]));
            add(scale >> 8);
            add(scale);
        }
        if (hash != test.expected)
            std::fprintf(stderr, "Eye (%d,%d), yaw %d, cell %d, phase %d: %08x vs %08x\n",
                         test.x, test.y, test.yaw, test.cellId, test.phase, hash, test.expected);
        assert(hash == test.expected);
    }

    // A wall outside the original 90 degrees appears in the extended field.
    // Changing the picture must not expand the simulation's wake fan.
    std::fill_n(level.mapT.begin(),1024,0);
    level.setCell(0,21,13,1);
    Camera north;
    north.px = 16.5; north.py = 16.375;
    north.angI = 0; north.dirX = 0; north.dirY = -1;
    auto wake = transit::traceWakeCells(north,level);
    gameview::Output view;
    view.resize(gameview::layoutFor(GameView::RealGecko,800,600));
    view.drawWorld(north,level,pal,meta,0);
    assert(view.depth.back() > 100.);
    view.resize(gameview::layoutFor(GameView::RealGecko,1920,1080));
    view.drawWorld(north,level,pal,meta,0);
    assert(view.depth.back() < 4.);
    assert(view.depth[view.scene.width/2] > 100.);
    assert(wake == transit::traceWakeCells(north,level));

    using namespace gameview;
    const auto depths = view.depth;
    std::vector<std::vector<uint32_t>> backgrounds;
    for (auto bg : {Background::Smooth, Background::Dither, Background::Extended, Background::Flat}) {
        view.drawWorld(north,level,gd.wallPal,meta,1,{Shading::Original,bg});
        for (const auto& other : backgrounds) assert(other != view.scene.px);
        backgrounds.push_back(view.scene.px);
        for (auto mode : {Shading::Smooth, Shading::Distance, Shading::Off}) {
            view.drawWorld(north,level,gd.wallPal,meta,1,{mode,bg});
            assert(view.depth == depths);
            assert(view.scene.px.front() == backgrounds.back().front());
        }
    }
}

static void checkPanoramas(const Rom& rom, GameData& gd) {
    Camera camera;
    for (int yaw : {0, 65, 128, 257, 511}) {
        camera.angI = yaw;
        const PanoramaView view(camera);
        for (const auto* bg : {&gd.bgSpace, &gd.bgCity})
            for (int x = 0; x < 256; ++x)
                assert(view.sample(*bg, x, 256, 0, 40) == bg->sample(x + 16 + 2*yaw, 8));
    }
    for (const auto* bg : {&gd.bgSpace,&gd.bgCity}) {
        const bool space=bg==&gd.bgSpace;
        assert(bg->lowerStart==(space ? 80 : bg->h));
        for (int y=0;y<bg->lowerStart;++y) for (int x=0;x<bg->w;++x) {
            assert(bg->sampleExpanded(x,y)==bg->sample(x,y));
            assert(bg->sampleExpanded(x,y,true)==bg->sample(x,y,true));
        }
        const auto rebuilt=loadZtBackground(rom,space);
        assert(bg->upperSky==rebuilt.upperSky && bg->lowerSky==rebuilt.lowerSky);
        assert(bg->lowerSky.size()==size_t(256*bg->w));
        for (int x=0;x<bg->w;++x) {
            for (int y=bg->lowerStart;y<bg->h;++y) assert(bg->indices[y*bg->w+x]==0);
            assert(bg->sample(x,bg->h+20)==bg->sample(x,bg->h-1));
        }
        int changes=0;
        for (int row=0;row<256;++row) {
            const int y=bg->lowerStart+row;
            for (int x=0;x<bg->w;++x) {
                auto index=bg->lowerSky[row*bg->w+x];
                assert(index<16);
                assert(bg->sampleExpanded(x-bg->w,y)==bg->palette.c[index]);
                assert(bg->sampleExpanded(x+bg->w,y,true)==bg->nightPalette.c[index]);
                if (bg->sampleExpanded(x,y)!=bg->sampleExpanded(x,y-1)) ++changes;
            }
            if (row%16==15) {
                assert(changes>0);
                changes=0;
            }
        }
        assert(bg->sampleExpanded(0,bg->lowerStart+256)==0xff000000u);
        int stars=0;
        for (int y=-1;y>=-192;--y) {
            for (int x=0;x<bg->w;++x) {
                auto c=bg->sampleExpanded(x,y);
                assert(bg->sampleExpanded(x-bg->w,y)==c);
                assert(bg->sampleExpanded(x+bg->w,y)==c);
                auto index=bg->upperSky[(-1-y)*bg->w+x];
                assert(bg->sampleExpanded(x,y,true)==bg->nightPalette.c[index]);
                if (c!=0xff000000u) ++stars;
            }
            if (y%16==0) {
                assert(stars>0 && stars<bg->w*4);
                stars=0;
            }
        }
    }
    // Verify the compositor across the yaw wrap, not only the source map.
    MetaCache meta;
    auto& level=gd.levels[0];
    meta.wall=&gd.wall;
    meta.shadeRampData=gd.shadeRamps.data();
    meta.fcTemplateData=gd.fcTemplates.data();
    meta.reset(&level);
    camera.px=camera.py=16.5;
    camera.dirX=0;
    camera.dirY=-1;
    gameview::Output output;
    for (auto mode:{GameView::RealGecko,GameView::Customizable}) {
        output.resize(gameview::layoutFor(mode,1280,720));
        for (auto* bg:{&gd.bgCity,&gd.bgSpace}) {
            activeBg()=bg;
            for (int yaw:{511,0,124}) {
                camera.angI=yaw;
                output.drawWorld(camera,level,gd.wallPal,meta,3);
                int w=output.scene.width,h=output.scene.height;
                for (int y=0;y<h/2-96;++y) for (int x=0;x<w;++x) {
                    const int u=16+2*yaw+128+int(std::floor((x-w/2)*.5));
                    const int v=48-(h/2-y+1)/2;
                    assert(output.scene.px[y*w+x]==bg->sampleExpanded(u,v));
                }
            }
        }
    }
    activeBg()=nullptr;
    for (int y=-1;y>=-32;--y) assert(gd.bgSpace.upperSky[(-1-y)*1024+391]>=10);

    camera.cabin = -1;
    assert(PanoramaView(camera).top == 7);
    camera.cabin = 64;
    const double top = PanoramaView(camera).top;
    ++camera.floor;
    camera.cabin = -64;
    assert(PanoramaView(camera).top == top);

    seedZtRandom(0x12345678);
    CityPanoramaAnimation lights;
    lights.reset(rom, gd.bgCity);
    const auto before = gd.bgCity.sample(163, 24);
    for (int i = 0; i < 12; ++i) lights.tick(rom, gd.bgCity);
    assert(gd.bgCity.sample(163, 24) != before);
    assert(gd.bgCity.sample(163, 24) == gd.bgCity.sample(188, 24));
}

static void checkSniper(const Rom& rom) {
    assert(snip::init(rom));
    snip::reset();
    auto& s=snip::st();
    s.active=true;
    s.window=64;
    s.phase=10;
    snip::buildFrame(true,128,4096,0,0);
    const auto original=snip::lowLayer().pixels;
    assert(s.scrX==288);
    snip::buildFrame(true,128,4096,0,0,1024,480);
    assert(s.scrX==288);
    for (int y=0;y<80;++y) for (int x=0;x<256;++x)
        assert(snip::sampleExpanded(x*2,y*2)==original[y*256+x]);
    // Roof, last column, and rows below the original viewport.
    assert(snip::sampleExpanded(96,78) && snip::sampleExpanded(415,78));
    assert(!snip::sampleExpanded(95,78) && !snip::sampleExpanded(416,78));
    assert(snip::sampleExpanded(96,200));
    snip::buildFrame(true,128,4096,14,0,1024,480);
    assert(snip::sampleExpanded(96,-146) && !snip::sampleExpanded(96,-147));
    snip::buildFrame(true,184,4096,0,0,1024,480);
    assert(snip::sampleExpanded(-128,78));
    const int aim=s.scrX;
    // Still visible through the left edge after the 1024-pixel wrap.
    snip::buildFrame(true,240,4096,0,0,1024,480);
    assert(snip::sampleExpanded(-100,78) && s.scrX==aim);
    snip::buildFrame(false,0,0,0,0);
    assert(!snip::sampleExpanded(-100,78));
    snip::reset();
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    ztReleaseEffects() = true;
    checkLighting();
    checkOriginalSmooth();
    checkEnvironment();
    checkImportedFog();
    checkGameView();
    checkExpandedHud();
    checkCockpitFlash();
    checkWalls(gd);
    checkPanoramas(rom, gd);
    checkSniper(rom);
}
