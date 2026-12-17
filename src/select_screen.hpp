// select_screen.hpp — ЭКРАН ВЫБОРА БОЙЦА (PLANET DEFENSE CORPS), ТОЧНО как оригинал ZT.
// Референс: MAME-дамп VRAM (plane B @0xE000 = портрет+текст, plane A @0xC000 = DECEASED-панель для мёртвого).
// Layout из VRAM-адресов ZT (sub_0c6934/c69b8): портрет @(8,8) 128×96; статы шрифтом 8×16 @x144 (имя/код/класс/рост/вес/дата,
// шаг 16px); био 6 строк @x8 снизу (y104+). ВСЁ в native 320×224; fb reference = ×2 (640×448). Шрифт — фирменный ZtFontBig 8×16.
#pragma once
#include "rom/gamedata.hpp"
#include "ui.hpp"

struct SelectState {
    int  cursor = 0;             // текущий боец 0..4 (ZT $FF1030)
    bool dead[5] = { false, false, false, false, false };  // DECEASED (порт: true=мёртв; ZT $FF28EC 0=мёртв)
    int  slideT = 0;             // таймер слайд-перехода (ZT c683c/c6896: 0x20=32 кадра, скролл +8/кадр)
    int  slideCredit = 0;        // остаток при пересчёте миллисекунд в кадры развёртки
    int  slideDir = 0;           // +1 к следующей карточке, -1 к предыдущей
    int  slidePrev = 0;          // индекс уезжающего бойца
    bool allDead() const { for (bool d : dead) if (!d) return false; return true; }
    void move(int dir, int n);
    void tickSlide(Build build, unsigned elapsedMs);
};

// ── Beyond Zero Tolerance June ────────────────────────────────────────────
// 055682 and 064958 use their own VDP resources.  GameData keeps the decoded
// Plane-A/Plane-B result, so this renderer deliberately does no layout, text,
// colouring or framing of its own.
inline void drawJunePage(FB& fb, const std::vector<uint32_t>& page, int nativeY) {
    constexpr int K = 2, PAGE_W = 320, PAGE_H = 256, VISIBLE_H = 224;
    if (page.size() != (size_t)PAGE_W * PAGE_H) return;
    for (int y = 0; y < PAGE_H; ++y) {
        const int dy = (y + nativeY) * K;
        if (dy < 0 || dy >= VISIBLE_H * K) continue;
        for (int x = 0; x < PAGE_W; ++x) {
            const uint32_t c = page[(size_t)y * PAGE_W + x];
            fb.put(x * K, dy, c); fb.put(x * K + 1, dy, c);
            fb.put(x * K, dy + 1, c); fb.put(x * K + 1, dy + 1, c);
        }
    }
}

inline const std::vector<uint32_t>& juneSelectPage(const GameData& gd, int idx, bool dead) {
    static const std::vector<uint32_t> empty;
    const auto& pages = dead ? gd.juneSelectDeadPages : gd.juneSelectPages;
    return (idx >= 0 && idx < (int)pages.size()) ? pages[(size_t)idx] : empty;
}

inline void drawJuneSelectScreen(FB& fb, const GameData& gd, const SelectState& st) {
    constexpr int PAGE = 256;
    fb.clear(0xFF000000u);
    if (st.slideT > 0) {
        // 64D34/64D8E wait for VBlank *before* writing the next VSRAM word.
        // The just-written scroll therefore becomes visible on the following
        // scanout.  The main loop decrements slideT before calling us, so the
        // visible page is one 8-pixel VBlank behind that counter.
        const int off = (31 - st.slideT) * 8;       // 0,8,...,240 across the 32 VBlanks
        const int oldY = st.slideDir > 0 ? -off : off;
        const int newY = st.slideDir > 0 ? PAGE - off : -PAGE + off;
        drawJunePage(fb, juneSelectPage(gd, st.slidePrev, st.dead[st.slidePrev]), oldY);
        drawJunePage(fb, juneSelectPage(gd, st.cursor, st.dead[st.cursor]), newY);
    } else {
        drawJunePage(fb, juneSelectPage(gd, st.cursor, st.dead[st.cursor]), 0);
    }
}

inline void drawJuneTitleScreen(FB& fb, const GameData& gd, bool menuOn, int selection) {
    fb.clear(0xFF000000u);
    const auto& page = menuOn && !gd.juneTitleMenu.empty() ? gd.juneTitleMenu : gd.juneTitleBg;
    if (page.size() != 320u * 224u) return;
    for (int y = 0; y < 224; ++y) for (int x = 0; x < 320; ++x) {
        const uint32_t c = page[(size_t)y * 320 + x];
        fb.put(x * 2, y * 2, c); fb.put(x * 2 + 1, y * 2, c);
        fb.put(x * 2, y * 2 + 1, c); fb.put(x * 2 + 1, y * 2 + 1, c);
    }
    // 5576E: the ROM's 16x8 SAT cursor is placed at native (168, 116/132).
    if (menuOn && gd.juneTitleCursor.size() == 16u * 8u) {
        const int cx = 168, cy = 116 + (selection & 1) * 16;
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 16; ++x) {
            const uint32_t c = gd.juneTitleCursor[(size_t)y * 16 + x];
            if ((c >> 24) == 0) continue;
            fb.put((cx + x) * 2, (cy + y) * 2, c); fb.put((cx + x) * 2 + 1, (cy + y) * 2, c);
            fb.put((cx + x) * 2, (cy + y) * 2 + 1, c); fb.put((cx + x) * 2 + 1, (cy + y) * 2 + 1, c);
        }
    }
}

inline void drawJuneOptionsText(FB& fb, const GameData& gd, int nx, int ny, const char* text) {
    if (gd.juneOptionsGlyphs.size() != (size_t)96 * 8 * 16) return;
    for (int i = 0; text[i]; ++i) {
        const int glyph = (unsigned char)text[i] - 0x20;
        if (glyph < 0 || glyph >= 96) continue;
        const uint32_t* pixels = &gd.juneOptionsGlyphs[(size_t)glyph * 128];
        for (int y = 0; y < 16; ++y) for (int x = 0; x < 8; ++x) {
            const uint32_t c = pixels[y * 8 + x];
            if (!(c >> 24)) continue;
            const int dx = (nx + i * 8 + x) * 2, dy = (ny + y) * 2;
            fb.put(dx, dy, c); fb.put(dx + 1, dy, c);
            fb.put(dx, dy + 1, c); fb.put(dx + 1, dy + 1, c);
        }
    }
}

inline void drawJuneOptionsScreen(FB& fb, const GameData& gd, int selection,
                                  bool twoPlayers, bool music, bool voice, int soundTest) {
    fb.clear(0xFF000000u);
    if (gd.juneOptionsBg.size() != 320u * 224u) return;
    for (int y = 0; y < 224; ++y) for (int x = 0; x < 320; ++x) {
        const uint32_t c = gd.juneOptionsBg[(size_t)y * 320 + x];
        fb.put(x * 2, y * 2, c); fb.put(x * 2 + 1, y * 2, c);
        fb.put(x * 2, y * 2 + 1, c); fb.put(x * 2 + 1, y * 2 + 1, c);
    }
    // A90F4 writes the power-on RAM values; A91B8 later overwrites precisely
    // these same destinations.  Values below therefore use the original
    // 64FAA glyph images, not a port UI font.
    drawJuneOptionsText(fb, gd, 160, 48, "_________");
    drawJuneOptionsText(fb, gd, 152, 64, twoPlayers ? "Two (via Cable)" : "One");
    drawJuneOptionsText(fb, gd, 136, 80, music ? "On " : "Off");
    drawJuneOptionsText(fb, gd, 136, 96, voice ? "On " : "Off");
    char hex[3]; static constexpr char digits[] = "0123456789ABCDEF";
    const int id = soundTest & 0xFF;
    hex[0] = digits[id >> 4]; hex[1] = digits[id & 15]; hex[2] = 0;
    drawJuneOptionsText(fb, gd, 176, 112, hex);

    if (gd.juneOptionsCursor.size() == 16u * 8u) {
        selection = selection < 0 ? 0 : (selection > 5 ? 5 : selection);
        const int cx = 56, cy = selection == 5 ? 148 : 52 + selection * 16;
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 16; ++x) {
            const uint32_t c = gd.juneOptionsCursor[(size_t)y * 16 + x];
            if (!(c >> 24)) continue;
            fb.put((cx + x) * 2, (cy + y) * 2, c); fb.put((cx + x) * 2 + 1, (cy + y) * 2, c);
            fb.put((cx + x) * 2, (cy + y) * 2 + 1, c); fb.put((cx + x) * 2 + 1, (cy + y) * 2 + 1, c);
        }
    }
}

// The 696EE handlers scroll Plane A while Plane B stays fixed.  planeStage is
// the number of already emitted 0x25-byte records; scroll is the exact 1C3FE
// VSRAM value (the typewriter counter, not a port-side animation).
// 68FC8 shifts Plane A horizontally by $140 in scanlines 0..24 and 201..255.
// That hides the first, top-side pass of a record before its wrapped copy
// enters the visible picture from below.
inline void drawJuneTypewriterScreen(FB& fb, const JuneTypewriterScreen& screen,
                                     int planeStage, int scroll) {
    fb.clear(0xFF000000u);
    if (screen.background.size() != 320u * 224u || screen.planeStages.empty()) return;
    int s = planeStage;
    if (s < 0) s = 0;
    if (s >= (int)screen.planeStages.size()) s = (int)screen.planeStages.size() - 1;
    const auto& plane = screen.planeStages[(size_t)s];
    if (plane.size() != 320u * 512u) return;
    scroll &= 0x1FF;
    for (int y = 0; y < 224; ++y) for (int x = 0; x < 320; ++x) {
        uint32_t c = screen.background[(size_t)y * 320 + x];
        // Plane A was cleared before 696EE, so the $140 horizontal shift
        // selects an empty part of its 128-cell map in these two bands.
        if (y > 0x18 && y <= 0xC8) {
            const uint32_t a = plane[(size_t)((y + scroll) & 0x1FF) * 320 + x];
            if (a >> 24) c = a;
        }
        fb.put(x * 2, y * 2, c); fb.put(x * 2 + 1, y * 2, c);
        fb.put(x * 2, y * 2 + 1, c); fb.put(x * 2 + 1, y * 2 + 1, c);
    }
}

inline void drawJuneGameOverScreen(FB& fb, const GameData& gd, int episode,
                                   int planeStage, int scroll = 0) {
    if (episode < 0 || episode >= (int)gd.juneGameOver.size()) { fb.clear(0xFF000000u); return; }
    drawJuneTypewriterScreen(fb, gd.juneGameOver[(size_t)episode], planeStage, scroll);
}

// Текст фирменным шрифтом экрана выбора (8×16, родная сине-белая палитра). Позиции в native, масштаб K.
// Билды без вскрытого SelFont (ZTU): фолбэк на 8×8-шрифт UI (тёмно-синий, по центру строки 8×16).
inline void drawSelText(FB& fb, const SelFont& fnt, int nx, int ny, const std::string& s, int K) {
    if (!fnt.have) { drawText(fb, nx * K, ny * K + 4 * K, s.c_str(), 0xFF20386Cu, K); return; }
    int px = nx * K;
    for (char chc : s) {
        int e = (unsigned char)chc - 0x20;
        if (e >= 0 && e < 96) {
            const uint32_t* g = fnt.glyph[e];
            for (int r = 0; r < 16; ++r) for (int c = 0; c < 8; ++c) {
                uint32_t col = g[r * 8 + c]; if (!(col >> 24)) continue;
                for (int sy = 0; sy < K; ++sy) for (int sx = 0; sx < K; ++sx)
                    fb.put(px + c * K + sx, ny * K + r * K + sy, col);
            }
        }
        px += 8 * K;
    }
}

void drawSelectScreen(FB& fb, const GameData& gd, const SelectState& state, int step = 6, bool out = false);
