#pragma once
// SDL launcher and native launcher dispatch.
#include "launcher_data.hpp"
#include "version.hpp"   // версия в заголовке лаунчера
#include "app_icon.hpp"  // иконка окна + лого в шапке
#include "framebuffer.hpp"      // FB + FBW/FBH (SDL-фолбэк рисует в фреймбуфер)
#include "ui.hpp"               // drawText/drawTextC (до загрузки ROM — public-domain FONT8X8)

namespace launcher {

// ---- Геометрия SDL-списка (VIS_ROWS — в launcher_data.hpp, нужен makeState/clampScroll) ----
inline constexpr Rect languageBox{252, 486, 136, 14};
inline constexpr Rect hackBox{466, 8, 166, 40};
inline constexpr int LNC_W = 640, LNC_H = 530;
inline constexpr int LIST_X = 16, LIST_Y = 72, LIST_W = 608, ROW_H = 34;

inline std::string truncLeft(const std::string& s, size_t n) {  // хвост пути виднее начала
    return s.size() <= n ? s : "..." + s.substr(s.size() - (n - 3));
}
inline std::string truncRight(const std::string& s, size_t n) {
    return s.size() <= n ? s : s.substr(0, n - 1) + "~";
}

AudioSettings* selectedAudio(const State& st, AudioProfiles& profiles);
void drawAudio(FB& fb, const AudioSettings& audio);
bool audioClick(AudioSettings& audio, int x, int y);
void audioKey(AudioSettings& audio, SDL_Scancode key);

inline void drawLauncher(FB& fb, const State& st, AudioProfiles& profiles) {
    const uint32_t BG = 0xFF0C0C10, PANEL = 0xFF15151C, SELBG = 0xFF20301E, ACCENT = 0xFF6CD86C,
                   WHITE = 0xFFE8E8E8, GREY = 0xFF8A8A92, DGREY = 0xFF55555C, RED = 0xFFE86050,
                   YELLOW = 0xFFE8D06C, GREEN = 0xFF6CD86C;
    fb.clear(BG);
    // Шапка
    fb.rect(0, 0, LNC_W, 56, PANEL);
    fb.rect(0, 56, LNC_W, 2, ACCENT);
    // ⭐ЛОГОТИП (logo_data.hpp, 64×64 → 40×40 nearest) вместо текстового «ZTPP»
    for (int y = 0; y < 40; ++y) for (int x = 0; x < 40; ++x) {
        uint32_t c = ZTPP_ICON64[(y * 64 / 40) * 64 + (x * 64 / 40)];
        if (c >> 24 >= 0x80) fb.put(14 + x, 6 + y, c | 0xFF000000u);
    }
    { char lv[24]; std::snprintf(lv, sizeof lv, "ZTPP V%s", ztppVersion()); drawLauncherText(fb, 60, 30, lv, GREY, 1); }
    drawLauncherText(fb, 168, 16, uiLang::tr("ZERO TOLERANCE PORT"), WHITE, 2);
    drawLauncherText(fb, 168, 38, uiLang::tr("SELECT A ROM TO LAUNCH"), GREY, 1);

    // Панель списка
    fb.rect(LIST_X, LIST_Y, LIST_W, VIS_ROWS * ROW_H, PANEL);
    if (st.entries.empty()) {
        drawLauncherTextC(fb, LNC_W / 2, LIST_Y + 120, uiLang::tr("NO ZERO TOLERANCE ROMS FOUND"), YELLOW, 2);
        drawLauncherTextC(fb, LNC_W / 2, LIST_Y + 150, uiLang::tr("PUT A ROM (.GEN/.BIN/.MD) NEXT TO THE ZTPP BINARY"), GREY, 1);
        drawLauncherTextC(fb, LNC_W / 2, LIST_Y + 164, uiLang::tr("OR DRAG & DROP A ROM FILE INTO THIS WINDOW"), GREY, 1);
    }
    for (int r = 0; r < VIS_ROWS; ++r) {
        int idx = st.scroll + r;
        if (idx >= (int)st.entries.size()) break;
        const Entry& e = st.entries[idx];
        int y = LIST_Y + r * ROW_H;
        if (idx == st.sel) {
            fb.rect(LIST_X, y, LIST_W, ROW_H, SELBG);
            fb.rect(LIST_X, y, 4, ROW_H, ACCENT);
        }
        uint32_t nameCol = DGREY;
        switch (buildTextTone(e)) {
            case TextTone::Green:  nameCol = GREEN;  break;
            case TextTone::Yellow: nameCol = YELLOW; break;
            case TextTone::Red:    nameCol = RED;    break;
            default: if (e.supported()) nameCol = WHITE; break;
        }
        uint32_t infoCol = nameCol;
        drawLauncherText(fb, LIST_X + 12, y + 4, truncRight(e.file, 36).c_str(), nameCol, 2);
        char info[164];
        std::snprintf(info, sizeof(info), uiLang::russian() ? "%-28s %4.1f МБ  %s" : "%-28s %4.1f MB  %s",
                      buildLabel(e), (double)e.size / (1024.0 * 1024.0),
                      launcher::buildStatus(e));
        drawLauncherText(fb, LIST_X + 12, y + 22, info, infoCol, 1);
    }
    // Скроллбар
    if ((int)st.entries.size() > VIS_ROWS) {
        int barH = VIS_ROWS * ROW_H * VIS_ROWS / (int)st.entries.size();
        if (barH < 16) barH = 16;
        int barY = LIST_Y + (VIS_ROWS * ROW_H - barH) * st.scroll
                   / ((int)st.entries.size() - VIS_ROWS);
        fb.rect(LIST_X + LIST_W - 4, LIST_Y, 4, VIS_ROWS * ROW_H, BG);
        fb.rect(LIST_X + LIST_W - 4, barY, 4, barH, DGREY);
    }

    // Детали выбранного
    int dy = LIST_Y + VIS_ROWS * ROW_H + 8;
    if (st.sel >= 0 && st.sel < (int)st.entries.size()) {
        const Entry& e = st.entries[st.sel];
        if (e.needsConsent()) {
            const bool checked = st.checkedHash == e.digest;
            drawLauncherText(fb, hackBox.x + 8, 14, checked ? uiLang::tr("[X] LEVEL HACK") : uiLang::tr("[ ] LEVEL HACK"), YELLOW, 1);
            drawLauncherText(fb, hackBox.x + 8, 32, uiLang::tr("H TO TOGGLE"), GREY, 1);
        }
        char det[192];
        std::snprintf(det, sizeof(det), uiLang::tr("TITLE: %s   SERIAL: %s"),
                      truncRight(e.title, 40).c_str(), e.serial.c_str());
        drawLauncherText(fb, LIST_X, dy, det, GREY, 1);
        drawLauncherText(fb, LIST_X, dy + 12, (uiLang::tr("PATH: ") + truncLeft(e.path, 70)).c_str(), GREY, 1);
    }

    if (auto* values = selectedAudio(st, profiles)) drawAudio(fb, *values);

    // Подвал: подсказки + мигающее сообщение
    fb.rect(0, LNC_H - 34, LNC_W, 34, PANEL);
    drawLauncherTextC(fb, LNC_W/2, LNC_H - 41, uiLang::russian() ? "[L] ENGLISH" : "[L] РУССКИЙ", ACCENT, 1);
    drawLauncherTextC(fb, LNC_W / 2, LNC_H - 28, uiLang::tr("UP/DOWN: SELECT   ENTER: LAUNCH   ESC: QUIT   DRAG & DROP: ADD ROM"), GREY, 1);
    if (st.msgTimer > 0)
        drawLauncherTextC(fb, LNC_W / 2, LNC_H - 14, st.msg.c_str(), RED, 1);
}

// ---- Headless-кадр лаунчера в PPM (для отладки без окна: --launcherdump --dump out.ppm) ----
inline bool dumpFrame(const char* outPath) {
    int ow = FBW, oh = FBH;
    FBW = LNC_W; FBH = LNC_H;
    {
        FB fb;
        State st = makeState("");
        AudioProfiles audio;
        drawLauncher(fb, st, audio);
        FILE* f = std::fopen(outPath, "wb");
        if (!f) { FBW = ow; FBH = oh; std::fprintf(stderr, "launcher: cannot write %s\n", outPath); return false; }
        std::fprintf(f, "P6\n%d %d\n255\n", LNC_W, LNC_H);
        for (int i = 0; i < LNC_W * LNC_H; ++i) {
            uint32_t c = fb.px[(size_t)i];
            uint8_t rgb[3] = { (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c };
            std::fwrite(rgb, 1, 3, f);
        }
        std::fclose(f);
        std::printf("launcher: dumped %s\n", outPath);
    }
    FBW = ow; FBH = oh;
    return true;
}

// ---- SDL-фолбэк окна выбора ROM (не-macOS). Возвращает путь или "" (закрыли/ESC = выход) ----
inline LaunchChoice runSdl(const std::string& preselect, AudioProfiles& audio) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "launcher: SDL_Init failed (%s), falling back to default ROM\n", SDL_GetError());
        return {preselect, {}};   // без видео окна не будет — тихий fallback на автопоиск
    }
    int ow = FBW, oh = FBH;
    FBW = LNC_W; FBH = LNC_H;
    LaunchChoice selected;
    std::string result;
    {
        char lt[64]; std::snprintf(lt, sizeof lt, uiLang::tr("ztpp v%s - select ROM"), ztppVersion());
        SDL_Window* win = SDL_CreateWindow(lt,
            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, LNC_W, LNC_H, SDL_WINDOW_SHOWN);
        ztppApplyWindowIcon(win);       // ⭐иконка ZTPP
        SDL_Renderer* ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED) : nullptr;
        SDL_Texture* tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
                                                   SDL_TEXTUREACCESS_STREAMING, LNC_W, LNC_H) : nullptr;
        if (!tex) {
            std::fprintf(stderr, "launcher: window/renderer failed (%s)\n", SDL_GetError());
            if (ren) SDL_DestroyRenderer(ren);
            if (win) SDL_DestroyWindow(win);
            FBW = ow; FBH = oh;
            return {preselect, {}};
        }
        FB fb;
        State st = makeState(preselect);
        auto toggleLanguage = [&] {
            uiLang::toggle();
            st.msgTimer = 0;
            std::snprintf(lt, sizeof lt, uiLang::tr("ztpp v%s - select ROM"), ztppVersion());
            SDL_SetWindowTitle(win, lt);
        };
        auto toggleHack = [&] {
            if (st.entries.empty()) return;
            const auto& e = st.entries[st.sel];
            if (e.needsConsent()) st.checkedHash = st.checkedHash == e.digest ? "" : e.digest;
            st.msgTimer = 0;
        };
        auto tryLaunch = [&] {
            if (st.entries.empty()) return false;
            const auto& e = st.entries[st.sel];
            if (!e.canPlay(st.checkedHash == e.digest)) {
                st.msg = e.needsConsent() ? uiLang::tr("ENABLE LEVEL HACK FIRST (H)") : uiLang::tr("UNSUPPORTED ROM");
                st.msgTimer = 180;
                return false;
            }
            if (e.needsConsent()) {
                const SDL_MessageBoxButtonData buttons[] = {
                    {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, uiLang::tr("Cancel")},
                    {0, 1, uiLang::tr("Play")}
                };
                const SDL_MessageBoxData dialog{SDL_MESSAGEBOX_WARNING, win,
                    uiLang::tr("Launch this level hack?"), riskWarning(), 2, buttons, nullptr};
                int answer = 0;
                if (SDL_ShowMessageBox(&dialog, &answer) < 0 || answer != 1) return false;
            }
            result = e.path;
            return true;
        };
        bool running = true;
        uint32_t lastClickTicks = 0; int lastClickRow = -1;   // распознавание двойного клика
        while (running) {
            SDL_Event ev;
            while (running && SDL_PollEvent(&ev)) {
                const int oldSelection = st.sel;
                if (ev.type == SDL_QUIT) running = false;
                else if (ev.type == SDL_DROPFILE) {
                    st.checkedHash.clear();
                    addDropped(st, ev.drop.file);
                    SDL_free(ev.drop.file);
                }
                else if (ev.type == SDL_KEYDOWN) {
                    switch (ev.key.keysym.scancode) {       // по scancode (не keysym: раскладка)
                        case SDL_SCANCODE_ESCAPE:   running = false; break;
                        case SDL_SCANCODE_UP:       st.sel--; clampScroll(st); break;
                        case SDL_SCANCODE_DOWN:     st.sel++; clampScroll(st); break;
                        case SDL_SCANCODE_PAGEUP:   st.sel -= VIS_ROWS; clampScroll(st); break;
                        case SDL_SCANCODE_PAGEDOWN: st.sel += VIS_ROWS; clampScroll(st); break;
                        case SDL_SCANCODE_HOME:     st.sel = 0; clampScroll(st); break;
                        case SDL_SCANCODE_END:      st.sel = (int)st.entries.size() - 1; clampScroll(st); break;
                        case SDL_SCANCODE_L: if (!ev.key.repeat) toggleLanguage(); break;
                        case SDL_SCANCODE_H: if (!ev.key.repeat) toggleHack(); break;
                        case SDL_SCANCODE_RETURN:
                        case SDL_SCANCODE_KP_ENTER:
                            if (!ev.key.repeat && tryLaunch()) running = false;
                            break;
                        default:
                            if (auto* values = selectedAudio(st, audio))
                                audioKey(*values, ev.key.keysym.scancode);
                            break;
                    }
                }
                else if (ev.type == SDL_MOUSEWHEEL) {
                    st.scroll -= ev.wheel.y;
                    int maxScroll = (int)st.entries.size() - VIS_ROWS;
                    if (st.scroll > maxScroll) st.scroll = maxScroll;
                    if (st.scroll < 0) st.scroll = 0;
                }
                else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                    int mx = ev.button.x, my = ev.button.y;
                    if (languageBox.has(mx, my)) { toggleLanguage(); continue; }
                    if (hackBox.has(mx, my)) { toggleHack(); continue; }
                    if (auto* values = selectedAudio(st, audio); values && audioClick(*values, mx, my))
                        continue;
                    if (mx >= LIST_X && mx < LIST_X + LIST_W && my >= LIST_Y && my < LIST_Y + VIS_ROWS * ROW_H) {
                        int row = st.scroll + (my - LIST_Y) / ROW_H;
                        if (row < (int)st.entries.size()) {
                            uint32_t now = SDL_GetTicks();
                            bool dbl = (row == lastClickRow && row == st.sel && now - lastClickTicks < 400);
                            st.sel = row; clampScroll(st);
                            if (dbl && tryLaunch()) running = false;
                            lastClickTicks = now; lastClickRow = row;
                        }
                    }
                }
                if (st.sel != oldSelection) {
                    st.checkedHash.clear();
                    st.msgTimer = 0;
                }
            }
            if (st.msgTimer > 0) st.msgTimer--;
            drawLauncher(fb, st, audio);
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), LNC_W * 4);
            SDL_RenderClear(ren);
            SDL_RenderCopy(ren, tex, nullptr, nullptr);
            SDL_RenderPresent(ren);
            SDL_Delay(16);
        }
        selected = selectedRom(st, result);
        SDL_DestroyTexture(tex);
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
    }
    FBW = ow; FBH = oh;   // восстановить размеры игрового буфера
    if (!result.empty()) std::printf("launcher: selected %s\n", result.c_str());
    else                 std::printf("launcher: no ROM selected, exit\n");
    return selected;
}

// ---- Точка входа: выбор реализации окна выбора ROM по платформе (ZTPP_HAS_NATIVE_LAUNCHER
//      ставится в launcher_data.hpp: macOS/Cocoa, Windows/Win32, Linux/GTK при наличии) ----
inline LaunchChoice run(const std::string& preselect, AudioProfiles& audio) {
#ifdef ZTPP_HAS_NATIVE_LAUNCHER
    return runNative(preselect, audio);   // реальные виджеты ОС (как per-platform startup-window eduke32)
#else
    return runSdl(preselect, audio);      // фолбэк: самодельное SDL-окно
#endif
}

} // namespace launcher
