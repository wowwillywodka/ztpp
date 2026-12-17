#include "select_screen.hpp"

void SelectState::move(int dir, int n) {
    if (n <= 0) return;
    slidePrev = cursor;
    cursor = (cursor + dir + n) % n;
    slideDir = dir;
    slideT = 32;
    slideCredit = 0;
}

void SelectState::tickSlide(Build build, unsigned elapsedMs) {
    if (slideT == 0) return;
    if (usesZtGameplay(build)) {
        slideCredit += elapsedMs * 60;
        slideT = std::max(0, slideT - slideCredit / 1000);
        slideCredit %= 1000;
    } else {
        --slideT;
    }
}

// The selector assets use 3-bit CRAM expanded linearly in GameData. Decode
// those levels exactly, then use the same DAC as the gameplay renderer.
struct SelectPalette {
    int step;
    bool out;

    uint32_t color(uint32_t rgb, bool lineZero) const {
        if (step < 0) return rgb;
        auto channel = [&](int v) {
            const int level = (v * 7 + 127) / 255;
            // 1F934 returns before uploading the final all-matched palette.
            // 1F93A restores line zero alone before the first fade-out step.
            if (out && step == 0 && !lineZero) return MD_DAC[std::min(6, level)];
            return MD_DAC[out ? std::max(0, level - step) : std::min({6, level, step})];
        };
        return 0xff000000u | (channel((rgb >> 16) & 255) << 16) |
               (channel((rgb >> 8) & 255) << 8) | channel(rgb & 255);
    }
};

// Отрисовать ОДНОГО бойца (портрет+статы+био+DECEASED) со сдвигом по Y (native px). K = масштаб. clipT/clipB = границы fb-Y.
static void drawFighterCard(FB& fb, const GameData& gd, int idx, bool isDead, int nyoff, int K, int clipT, int clipB, const SelectPalette& pal) {
    if (idx < 0 || idx >= (int)gd.fighters.size()) return;
    const FighterCard& f = gd.fighters[idx];
    auto putc = [&](int fx, int fy, uint32_t c) { if (fy >= clipT && fy < clipB) fb.put(fx, fy, pal.color(c, false)); };
    // ПОРТРЕТ @ native (8,8) + верт.сдвиг
    const int pw = f.pw > 0 ? f.pw : 128, ph = f.ph > 0 ? f.ph : 96;
    if (!f.portrait.empty())
        for (int y = 0; y < ph * K; ++y) for (int x = 0; x < pw * K; ++x)
            if (int fy = (8 + nyoff) * K + y; fy >= clipT && fy < clipB)
                fb.put(8 * K + x, fy, pal.color(f.portrait[(size_t)(y / K) * pw + (x / K)], true));
    // СТАТЫ + БИО фирменным шрифтом
    auto T = [&](int nx, int ny, const std::string& s) {
        if (!gd.selFont.have) {           // билд без SelFont (ZTU): фолбэк 8×8 UI-шрифтом с тем же клипом
            int px = nx * K, base = (ny + nyoff + 4) * K;
            for (char chc : s) { unsigned char uc = (unsigned char)chc; if (uc < 32 || uc > 127) uc = '?';
                const uint8_t* g8 = FONT8X8[uc - 32];
                for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) if (g8[r] & (1 << c))
                    for (int sy = 0; sy < K; ++sy) for (int sx = 0; sx < K; ++sx)
                        putc(px + c * K + sx, base + r * K + sy, 0xFF20386Cu);
                px += 8 * K; }
            return;
        }
        int px = nx * K, base = (ny + nyoff) * K;
        for (char chc : s) { int e = (unsigned char)chc - 0x20;
            if (e >= 0 && e < 96) { const uint32_t* g = gd.selFont.glyph[e];
                for (int r = 0; r < 16; ++r) for (int c = 0; c < 8; ++c) { uint32_t col = g[r * 8 + c]; if (!(col >> 24)) continue;
                    for (int sy = 0; sy < K; ++sy) for (int sx = 0; sx < K; ++sx) putc(px + c * K + sx, base + r * K + sy, col); } }
            px += 8 * K; }
    };
    T(144,  8, f.name);   T(144, 24, f.code);  T(144, 40, f.cls);
    T(144, 56, f.height); T(144, 72, f.weight); T(144, 88, f.dob);
    for (int b = 0; b < 6; ++b) if (!f.bio[b].empty()) T(8, 104 + b * 16, f.bio[b]);
    if (usesZtGameplay(gd.build) && nyoff != 0) {
        // CharacterMenuDivider at $EE00/$FE00: row 28 of each 32-tile page.
        static const std::string divider(40, '-');
        T(0, 224, divider);
    }
    // DECEASED-панель поверх (ZT c6a16, native-позиция bbox + верт.сдвиг)
    if (isDead && !gd.deceasedGfx.empty() && gd.deceasedW > 0) {
        int bx = gd.deceasedX, by = gd.deceasedY + nyoff;
        for (int y = 0; y < gd.deceasedH; ++y) for (int x = 0; x < gd.deceasedW; ++x) {
            uint32_t c = gd.deceasedGfx[(size_t)y * gd.deceasedW + x]; if (!(c >> 24)) continue;
            for (int sy = 0; sy < K; ++sy) for (int sx = 0; sx < K; ++sx) putc((bx + x) * K + sx, (by + y) * K + sy, c);
        }
    }
    // СПРАЙТЫ (ZT: часть страницы бойца — СКРОЛЛЯТСЯ вместе с ним через nyoff): стрелка↑ @(288,39), push @(284,91), стрелка↓ @(288,143).
    auto spr = [&](const std::vector<uint32_t>& s, int w, int h, int nx, int ny, bool vf) {
        if (s.empty()) return;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            uint32_t c = s[(size_t)(vf ? (h - 1 - y) : y) * w + x]; if (!(c >> 24)) continue;
            for (int sy = 0; sy < K; ++sy) for (int sx = 0; sx < K; ++sx) putc((nx + x) * K + sx, (ny + nyoff + y) * K + sy, c);
        }
    };
    spr(gd.selArrow, 24, 32, 288, 39,  false);
    spr(gd.selPush,  32, 32, 284, 91,  false);
    spr(gd.selArrow, 24, 32, 288, 143, true);
}

// ── РЕНДЕР экрана выбора: ТОЧНЫЙ layout оригинала + вертик.слайд + спрайты (стрелки/push-start) + белый фон. ──
void drawSelectScreen(FB& fb, const GameData& gd, const SelectState& st, int step, bool out) {
    const SelectPalette pal{usesZtGameplay(gd.build) ? step : -1, out};
    const uint32_t backdrop = pal.color(gd.selBg, true);
    const int K = 2;                                                     // native 320×224 → fb 640×448
    // ФОН = backdrop CRAM[0] (светло-серый, как оригинал; НЕ чёрный).
    for (int y = 0; y < 224 * K; ++y) for (int x = 0; x < FBW; ++x) fb.px[(size_t)y * FBW + x] = backdrop;
    for (int y = 224 * K; y < FBH; ++y) for (int x = 0; x < FBW; ++x) fb.px[(size_t)y * FBW + x] = 0xFF000000u;
    if (gd.fighters.empty()) { drawSelText(fb, gd.selFont, 90, 100, "NO FIGHTER DATA", K); return; }
    const int pageHeight = usesZtGameplay(gd.build) ? 256 : 224;
    if (st.slideT > 0) {
        int off = (32 - st.slideT) * pageHeight / 32;
        int newFrom = st.slideDir > 0 ? pageHeight - off : -pageHeight + off;
        int oldTo   = st.slideDir > 0 ? -off : off;
        drawFighterCard(fb, gd, st.slidePrev, st.dead[st.slidePrev], oldTo,   K, 0, 224 * K, pal);
        drawFighterCard(fb, gd, st.cursor,    st.dead[st.cursor],    newFrom, K, 0, 224 * K, pal);
    } else {
        drawFighterCard(fb, gd, st.cursor, st.dead[st.cursor], 0, K, 0, 224 * K, pal);
    }
}
