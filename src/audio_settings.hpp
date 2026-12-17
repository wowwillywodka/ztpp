#pragma once
#include "rom_identity.hpp"
#include "tuning.hpp"
#include <map>
#include <string>

struct AudioSettings {
    bool sound = true, music = true, dual = false, pcm = false, voice = true;
    double volume = 0.7, pcmVolume = defaultPcmMusicVolume;

    static AudioSettings current();
    bool parse(const std::string& key, double value);
    void apply() const;
};

namespace launcher {
// Drafts live only while selecting a ROM. Identical ROMs share drafts across paths.
class AudioProfiles {
    std::map<std::string, AudioSettings> drafts;
public:
    AudioSettings& get(const RomIdentity& id);
    void apply(const RomIdentity& id) const;
};
}
