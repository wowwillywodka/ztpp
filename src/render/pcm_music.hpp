#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>

enum class Build;

namespace snd::pcm {
// Events are the ROM sound IDs, not the underlying GEMS sequence numbers.
void configure(Build game, std::filesystem::path root = {});
class Track {
public:
    static std::unique_ptr<Track> open(int event, int rate);
    ~Track();
    bool pump(); // main thread only
    void mix(int16_t* stereo, int frames, double volume); // audio thread only

private:
    struct State;
    std::unique_ptr<State> state;
    Track();
};
}
