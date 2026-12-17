#include "pcm_music.hpp"
#include "gamedata.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <string>

#define DR_MP3_IMPLEMENTATION
#include "third_party/dr_mp3.h"
#define DR_WAV_IMPLEMENTATION
#include "third_party/dr_wav.h"
#define STB_VORBIS_NO_PUSHDATA_API
#include "third_party/stb_vorbis.inc"

namespace snd::pcm {
namespace fs = std::filesystem;
namespace {
fs::path directory;
bool underground = false;

const char* segment(int event) {
    switch (event) {
        case 3: return "title";
        case 0: return "ep1";
        case 1: return underground ? "briefing" : "ep2";
        case 2: return underground ? nullptr : "ep3";
        case 0x87: return "gameover";
        case 0x88: return "elevator";
        case 0x89: return "ending";
        default: return nullptr;
    }
}

fs::path portDirectory() {
    char* base = SDL_GetBasePath();
    if (!base) return ".";
    auto path = fs::u8path(base).lexically_normal();
    SDL_free(base);
    if (path.filename().empty()) path = path.parent_path();
#ifdef __APPLE__
    // SDL can point to Contents/Resources or Contents/MacOS in a bundle.
    if (path.parent_path().filename() == "Contents" &&
        path.parent_path().parent_path().extension() == ".app")
        return path.parent_path().parent_path().parent_path();
    if (path.extension() == ".app") return path.parent_path();
#endif
    return path;
}
}

void configure(Build game, fs::path root) {
    directory.clear();
    underground = game == Build::ZTU;
    if (!underground && game != Build::ZT && game != Build::ZT_German) return;
    directory = (root.empty() ? portDirectory() : root) / (underground ? "ztu" : "zt");
}

struct Track::State {
    std::unique_ptr<drmp3> mp3;
    std::unique_ptr<drwav> wav;
    stb_vorbis* ogg = nullptr;
    SDL_AudioStream* converter = nullptr;
    int channels = 0;
    // One producer, one consumer. Only publish complete stereo frames.
    static constexpr unsigned capacity = 32768;
    std::array<int16_t, 2 * capacity> samples;
    std::atomic<unsigned> queued{0};
    unsigned readAt = 0, writeAt = 0;

    ~State() {
        if (converter) SDL_FreeAudioStream(converter);
        if (mp3) drmp3_uninit(mp3.get());
        if (wav) drwav_uninit(wav.get());
        if (ogg) stb_vorbis_close(ogg);
    }

    bool init(const fs::path& path, int outputRate) {
        int rate;
        if (path.extension() == ".mp3") {
            auto decoder = std::make_unique<drmp3>();
#ifdef _WIN32
            if (!drmp3_init_file_w(decoder.get(), path.c_str(), nullptr)) return false;
#else
            if (!drmp3_init_file(decoder.get(), path.c_str(), nullptr)) return false;
#endif
            mp3 = std::move(decoder);
            channels = mp3->channels;
            rate = mp3->sampleRate;
        } else if (path.extension() == ".wav") {
            auto decoder = std::make_unique<drwav>();
#ifdef _WIN32
            if (!drwav_init_file_w(decoder.get(), path.c_str(), nullptr)) return false;
#else
            if (!drwav_init_file(decoder.get(), path.c_str(), nullptr)) return false;
#endif
            wav = std::move(decoder);
            channels = wav->channels;
            rate = wav->sampleRate;
        } else {
#ifdef _WIN32
            FILE* file = _wfopen(path.c_str(), L"rb");
#else
            FILE* file = std::fopen(path.c_str(), "rb");
#endif
            if (!file) return false;
            ogg = stb_vorbis_open_file(file, 1, nullptr, nullptr);
            if (!ogg) return false;
            const auto info = stb_vorbis_get_info(ogg);
            channels = info.channels;
            rate = info.sample_rate;
        }
        if (channels < 1 || channels > 8 || rate < 1000 || rate > 384000) return false;
        converter = SDL_NewAudioStream(AUDIO_S16SYS, channels, rate, AUDIO_S16SYS, 2, outputRate);
        return converter != nullptr;
    }

    int read(int16_t* data, int frames) {
        if (mp3) return int(drmp3_read_pcm_frames_s16(mp3.get(), frames, data));
        if (wav) return int(drwav_read_pcm_frames_s16(wav.get(), frames, data));
        return stb_vorbis_get_samples_short_interleaved(ogg, channels, data, frames * channels);
    }

    bool rewind() {
        if (mp3) return drmp3_seek_to_pcm_frame(mp3.get(), 0);
        if (wav) return drwav_seek_to_pcm_frame(wav.get(), 0);
        return stb_vorbis_seek_start(ogg);
    }
};

Track::Track() : state(std::make_unique<State>()) {}
Track::~Track() = default;

std::unique_ptr<Track> Track::open(int event, int rate) {
    const char* name = segment(event);
    if (!name || directory.empty()) return {};
    for (auto ext : {".mp3", ".wav", ".ogg"}) {
        const auto path = directory / (std::string(name) + ext);
        std::error_code ec;
        if (!fs::is_regular_file(path, ec)) continue;
        std::unique_ptr<Track> track(new Track);
        if (track->state->init(path, rate) && track->pump()) return track;
        SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "Cannot play %s", path.u8string().c_str());
    }
    return {};
}

bool Track::pump() {
    auto& s = *state;
    unsigned space = State::capacity - s.queued.load();
    if (space < State::capacity / 3) return true;
    int16_t block[8192];
    while (space) {
        const unsigned n = std::min(space, State::capacity - s.writeAt);
        const int bytes = SDL_AudioStreamGet(s.converter, &s.samples[2 * s.writeAt], int(n * 4));
        if (bytes < 0) return false;
        if (bytes > 0) {
            unsigned frames = unsigned(bytes) / 4;
            s.writeAt = (s.writeAt + frames) % State::capacity;
            s.queued.fetch_add(frames);
            space -= frames;
            continue;
        }
        const int chunk = 8192 / s.channels;
        int got = s.read(block, chunk);
        if (got <= 0) {
            if (!s.rewind()) return false;
            got = s.read(block, chunk);
            if (got <= 0) return false;
        }
        if (SDL_AudioStreamPut(s.converter, block, got * s.channels * 2) != 0) return false;
    }
    return true;
}

void Track::mix(int16_t* stereo, int frames, double volume) {
    auto& s = *state;
    const unsigned count = std::min(unsigned(frames), s.queued.load());
    for (unsigned i = 0; i < count; ++i) {
        for (int c = 0; c < 2; ++c) {
            const int sample = stereo[2*i+c] + int(s.samples[2*s.readAt+c] * volume);
            stereo[2*i+c] = int16_t(std::clamp(sample, -32768, 32767));
        }
        s.readAt = (s.readAt + 1) % State::capacity;
    }
    s.queued.fetch_sub(count);
}
}
