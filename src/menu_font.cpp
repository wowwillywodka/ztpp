#include "ui.hpp"

namespace {
// Imaginary Build, CompactPasswordPunctuationTiles, in password alphabet order.
// Each row holds eight 4-bit palette indices, leftmost pixel first.
// Source art: assets/graphics/password_punctuation_8x16.json in bzt-unofficial-build.
struct MenuGlyph {
    char code;
    uint32_t rows[16];
};
constexpr MenuGlyph punctuation[] = {
    {'+', {
        0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00090000, 0x00090000, 0x00090000, 0x09999990,
        0x00090000, 0x00090000, 0x00090000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'=', {
        0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x09999990, 0x00000000, 0x00000000,
        0x09999990, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'@', {
        0x00000000, 0x00000000, 0x00E99E00, 0x0E9009E0, 0x09000090, 0x900E9090, 0x90E09090, 0x90909090,
        0x90909090, 0x90E99990, 0x09000000, 0x0E9000E0, 0x00E999E0, 0x00000000, 0x00000000, 0x00000000,
    }},
    {':', {
        0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00E9E000, 0x00E9E000, 0x00000000,
        0x00000000, 0x00000000, 0x00000000, 0x00E9E000, 0x00E9E000, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'<', {
        0x00000000, 0x00000000, 0x00000000, 0x000000E0, 0x000009E0, 0x00009E00, 0x0009E000, 0x009E0000,
        0x0009E000, 0x00009E00, 0x000009E0, 0x000000E0, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'>', {
        0x00000000, 0x00000000, 0x00000000, 0x0E000000, 0x0E900000, 0x00E90000, 0x000E9000, 0x0000E900,
        0x000E9000, 0x00E90000, 0x0E900000, 0x0E000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'[', {
        0x00000000, 0x00000000, 0x009999E0, 0x00990000, 0x00990000, 0x00990000, 0x00990000, 0x00990000,
        0x00990000, 0x00990000, 0x00990000, 0x00990000, 0x009999E0, 0x00000000, 0x00000000, 0x00000000,
    }},
    {']', {
        0x00000000, 0x00000000, 0x0E999900, 0x00009900, 0x00009900, 0x00009900, 0x00009900, 0x00009900,
        0x00009900, 0x00009900, 0x00009900, 0x00009900, 0x0E999900, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'{', {
        0x00000000, 0x00000000, 0x0000E990, 0x000E9000, 0x00099000, 0x00099000, 0x0009E000, 0x0E9E0000,
        0x0009E000, 0x00099000, 0x00099000, 0x000E9000, 0x0000E990, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'}', {
        0x00000000, 0x00000000, 0x099E0000, 0x0009E000, 0x00099000, 0x00099000, 0x000E9000, 0x0000E9E0,
        0x000E9000, 0x00099000, 0x00099000, 0x0009E000, 0x099E0000, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'(', {
        0x00000000, 0x00000000, 0x00000900, 0x00009E00, 0x000E9000, 0x000E9000, 0x00099000, 0x0009E000,
        0x00099000, 0x000E9000, 0x000E9000, 0x00009E00, 0x00000900, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'#', {
        0x00000000, 0x00000000, 0x00090E90, 0x00090900, 0x00090900, 0x00E90900, 0x09999990, 0x0090E900,
        0x00909000, 0x09999990, 0x00909000, 0x0E909000, 0x09009000, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'$', {
        0x00000000, 0x00090000, 0x00E99E90, 0x0E990990, 0x099900E0, 0x099E0000, 0x0E999000, 0x00E99E00,
        0x000E99E0, 0x000E0990, 0x0E0E0990, 0x099E99E0, 0x09EE9E00, 0x00090000, 0x00000000, 0x00000000,
    }},
    {'%', {
        0x00000000, 0x00000000, 0x0E9E0090, 0x09090EE0, 0x09090900, 0x0E9EEE00, 0x00009000, 0x000EE000,
        0x00090000, 0x00EE0E9E, 0x00900909, 0x0EE00909, 0x09000E9E, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'&', {
        0x00000000, 0x00000000, 0x00E99E00, 0x009E09E0, 0x009E09E0, 0x0099E900, 0x00099000, 0x00E99E00,
        0x0E9099E9, 0x09900990, 0x099009E0, 0x0E9E99E0, 0x00E99E9E, 0x00000000, 0x00000000, 0x00000000,
    }},
    {'~', {
        0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00E9E009, 0x0900E9E0,
        0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    }},
};
} // namespace

ZtFontBig makeMenuFont(const ZtFontBig& original) {
    if (!original.have) return {};
    ZtFontBig font = original;
    for (const auto& glyph : punctuation) {
        const int c = glyph.code;
        // These three have real ROM glyphs. Other entries can point to
        // the asterisk or beyond the original mapping despite supported[].
        if ((c == '@' || c == ':' || c == '(') && original.supported[c]) continue;
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 8; ++x)
                font.pix[c][y][x] = (glyph.rows[y] >> (28 - x * 4)) & 0xF;
        font.supported[c] = true;
    }
    return font;
}

namespace {
#include "menu_glyphs.inc"
static_assert(std::size(cyrillic) == 33 && std::size(latin) == 64);

// Keep cartridge character codes out of UI strings. Both alphabets use
// uppercase, like the original Options menu. One cell per UTF-8 character.
int nextLetter(const char*& p) {
    unsigned code = static_cast<unsigned char>(*p++);
    if (code < 128) return code >= 'a' && code <= 'z' ? int(code - 32) : int(code);
    if ((code == 0xd0 || code == 0xd1) && (*p & 0xc0) == 0x80) {
        code = (code & 31) * 64 + (*p++ & 63);
        if (code == 0x401 || code == 0x451) return 128 + 32;
        if (code >= 0x410 && code <= 0x44f) return 128 + (code - 0x410) % 32;
    }
    while ((*p & 0xc0) == 0x80) ++p;
    return '?';
}

ZtFontBig interfaceLatin() {
    ZtFontBig font{};
    font.have = true;
    for (int c = 32; c < 96; ++c) {
        font.supported[c] = true;
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 8; ++x)
                font.pix[c][y][x] = (latin[c-32][y] >> (28-4*x)) & 15;
    }
    return makeMenuFont(font);
}
}

int menuTextWidth(const char* text, int scale) {
    int width = 0;
    while (*text) { nextLetter(text); width += 8 * scale; }
    return width;
}

const ZtFontBig& menuLatinFont() {
    static const ZtFontBig font = interfaceLatin();
    return font;
}

void drawMenuText(FB& fb, int x, int y, const char* text, int scale) {
    const auto& font = menuLatinFont();
    while (*text) {
        int c = nextLetter(text);
        if (c < 128 && !font.supported[c]) c = '?';
        for (int r = 0; r < 16; ++r) for (int k = 0; k < 8; ++k) {
            const int v = c >= 128 ? (cyrillic[c-128][r] >> (28-4*k)) & 15 : font.pix[c][r][k];
            if (!v) continue;
            uint32_t color = v == 8 ? 0xff000000u : v == 14 ? 0xff909090u :
                             v == 13 ? 0xffacacacu : 0xffffffffu;
            fb.rect(x + k*scale, y + r*scale, scale, scale, color);
        }
        x += 8*scale;
    }
}

// The SDL-only launcher uses 8x8 cells, before any ROM is loaded.
void drawLauncherText(FB& fb, int x, int y, const char* text, uint32_t color, int scale) {
    while (*text) {
        const int c = nextLetter(text);
        if (c < 128) drawChar(fb, x, y, char(c), color, scale);
        else {
            const auto& glyph = cyrillic[c-128];
            for (int r = 0; r < 8; ++r) for (int k = 0; k < 8; ++k)
                if (((glyph[2*r] | glyph[2*r+1]) >> (28-4*k)) & 7)
                    fb.rect(x + k*scale, y + r*scale, scale, scale, color);
        }
        x += 8*scale;
    }
}
void drawLauncherTextC(FB& fb, int x, int y, const char* text, uint32_t color, int scale) {
    drawLauncherText(fb, x-menuTextWidth(text, scale)/2, y, text, color, scale);
}
