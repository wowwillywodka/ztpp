#include "soundtest.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
int advance(int samples) {
    int lo = 32767, hi = -32768;
    for (int i = 0; i < samples; ++i) {
        int l, r;
        snd::genNative(l, r);
        lo = std::min(lo, l);
        hi = std::max(hi, l);
    }
    return hi - lo;
}
int voices(int type) {
    auto state = snd::channelMonitor();
    return int(std::count(state.begin(), state.end(), type));
}
int duration(int id, int divisor) {
    CHECK(snd::playSfx(id));
    int n = 0;
    for (int i = 0; i < 100000; ++i) {
        advance(1);
        if (snd::chip().dacen) {
            CHECK(snd::chip().timer_a_reg == 1024 - divisor);
            ++n;
        } else if (n) break;
    }
    return n;
}
void original() {
    CHECK(!dualYm2612() && snd::usingRomDriver());
    CHECK(snd::sfxCount() == 162);
    advance(3000);
    // Same PCM descriptor. Detect incorrect timer polling as well as a lost rate override.
    int slow = duration(0x18, 7), fast = duration(0x8a, 5);
    CHECK(slow > 72000 && slow < 75000);
    CHECK(fast > 51000 && fast < 54000);
    CHECK(snd::playSfx(0x67));
    advance(3000);
    CHECK(snd::chip().fnum[0] == 0x43b && snd::chip().block[0] == 1);
    CHECK(snd::playSfx(0x69) && snd::playSfx(0x6a));
    advance(6000);
    CHECK(voices(2) == 2);
    snd::stopAllSfx();
    advance(3000);
    CHECK(voices(0) == 12);
    static constexpr snd::VoiceWord phrase[] = {{30,0x34},{0,0}};
    snd::startVoice(phrase);
    CHECK(snd::currentVoiceId() == 0x34);
    advance(2000);
    CHECK(!snd::playSfxPolite(0x19, 20));
    CHECK(!snd::playSfx(0x34));
    CHECK(snd::playSfxForce(0x19, 20));
    CHECK(!snd::voiceBusy() && snd::dacGateVbl() == 20);
    advance(3000);
    CHECK(snd::dacGateVbl() == 16 || snd::dacGateVbl() == 17);
    CHECK(voices(3) == 1 && snd::chip().dacen && !snd::chip(1).dacen);
    snd::stopAllSfx();
    advance(3000);
    CHECK(!snd::chip().dacen);
    CHECK(snd::playSfx(0x97));
    CHECK(advance(8000) > 50);
}
void dual() {
    snd::setDual(true);
    CHECK(!snd::usingRomDriver());
    CHECK(snd::playSfx(0x67));
    advance(2000);
    CHECK(snd::chip(1).fnum[0] == 0x43b && snd::chip(1).block[0] == 1);
    CHECK(snd::chip(0).fnum[0] == 0);
    for (int i = 1; i < 10; ++i) CHECK(snd::playSfx(0x69));
    advance(1000);
    auto state = snd::channelMonitor();
    CHECK(voices(2) == 10 && state[5] == 0 && state[11] == 0);
    for (int i = 0; i < 2; ++i) CHECK(snd::playSfx(0x6a));
    advance(1000);
    CHECK(voices(2) == 12);
    for (int c = 0; c < 2; ++c)
        for (auto fnum : snd::chip(c).fnum) CHECK(fnum != 0);

    static constexpr snd::VoiceWord phrase[] = {{30,0x34},{0,0}};
    snd::startVoice(phrase);
    CHECK(snd::currentVoiceId() == 0x34);
    CHECK(snd::playSfxForce(0x19, 20));
    advance(1000);
    CHECK(snd::voiceBusy() && snd::dacGateVbl() == 0);
    CHECK(snd::chip(0).dacen && snd::chip(1).dacen);
    CHECK(voices(4) == 1 && voices(3) == 1 && voices(2) == 10);
    auto speech = snd::dacv()[0];
    CHECK(speech.speech && speech.pos > 0);
    CHECK(snd::playSfxPolite(0x8a, 20));
    advance(2000);
    CHECK(snd::dacv()[0].s == speech.s && snd::dacv()[0].pos > speech.pos);
    CHECK(snd::dacv()[1].step == 0.2);
    snd::stopAllSfx();
    advance(2000);
    CHECK(!snd::chip(0).dacen && !snd::chip(1).dacen);
    CHECK(voices(0) == 12);

    // Musical notes can spill onto chip two. A burst of effects cannot steal them.
    auto& m = snd::music();
    for (int i = 0; i < 8; ++i) {
        m.ch[i].patch = 0;
        snd::gemsNoteOn(m, i, 36+i);
    }
    for (int i = 0; i < 14; ++i) CHECK(snd::playSfx(0x69));
    advance(2000);
    CHECK(voices(1) == 8 && voices(2) == 4);
    snd::musicStop();
    snd::stopAllSfx();
    advance(2000);
}
void energyRepeats() {
    snd::setDual(true);
    snd::ev(snd::SFX_PULSE);
    advance(300);
    snd::ev(snd::SFX_LASER);
    CHECK(voices(3) == 1);
    CHECK(snd::dacv()[snd::dacv()[0].active ? 0 : 1].pos == 0);
    for (int other : {0x34, 0x19}) {
        snd::stopAllSfx();
        advance(1000);
        snd::playZtEnergyShot(snd::SFX_LASER, snd::EnergyCue::Press);
        snd::playZtEnergyShot(snd::SFX_LASER, snd::EnergyCue::Repeat);
        CHECK(voices(3) == 1);
        const int stream = snd::dacv()[0].active ? 0 : 1;
        auto& laser = snd::dacv()[stream];
        auto& independent = snd::dacv()[1-stream];
        CHECK(snd::playSfx(other));
        CHECK(independent.active && independent.speech == (other == 0x34));
        const auto started = independent.started;
        advance(600);
        CHECK(laser.started > started && independent.started == started);
        CHECK(independent.active && independent.pos > laser.pos);
        // A slow render frame may deliver several updates at once.
        for (int i = 0; i < 10; ++i)
            snd::playZtEnergyShot(snd::SFX_LASER, snd::EnergyCue::Repeat);
        advance(5000);
        const auto last = laser.started;
        CHECK(last > started + 4500);
        advance(5000);
        CHECK(laser.started == last);
        snd::playZtEnergyShot(snd::SFX_PULSE, snd::EnergyCue::Press);
        snd::playZtEnergyShot(snd::SFX_PULSE, snd::EnergyCue::Repeat);
        snd::stopAllSfx();
        advance(6000);
        CHECK(voices(3) == 0 && voices(4) == 0);
    }
}
void transport(bool dual) {
    snd::setDual(dual);
    CHECK(snd::playSfx(3));
    CHECK(advance(20000) > 100);
    snd::musicSetPaused(true);
    advance(5000);
    CHECK(voices(1) == 0);
    CHECK(snd::playSfx(0x69));
    advance(3000);
    CHECK(voices(2) == 1);
    snd::setDual(!dual);
    advance(5000);
    CHECK(snd::musicCurrent() == 8 && snd::music().paused);
    CHECK(voices(0) == 12);
    snd::musicSetPaused(false);
    CHECK(advance(25000) > 100);
    snd::musicStop();
    snd::stopAllSfx();
    advance(5000);
    CHECK(voices(0) == 12);
}
} // namespace

int main(int argc, char** argv) {
    Rom rom;
    CHECK(argc == 2 && rom.load(argv[1]));
    CHECK(SDL_Init(SDL_INIT_AUDIO) == 0);
    soundOn() = true;
    snd::load(rom);
    CHECK(snd::dev() != 0);
    SDL_PauseAudioDevice(snd::dev(), 1);
    original();
    dual();
    energyRepeats();
    transport(true);
    transport(false);
    for (bool mode : {false,true}) {
        snd::setDual(mode);
        for (int song = 0; song < 9; ++song) {
            CHECK(snd::musicPlay(song));
            CHECK(advance(60000) > 50);
        }
        snd::musicStop();
        advance(4000);
        sndtest::begin();
        sndtest::cursor() = 3;
        sndtest::play();
        CHECK(snd::musicCurrent() == 8);
        FB fb;
        sndtest::draw(fb);
        sndtest::close();
        CHECK(snd::musicCurrent() == -1);
        snd::playSfxForce(0x19, 1);
        int16_t output[4096]{};
        snd::mix(nullptr, reinterpret_cast<Uint8*>(output), sizeof(output));
        CHECK(snd::dacGateVbl() == 0);
        CHECK(*std::max_element(output, output + 4096) > 1000);
    }
    SDL_CloseAudioDevice(snd::dev());
    SDL_Quit();
}
