#undef NDEBUG
#include <cassert>
#include "raycaster.hpp"
#include "messages.hpp"

static void ride(const Rom& rom, int ep, bool up, int fps) {
    Level level;
    loadLevelFromRom(level, rom, ep ? 0x160420 : 0x15a106);
    assert(level.valid());
    Camera cam;
    cam.px = ep ? 27.5 : 15.5;
    cam.py = ep ? 26.5 : 4.5;
    cam.floor = ep ? 5 : int(up);
    const int destination = ep ? 8 : int(!up);
    HudMessages hud;
    hud.showFrames = 20;
    if (!up) hud.push(ztmsg::FLOOR_NOT_SEC);
    snd::playElevatorHum();
    assert(snd::playSfx(0x88));

    // BlastEm NTSC, Rev A. From trigger to swap/arrival: 109/221 VBlanks
    // down and 108/227 up. High Rise 160 -> 159 -> 158 continues after 109/341.
    int changes = 0, arrivals = 0, announcements = 0, words = 0;
    const int stride = fps / 15;
    Camera previous = cam;
    double lastHeight = 0;
    int lastWord = 0;
    auto simulate = [&](int tick) {
        previous = cam;
        const int before = cam.floor;
        rcUpdateTransit(cam, level, tick == 0);
        if (cam.floor != before) {
            assert(std::abs(tick * 4 - (109 + 231 * changes)) <= 4);
            ++changes;
            hud.pushFloor(ep, before, cam.floor);
        }
        if (!arrivals && std::abs(cam.elevState) == 2) {
            assert(std::abs(tick * 4 - (ep ? 683 : up ? 227 : 221)) <= 4);
            assert(cam.floor == destination && cam.cabin == 0);
            ++arrivals;
        }
        hud.update(rcLiftFrame(cam));
        bool newWord = false;
        for (int sample = 0; sample < int(snd::NATIVE_RATE / 15); ++sample) {
            int l, r;
            snd::genNative(l, r);
            const int word = snd::currentVoiceId();
            if (word && word != lastWord) {
                if (word == 0x53) {
                    if (!up && !announcements) assert(std::abs(tick * 4 - 129) <= 7);
                    ++announcements;
                }
                if (announcements) { ++words; newWord = true; }
            }
            lastWord = word;
        }
        if (newWord) assert(snd::chip().dacen || snd::chip(1).dacen);
    };
    for (int frame = 0; frame < 14 * fps; ++frame) {
        const int tick = frame / stride;
        if (frame % stride == 0) simulate(tick);
        if (stride > 1) {
            const auto view = rcInterpolateView(previous, cam, level, double(frame % stride) / stride);
            assert(view.pitch == -view.cabin);
            // A 60 Hz render must keep moving even across a held logic pose.
            if (tick >= 5 && tick <= 25) {
                double delta = (view.cabin - lastHeight) * (up ? -1 : 1);
                assert(delta > 0.5 && delta < 0.6);
            }
            lastHeight = view.cabin;
        }
        if (arrivals && !snd::voiceBusy() && hud.queue.empty()) break;
    }
    assert(arrivals && changes == (ep ? 3 : 1));
    assert(announcements == changes && words == (ep ? 15 : 4));
    assert(!snd::voiceBusy());
    snd::musicStop();
    snd::stopAllSfx();
}

int main(int argc, char** argv) {
    Rom rom;
    assert(argc == 2 && rom.load(argv[1]));
    ztReleaseEffects() = true;
    assert(SDL_Init(SDL_INIT_AUDIO) == 0);
    soundOn() = true;
    snd::load(rom);
    assert(snd::dev());
    SDL_PauseAudioDevice(snd::dev(), 1);
    for (bool dual : {false, true}) {
        snd::setDual(dual);
        ride(rom, 0, false, 15);
        ride(rom, 0, false, 60);
        ride(rom, 0, true, 60);
        ride(rom, 1, false, 60);
    }
    SDL_CloseAudioDevice(snd::dev());
    SDL_Quit();
}
