#undef NDEBUG
#include "launcher_data.hpp"
#include "messages.hpp"
#include "password_entry.hpp"
#include "profile.hpp"
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <set>

namespace {
void checkHud(const Rom& rom, const TranslationText& text) {
    const bool dubbed = text.variant == ZtTranslation::SeregaZ;
    HudMessages hud;
    hud.translation = &text;
    FBW = 144;
    FBH = 64;
    FB fb;
    auto verify = [&](size_t offset, const char* correction = nullptr) {
        assert(hud.queue.size() == 1);
        auto& m = hud.queue.front();
        const std::string expected = correction ? std::string(correction) :
            std::string(reinterpret_cast<const char*>(rom.data.data() + offset), 36);
        assert(expected.size() == 36);
        std::string actual;
        for (auto& row : m.row) {
            std::string line(row);
            line.resize(9, ' ');
            actual += line;
        }
        assert(actual == expected);
        // Compare the rendered 4x9 block to the ROM's tile table and 4bpp pixels.
        hud.timer = 1;
        fb.clear(0);
        hud.draw(fb, 0, 0, 2);
        for (int y = 0; y < FBH; ++y) for (int x = 0; x < FBW; ++x) {
            const int c = expected[y / 16 * 9 + x / 16];
            assert(c >= 32 && c <= 90);
            const int tile = rom.u16(0x1e04c + 2 * (c - 32)) & 0x7ff;
            assert(tile >= 0x573 && tile <= 0x59b);
            int ink = 15;
            if (tile != 0x573) {
                const int pair = rom.u8(0x16e758 + (tile - 0x574) * 32 + y / 2 % 8 * 4 + x / 4 % 4);
                ink = (pair >> (x & 2 ? 0 : 4)) & 15;
            }
            const auto color = ink == 15 ? 0 : cramToArgb(rom.u16(0x2152 + 2 * ink));
            assert(fb.px[y * FBW + x] == color);
        }
        offset += 36;
        const auto* voice = m.voice;
        for (; rom.u16(offset) != 0xffff; offset += 4, ++voice) {
            assert(voice && voice->dur == rom.u16(offset) && voice->id == rom.u16(offset+2));
        }
        assert(!voice || !voice->id);
        hud.queue.clear();
    };
    for (int i = 1; i <= 14; ++i) {
        hud.pushItem(i);
        verify(rom.u32((dubbed ? 0x1fe0ec : 0x1ef14) + i*4));
    }
    for (int i = 0; i < 32; ++i) {
        hud.pushFloor(i/16, i%16-1, i%16);
        if (dubbed && i >= 4 && i <= 6) {
            const size_t decks[] = {0x1fe8a0, 0x1fe8d2, 0x1fe904};
            verify(decks[i-4]);
        } else verify(rom.u32((dubbed ? 0x1fe06c : 0x1ee94) + i*4));
    }
    const bool pirate = text.variant == ZtTranslation::Pirate;
    auto status = [&](int index) { return rom.u32((dubbed ? 0x1fe000 : 0x1ee28) + index * 4); };
    hud.push(ztmsg::MEDIPACK); verify(status(14));
    hud.pushFloor(2, 1, 0); verify(status(15));
    hud.pushFloor(2, 0, 1); verify(status(16));
    hud.push(ztmsg::FLOOR_SECURED); verify(status(17));
    hud.push(ztmsg::FLOOR_NOT_SEC); verify(status(18));
    hud.push(ztmsg::CONNECTION_LOST);
    verify(status(19), pirate ? "CBR3U C  IGPOKOM 2NOTEPRHA          " : nullptr);
    hud.push(ztmsg::HEALTH_LOW);
    verify(status(21), pirate ? "HI3KIQ   JPOBEHU  3DOPOBUR          " : nullptr);
    hud.push(ztmsg::HEALTH_CRITICAL);
    verify(status(22), pirate || dubbed ? nullptr : "JCNFKJCM JXTYM    VFKJ     PLJHJDMZ ");
    hud.push(ztmsg::AMMO_LOW); verify(status(23));
    hud.push(ztmsg::ZERO_ENEMIES); verify(status(25));
    hud.push(ztmsg::PROCEED_NEXT); verify(status(26));
}

void checkDub(const Rom& rom, const TranslationText& text) {
    GameData gd;
    assert(loadGameDataFromRom(gd, rom));
    assert(gd.sndSamp == 0x1fedc0 && gd.sndSfx == 0x1fe128 && gd.sndSfxCount == 163);
    assert(SDL_Init(SDL_INIT_AUDIO) == 0);
    soundOn() = voiceOn() = true;
    snd::load(rom, gd.sndSamp, gd.sndPatch, gd.sndSeq, gd.sndSfx, gd.sndSfxCount);
    assert(snd::dev());
    SDL_PauseAudioDevice(snd::dev(), 1);
    assert(snd::count() == 94 && snd::sfxCount() == 163);
    assert(snd::dacSampleIdx(snd::sfxTable()[0xa2]) == 93);
    size_t offset = 0x1ff228;
    for (int i = 0; i < snd::count(); ++i) {
        const auto& pcm = snd::samples()[i].pcm;
        assert(pcm.empty() == (i == 73 || i == 75));
        assert(offset + pcm.size() <= rom.size());
        assert(std::equal(pcm.begin(), pcm.end(), rom.data.begin() + offset));
        offset += pcm.size();
    }
    assert(offset == rom.size());
    for (bool dual : {false, true}) {
        snd::setDual(dual);
        assert(snd::usingRomDriver() == !dual);
        HudMessages hud;
        hud.translation = &text;
        hud.pushItem(2); // НАЙДЕНА МИНА, including the new final sample.
        hud.update();
        assert(snd::currentVoiceId() == 0xa2);
        std::vector<uint8_t> actual;
        for (int i = 0; i < 41000; ++i) {
            int l, r;
            snd::genNative(l, r);
            const auto& ym = snd::chip();
            if (ym.dacen) actual.push_back(uint8_t((ym.dacdata >> 1) ^ 0x80));
        }
        assert(snd::currentVoiceId() == 0x40);
        // Compare live DAC bytes with the Russian PCM, independent of
        // register latency and how many clocks each byte is held.
        auto expected = snd::samples()[93].pcm;
        expected.erase(std::unique(expected.begin(), expected.end()), expected.end());
        actual.erase(std::unique(actual.begin(), actual.end()), actual.end());
        assert(expected.size() > 1100);
        assert(std::search(actual.begin(), actual.end(), expected.begin()+1000,
                           expected.begin()+1100) != actual.end());
        snd::stopVoice();
    }
    SDL_CloseAudioDevice(snd::dev());
    snd::dev() = 0;
    SDL_Quit();
}

void checkKeyboard(const Rom& rom, const TranslationText& text) {
    pwscr::State state;
    state.translation = &text;
    for (int i = 0; i < 64; ++i) {
        state.open();
        state.cy = i/8;
        state.cx = i%8;
        assert(state.activate() == pwscr::A_TYPED);
        assert(state.buf.front() == rom.u8(0x585a2 + i));
        assert(text.labels[i] == rom.u8(0x584e1 + 2*i));
    }
    state.open();
    const char* p = "АБВак7";
    while (*p) state.typeChar(text.passwordKey(p));
    // The NewGame keyboard has no uppercase Б.
    assert(state.buf == (text.variant == ZtTranslation::Pirate ? "AJBak7" : "FDfr7"));
    state.open();
    p = "Highrise!";
    while (*p) state.typeChar(text.passwordKey(p));
    assert(state.buf == "Highrise!");
    if (text.variant != ZtTranslation::Pirate) {
        p = "О0";
        assert(text.passwordKey(p) == 'J');
        assert(text.passwordKey(p) == 'O');
    }
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    std::set<std::string> digests;
    for (const auto& file : std::filesystem::directory_iterator(argv[1])) {
        if (!file.is_regular_file()) continue;
        Rom rom;
        if (!rom.load(file.path().string())) continue;
        const auto id = identifyRom(rom);
        if (id.digest == "91d743bff0d8b30aea5055e758a00912e0a0b2fb554207017b963fad0e252f99") {
            assert(id.kind == RomKind::Translation && id.translation == ZtTranslation::SeregaZ);
        }
        if (id.kind != RomKind::Translation || !digests.insert(id.digest).second) continue;
        assert(id.build == Build::ZT && id.translated() && !id.isHack());
        assert(launcher::Entry(id).canPlay(false));
        assert(profileDirectory(id).filename() == id.digest);
        TranslationText text;
        assert(text.load(rom, id.translation));
        const bool dubbed = id.translation == ZtTranslation::SeregaZ;
        if (dubbed) checkDub(rom, text);
        checkHud(rom, text);
        checkKeyboard(rom, text);
        rom.data[0x15ba0a] ^= 1;
        const auto edited = identifyRom(rom);
        assert(edited.isHack() && edited.translated());
        assert(!launcher::Entry(edited).canPlay(false) && launcher::Entry(edited).canPlay(true));
        assert(profileDirectory(id) != profileDirectory(edited));
        assert(text.load(rom, edited.translation));
        checkHud(rom, text);
        checkKeyboard(rom, text);
        // A hack's own critical-health wording must take precedence.
        const auto low = text.messages.at(ztmsg::HEALTH_LOW).text;
        std::copy(low.begin(), low.end(), rom.data.begin() + (dubbed ? 0x1fe702 : 0x1e726));
        assert(text.load(rom, edited.translation));
        assert(text.messages.at(ztmsg::HEALTH_CRITICAL).text == low);
        rom.data[0x585a2] = rom.data[0x585a3];
        assert(!text.load(rom, edited.translation));
        rom.data[0x585a2] = rom.data[0x584e1];
        rom.data[dubbed ? 0x1fe06c : 0x1ee94] = 0xff;
        assert(!text.load(rom, edited.translation));
        if (dubbed) {
            rom.data[0x1fedc1] ^= 1;
            assert(!identifyRom(rom).supported());
            rom.data[0x1fedc1] ^= 1;
            rom.data.pop_back();
            assert(!identifyRom(rom).supported());
            rom.data.resize(0x200000);
            assert(!identifyRom(rom).supported());
            assert(!text.load(rom, id.translation));
        }
    }
    assert(!digests.empty());
}
