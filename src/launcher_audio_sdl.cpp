#include "launcher.hpp"

namespace launcher {
namespace {
constexpr Rect hardware{16, 418, 180, 30}, sound{204, 418, 122, 30}, music{334, 418, 122, 30}, pcm{464, 418, 160, 30};
constexpr Rect volume{16, 455, 192, 30}, pcmVolume{216, 455, 208, 30}, voice{432, 455, 192, 30};
}

AudioSettings* selectedAudio(const State& st, AudioProfiles& profiles) {
    if (st.sel < 0 || st.sel >= int(st.entries.size())) return nullptr;
    auto& e = st.entries[st.sel];
    return e.supported() ? &profiles.get(e) : nullptr;
}

void drawAudio(FB& fb, const AudioSettings& a) {
    auto button = [&](Rect rect, const char* text, bool active) {
        fbBox(fb, rect, active ? 0xff20301eu : 0xff171b24u, active ? 0xff5da65du : 0xff384153u);
        drawLauncherTextC(fb, rect.x + rect.w/2, rect.y + 11, text, 0xffe8e8e8u, 1);
    };
    button(hardware, a.dual ? uiLang::tr("[D] DUAL YM2612") : uiLang::tr("[D] ORIGINAL YM2612"), a.dual);
    button(sound, a.sound ? uiLang::tr("[S] SOUND ON") : uiLang::tr("[S] SOUND OFF"), a.sound);
    button(music, a.music ? uiLang::tr("[M] MUSIC ON") : uiLang::tr("[M] MUSIC OFF"), a.music);
    button(pcm, a.pcm ? uiLang::tr("[P] PCM MUSIC ON") : uiLang::tr("[P] PCM MUSIC OFF"), a.pcm);
    char text[96];
    std::snprintf(text, sizeof text, uiLang::tr("-   VOLUME  %.0f%%   +"), a.volume * 100);
    button(volume, text, false);
    if (a.pcm) {
        std::snprintf(text, sizeof text, uiLang::tr("<   PCM VOLUME  %.0f%%   >"), a.pcmVolume * 100);
        button(pcmVolume, text, false);
    }
    button(voice, a.voice ? uiLang::tr("[V] VOICE ON") : uiLang::tr("[V] VOICE OFF"), a.voice);
}

void audioKey(AudioSettings& a, SDL_Scancode key) {
    switch (key) {
        case SDL_SCANCODE_D: a.dual = !a.dual; break;
        case SDL_SCANCODE_S: a.sound = !a.sound; break;
        case SDL_SCANCODE_M: a.music = !a.music; break;
        case SDL_SCANCODE_P: a.pcm = !a.pcm; break;
        case SDL_SCANCODE_MINUS: case SDL_SCANCODE_EQUALS:
            a.volume = std::clamp(std::round(a.volume*100) + (key == SDL_SCANCODE_MINUS ? -5 : 5), 0., 100.) / 100;
            break;
        case SDL_SCANCODE_COMMA: case SDL_SCANCODE_PERIOD:
            if (a.pcm)
                a.pcmVolume = std::clamp(std::round(a.pcmVolume*100) + (key == SDL_SCANCODE_COMMA ? -5 : 5), 0., 100.) / 100;
            break;
        case SDL_SCANCODE_V: a.voice = !a.voice; break;
        default: break;
    }
}

bool audioClick(AudioSettings& a, int x, int y) {
    if (hardware.has(x,y)) a.dual = !a.dual;
    else if (sound.has(x,y)) a.sound = !a.sound;
    else if (music.has(x,y)) a.music = !a.music;
    else if (pcm.has(x,y)) a.pcm = !a.pcm;
    else if (volume.has(x,y)) audioKey(a, x < volume.x + volume.w/2 ? SDL_SCANCODE_MINUS : SDL_SCANCODE_EQUALS);
    else if (a.pcm && pcmVolume.has(x,y)) audioKey(a, x < pcmVolume.x + pcmVolume.w/2 ? SDL_SCANCODE_COMMA : SDL_SCANCODE_PERIOD);
    else if (voice.has(x,y)) a.voice = !a.voice;
    else return false;
    return true;
}
} // namespace launcher
