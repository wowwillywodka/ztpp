#pragma once
#include "rom_identity.hpp"
#include "render/sound.hpp"
#include <array>
#include <string>
#include <unordered_map>

struct FB;

// Bytes in the ROM are glyph selectors, not UTF-8. Keep the text and voice
// records alive for the entire game, including playback after a HUD change.
struct TranslationText {
    struct Message {
        std::string text;
        std::array<snd::VoiceWord, 6> voice{};
    };
    std::unordered_map<std::string, Message> messages;
    std::array<char, 64> keys{}, labels{};
    std::string prompt, incorrect;
    std::array<std::string, 3> actions;
    ZtTranslation variant = ZtTranslation::None;

    bool load(const Rom& rom, ZtTranslation version);
    bool drawHudChar(FB& fb, int x, int y, int scale, unsigned char code) const;
    char passwordKey(const char*& utf8) const;

private:
    // HudGlyphTiles covers $20..$5A. The small HUD font has its own encoding.
    struct HudGlyph {
        std::array<uint8_t, 64> pixels{};
        bool mapped = false;
    };
    std::array<HudGlyph, 0x5b - 0x20> hudGlyphs{};
    Palette hudPalette{};
};
