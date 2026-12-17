#pragma once
#include <cstdint>

struct Rom;
namespace snd::original {
// Called with the audio device locked, or from the audio thread.
bool load(const Rom& rom, int samplesBase);
void reset();
void sequence(int song, int tempo);
void stop(int song);
void pause(bool paused);
void instrument(int patch, int note);
void pcm(int note, int rate);
void stopEffects();
void render(int& left, int& right);
uint8_t channel(int index);
}
