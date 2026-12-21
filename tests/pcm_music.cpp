#include "launcher.hpp"
#include "pcm_music.hpp"
#include "soundtest.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
int mixBlock() {
    std::array<int16_t, 1024> block{};
    snd::pumpMusic();
    snd::mix(nullptr, reinterpret_cast<Uint8*>(block.data()), sizeof(block));
    auto bounds = std::minmax_element(block.begin(), block.end());
    return *bounds.second - *bounds.first;
}

void options() {
    AudioSettings a;
    CHECK(simBaseFps() == 12.0);
    CHECK(!a.pcm && a.music && a.pcmVolume == 0.33);
    CHECK(pcmMusicVolume() == a.pcmVolume);
    CHECK(a.voice && a.parse("voice_pace", 0) && !a.voice);
    CHECK(a.parse("voice_pace", 1.7) && a.voice);
    CHECK(launcher::audioClick(a, 520, 460) && !a.voice);
    launcher::audioKey(a, SDL_SCANCODE_V);
    CHECK(a.voice && a.parse("voice_on", 0) && !a.voice);
    CHECK(!launcher::audioClick(a, 240, 460));
    launcher::audioKey(a, SDL_SCANCODE_P);
    CHECK(a.pcm && launcher::audioClick(a, 240, 460));
    CHECK(a.pcmVolume == 0.28 && a.volume == 0.7);
    CHECK(launcher::audioClick(a, 520, 430) && !a.pcm && a.music);
    launcher::audioKey(a, SDL_SCANCODE_COMMA);
    CHECK(a.pcmVolume == 0.28);
    CHECK(a.parse("pcm_music_vol", 1.5) && a.pcmVolume == 1.0);
    CHECK(a.parse("pcm_music_vol", -1) && a.pcmVolume == 0.0);
    CHECK(a.parse("pcm_music_vol", 0.35));
    CHECK(a.parse("pcm_music", 1));
    a.apply();
    CHECK(AudioSettings::current().pcm);
    menuMode() = 1;
    double frac = 0;
    const auto button = menu::audioTog(2);
    CHECK(menuHit(button.x + 1, button.y + 1, 1, false, frac) == MA_PCM_MUSIC);
    const auto toggle = menu::audioTog(4);
    CHECK(menuHit(toggle.x + 1, toggle.y + 1, 1, false, frac) == MA_VOICE);
    const auto bar = menu::bar(1);
    CHECK(menuHit(bar.x + bar.w/2, bar.y + 1, 1, false, frac) == MA_PCM_VOL_BAR && frac == 0.5);
    double mv = 0.1, turn = 0.1, scale = 1, speed = 1;
    int fps = 60;
    bool fa = true, nc = false, ref = true, en = true, gm = false;
    CHECK(!megaScaling());
    std::ofstream("settings.ini") << "sega_cd_mode=1\n";
    CHECK(loadSettings("settings.ini", mv, turn, scale, fps, speed, fa, nc, ref, en, gm));
    CHECK(megaScaling());
    CHECK(!hudCurrentFloor());
    hudCurrentFloor() = true;
    presentAspect()=Aspect16x9;
    saveSettings("settings.ini", mv, turn, scale, fps, speed, fa, nc, ref, en, gm);
    presentAspect()=AspectCRT;
    hudCurrentFloor() = false;
    megaScaling() = false;
    voiceOn() = true;
    pcmMusic() = false;
    pcmMusicVolume() = 1.0;
    CHECK(menuHit(bar.x + 1, bar.y + 1, 1, false, frac) == MA_NONE);
    CHECK(loadSettings("settings.ini", mv, turn, scale, fps, speed, fa, nc, ref, en, gm));
    CHECK(megaScaling());
    CHECK(hudCurrentFloor());
    CHECK(presentAspect()==Aspect16x9);
    presentAspect()=AspectCRT;
    hudCurrentFloor() = false;
    megaScaling() = false;
    CHECK(pcmMusic() && pcmMusicVolume() == 0.35 && soundVolume() == 0.7);
    CHECK(!voiceOn());
    voiceOn() = true;
    pcmMusicVolume() = 1.0;
}

void startGame(const char* path, Build build) {
    Rom rom;
    CHECK(rom.load(path));
    GameData gd;
    CHECK(loadGameDataFromRom(gd, rom) && gd.build == build);
    snd::pcm::configure(gd.build);
    snd::load(rom, gd.sndSamp, gd.sndPatch, gd.sndSeq, gd.sndSfx, gd.sndSfxCount);
    CHECK(snd::dev());
    SDL_PauseAudioDevice(snd::dev(), 1);
}

void checkTrack(int event) {
    CHECK(snd::playSfx(event));
    CHECK(snd::playingPcm() && !snd::music().active && snd::musicEvent() == event);
    CHECK(snd::musicCurrent() == snd::sfxTable()[event].p1);
    // Longer than the ring buffer and several loops of the source file.
    for (int i = 0; i < 96; ++i) CHECK(mixBlock() > 1000);
}
}

int main(int argc, char** argv) {
    CHECK(argc >= 2 && SDL_Init(SDL_INIT_AUDIO) == 0);
    options();
    startGame(argv[1], Build::ZT);
    for (bool dual : {false, true}) {
        snd::setDual(dual);
        snd::setMusicOptions(true, true);
        snd::pcm::configure(Build::ZT, "partial");
        CHECK(snd::playSfx(0) && snd::playingPcm());
        for (int i = 0; i < 10; ++i) mixBlock();
        const int full = mixBlock();
        pcmMusicVolume() = 0.5;
        const int half = mixBlock();
        CHECK(full > 10000 && std::abs(full - 2*half) < 500);
        pcmMusicVolume() = 0;
        CHECK(mixBlock() < 1000 && snd::playingPcm());
        // A missing file still falls back to audible FM even at zero PCM volume.
        CHECK(snd::playSfx(0x88) && !snd::playingPcm() && snd::musicCurrent() == 3);
        int peak = 0;
        for (int i = 0; i < 48; ++i) peak = std::max(peak, mixBlock());
        CHECK(peak > 1000);
        pcmMusicVolume() = 1.0;
        CHECK(snd::playSfx(0) && snd::playingPcm());
        snd::pcm::configure(Build::ZT);
        for (int id : {3, 0, 1, 2, 0x88, 0x89}) checkTrack(id);
        snd::musicSetPaused(true);
        CHECK(mixBlock() < 1000);
        snd::setMusicOptions(true, false);
        CHECK(!snd::playingPcm() && snd::music().paused);
        snd::setMusicOptions(true, true);
        CHECK(snd::playingPcm() && mixBlock() < 1000);
        snd::musicSetPaused(false);
        CHECK(mixBlock() > 1000);
        soundVolume() = 0;
        CHECK(mixBlock() == 0);
        soundVolume() = 0.7;
        pcmMusicVolume() = 0;
        for (int id : {0x69, 0x18, 0x34}) { // FM effect, DAC effect, speech
            CHECK(snd::playSfx(id) && snd::playingPcm());
            int range = 0;
            for (int i = 0; i < 32; ++i) range = std::max(range, mixBlock());
            CHECK(range > 1000);
            snd::stopAllSfx();
        }
        pcmMusicVolume() = 1.0;
        snd::setMusicOptions(false, true);
        CHECK(!snd::playingPcm() && snd::musicCurrent() == -1);
        snd::setMusicOptions(true, true);
        CHECK(snd::playingPcm());
        sndtest::begin();
        sndtest::stop();
        CHECK(snd::musicPlay(0) && !snd::playingPcm());
        sndtest::close();
        CHECK(snd::playingPcm() && snd::musicEvent() == 0x89);
        CHECK(snd::playSfx(0x87) && !snd::playingPcm() && snd::musicCurrent() == 1);
        snd::setMusicOptions(true, false);
        CHECK(snd::playSfx(3) && !snd::playingPcm() && snd::musicCurrent() == 8);
        snd::musicStop();
    }
    snd::setDual(false);
    snd::setMusicOptions(true, true);
    snd::pcm::configure(Build::ZT_German);
    CHECK(snd::playSfx(3) && snd::playingPcm());
    snd::musicStop();
    snd::pcm::configure(Build::ZTU, "partial");
    CHECK(!snd::pcm::Track::open(1, 44100)); // ep2.wav must not override the prologue
    snd::pcm::configure(Build::ZTU);
    CHECK(snd::pcm::Track::open(1, 44100));
    if (argc > 2) {
        startGame(argv[2], Build::ZTU);
        for (int id : {3, 1, 0, 0x87, 0x88, 0x89}) checkTrack(id);
        CHECK(snd::playUndergroundDefeatMusic() && snd::playingPcm() && snd::musicEvent() == 0x87);
        snd::setMusicOptions(true, false);
        CHECK(!snd::playingPcm() && snd::musicCurrent() == 9);
        snd::setMusicOptions(true, true);
        CHECK(snd::playingPcm());
        snd::pcm::configure(Build::ZTU, "partial");
        CHECK(snd::playUndergroundDefeatMusic() && !snd::playingPcm() && snd::musicCurrent() == 9);
        CHECK(snd::playSfx(1) && !snd::playingPcm() && snd::musicCurrent() == 9);
        std::puts("ZTU verified");
    }
    snd::musicStop();
    SDL_CloseAudioDevice(snd::dev());
    SDL_Quit();
}
