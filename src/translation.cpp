#include "translation.hpp"
#include "messages.hpp"
#include "password.hpp"
#include "seregaz.hpp"
#include <algorithm>
#include <sstream>

namespace {
// Match the entire original record before correcting it. Level hacks may
// supply their own wording even when they share the translation's font.
void correctHudText(ZtTranslation version, const char* key, std::string& text) {
    using namespace ztmsg;
    if (version == ZtTranslation::NewGame || version == ZtTranslation::SergeyKPirate) {
        // The English placeholder renders as РУФДЕР СЩТВШЕШЩТ СКШЕШСФД.
        if (key == HEALTH_CRITICAL && text == HEALTH_CRITICAL)
            text = "JCNFKJCM " "JXTYM    " "VFKJ     " "PLJHJDMZ "; // ОСТАЛОСЬ ОЧЕНЬ МАЛО ЗДОРОВЬЯ
    } else if (version == ZtTranslation::Pirate) {
        if (key == HEALTH_LOW && text == "HI3KII   " "JPOBEHU  " "3DOPOBUR " "         ")
            text[5] = 'Q'; // НИЗКИЙ, not НИЗКИИ
        if (key == CONNECTION_LOST && text == "2 CBR3U  " "  NOTEPRH" "A        " "         ")
            text = "CBR3U C  " "IGPOKOM 2" "NOTEPRHA " "         "; // СВЯЗЬ С ИГРОКОМ 2 ПОТЕРЯНА
    }
}
}

bool TranslationText::load(const Rom& rom, ZtTranslation version) {
    *this = {};
    if (version == ZtTranslation::None) return true;
    const bool dubbed = version == ZtTranslation::SeregaZ;
    if (dubbed ? !seregaz::hasLayout(rom) : rom.size() != 0x200000) return false;
    const size_t first = dubbed ? seregaz::messages : 0x1e326;
    const size_t end = dubbed ? seregaz::samples : 0x1ee94;
    const size_t events = dubbed ? seregaz::sfx : 0xc5eb4;
    const int eventCount = dubbed ? seregaz::eventCount : 0xa2;
    variant = version;
    // $1E204 uses the ROM tile map, including punctuation reused for letters.
    // Pirate's Э contains a second ink colour, lost by a monochrome mask.
    hudPalette = readPalette(rom, 0x2152);
    for (size_t i = 0; i < hudGlyphs.size(); ++i) {
        const unsigned tile = rom.u16(0x1e04c + 2 * i) & 0x7ff;
        if (tile < 0x573 || tile > 0x59b) continue;
        auto& glyph = hudGlyphs[i];
        glyph.mapped = true;
        if (tile == 0x573) continue;
        const size_t base = 0x16e758 + 32 * (tile - 0x574);
        for (size_t p = 0; p < 64; ++p) {
            const auto pair = rom.u8(base + p / 2);
            glyph.pixels[p] = (p & 1) ? pair & 15 : pair >> 4;
        }
    }
    auto printable = [](unsigned char ch) { return ch >= 32 && ch <= 126; };
    auto read = [&](size_t offset, size_t count) {
        return std::string(reinterpret_cast<const char*>(rom.data.data() + offset), count);
    };
    auto record = [&](const char* key, size_t addr) {
        if (!key || addr < first || addr > end - 38) return false;
        Message& msg = messages[key];
        msg.text = read(addr, 36);
        if (!std::all_of(msg.text.begin(), msg.text.end(), printable)) return false;
        correctHudText(version, key, msg.text);
        addr += 36;
        for (size_t i = 0; i < msg.voice.size() && addr + 2 <= end; ++i, addr += 4) {
            const auto duration = rom.u16(addr);
            if (duration == 0xffff) return true;
            if (addr + 4 > end || duration > 255 || i + 1 == msg.voice.size()) return false;
            const auto event = rom.u16(addr + 2);
            if (!event || event >= eventCount || rom.u8(events + event * 3) != 3) return false;
            msg.voice[i] = {uint8_t(duration), uint8_t(event)};
        }
        return false;
    };
    using namespace ztmsg;
    const size_t floors = dubbed ? seregaz::floors : 0x1ee94;
    const size_t items = dubbed ? seregaz::items : 0x1ef14;
    const size_t status = dubbed ? seregaz::status : 0x1ee28;
    for (int i = 0; i < 32; ++i) {
        size_t addr = rom.u32(floors + i * 4);
        // The 2022 table points all engine decks at deck 1. The four
        // complete records are consecutive, including the spoken numbers.
        if (dubbed && i >= 4 && i <= 6 && addr == 0x1fe86e)
            addr += (i - 3) * 50;
        if (!record(enteringFloor(i / 16, i % 16), addr)) return false;
    }
    for (int i = 1; i <= 14; ++i)
        if (!record(itemCollected(i), rom.u32(items + i * 4))) return false;
    const std::pair<const char*, int> system[] = {
        {MEDIPACK, 14}, {FLOOR_UP, 15}, {FLOOR_DOWN, 16}, {FLOOR_SECURED, 17},
        {FLOOR_NOT_SEC, 18}, {CONNECTION_LOST, 19}, {HEALTH_LOW, 21},
        {HEALTH_CRITICAL, 22}, {AMMO_LOW, 23}, {ZERO_ENEMIES, 25}, {PROCEED_NEXT, 26}
    };
    for (auto [key, index] : system) if (!record(key, rom.u32(status + index * 4))) return false;

    incorrect = read(0x584be, 18);
    prompt = read(0x584d1, 15);
    std::istringstream footer(read(0x58561, 15));
    for (auto& action : actions)
        if (!(footer >> action) || action.size() > 6 ||
            !std::all_of(action.begin(), action.end(), printable)) return false;
    std::array<bool, 128> seen{};
    for (size_t i = 0; i < keys.size(); ++i) {
        const auto key = rom.u8(0x585a2 + i);
        const auto label = rom.u8(0x584e1 + 2 * i);
        if (!printable(key) || !printable(label) || seen[key] || !std::strchr(ztpass::ALPHABET, key))
            return false;
        seen[key] = true;
        keys[i] = char(key);
        labels[i] = char(label);
    }
    return std::all_of(prompt.begin(), prompt.end(), printable) &&
           std::all_of(incorrect.begin(), incorrect.end(), printable);
}

bool TranslationText::drawHudChar(FB& fb, int x, int y, int scale, unsigned char code) const {
    if (code < 0x20 || code > 0x5a) return false;
    const auto& glyph = hudGlyphs[code - 0x20];
    if (!glyph.mapped) return false;
    for (int p = 0; p < 64; ++p) {
        const auto ink = glyph.pixels[p];
        if (ink && ink != 15)
            fb.rect(x + (p % 8) * scale, y + (p / 8) * scale, scale, scale, hudPalette.c[ink]);
    }
    return true;
}

char TranslationText::passwordKey(const char*& utf8) const {
    unsigned c = static_cast<unsigned char>(*utf8++);
    // SergeyK displays the otherwise unused O key as a zero beside the digits.
    if (c == '0' && (variant == ZtTranslation::NewGame || variant == ZtTranslation::SergeyKPirate ||
                     variant == ZtTranslation::SeregaZ))
        return 'O';
    // Raw, case-sensitive ASCII passwords remain valid in every edition.
    if (c < 128) return char(c);
    if ((c != 0xd0 && c != 0xd1) || (*utf8 & 0xc0) != 0x80) return 0;
    c = ((c & 31) << 6) | (*utf8++ & 63);
    // Glyphs in the two password keyboards, in ROM key order. Only
    // letters actually present in the 64-key alphabet are selectable.
    static constexpr char32_t pirate[] =
        U"АВСДЕФГНБКЛМПОРйЫЭТЦЧШХУЩабсдефг"
        U"пижкмнорюыэтцвшхуз23456789чь!ъ-Ж";
    static constexpr char32_t sergey[] =
        U"АВГДЕЗИЙКЛМНОПРСТУФХЧЬЭЯавгежзий"
        U"клмнопрстуфхцчшщьыэюя023456789/*";
    static_assert(std::size(pirate) == 65 && std::size(sergey) == 65);
    const bool isPirate = variant == ZtTranslation::Pirate;
    const auto* glyphs = isPirate ? pirate : sergey;
    const char* codes = isPirate
        ? "ABCDEFGHJKLMNOPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789?)!/-*"
        : "FDULTPBQRKVYJGHCNEAWXMSZfdut!pbqrkvxjghcnea-wyioms?)zO23456789/*";
    for (size_t i = 0; i < keys.size(); ++i)
        if (glyphs[i] == c) return codes[i];
    return 0;
}
