#include "audio_settings.hpp"
#include "profile.hpp"
#include "tuning.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>

AudioSettings AudioSettings::current() {
    return {soundOn().load(), musicOn(), dualYm2612(), pcmMusic(), voiceOn(),
            soundVolume().load(), pcmMusicVolume().load()};
}

bool AudioSettings::parse(const std::string& key, double value) {
    if (!std::isfinite(value)) return false;
    if (key == "sound_on") sound = value != 0;
    else if (key == "music_on") music = value != 0;
    else if (key == "pcm_music") pcm = value == 1;
    else if (key == "pcm_music_vol") pcmVolume = std::clamp(value, 0.0, 1.0);
    else if (key == "dual_ym2612") dual = value == 1;
    else if (key == "sound_vol") volume = std::clamp(value, 0.0, 1.0);
    else if (key == "voice_on") voice = value != 0;
    else if (key == "voice_pace") voice = value > 0.01; // old slider also served as mute
    else return false;
    return true;
}

void AudioSettings::apply() const {
    soundOn() = sound;
    musicOn() = music;
    dualYm2612() = dual;
    pcmMusic() = pcm;
    pcmMusicVolume() = pcmVolume;
    soundVolume() = volume;
    voiceOn() = voice;
}

AudioSettings& launcher::AudioProfiles::get(const RomIdentity& id) {
    auto [it, fresh] = drafts.try_emplace(id.digest);
    auto& audio = it->second;
    if (!fresh) return audio;

    // Mirror initProfile's one-time ZT migration without touching the filesystem.
    std::filesystem::path path = profileDirectory(id) / "ztpp_settings.ini";
    std::error_code ec;
    if (id.kind == RomKind::Original && id.build == Build::ZT && !std::filesystem::exists(path, ec) && !ec)
        path = "ztpp_settings.ini";
    std::ifstream input(path);
    std::string line;
    while (std::getline(input, line)) {
        auto sep = line.find('=');
        if (sep != std::string::npos)
            audio.parse(line.substr(0, sep), std::atof(line.c_str() + sep + 1));
    }
    return audio;
}

void launcher::AudioProfiles::apply(const RomIdentity& id) const {
    const auto it = drafts.find(id.digest);
    if (it != drafts.end()) it->second.apply();
}
