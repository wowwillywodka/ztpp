#undef NDEBUG
#include <cassert>
#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include "gamedata.hpp"
#include "messages.hpp"

// Read the tail of each actual HUD record, independently of the port's tables.
static size_t checkRecord(const Rom& rom, const char* text) {
    auto begin = std::search(rom.data.begin(), rom.data.end(), text, text + 36);
    if (begin == rom.data.end()) std::fprintf(stderr, "Missing %.36s\n", text);
    assert(begin != rom.data.end());
    const size_t tail = begin - rom.data.begin() + 36;
    const auto* word = ztmsg::voiceFor(text);
    assert(word);
    size_t i = tail;
    for (; word->id; ++word, i += 4) {
        if (word->dur != rom.u16(i) || word->id != rom.u16(i+2))
            std::fprintf(stderr, "%.36s at %zx expected %d/%d got %d/%d\n", text, i,
                         rom.u16(i), rom.u16(i+2), word->dur, word->id);
        assert(word->dur == rom.u16(i) && word->id == rom.u16(i+2));
        assert(word->id < snd::sfxCount() && snd::sfxTable()[word->id].type == 3);
    }
    assert(rom.u16(i) == 0xffff);
    return tail;
}

// End offsets in NTSC fields, including the final release of the busy flag.
// Check against observed word starts, without reimplementing the scheduler.
static void phrase(const Rom& rom, const char* text, int hz, std::initializer_list<int> boundaries,
                   int ep = -1, int from = 0, int to = 0) {
    auto i = checkRecord(rom, text);
    HudMessages hud;
    simBaseFps() = hz ? hz : 15;
    if (ep >= 0) hud.pushFloor(ep, from, to);
    else hud.push(text);
    hud.update();
    int samples = 0, previous = 0;
    double credit = 0;
    for (int fields : boundaries) {
        assert(rom.u16(i) != 0xffff && fields - previous > rom.u16(i));
        previous = fields;
        int id = rom.u16(i+2);
        const int boundary = int(std::ceil(fields * 3420.0 * 262 / (7 * 144)));
        int peak = 0;
        for (; samples < boundary; ++samples) {
            int l, r;
            snd::genNative(l, r);
            assert(snd::currentVoiceId() == id);
            peak = std::max(peak, std::abs(l) + std::abs(r));
            credit += hz;
            if (credit >= snd::NATIVE_RATE) {
                hud.update();
                credit -= snd::NATIVE_RATE;
            }
        }
        assert(peak > 0);
        i += 4;
    }
    assert(rom.u16(i) == 0xffff);
    int l,r;
    snd::genNative(l,r);
    assert(!snd::voiceBusy());
    snd::stopAllSfx();
}

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(SDL_Init(SDL_INIT_AUDIO) == 0);
    soundOn() = voiceOn() = true;
    snd::load(rom, gd.sndSamp, gd.sndPatch, gd.sndSeq, gd.sndSfx, gd.sndSfxCount);
    assert(snd::dev());
    SDL_PauseAudioDevice(snd::dev(), 1);
    const bool subway = gd.build == Build::ZTU;
    ztmsg::msgBuild() = subway;
    using namespace ztmsg;
    for (auto text : {FLOOR_UP, FLOOR_DOWN, FLOOR_SECURED, FLOOR_NOT_SEC, ZERO_ENEMIES,
                      PROCEED_NEXT, AMMO_LOW, HEALTH_LOW, HEALTH_CRITICAL, MEDIPACK})
        checkRecord(rom, text);
    for (int id=1; id<=14; ++id) checkRecord(rom, itemCollected(id));
    for (int ep=0; ep<(subway ? 1 : 2); ++ep)
        for (int f=0; f<16; ++f) checkRecord(rom, enteringFloor(ep,f));
    for (bool dual : {false,true}) {
        snd::setDual(dual);
        // No HUD updates at all, then several different simulation rates.
        for (int hz : {0,10,12,15,60}) {
            if (subway) {
                // PlayQueuedSound $DA32, first stairs in both directions.
                phrase(rom, enteringFloor(0,1), hz, {31,58,94}, 0,0,1);
                phrase(rom, enteringFloor(0,0), hz, {36,57,88}, 0,1,0);
                phrase(rom, itemCollected(8), hz, {18,36,72});
            } else {
                // $D796, 165 -> 164: 2321,2356,2377,2419,2447.
                phrase(rom, enteringFloor(1,1), hz, {35,56,98,126,161}, 1,0,1);
                phrase(rom, enteringFloor(1,0), hz, {35,56,98,119,154}, 1,1,0);
                phrase(rom, enteringFloor(0,1), hz, {35,77,98,133}, 0,0,1);
                phrase(rom, enteringFloor(1,6), hz, {35,56,98,133,168}, 1,5,6);
                phrase(rom, itemCollected(8), hz, {20,40,75});
            }
        }
        HudMessages hud;
        hud.showFrames = 1;
        hud.push(FLOOR_SECURED);
        hud.update();
        hud.push(ZERO_ENEMIES);
        hud.update();
        assert(snd::currentVoiceId() == 0x56);
        hud.clear();
        assert(!snd::voiceBusy());
        voiceOn() = false;
        hud.push(FLOOR_DOWN);
        hud.update();
        assert(!snd::voiceBusy() && hud.timer == 1);
        voiceOn() = true;
    }
    SDL_CloseAudioDevice(snd::dev());
    SDL_Quit();
}
