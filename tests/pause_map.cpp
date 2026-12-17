#undef NDEBUG
#include <cassert>
#include "mapview.hpp"

static uint32_t hashRgb(const FB& fb) {
    uint32_t hash = 2166136261u;
    for (auto color : fb.px)
        for (int shift : {16, 8, 0})
            hash = (hash ^ uint8_t(color >> shift)) * 16777619u;
    return hash;
}

static void checkRadar(const GameData& gd) {
    Level floor;
    floor.fw[0] = floor.fh[0] = 32;
    floor.mapT.resize(32 * 32);
    Camera cam;
    cam.px = cam.py = 15.5;
    Actor& enemy = allocActor();
    enemy.think = AT_ENEMY;
    enemy.hp = 1;
    enemy.x = 13.5;
    enemy.y = 15.5;
    pendingSpawns().push_back({13, 13, 0});

    // BlastEm at ZT $EA32 / ZTU $EEAA: offsets from $E34F, plus three
    // direction dots on odd ticks. Repeated renders must hold the same pose.
    constexpr int pulse[] = {0, 1, 2, 3, 4, 3, 2, 1};
    uint32_t pixels[80 * 80];
    auto checkMarker = [&](int cx, int cy, const uint8_t* tile) {
        for (int y = 0; y < 5; ++y) for (int x = 0; x < 5; ++x) {
            const int index = tile ? tile[y * 8 + x] : 0;
            assert(pixels[(cy + y - 2) * 80 + cx + x - 2] == radarres::PAL[index ? index : 15]);
        }
    };
    for (bool scanner : {false, true}) for (int fps : {15, 60}) {
        for (int frame = 0; frame < 2 * fps; ++frame) {
            const int tick = frame * 12 / fps;
            decorFrame() = tick;
            drawGameMap(pixels, 80, 80, 0, 0, 80, 80, floor, cam, gd, scanner);
            const int phase = pulse[tick % 8];
            checkMarker(44, 44, radarres::PULSE[phase]);
            checkMarker(28, 44, radarres::ENEMY[phase]);
            checkMarker(28, 28, scanner ? radarres::ENEMY[phase] : nullptr);
            assert(pixels[44 * 80 + 52] == radarres::PAL[(tick & 1) ? 7 : 15]);
        }
    }
    clearActors();
    pendingSpawns().clear();
    decorFrame() = 0;
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    checkRadar(gd);
    const bool subway = gd.build == Build::ZTU;
    PauseMapState map;
    map.open(0);
    const auto rows = map.lines(gd, 0, false, {}, {});
    assert(rows[0].empty() && rows[2].empty());
    assert(rows[1] == (subway ? "SUBWAY LEVEL 1      : *NOT SECURED*" : "DOCKING BAY LEVEL 1 : *NOT SECURED*"));
    FBW = 320; FBH = 224;
    FB fb;
    Camera cam;
    cam.px = subway ? 16.5 : 15.5;
    cam.py = subway ? 16.5 : 29.5;
    // BlastEm fork, NTSC, frames 1560 and 1576. Convert its eight RGB levels
    // to the port's CRAM levels before computing the reference FNV-1a hashes.
    for (bool visible : {true, false}) {
        drawPauseMap(fb, gd, 0, 0, cam, &rows, nullptr, visible);
        const auto expected = subway ? (visible ? 0x2f664d37u : 0xc34f4f9bu)
                                     : (visible ? 0xc17bddccu : 0xf1c9146cu);
        assert(hashRgb(fb) == expected);
    }
    FBW = 640; FBH = 640;
    FB scaled;
    drawPauseMap(scaled, gd, 0, 0, cam, &rows, nullptr, false);
    for (int y = 0; y < 448; ++y)
        for (int x = 0; x < 640; ++x)
            assert(scaled.px[(y + 96) * 640 + x] == fb.px[(y / 2) * 320 + x / 2]);

    const std::vector<std::string> passwords{"aBc1234Z9", "2pA1111uX", "A8aBb33Fy"};
    // BlastEm -T sets two completed floors and their passwords before RunPauseMap.
    // Pressing Up selects floor 1, but the map and its caption stay on floor 0.
    map.open(2);
    assert(map.move(-1, 0, true, false));
    const auto triplet = map.lines(gd, 0, false, passwords, {});
    FBW = 320; FBH = 224;
    drawPauseMap(fb, gd, 0, 0, cam, &triplet);
    assert(hashRgb(fb) == (subway ? 0xe22e5b48u : 0xb00767bbu));

    map.open(3);
    auto status = [&] { return map.lines(gd, 0, true, passwords, {}); };
    assert(status()[2].empty() && status()[1] == gd.pauseMap.labels[3] + "*SECURED*    ");
    assert(!map.move(1, 0, true, true));
    assert(map.move(-1, 1, true, true));
    assert(status()[1] == gd.pauseMap.labels[2] + "A8aBb33Fy    ");
    assert(status()[2] == gd.pauseMap.labels[3] + "*SECURED*    ");
    for (int frame = 2; frame <= 19; ++frame)
        assert(map.move(-1, frame, false, true) == (frame == 16 || frame == 19));
    assert(status()[0].empty() && status()[1] == gd.pauseMap.labels[0] + "aBc1234Z9    ");
    assert(!map.move(-1, 22, false, true));
    assert(map.move(1, 23, true, true));
    assert(!map.move(1, 24, false, false));
    assert(!map.move(1, 38, false, true));
    assert(map.move(1, 39, true, false));
    map.open(1);
    assert(map.lines(gd, 0, false, {}, {})[0] == gd.pauseMap.labels[0] + "*SECURED*    ");
    assert(map.move(-1, 40, true, false));
    if (!subway) {
        assert(map.lines(gd, 1, false, {}, passwords[0])[0] == "SPACE STATION       : aBc1234Z9    ");
        assert(map.lines(gd, 2, false, {}, passwords[1])[0] == "HIGH RISE            : 2pA1111uX    ");
    }
}
