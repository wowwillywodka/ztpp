#undef NDEBUG
#include <cassert>
#include <cstring>
#include "gamedata.hpp"
#include "ui.hpp"

int main(int argc, char** argv) {
    Rom rom;
    GameData gd;
    assert(argc == 2 && rom.load(argv[1]) && loadGameDataFromRom(gd, rom));
    assert(gd.fontBig.have && !makeMenuFont({}).have);
    const auto font = makeMenuFont(gd.fontBig);
    assert(font.have && !std::memcmp(font.pal, gd.fontBig.pal, sizeof(font.pal)));
    constexpr char added[] = "+=<>[]{}#$%&~";
    for (int c = 0; c < 128; ++c) {
        if (c && std::strchr(added, c)) continue;
        assert(font.supported[c] == gd.fontBig.supported[c]);
        assert(!std::memcmp(font.pix[c], gd.fontBig.pix[c], sizeof(font.pix[c])));
    }

    // Hash of the unpacked Imaginary Build tiles in the order above.
    uint32_t hash = 2166136261u;
    for (const char* p = added; *p; ++p) {
        const int c = *p;
        assert(font.supported[c]);
        for (auto& row : font.pix[c])
            for (auto pixel : row) {
                assert(pixel == 0 || pixel == 9 || pixel == 14);
                hash = (hash ^ pixel) * 16777619u;
            }
    }
    assert(hash == 0xe154c498u);

    g_uiFontBig = &font;
    constexpr uint32_t background = 0xff172332;
    FB fb;
    for (int scale : {1, 2, 4}) {
        fb.clear(background);
        const auto* palette = gd.pauseTextPal.c.data();
        drawTextBig(fb, 0, 0, added, 0, scale, false, palette);
        const int width = textWBig(added, scale);
        for (int y = 0; y <= 16 * scale; ++y)
            for (int x = 0; x <= width; ++x) {
                uint32_t expected = background;
                if (y < 16 * scale && x < width) {
                    const int c = added[x / scale / 8];
                    const int index = font.pix[c][y / scale][x / scale % 8];
                    if (index) expected = palette[index];
                }
                assert(fb.px[y * FBW + x] == expected);
            }
    }
    g_uiFontBig = nullptr;
    // The port interface must also work before a ROM has been selected.
    const char* alphabet = "АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ";
    assert(menuTextWidth(alphabet, 2) == 33 * 16);
    assert(menuTextWidth("< Ёж YM2612 >", 1) == 13 * 8);
    fb.clear(background);
    drawMenuText(fb, 0, 0, alphabet, 2);
    for (int i = 0; i < 33; ++i) {
        int white = 0;
        for (int y = 0; y < 32; ++y)
            for (int x = i * 16; x < (i+1) * 16; ++x) {
                const auto color = fb.px[y * FBW + x];
                if (color == background) continue;
                assert((color & 255) == ((color >> 8) & 255) && (color & 255) == ((color >> 16) & 255));
                white += color == 0xffffffffu;
            }
        assert(white > 0);
    }
    const auto upper = fb.px;
    fb.clear(background);
    drawMenuText(fb, 0, 0, "абвгдеёжзийклмнопрстуфхцчшщъыьэюя", 2);
    assert(fb.px == upper);
}
