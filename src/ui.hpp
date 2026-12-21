#pragma once
// Экранное меню настроек (ESC) с кликабельными мышью элементами + сохранение/загрузка в файл.
// Подключается ПОСЛЕ объявления FB в main.cpp (использует FB).
#include "game_view.hpp"
#include "framebuffer.hpp"   // FB (меню/текст рисуются в framebuffer)
#include "font8x8.hpp"
#include "tuning.hpp"     // playerPhysics/gameDistOctagonal — тумблеры reference-точности (меню)
#include "keybind.hpp"   // переназначаемые клавиши (страница CONTROLS)
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <fstream>
#include <string>

// ---- Настройки ПРЕЗЕНТАЦИИ (вариант A: внутренний рендер фикс., меняем только финальный блит в окно) ----
// Stored as aspect_mode in game profiles. Append new formats without renumbering existing ones.
enum PresentationAspect { AspectCRT, AspectSquare, AspectStretch, Aspect16x10, Aspect16x9, AspectCount };
//   filter: false = nearest (чёткие пиксели), true = linear (сглаживание). fullscreen — borderless desktop.
bool selectGameView(const char* option);
GameView& gameView();
void cycleGameView(int direction);
const char* gameViewName();
const gameview::Style& gameViewStyle();
bool selectShading(const char* option);
bool selectGradient(const char* option);
void cycleShading(int direction);
void cycleGradient(int direction);
inline int&  presentAspect()     { static int a = 0; return a; }
inline bool& presentLinear()     { static bool l = false; return l; }
inline bool& presentFullscreen() { static bool f = false; return f; }
const char* presentAspectName();
void cycleAspect(int direction);
// Карта: показывать cell ID (hex-код клетки) поверх значков. Переключается в настройках.
inline bool& mapShowIds() { static bool s = false; return s; }
// TAB-карта: false = МЕНЮ ПАУЗЫ (хедер здание/этаж + SECURED, как ориг.); true = плоская FULL MAP. Тумблер настроек.
inline bool& pauseFullMap() { static bool s = false; return s; }
// BZT June: открывать автоматическую карту целиком с начала эпизода.  Настройка
// сохранена в профиле, но используется только June-веткой карты/радара.
inline bool& bztRevealAllMaps() { static bool s = false; return s; }
inline constexpr int uiScale() { return 1; }

// ---- Текст битмап-шрифтом 8x8 ----
// Настоящий ZT-шрифт (Letters), ставится из main после загрузки GameData. Если у символа есть
// ZT-глиф — рисуем им (заглавные/цифры/.-:?), иначе fallback на public-domain FONT8X8.
inline const ZtFont* g_uiFont = nullptr;

inline void drawChar(FB& fb, int x, int y, char ch, uint32_t col, int sc) {
    unsigned char uc = (unsigned char)ch;
    const uint8_t* g = nullptr;
    if (g_uiFont && g_uiFont->have) {
        unsigned char up = (uc >= 'a' && uc <= 'z') ? (unsigned char)(uc - 32) : uc;  // ZT = заглавные
        if (up < 128 && g_uiFont->supported[up]) g = g_uiFont->glyph[up];
    }
    if (!g) {                                   // fallback: public-domain 8×8
        if (uc < 32 || uc > 127) uc = '?';
        g = FONT8X8[(int)uc - 32];
    }
    for (int ry = 0; ry < 8; ++ry)
        for (int rx = 0; rx < 8; ++rx)
            if (g[ry] & (1 << rx))
                for (int sy = 0; sy < sc; ++sy)
                    for (int sx = 0; sx < sc; ++sx)
                        fb.put(x + rx * sc + sx, y + ry * sc + sy, col);
}
inline int  textW(const char* s, int sc) { int n = 0; while (s[n]) ++n; return n * 8 * sc; }
inline void drawText(FB& fb, int x, int y, const char* s, uint32_t col, int sc) {
    for (; *s; ++s) { drawChar(fb, x, y, *s, col, sc); x += 8 * sc; }
}
inline void drawTextC(FB& fb, int cx, int y, const char* s, uint32_t col, int sc) {
    drawText(fb, cx - textW(s, sc) / 2, y, s, col, sc);
}
// Рендер строки ПРОИЗВОЛЬНЫМ ZT-шрифтом 8×8 (напр. gd.fontAlt = Font2 для имени уровня на паузе).
inline void drawCharFont(FB& fb, int x, int y, char ch, uint32_t col, int sc, const ZtFont* font) {
    unsigned char uc = (unsigned char)ch; const uint8_t* g = nullptr;
    if (font && font->have) { unsigned char up = (uc >= 'a' && uc <= 'z') ? (unsigned char)(uc - 32) : uc;
                              if (up < 128 && font->supported[up]) g = font->glyph[up]; }
    if (!g) { if (uc < 32 || uc > 127) uc = '?'; g = FONT8X8[(int)uc - 32]; }
    for (int ry = 0; ry < 8; ++ry) for (int rx = 0; rx < 8; ++rx) if (g[ry] & (1 << rx))
        for (int sy = 0; sy < sc; ++sy) for (int sx = 0; sx < sc; ++sx) fb.put(x + rx*sc + sx, y + ry*sc + sy, col);
}
inline void drawTextFontC(FB& fb, int cx, int y, const char* s, uint32_t col, int sc, const ZtFont* font) {
    int n = 0; while (s[n]) ++n; int x = cx - (n * 8 * sc) / 2;
    for (; *s; ++s) { drawCharFont(fb, x, y, *s, col, sc, font); x += 8 * sc; }
}

// ---- Большой шрифт ZT (Font_grph 8×16, ЦВЕТНОЙ со своей палитрой): меню/настройки/сюжет/пауза ----
int menuTextWidth(const char* text, int scale);
void drawMenuText(FB& fb, int x, int y, const char* text, int scale);
void drawLauncherText(FB& fb, int x, int y, const char* text, uint32_t color, int scale);
void drawLauncherTextC(FB& fb, int x, int y, const char* text, uint32_t color, int scale);
ZtFontBig makeMenuFont(const ZtFontBig& original);
const ZtFontBig& menuLatinFont();
inline const ZtFontBig* g_uiFontBig = nullptr;   // ставится из main после загрузки GameData
// ⭐ПАЛИТРА ТЕКСТА ЭКРАНА ОПЦИЙ (ROM CRAM line3 0x1CDAE = gd.pauseTextPal): ESC-меню рисуется ею через palOv.
inline const uint32_t* g_uiOptPal   = nullptr;   // 16 ARGB или nullptr (тогда родная жёлтая палитра Font_grph)
// ⭐СТРЕЛКА-КУРСОР МЕНЮ ОПЦИЙ (оригинальный спрайт 16×8 ARGB @gd.optArrow) или nullptr → векторный треугольник.
inline const uint32_t* g_uiOptArrow = nullptr;
// ⭐КУРСОР-СКОБКА ЭКРАНА ПАРОЛЯ (ROM тайл 0x243, 8×8 ARGB @gd.pwCursor) или nullptr → векторные уголки.
inline const uint32_t* g_pwCursor = nullptr;

inline bool& menuPreGame() { static bool p = false; return p; }   // ⭐OPTIONS открыты ДО геймплея (с титула) → показывать PASSWORD и LOAD GAME

// mono=true → все непрозрачные пиксели глифа красятся в col; palOv → рендер родными ИНДЕКСАМИ глифа через
// ДРУГУЮ CRAM-линию (напр. пауза: глифы 57bc2 несут pal2 → 0x2132, gd.pauseTextPal); иначе родная жёлтая.
inline void drawCharBig(FB& fb, int x, int y, char ch, uint32_t col, int sc, bool mono = false, const uint32_t* palOv = nullptr) {
    unsigned char uc = (unsigned char)ch;
    unsigned char up = (uc >= 'a' && uc <= 'z') ? (unsigned char)(uc - 32) : uc;  // Font_grph = заглавные
    if (!(g_uiFontBig && g_uiFontBig->have) || up >= 128 || !g_uiFontBig->supported[up]) {
        drawChar(fb, x, y, ch, col, sc * 2);    // fallback: public-domain 8×8, ×2 по высоте (col)
        return;
    }
    for (int ry = 0; ry < 16; ++ry)
        for (int rx = 0; rx < 8; ++rx) {
            uint8_t idx = g_uiFontBig->pix[up][ry][rx];
            if (idx == 0) continue;
            uint32_t c = palOv ? palOv[idx] : (mono ? col : g_uiFontBig->pal[idx]);
            for (int sy = 0; sy < sc; ++sy)
                for (int sx = 0; sx < sc; ++sx)
                    fb.put(x + rx * sc + sx, y + ry * sc + sy, c);
        }
}
inline int  textWBig(const char* s, int sc) { int n = 0; while (s[n]) ++n; return n * 8 * sc; }
inline void drawTextBig(FB& fb, int x, int y, const char* s, uint32_t col, int sc, bool mono = false, const uint32_t* palOv = nullptr) {
    for (; *s; ++s) { drawCharBig(fb, x, y, *s, col, sc, mono, palOv); x += 8 * sc; }
}
inline void drawTextBigC(FB& fb, int cx, int y, const char* s, uint32_t col, int sc, bool mono = false, const uint32_t* palOv = nullptr) {
    drawTextBig(fb, cx - textWBig(s, sc) / 2, y, s, col, sc, mono, palOv);
}
// ⭐СТРЕЛКА-КУРСОР меню: аутентичный спрайт ОПЦИЙ 16×8 «────►» если декодирован, иначе жёлтая стрелка вправо.
inline void drawMenuArrow(FB& fb, int x, int y, int sc) {
    if (g_uiOptArrow) {
        for (int ry = 0; ry < 8; ++ry)
            for (int rx = 0; rx < 16; ++rx) {
                uint32_t c = g_uiOptArrow[ry * 16 + rx];
                if (!(c >> 24)) continue;                                 // прозрачный пиксель глифа
                for (int sy = 0; sy < sc; ++sy)
                    for (int sx = 0; sx < sc; ++sx)
                        fb.put(x + rx * sc + sx, y + ry * sc + sy, c);
            }
    } else {                                                             // фолбэк (ZTU/др.): «──►» вправо
        for (int ry = 3; ry <= 4; ++ry)                                  // древко
            for (int rx = 0; rx < 11; ++rx)
                for (int sy = 0; sy < sc; ++sy) for (int sx = 0; sx < sc; ++sx)
                    fb.put(x + rx * sc + sx, y + ry * sc + sy, 0xFFF0D040u);
        for (int ry = 0; ry < 8; ++ry) {                                 // остриё
            int hw = (ry < 4 ? ry : 7 - ry);
            for (int rx = 11 - hw; rx <= 11 + hw && rx < 16; ++rx)
                for (int sy = 0; sy < sc; ++sy) for (int sx = 0; sx < sc; ++sx)
                    fb.put(x + rx * sc + sx, y + ry * sc + sy, 0xFFF0D040u);
        }
    }
}

// ---- Примитивы ----
struct Rect { int x, y, w, h; bool has(int mx, int my) const { return mx >= x && mx < x + w && my >= y && my < y + h; } };

inline void fbDim(FB& fb, int pct) {                 // затемнить весь экран (pct% яркости)
    for (auto& p : fb.px) {
        uint32_t c = p;
        uint32_t r = ((c >> 16) & 0xFF) * pct / 100;
        uint32_t g = ((c >> 8)  & 0xFF) * pct / 100;
        uint32_t b = ( c        & 0xFF) * pct / 100;
        p = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
}
// ⭐ROM-ФЕЙДЫ (ZT 1f870 in / 1f93a out): каждый канал CRAM ползёт СТУПЕНЯМИ по 1 из 8 уровней за шаг.
// t = 0..7: in → канал' = min(c3, t) (из чёрного к цели); out → канал' = max(0, c3 − t) (тёмные гаснут первыми).
inline const int MD_DAC[8] = { 0, 52, 87, 116, 144, 172, 206, 255 };
inline void fbFadeInMD(FB& fb, int t) {
    if (t >= 7) return; if (t < 0) t = 0;
    for (auto& p : fb.px) {
        int r = ((p>>16)&0xFF)*7/255, g = ((p>>8)&0xFF)*7/255, b = (p&0xFF)*7/255;
        if (r > t) r = t; if (g > t) g = t; if (b > t) b = t;
        p = 0xFF000000u | ((uint32_t)MD_DAC[r]<<16) | ((uint32_t)MD_DAC[g]<<8) | (uint32_t)MD_DAC[b];
    }
}
inline void fbFadeOutMD(FB& fb, int t) {
    if (t <= 0) return; if (t > 7) t = 7;
    for (auto& p : fb.px) {
        int r = ((p>>16)&0xFF)*7/255 - t, g = ((p>>8)&0xFF)*7/255 - t, b = (p&0xFF)*7/255 - t;
        if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0;
        p = 0xFF000000u | ((uint32_t)MD_DAC[r]<<16) | ((uint32_t)MD_DAC[g]<<8) | (uint32_t)MD_DAC[b];
    }
}

void fbFadeGameplayIn(FB& fb, int vblank, bool expanded);

// BZT June $54078: one component changes by one Mega Drive colour step (2 in
// CRAM) every other VBlank; components rotate 1,2,0.  Once no component changes,
// its caller $1C88/$1C10 waits another 0x14 such updates before returning.
inline constexpr int JUNE_PALETTE_FADE_UPDATES = 3 * 7 + 0x14;
inline constexpr int JUNE_PALETTE_FADE_VBLANKS = 2 * JUNE_PALETTE_FADE_UPDATES;
inline void fbFadeJunePaletteMD(FB& fb, int vblank, bool out) {
    const int updates = std::min(JUNE_PALETTE_FADE_UPDATES, vblank / 2);
    const int phase0 = updates / 3;
    const int phase1 = (updates + 2) / 3;
    const int phase2 = (updates + 1) / 3;
    // After all seven 3-bit steps, the final scene palette is already in CRAM.
    if (!out && phase0 >= 7 && phase1 >= 7 && phase2 >= 7) return;
    if (out && updates == 0) return;
    for (auto& p : fb.px) {
        int c[3] = {
            (int)(((p >> 16) & 0xFF) * 7 / 255),
            (int)(((p >> 8)  & 0xFF) * 7 / 255),
            (int)((p & 0xFF) * 7 / 255),
        };
        const int step[3] = { phase0, phase1, phase2 };
        for (int i = 0; i < 3; ++i)
            c[i] = out ? std::max(0, c[i] - step[i]) : std::min(c[i], step[i]);
        p = 0xFF000000u | ((uint32_t)MD_DAC[c[0]] << 16) |
            ((uint32_t)MD_DAC[c[1]] << 8) | (uint32_t)MD_DAC[c[2]];
    }
}
inline void fbBox(FB& fb, const Rect& r, uint32_t fill, uint32_t border) {
    fb.rect(r.x, r.y, r.w, r.h, fill);
    for (int i = 0; i < r.w; ++i) { fb.put(r.x + i, r.y, border); fb.put(r.x + i, r.y + r.h - 1, border); }
    for (int i = 0; i < r.h; ++i) { fb.put(r.x, r.y + i, border); fb.put(r.x + r.w - 1, r.y + i, border); }
}

// Port menus share the 320x224 presentation area with the original screens.
inline int& menuMode() { static int m = 0; return m; }       // 0=корень, 1=OPTIONS, 2=DEBUG, 3=SAVE, 4=LOAD, 5=ABOUT
namespace menu {
    const int CUSTOM_PAGE = 5;
    const int PAD_PAGE = 4;
    const int NPAGE_OPT = PAD_PAGE + 1;
    const int NPAGE_DBG = 2;                                 // DEBUG: 2 страницы тумблеров/ползунков
    const int CTRL_PAGE = 3;                                 // страница переназначения клавиш (в OPTIONS)
    const int NROOT = 8;                                     // пунктов в корне (+ABOUT 2026-07-22)
    inline constexpr int K() { return uiScale(); }
    // ⭐ЕДИНЫЙ РЕГИОН ПРЕЗЕНТАЦИИ: все экраны (игра/пауза/меню) живут в 640×448 (=320×224×2) по центру fb —
    // «скукоженность» (меню-квадрат 640×640 против игры 640×448 при 4:3-блите) устранена.
    inline int OY() { return (FBH - 448 * K()) / 2; }        // верх региона (96·K)
    inline int RY(int y) { return OY() + y * K(); }          // y в 448-пространстве → fb
    Rect bar(int slot);
    Rect audioTog(int index);
}

enum MenuAction {
    MA_NONE = 0,
    MA_MV_DEC, MA_MV_INC, MA_MV_BAR,     // 1..3  скорость движения
    MA_TN_DEC, MA_TN_INC, MA_TN_BAR,     // 4..6  скорость поворота
    MA_ST_DEC, MA_ST_INC, MA_ST_BAR,     // 7..9  растяжка
    MA_FL_DEC, MA_FL_INC, MA_FL_BAR,     // 10..12 лимит кадров
    MA_ES_DEC, MA_ES_INC, MA_ES_BAR,     // 13..15 СКОРОСТЬ ВРАГОВ
    MA_WA_DEC, MA_WA_INC, MA_WA_BAR,     // замедление анимации стен
    MA_MS_DEC, MA_MS_INC, MA_MS_BAR,     // чувствительность мыши
    MA_REND, MA_NOCLIP, MA_REFERENCE, MA_ENEMIES, MA_MAP, MA_MAPIDS, MA_PAUSEFULLMAP, MA_BZT_REVEALMAP,
    MA_ASPECT, MA_FILTER, MA_FULLSCREEN,                 // видео: аспект / фильтр / фуллскрин
    MA_PHYSICS, MA_GAMEDIST, MA_INVUNLIM, MA_SND,        // СТР.4 точность: физика / дистанция / инвентарь / звук вкл-выкл
    MA_SV_DEC, MA_SV_INC, MA_SV_BAR,                     // громкость звука
    MA_PCM_VOL_DEC, MA_PCM_VOL_INC, MA_PCM_VOL_BAR,
    MA_ET_DEC, MA_ET_INC, MA_ET_BAR,                     // масштаб тик-таймеров врагов (enemyTimerScale)
    MA_VOICE,
    MA_MUSIC, MA_PCM_MUSIC, MA_SOUND_HARDWARE,                                            // музыка вкл/выкл (заставки/лифт)
    MA_PAGE, MA_PREV_PAGE, MA_PREV_ASPECT, MA_SAVE, MA_QUIT, MA_RESUME,
    MA_NEWGAME, MA_OPTIONS, MA_DEBUG, MA_BACK,           // ⭐корневое ESC-меню / возврат из подменю
    MA_SAVEGAME, MA_LOADGAME,                            // ⭐корень: открыть меню слотов SAVE/LOAD
    MA_CAMERA_INTERP, MA_SB_DEC, MA_SB_INC, MA_SB_BAR,   // camera interpolation and simulation rate
    MA_LANGUAGE, MA_MEGA_SCALING, MA_ENEMY_COUNT, MA_VIEW, MA_PREV_VIEW,
    MA_SHADING, MA_PREV_SHADING, MA_GRADIENT, MA_PREV_GRADIENT,
    MA_CUSTOM, MA_CUSTOM_BACK,
    MA_INTRES,                                           // ⭐эксперимент: внутр. разрешение вида (SSAA 1..4)
    MA_PASSWORD,                                         // ⭐корень ESC: открыть экран ввода пароля (ROM 58054)
    MA_ABOUT,                                            // ⭐корень ESC: экран ABOUT (версия/инфо о порте)
    MA_SLOT = 240,                                       // MA_SLOT + слот (0..5) в меню SAVE/LOAD
    MA_PRESET = 200,      // CONTROLS: MA_PRESET + preset (0..3) — выбор пресета управления
    MA_KEYBIND = 220      // CONTROLS: MA_KEYBIND + action (0..GA_COUNT-1) — клик по кнопке-клавише действия
};

namespace menu {
    // All keyboard and mouse input resolves to the same actions.
    bool hover(int x, int y, int page, bool bzt);
    void move(int direction, int page, bool bzt);
    MenuAction activate(int direction, int page, bool bzt);
    void resetCursor();
}
namespace menu::editor {
    void open();
    void move(int direction);
    void page(int direction);
    MenuAction change(int direction,int multiplier=1);
    MenuAction mouse(int x,int y,bool click);
    void draw(FB&, const char* status);
}
MenuAction menuHit(int mx, int my, int page, bool bztBuild, double& frac);

void drawMenu(FB& fb, double mv, double tn, int fps, double espd, int page, bool noclip, bool enemiesOn, bool bztBuild, const char* status);   // ui.cpp

// ---- Настройки: файл key=value ----
void saveSettings(const char* path, double mv, double tn, double st, int fps, double es, bool fa, bool nc, bool ref, bool en, bool gm);   // ui.cpp
bool loadSettings(const char* path, double& mv, double& tn, double& st, int& fps, double& es, bool& fa, bool& nc, bool& ref, bool& en, bool& gm);   // ui.cpp
