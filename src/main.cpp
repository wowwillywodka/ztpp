// ztpp — Zero Tolerance C++ port, прототип (Фаза 0–2).
//
// Режимы (TAB): 0 celltype-карта · 1 текстурная карта · 2 атлас банка стен ·
//               3 FPS-вид (рейкастер, вид от 1-го лица по реальной геометрии ZT).
//
// Конвейер (валидирован): ROM -> CRAM-палитра -> 32x32 тайлы (column-major) ->
// ZMAP с ДВОЙНОЙ КОСВЕННОСТЬЮ (cell-ID -> celltype / texorder -> texdef -> тайл).
//
// Управление: 1/2/3 эпизод · TAB режим · G сетка · , / . (или [ ]) — этаж ·
//   FPS:    W/S или ↑/↓ — вперёд/назад · A/D — стрейф · ←/→ — поворот · N — noclip
//   ESC/Q — выход.
//
// Без окна: `ztpp <rom> --dump out.ppm [--ep N] [--floor N] [--mode N]`.

#include "rom.hpp"
#include "zt_random.hpp"
#include "gfx.hpp"
#include "level.hpp"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <cstdint>
#include <fstream>
#include <algorithm>
#include <numeric>

// ROM-адреса ZT-релиза вынесены в gamedata.hpp::loadGameDataFromRom (ЭТАП 0: модель данных).

// ----- Софт-framebuffer ----- вынесен в render/framebuffer.hpp (FB + FBW/FBH/g_view*).
#include "framebuffer.hpp"

#include "raycaster.hpp"
#include "faithful.hpp"
#include "game_view.hpp"
#include "custom_view.hpp"
#include "ui.hpp"          // экранное меню настроек (ESC) + шрифт + сохранение в файл
#include "password.hpp"
#include "select_screen.hpp"
#include "briefing.hpp"      // ⭐заставки/брифинги (скроллящийся текст поверх фона)
#include "train.hpp"         // ⭐поезд метро ZTU (FSM 0xDE8DA: клетки ряда + скрипт-текстуры)
#include "password_entry.hpp" // ⭐экран ввода пароля (сетка ROM 58054 + клавиатура)
#include "title_fx.hpp"
#include "version.hpp"      // ⭐версия порта (ZTPP_VERSION из CMake)
#include "app_icon.hpp"      // ⭐иконка окна/Dock из встроенного логотипа (logo_data.hpp)
#include "sega_intro.hpp"    // ⭐SEGA-заставка: вращающийся логотип (5711e, колоночный скейлер + палитро-цикл)
#include "map_icons.hpp"   // значки клеток карты (16×16, из mdgfx/mapres) — рисуются по типу клетки
#include "map_render.hpp"  // ⭐ассеты пауза-карты ZT (кирпичики/палитра CRAM3/маркер-крестик из VRAM+ROM)
#include "radar_render.hpp"// ⭐ассеты РАДАРА кокпита ZT (тайлы-грид 0x347+/палитра линии3/маркер-«+» 0x351 из геймплей-VRAM)
#include "walls.hpp"       // разрушаемые/секрет-стены (применение очереди разрушения к Level)
#include "weapons.hpp"     // инвентарь / подбор / выбор оружия / отрисовка в руках (после FB + ui)
#include "messages.hpp"    // HUD-сообщения ZT (очередь, нижний-левый угол) — после ui + actors
#include "console.hpp"     // внутриигровая консоль (`): команды give/spawn/god/…, история, автодополнение, логи
#include "launcher.hpp"    // стартовое окно выбора ROM (а-ля rednukem): скан+детекция билдов, drag&drop
#include "profile.hpp"     // контур данных на ROM: настройки/сейвы в profiles/<buildKey>/
#include "sound.hpp"       // PCM-звук эффектов (SDL audio): загрузка сэмплов + микшер + триггеры событий
#include "pcm_music.hpp"
#include "soundtest.hpp"   // Sound Test меню (F2): прокрутка/проигрывание/стоп/подстройка ноты всех звуков

#include "mapview.hpp"   // top-down виды карт (вынесены из main.cpp)

// (см. README: враги — AI/LOS/типы атак в actors.hpp; карта — drawGameMap выше; настройки — ui.hpp)
// ⭐ПЕРФ-СЧЁТЧИКИ (диагностика статтеров, консоль `perfstat`/`perflog`): работа кадра без сна vs бюджет.
static struct { long frames = 0, spikes = 0; double worstMs = 0, worstAudioMs = 0; bool log = false;
                void reset() { frames = spikes = 0; worstMs = worstAudioMs = 0; } } g_perf;

// HUD оружия: имя текущего ствола + боезапас (низ-лево) + HP. Кулаки = "FISTS" без счётчика.
static void drawWeaponHud(FB& fb, const Inventory& inv) {
    char line[64];
    if (inv.current < 0) std::snprintf(line, sizeof(line), "FISTS");
    else                 std::snprintf(line, sizeof(line), "%s  %d", ITEMS[inv.current].name, inv.ammo[inv.current]);
    drawText(fb, 12, FBH - 28, line, 0xFFFFD050u, 2);   // жёлтый, как HUD оружия ZT
    drawText(fb, 12, FBH - 50, "[Z/X] WEAPON", 0xFF80C0FFu, 1);
    const PlayerState& p = player();                     // HP (низ-право): число + цвет по HP (жёлт/оранж/красн, как ZT)
    const int shown = ztReleaseEffects() ? ztHudHealth(p.hp) : p.hp;
    char hp[16]; std::snprintf(hp, sizeof(hp), "HP %d", shown);
    drawText(fb, FBW - 90, FBH - 28, hp, hpColor(shown), 2);
}

static void renderFPStoFB(FB& fb, const GameData& gd, const Level& lvl, const Palette& wallPal,
                          Camera& cam, MetaCache& meta, std::vector<double>& zbuf, bool faithful,
                          const Inventory& inv, bool initialScene = false) {
    if (usesZtGameplay(gd.build)) meta.setFloorSign(cam.floor);
    int envMode = juneVisualEnv(lvl.env(cam.floor));
    if (gd.build == Build::BZT_June) {
        const int dist = faDrawDist() > 0 ? faDrawDist() : drawDistForEnv(envMode);
        bztPauseMapMarkVisible(lvl, cam, faHStretch(), dist);
    }
    auto putfn = [&](int x, int y, uint32_t c) { fb.put(x, y, c); };
    // ⭐СНАЙПЕР-ОВЕРЛЕЙ (ROM 2404): построение слоя на кадр (живой цикл минует render() — строим здесь)
    { bool city = faSnipers() && activeBg() == &gd.bgCity && gd.bgCity.valid();
      int angRam = cam.angI >= 0 ? cam.angI : (((int)std::lround(camDirToAng512(cam)) + 128) & 0x1FF);
      snip::buildFrame(city, angRam, (int)std::lround(cam.py * 256.0), cam.floor, (int)cam.cabin); }
    if (faithful) renderFaithful(putfn, FBW, FBH, lvl, wallPal, meta, cam, zbuf, envMode);
    else          renderFPS(putfn, FBW, FBH, lvl, wallPal, meta, cam, zbuf, envMode);
    snip::drawHi(putfn, 0, 0, FBW, FBH);        // рикошеты снайпера (pri=1) поверх вида
    drawMinimap(fb, lvl, cam);
    if (initialScene) return;
    drawHeldWeapon(fb, FBW, FBH, gd, inv, cam.bob);   // оружие в руках (низ-центр)
    if (inv.current == 10) drawLaserSight([&](int x, int y, uint32_t c) { fb.put(x, y, c); }, 0, 0, FBW, FBH, gd, inv,
                   laserWallScale(cam, lvl, zbuf), cam.bob);
    drawWeaponHud(fb, inv);                   // имя + боезапас + HP
    // (вспышка — палитрой сцены в main)
}

// РЕФЕРЕНС-РЕЖИМ: рендер игры точно как в оригинале — 3D-вид в нативном окошке 128×80 (×2 по гориз.
// = 256×80) внутри кокпит-HUD 320×224, всё масштабируется равномерно в окно. Для точного сравнения
// с игрой и заполнения пространства HUD-ом. Раскладка/HUD — из дизасма (gamedata.hpp).
static void renderReference(FB& fb, const GameData& gd, const Level& lvl, const Palette& wallPal,
                            Camera& cam, MetaCache& meta, std::vector<double>& zbuf, const Inventory& inv,
                            bool initialScene = false, int remaining = -1, gameview::Output* expanded = nullptr) {
    // 1) 3D faithful в ИСТИННОМ нативном ZT 256×80 (focalH=128/focalV=64, неквадратный пиксель 2:1):
    //    128 геом-колонн × 2px, дизер пол/потолок 256 (2 нибла = 2 разных px), стены 256, высота 1:1.
    //    hstretch=1 — растяжки нет (×2 по гориз. уже встроена в нативные 256). Это и есть кадр игры 1:1.
    static std::vector<uint32_t> view; view.assign((size_t)HUD_VW * HUD_VH, expanded ? 0u : 0xFF000000u);
    double savedHs = faHStretch(); faHStretch() = 1.0;
    if (usesZtGameplay(gd.build)) meta.setFloorSign(cam.floor);
    int envMode = juneVisualEnv(lvl.env(cam.floor));
    if (gd.build == Build::BZT_June) {
        const int dist = faDrawDist() > 0 ? faDrawDist() : drawDistForEnv(envMode);
        bztPauseMapMarkVisible(lvl, cam, 1.0, dist);
    }
    // ⭐СНАЙПЕР-ОВЕРЛЕЙ (ROM 2404, гейт ed3e: городской фон): построение спрайт-слоя НА КАДР —
    // здесь (а не в render()), т.к. живой цикл зовёт renderReference напрямую, минуя render().
    { bool city = faSnipers() && activeBg() == &gd.bgCity && gd.bgCity.valid();
      int angRam = cam.angI >= 0 ? cam.angI : (((int)std::lround(camDirToAng512(cam)) + 128) & 0x1FF);
      snip::buildFrame(city,angRam,int(std::lround(cam.py*256.0)),cam.floor,int(cam.cabin),
                       expanded ? expanded->scene.width : 0,expanded ? expanded->scene.height : 0,
                       int(std::floor(2*cam.yawFraction+.5))); }
    // ⭐НАТИВ 128 КОЛОНОК (как ZT: 128 геом-колонн, каждая ×2px = 256 на экране). renderFaithful рендерит
    // стены/дизер/аффинный-texU в 128-широкий nat, затем УДВАИВАЕТ по X до 256 (scX=W/NW=2). Рендер в 256
    // колонок давал ВДВОЕ высокое разрешение → мелкую «шахматку» дизера и «волны» аффин-texU при повороте.
    int M = faIntRes(); if (M < 1) M = 1; if (M > 4) M = 4;
    SightMask sight{(40 - 2 * fireRecoil(inv.heldRenderFire)) * M};
    SightMask* mask = usesZtGameplay(gd.build) && inv.current == 10 ? &sight : nullptr;
    if (expanded) {
        expanded->drawWorld(cam, lvl, wallPal, meta, envMode, gameViewStyle());
        zbuf.resize(HUD_VW);
        for (int x = 0; x < HUD_VW; ++x)
            zbuf[x] = expanded->depth[std::clamp(expanded->scene.width/2 +
                int(std::lround((x-HUD_VW/2)*expanded->layout.fx/128)),0,expanded->scene.width-1)];
    } else if (M == 1) {                                                // ⭐ДЕФОЛТ: бит-точный путь (не трогаем)
        renderFaithful([&](int x, int y, uint32_t c) { if (x >= 0 && x < HUD_VW && y >= 0 && y < HUD_VH) view[(size_t)y * HUD_VW + x] = c; },
                       HUD_VW, HUD_VH, lvl, wallPal, meta, cam, zbuf, envMode, HUD_VW / 2, HUD_VH, mask);
    } else {                                                     // ⭐ЭКСПЕРИМЕНТ: суперсэмплинг M× → downsample
        const int HW = HUD_VW * M, HH = HUD_VH * M;
        static std::vector<uint32_t> hires; hires.assign((size_t)HW * HH, 0xFF000000u);
        static std::vector<double> hzbuf;
        renderFaithful([&](int x, int y, uint32_t c) { if (x >= 0 && x < HW && y >= 0 && y < HH) hires[(size_t)y * HW + x] = c; },
                       HW, HH, lvl, wallPal, meta, cam, hzbuf, envMode, (HUD_VW / 2) * M, HH, mask);
        const int nn = M * M;                                    // box-downsample цвета → нативный вид 256×80
        for (int y = 0; y < HUD_VH; ++y)
            for (int x = 0; x < HUD_VW; ++x) {
                long r = 0, g = 0, b = 0;
                for (int sy = 0; sy < M; ++sy) { const uint32_t* row = &hires[(size_t)(y * M + sy) * HW + x * M];
                    for (int sx = 0; sx < M; ++sx) { uint32_t c = row[sx]; r += (c >> 16) & 0xFF; g += (c >> 8) & 0xFF; b += c & 0xFF; } }
                view[(size_t)y * HUD_VW + x] = 0xFF000000u | ((uint32_t)(r / nn) << 16) | ((uint32_t)(g / nn) << 8) | (uint32_t)(b / nn);
            }
        zbuf.assign(HUD_VW, 1e9);                                // downsample глубины (min) для held/лазера
        for (int x = 0; x < HUD_VW; ++x) { double m = 1e9;
            for (int sx = 0; sx < M && x * M + sx < (int)hzbuf.size(); ++sx) { double z = hzbuf[x * M + sx]; if (z < m) m = z; }
            zbuf[x] = m; }
    }
    faHStretch() = savedHs;
    // 2) кадр 320×224 = HUD-кокпит + 3D-вид (256×80) в окно (HUD_VX,HUD_VY) — НАПРЯМУЮ 1:1
    static std::vector<uint32_t> frame; frame.assign((size_t)HUD_W * HUD_H, 0xFF101014u);
    if ((int)gd.hud.size() == HUD_W * HUD_H) std::copy(gd.hud.begin(), gd.hud.end(), frame.begin());
    // ⭐ID-КАРТА БОЙЦА на кокпите (ROM 2acc при загрузке уровня: таблица 0x2CC8[$FF1030] → блиттер 1f72,
    //   nametable 0xC830 = ячейка (24,16) → (192,128), пал.линия 3 = 0x20D2; статический HUD там пуст)
    if (!expanded) { int fi = playerFighter();
      if (fi >= 0 && fi < (int)gd.idCards.size() && !gd.idCards[fi].empty() && gd.idcW > 0)
          for (int y = 0; y < gd.idcH && 128 + y < HUD_H; ++y)
              for (int x = 0; x < gd.idcW && 192 + x < HUD_W; ++x) {
                  uint32_t p = gd.idCards[fi][(size_t)y * gd.idcW + x];
                  if (p >> 24) frame[(size_t)(128 + y) * HUD_W + 192 + x] = p;
              } }
    for (int y = 0; y < HUD_VH; ++y)
        for (int x = 0; x < HUD_VW; ++x)
            frame[(size_t)(HUD_VY + y) * HUD_W + (HUD_VX + x)] = view[(size_t)y * HUD_VW + x];

    // ⭐РИКОШЕТЫ СНАЙПЕРА (26da, VDP pri=1) — поверх 3D-вида НА frame (натив 320×224, 1:1), под оружием.
    if (!expanded) snip::drawHi([&](int x, int y, uint32_t c) { if (x >= 0 && x < HUD_W && y >= 0 && y < HUD_H) frame[(size_t)y * HUD_W + x] = c; },
                 HUD_VX, HUD_VY, HUD_VW, HUD_VH);

    // (радар рисуем НИЖЕ — прямо на fb в полном разрешении, чтобы значки/cell ID были мельче и чётче,
    //  а не удваивались вместе с кокпитом ×scale)

    // 2c) ОРУЖИЕ В РУКАХ — ПИКСЕЛЬ-В-ПИКСЕЛЬ как ZT: VDP-спрайт в нативных экранных координатах 320×224
    //     (точные SAT-позиции из дизасма), клип к 3D-окну (кокпит режет низ оружия, как в оригинале).
    if (!initialScene && !faWallsOnly() && !faHideHand()) {   // отладка wallsonly/nohand: без оружия/прицела в кадре
        auto putHeld = [&](int x, int y, uint32_t c) {
            if (x >= 0 && x < HUD_W && y >= 0 && y < HUD_H) frame[(size_t)y * HUD_W + x] = c;
        };
        auto drawSight = [&] {
            if (inv.current == 10 && sight.background != 3)
                drawLaserSight([&](int x, int y, uint32_t c) {
                    if (expanded) expanded->scene.rect(expanded->scene.width/2 + int((x-HUD_VX-HUD_VW/2)*expanded->layout.fx/128),
                                                       expanded->scene.height/2 + int((y-HUD_VY-HUD_VH/2)*expanded->layout.fy/64), 2, 2, c);
                    else putHeld(x,y,c);
                }, HUD_VX, HUD_VY, HUD_VW, HUD_VH, gd, inv, laserWallScale(cam, lvl, zbuf), cam.bob);
        };
        if (usesZtGameplay(gd.build)) drawSight();
        drawHeldNative(putHeld, HUD_VX, HUD_VY, HUD_VW, HUD_VH, gd, inv, cam.bob);
        if (!usesZtGameplay(gd.build)) drawSight();
    }

    // Rev A changes CRAM lines 0..2 at their sources. Line 3 (cockpit) stays unchanged.
    if (!usesZtGameplay(gd.build) && nvActive()) {
        static const int DAC[8] = { 0, 52, 87, 116, 144, 172, 206, 255 };
        auto snapG = [&](int v) { int best = 0, bd = 1 << 30;
            for (int k = 0; k < 8; ++k) { int d = v - DAC[k]; if (d < 0) d = -d; if (d < bd) { bd = d; best = DAC[k]; } }
            return best; };
        for (int y = 0; y < HUD_H; ++y)
            for (int x = 0; x < HUD_W; ++x) {
                uint32_t& px = frame[(size_t)y * HUD_W + x];
                int r = (px >> 16) & 0xFF, g = (px >> 8) & 0xFF, b = px & 0xFF;
                if (g > r && g > b) continue;                        // уже зелёный (палитра 0x2072)
                int lum = (r * 3 + g * 6 + b) / 10;
                px = 0xFF000000u | ((uint32_t)snapG(lum) << 8);
            }
    }

    // 2d) HUD ИНВЕНТАРЯ — карусель иконок оружия (5 верхних панелей) + счётчик боезапаса, текущий по центру.
    if (!initialScene) drawInventoryHud(frame.data(), HUD_W, HUD_H, gd, inv);
    // 2e) HP — ЧИСЛО в ЖЁЛТОМ слоте справа-сверху кокпита (296,72) + СЧЁТЧИК ВРАГОВ в БЕЛОМ слоте слева (8,72).
    drawHpHud(frame.data(), HUD_W, HUD_H, gd);
    // Live Rev A supplies the count for the first unsecured floor.
    drawEnemyCountHud(frame.data(), HUD_W, HUD_H, gd, remaining >= 0 ? remaining : enemyCountRemaining(cam.floor));
    // 2f) ⭐ВСПЫШКА УРОНА/СМЕРТИ (ROM VBlank 0xB12): $FF1072 → CRAM-слот 63 (линия 3 цвет 15) = ЧЁРНЫЙ ФОН
    // КОКПИТА. В порту вся line3 рисует чёрный как 0xFF000000 (слот 63) → перекрашиваем ЧЁРНЫЕ пиксели ВНЕ
    // 3D-окна (фон панелей, плашки цифр, ЖК-панель, ID-карта — в ROM всё это line3/15). Сцена не трогается.
    const uint32_t fc = cramToArgb(uint16_t(player().flashCram));
    if (expanded) expanded->cockpitFlash = fc;
    if (player().flashCram > 0) {
        for (int y = 0; y < HUD_H; ++y) {
            bool inVyRow = (y >= HUD_VY && y < HUD_VY + HUD_VH);
            for (int x = 0; x < HUD_W; ++x) {
                if (inVyRow && x >= HUD_VX && x < HUD_VX + HUD_VW) continue;   // 3D-окно не красим
                uint32_t& px = frame[(size_t)y * HUD_W + x];
                if ((px & 0x00FFFFFFu) == 0) px = fc;
            }
        }
    }

    // 3) масштаб 320×224 → fb (равномерно, целочисленно, по центру; рамка-леттербокс чёрная)
    fb.clear(0xFF000000u);
    int scale = std::min(FBW / HUD_W, FBH / HUD_H); if (scale < 1) scale = 1;
    int ox = (FBW - HUD_W * scale) / 2, oy = (FBH - HUD_H * scale) / 2;
    for (int y = 0; y < HUD_H; ++y)
        for (int x = 0; x < HUD_W; ++x) {
            uint32_t c = frame[(size_t)y * HUD_W + x];
            for (int sy = 0; sy < scale; ++sy)
                for (int sx = 0; sx < scale; ++sx)
                    fb.put(ox + x * scale + sx, oy + y * scale + sy, c);
        }
    // 4) РАДАР — НА fb в ПОЛНОМ разрешении (значки + cell ID мельче/чётче: шрифт не удваивается с кокпитом).
    //    Позиция = радар-область кокпита (HUD_RX/RY) × scale.
    int rrx = ox + HUD_RX * scale, rry = oy + HUD_RY * scale, rrw = HUD_RW * scale, rrh = HUD_RH * scale;
    // June has only its ROM-style radar: it must never fall back to the port's debug
    // full minimap, otherwise its $54C4 fog of war is bypassed by an old game_map=0 ini.
    if (gd.build == Build::BZT_June || gameMapMode())
        drawGameMap(fb.px.data(), FBW, FBH, rrx, rry, rrw, rrh, lvl, cam, gd, inv.owned[1]);  // блипы: только BIO SCANNER (idx1)
    else
        drawMinimapRect(fb.px.data(), FBW, FBH, rrx, rry, rrw, rrh, lvl, cam);
}

static void render(FB& fb, const GameData& gd,
                   int ep, int floor, int mode, bool grid,
                   Camera& cam, MetaCache& meta, std::vector<double>& zbuf, bool faithful, bool reference,
                   const Inventory& inv, gameview::Output* expanded = nullptr) {
    // регион игры в fb для презентации (reference кладёт 320×224 ×2 = 640×448 по центру; иначе весь fb).
    // Презентуем именно его (без запечённых чёрных полос) → 4:3 заполняет окно по высоте.
    if (mode == 3 && reference) {
        g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
        g_viewX = (FBW - g_viewW) / 2; g_viewY = (FBH - g_viewH) / 2;     // = (0, 96) при scale 2
    } else { g_viewX = 0; g_viewY = 0; g_viewW = FBW; g_viewH = FBH; }
    // ⭐НОЧНИК (ROM 29ee): вся 3D-сцена рисуется ЗЕЛЁНОЙ палитрой 0x2072 вместо 0x20F2. Флаги активных
    // пассивок ставим здесь (ед. источник — и игровой цикл, и headless-дамп): наличие = активность (13182).
    nvActive() = inv.has(9);
    flActive() = inv.has(6) && !inv.has(9);
    // ⭐ВСПЫШКА УРОНА НЕ красит сцену (ROM 0xB12: $FF1072 → CRAM-слот 63 = чёрный фон КОКПИТА; линии сцены
    // не трогаются) — перекраска фона кокпита в renderReference ниже. Прежний палитро-своп сцены был неверен.
    Palette scenePal = nvActive() ? gd.nvPal : gd.wallPal;
    // (снайпер-оверлей строится/рисуется ВНУТРИ renderReference/renderFPStoFB — живой цикл зовёт их напрямую)
    Camera view = rcWalkingView(cam);
    if      (mode == 3 && reference) renderReference(fb, gd, gd.levels[ep], scenePal, view, meta, zbuf, inv, false, -1, expanded);
    else if (mode == 3) renderFPStoFB(fb, gd, gd.levels[ep], scenePal, view, meta, zbuf, faithful, inv);
    else if (mode == 2) renderAtlas(fb, gd.wall, gd.wallPal);
    else                renderMap(fb, gd.levels[ep], gd.wallPal, gd.wall, floor, mode, grid);
}

static bool writePPM(const FB& fb, const std::string& path) {
    const int FBW = fb.width, FBH = fb.height;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", FBW, FBH);
    std::vector<uint8_t> row(static_cast<size_t>(FBW) * 3);
    for (int y = 0; y < FBH; ++y) {
        for (int x = 0; x < FBW; ++x) {
            uint32_t c = fb.px[static_cast<size_t>(y) * FBW + x];
            row[x * 3 + 0] = (c >> 16) & 0xFF;
            row[x * 3 + 1] = (c >> 8) & 0xFF;
            row[x * 3 + 2] = (c >> 0) & 0xFF;
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    return true;
}

static std::string findRom(int argc, char** argv) {
    if (argc > 1 && argv[1][0] != '-') return argv[1];
    const char* cand[] = {
        "Zero Tolerance (USA, Europe) (Rev A).gen",
        "../Zero Tolerance (USA, Europe) (Rev A).gen",
        "../../Zero Tolerance (USA, Europe) (Rev A).gen",
    };
    for (auto c : cand) { std::ifstream f(c, std::ios::binary); if (f) return c; }
    return "";
}
static int argInt(int argc, char** argv, const char* key, int def) {
    for (int i = 1; i < argc - 1; ++i)
        if (std::strcmp(argv[i], key) == 0) return std::atoi(argv[i + 1]);
    return def;
}
static const char* argStr(int argc, char** argv, const char* key) {
    for (int i = 1; i < argc - 1; ++i)
        if (std::strcmp(argv[i], key) == 0) return argv[i + 1];
    return nullptr;
}
// Булев флаг (наличие без значения, может быть последним аргументом).
static bool hasFlag(int argc, char** argv, const char* key) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], key) == 0) return true;
    return false;
}

#ifndef ZTPP_NO_SDL
#include <SDL.h>
#include "input.hpp"
#include "gamepad_menu.hpp"

struct WeaponWheel {
    double remainder = 0.0;
    Uint32 lastStepMs = 0;
    int lastDirection = 0;

    int step(const SDL_MouseWheelEvent& event) {
        double delta = event.y;
#if SDL_VERSION_ATLEAST(2, 0, 18)
        if (event.preciseY != 0.0f) delta = event.preciseY;
#endif
        if (delta == 0.0) return 0;
        if (remainder * delta < 0.0) remainder = 0.0;
        remainder += delta;
        if (std::abs(remainder) < 1.0) return 0;
        const int direction = remainder > 0.0 ? -1 : 1;
        remainder = std::fmod(remainder, 1.0);
        // Accelerated wheel bursts produce one selection, with no queued slots after release.
        if (direction == lastDirection && event.timestamp - lastStepMs < 150) return 0;
        lastStepMs = event.timestamp;
        lastDirection = direction;
        return direction;
    }
};
// ── ПЕРЕНАЗНАЧАЕМЫЕ КЛАВИШИ + 4 ПРЕСЕТА: экранное имя (SDL) + дефолты (SDL_SCANCODE_*) ──
static void refreshKeyName(int a) {                              // имя клавиши АКТИВНОГО пресета
    const char* n = SDL_GetScancodeName((SDL_Scancode)keyBind(a));
    keyBindNames()[a] = (n && n[0]) ? std::string(n) : std::string("?");
}
static void refreshAllKeyNames() { for (int i = 0; i < GA_COUNT; ++i) refreshKeyName(i); }  // при смене пресета/загрузке
static void initKeyBinds() {                                     // дефолты для НЕзаданных (ini мог задать) в КАЖДОМ пресете + имена
    static const int DEF[GA_COUNT] = {
        SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,
        SDL_SCANCODE_SPACE, SDL_SCANCODE_J, SDL_SCANCODE_C, SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_TAB
    };
    for (int p = 0; p < NUM_PRESETS; ++p)
        for (int i = 0; i < GA_COUNT; ++i)
            if (keyBindP(p, i) == 0) keyBindP(p, i) = DEF[i];    // каждый пресет: незаданные → дефолт
    refreshAllKeyNames();                                        // экранные имена активного пресета
}
// Прямоугольник аспекта contentAR, вписанный в окно по центру (леттербокс/пилларбокс).
static SDL_Rect fitRect(int winW, int winH, double contentAR) {
    double winAR = (winH > 0) ? (double)winW / winH : 1.0;
    int dw, dh;
    if (winAR > contentAR) { dh = winH; dw = (int)(winH * contentAR + 0.5); }  // окно шире → поля по бокам
    else                   { dw = winW; dh = (int)(winW / contentAR + 0.5); }  // окно выше → поля сверху/снизу
    return SDL_Rect{(winW - dw) / 2, (winH - dh) / 2, dw, dh};
}
// The visible game area is 320×224 even when the backing texture is square.
// Stretch starts at CRT proportions and follows subsequent manual resizes.
static SDL_Point presentationRatio(int viewW, int viewH) {
    switch (presentAspect()) {
        case AspectSquare: return {viewW, viewH};
        case Aspect16x10: return {8, 5};
        case Aspect16x9: return {16, 9};
        default: return {4, 3};
    }
}

static SDL_Point fittedWindowSize(int display=0, int preferredWidth=1000) {
    SDL_Rect desktop{};
    if (SDL_GetDisplayUsableBounds(display, &desktop) != 0)
        desktop = {0, 0, 1040, 800};
    auto ratio = presentationRatio(HUD_W, HUD_H);
    const int divisor = std::gcd(ratio.x, ratio.y);
    ratio.x /= divisor;
    ratio.y /= divisor;
    // Leave room for window borders. Exact multiples avoid one-pixel bars.
    const int scale = std::max(1, std::min({(preferredWidth + ratio.x/2) / ratio.x, (desktop.w - 80) / ratio.x,
                                           (desktop.h - 80) / ratio.y}));
    return {ratio.x * scale, ratio.y * scale};
}

static void presentRects(int winW, int winH, bool menuOpen, SDL_Rect& src, SDL_Rect& dst) {
    if (menuOpen) { src = SDL_Rect{0, 0, FBW, FBH}; dst = fitRect(winW, winH, (double)FBW / FBH); return; }
    src = SDL_Rect{g_viewX, g_viewY, g_viewW, g_viewH};
    const auto ratio = presentationRatio(src.w, src.h);
    dst = presentAspect() == AspectStretch ? SDL_Rect{0, 0, winW, winH}
                               : fitRect(winW, winH, double(ratio.x) / ratio.y);
}
inline void applyFullscreen(SDL_Window* w) {
    SDL_SetWindowFullscreen(w, presentFullscreen() ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}
#endif

int main(int argc, char** argv) {
    if (hasFlag(argc, argv, "--help") || hasFlag(argc, argv, "-h")) {
        std::printf(
            "ztpp — Zero Tolerance port. Запуск: ztpp <rom.gen> [флаги]\n"
            "\nДЕБАГ (быстрый старт):\n"
            "  --fighter N       начать сразу за бойца N (0..4), пропуск заставок и выбора\n"
            "                    0=Ishii 1=Haile 2=Wolf 3=Ramos 4=Gjoerup (со своим стартовым инвентарём)\n"
            "  --level-hack      принять риск запуска нового хака уровней ZT Rev A (после пути к ROM)\n"
            "  --game-view classic|realgecko|customizable  вид игры (для --dump размер окна задаёт --view-size WxH)\n"
            "  --view-profile FILE  Load a custom view profile (INI)\n"
            "  --shading realgecko|original|smooth|distance|off  затенение в полноэкранном виде\n"
            "  --gradient smooth|dither|extended|flat  фон в полноэкранном виде\n"
            "  --mega-scaling 0|1  Mega Scaling для спрайтов мира (в том числе для --dump)\n"
            "  --skip-intro      пропустить заставки старта (сразу экран выбора бойца)\n"
            "  --ep N            эпизод (1..)\n"
            "  --floor N         этаж\n"
            "\nHEADLESS-ДАМП:\n"
            "  --dump out.ppm    рендер кадра в файл без окна (+ --brief N / --selscreen N для экранов)\n"
            "  --dumpmusic N:SEC:FILE.wav [--dual-ym2612]  рендер трека GEMS\n"
            "  --seed N          начальное значение генератора ZT для повтора тестов\n"
            "\nЛАУНЧЕР (окно выбора ROM, а-ля rednukem):\n"
            "  без явного пути ROM в оконном режиме открывается окно выбора\n"
            "  --nolauncher      пропустить окно выбора (старое поведение: автопоиск ROM)\n"
            "  --launcherdump    (вместе с --dump out.ppm) кадр лаунчера в PPM без окна\n");
        return 0;
    }
    uiLang::load();
    // Headless-кадр лаунчера (ДО загрузки ROM — лаунчеру ROM не нужен).
    if (hasFlag(argc, argv, "--launcherdump")) {
        const char* dp = argStr(argc, argv, "--dump");
        if (!dp) { std::fprintf(stderr, "--launcherdump требует --dump out.ppm\n"); return 2; }
        return launcher::dumpFrame(dp) ? 0 : 1;
    }
    launcher::AudioProfiles launcherAudio;
    std::string romPath = findRom(argc, argv);
    // Окно выбора ROM: интерактивный запуск без явного пути (headless-режимы не трогаем).
    bool explicitRom = argc > 1 && argv[1][0] != '-';
    bool headless = argStr(argc, argv, "--dump") || argStr(argc, argv, "--dumpmusic") || argStr(argc, argv, "--findct");
    launcher::LaunchChoice choice;
    if (!explicitRom && !headless && !hasFlag(argc, argv, "--nolauncher")) {
        choice = launcher::run(romPath, launcherAudio);
        romPath = choice.path;
        if (romPath.empty()) return 0;   // закрыли лаунчер без выбора = штатный выход
    }
    if (romPath.empty()) {
        std::fprintf(stderr, "ROM не найден. Запуск: ztpp <path-to-rom.gen> [--fighter N] [--skip-intro] [--dump out.ppm]  (--help для справки)\n");
        return 1;
    }
    Rom rom;
    if (!rom.load(romPath)) { std::fprintf(stderr, "Не удалось прочитать ROM: %s\n", romPath.c_str()); return 1; }
    const RomIdentity romId = identifyRom(rom);
    if (!romId.supported()) {
        std::fprintf(stderr, "Unsupported ROM. Use ZT Rev A, ZT German, ZTU 1.5, a supported ZT translation or a compatible ZT level hack.\n");
        return 1;
    }
    if (!choice.digest.empty() && choice.digest != romId.digest) {
        std::fprintf(stderr, "ROM changed after selection. Please reopen the launcher.\n");
        return 1;
    }
    const bool firstUse = romId.isHack() && !knownLevelHack(romId);
    if (firstUse && choice.digest.empty()) {
        std::fprintf(stderr, "%s\n", launcher::riskWarning());
        if (!explicitRom || !hasFlag(argc, argv, "--level-hack")) {
            std::fprintf(stderr, "Enable Level Hack in the launcher or run ztpp <rom> --level-hack.\n");
            return 1;
        }
    }
    std::printf("ROM: %s (%zu байт) %s%s\n", romPath.c_str(), rom.size(),
                romId.isHack() ? "Level Hack " : romId.translated() ? "ZT RU " : "", romId.digest.c_str());
    GameData gd;
    if (!loadGameDataFromRom(gd, rom) || gd.build != romId.build) {
        std::fprintf(stderr, "Unable to load the selected ROM.\n");
        return 1;
    }
    ztmsg::msgBuild() = gd.build == Build::ZTU ? 1 : 0;
    TranslationText translation;
    if (!translation.load(rom, romId.translation)) {
        std::fprintf(stderr, "Invalid ZT translation data (HUD or password keyboard).\n");
        return 1;
    }
    const auto* translated = romId.translated() ? &translation : nullptr;
    pwscr::st().translation = translated;
    if (!choice.digest.empty()) launcher::saveLastRom(romPath);
    if (!initProfile(romId)) return 1;
    std::printf("Билд: %s\n", buildName(gd.build));
    if (ztReleaseEffects()) {
        // $A3C samples the VDP counter. Use the host timer for interactive play.
        const char* seed = argStr(argc, argv, "--seed");
        seedZtRandom(seed ? uint32_t(std::strtoul(seed, nullptr, 0)) :
                     headless ? 0x12345678u : uint32_t(SDL_GetPerformanceCounter()));
    }
    // ⭐ФОНОВЫЙ СНАЙПЕР эп2 (sniper_overlay.hpp): тайлы 0x16DA58/0x16E058 + таблицы 2510/2600/265E/297A.
    // Адреса релиза ZT — на других билдах не инициализируем (клеток 0x27/0x28 у них нет).
    if (isZtCampaign(gd.build)) snip::init(rom, gd.build == Build::ZT_German ? ztGermanDataShift : 0);

    pickupHiddenFn() = pickupIsConsumed;   // рендер пикапов: скрывать подобранные клетки (хук в raycaster)
    g_uiFont = gd.font.have && !translated ? &gd.font : nullptr;
    const ZtFontBig menuFont = makeMenuFont(gd.fontBig);
    g_uiFontBig = translated ? &menuLatinFont() : (menuFont.have ? &menuFont : nullptr);
    g_uiOptPal   = gd.pauseTextPal.c.data();               // ⭐палитра текста экрана ОПЦИЙ (CRAM line3 0x1CDAE) для ESC-меню
    g_uiOptArrow = gd.optArrowHave ? gd.optArrow : nullptr; // ⭐стрелка-курсор ОПЦИЙ (иначе фолбэк-треугольник)
    g_pwCursor   = gd.pwCursorHave ? gd.pwCursor : nullptr; // ⭐курсор-скобка экрана пароля (реальная графика ROM)

    // Фон выбирается по эпизоду. В BZT June это собственный Plan A из записи эпизода;
    // в ZT — городской/космический набор. Прокрутка по углу выполняется рендером.
    if (argStr(argc, argv, "--findct")) {            // диаг: скан всех эпизодов/этажей на celltype HEX → печать локаций
        int want = (int)std::strtol(argStr(argc, argv, "--findct"), nullptr, 0);
        for (int e = 0; e < gd.episodes(); ++e) for (int f = 0; f < gd.levels[e].floors; ++f)
            for (int y = 0; y < gd.levels[e].H; ++y) for (int x = 0; x < gd.levels[e].W; ++x)
                if (gd.levels[e].cellType(f, x, y) == (uint8_t)want)
                    std::printf("ct=0x%02x ep=%d floor=%d x=%d y=%d\n", want, e + 1, f, x, y);
        return 0;
    }
    int ep    = argInt(argc, argv, "--ep", 1) - 1;   if (ep < 0 || ep >= gd.episodes()) ep = 0;
    gd.applyEpisodeAssets(ep);                       // June: per-episode банк стен/палитра/fc-шаблоны
    if (gd.build == Build::BZT_June || gd.build == Build::BZT_July) {
        faJuneBands() = true;                        // ⭐BZT: банды затенения по лестнице скейлеров 0x3B58
        juneEnemies() = true;                        // ⭐June-думалки врагов (роли пака/кружение/материализация)
    }
    int floor = argInt(argc, argv, "--floor", 0);    if (floor < 0 || floor >= gd.levels[ep].floors) floor = 0;
    int mode  = argInt(argc, argv, "--mode", 3);     if (mode < 0 || mode > 3) mode = 3; // ТОЛЬКО шутер (mode 3); прежние карта-режимы убраны, карта — по TAB (пауза)
    bool mapOpen = false;                            // ПАУЗА-КАРТА (по TAB): полная карта уровня + позиция игрока
    PauseMapState pauseMap;
    uint32_t visitedFloors = 0;                      // битмаска посещённых этажей уровня (вынесено из тика для сейвов)
    bool paused  = false;                            // ФОТОРЕЖИМ: пауза симуляции (кадр застывает для скрина; PAUSE/F1/\\ или консоль `pause`)
    bool prevFireHeld = false;                        // прошлый кадр: SPACE/ЛКМ зажаты (для edge-триггера semi-auto оружия)
    bool fireBlockUntilRelease = false;               // ⭐после меню/паузы/карты: НЕ стрелять, пока кнопку огня не отпустят (клик по CONTINUE не должен палить)
    int      pulseSndBurst = 0;                        // ПУЛЬС: очередь звука 0x1e (1 выстрел = звук 3×, но 1 патрон — как в оригинале)
    uint32_t pulseSndNext  = 0;                        // время следующего звука очереди пульса
    uint32_t flameSndNext  = 0;                        // ОГНЕМЁТ: кулдаун ретриггера SFX_FLAME (авто-фаер ~20/сек = слишком часто)
    double   footAccum = 0.0, footPrevX = 0.0, footPrevY = 0.0;  // ШАГИ игрока (sfx 0x65/0x66): аккумулятор дистанции
    int      footToggle = 0; bool footInit = false;    // чередование левой/правой ноги
    double mouseTurn = 0;                             // аккумулятор поворота мышью (применяется в движении, БЕЗ инерции)
    activeBg() = gd.bgForEpisode(ep);
    resetJuneBgMotion(gd.build == Build::BZT_June && ep == 0);
    bool grid = true;

    FB fb;
    gameview::Output wideFrame;
    const char* viewProfile = argStr(argc,argv,"--view-profile");
    const char* viewOption = viewProfile ? "customizable" : argStr(argc, argv, "--game-view");
    const char* shadingOption = argStr(argc, argv, "--shading");
    const char* gradientOption = argStr(argc, argv, "--gradient");
    if ((shadingOption && !selectShading(shadingOption)) ||
        (gradientOption && !selectGradient(gradientOption))) {
        std::fprintf(stderr, "Unknown shading or gradient mode. See --help.\n");
        return 2;
    }
    if (viewOption && !selectGameView(viewOption)) {
        std::fprintf(stderr, "Unknown game view '%s'\n", viewOption);
        return 2;
    }
    Camera cam;  cam.floor = floor;
    MetaCache meta; meta.wall = &gd.wall; meta.obj = &gd.obj; meta.shadeRampData = gd.shadeRamps.data();
    meta.fcTemplateData = gd.fcTemplates.data();   // слой пол/потолок (ROM-шаблоны по env)
    WallAnimator wallAnim;                          // анимация текстур стен (мигание экранов/ламп/глаз)
    SubwayTrain train; train.script = gd.trainScript;   // ⭐поезд метро (ZTU; пустой скрипт = выкл)
    JuneTrain juneTrain;                              // ⭐BZT June ep.3: межэтажный поезд BA258 (отдельный от ZTU)
    juneTrain.arrive = gd.juneTrainArrive; juneTrain.depart = gd.juneTrainDepart;
    std::vector<double> zbuf;
    Inventory inv;                  // инвентарь игрока (старт: пусто = кулаки, current=−1)
    inv.juneSeparateItems = gd.build == Build::BZT_June;
    juneDrainInventoryFn() = [&inv]() { return drainRandomInventory(inv); };
    int aEp = -1, aFloor = -1;      // эпизод/этаж, для которого заспавнены враги-актёры (респавн при смене)
    bool fullInv = false;           // V: тест-режим «всё оружие + неограниченный инвентарь» (Z/X листают карусель)
    Inventory savedInv;             // сохранённый инвентарь до входа в fullInv (восстанавливается на выходе)
    HudMessages msgs;               // HUD-сообщения как в ZT (очередь, нижний-левый угол, 4×9, Letters)
    msgs.translation = translated;
    int msgFloor = cam.floor;       // для детекта смены этажа (вверх/вниз)
    int prevAlive = -1;             // живых врагов в прошлом кадре (для «FLOOR SECURED»)
    int floorSecT = 0;              // тикер зачищенного этажа (ROM -$58d4: 0=не зачищен; 0xE1-цикл напоминаний)
    // ⭐СТЕК ПАРОЛЕЙ (ROM -$58C4, 9 симв × слот; индекс -$58D6 = pwProgressFloor()): пароль этажа N
    // ФИКСИРУЕТСЯ ОДИН РАЗ при смене этажа с зачищенным прогресс-этажом (b8fc→57ec4, снапшот состояния
    // НА ТОТ МОМЕНТ) — карта листает сохранённые строки, НЕ перегенеривает. Старт с пароля floor N →
    // слоты 0..N-1 = «*SECURED*» (ROM 0x1094). Эпизод-пароль (ROM -$58CE, статус ep<<4|0xF) — отдельный
    // буфер, строка НАД этажом 0 с именем ПРЕДЫДУЩЕГО эпизода (57b5a: «SPACE STATION/HIGH RISE»).
    std::vector<std::string> pwStack;
    std::string pwEpisodePass;
    // Direct --floor starts use the same history placeholders as LoadEpisode.
    if (usesZtGameplay(gd.build)) {
        pwProgressFloor() = floor;
        pwStack.assign(floor, "*SECURED*");
    }
    int deathTimer = 0;             // показ «WASTED» после смерти (кадры)
    // ⭐ЭКРАН ВЫБОРА БОЙЦА (ZT @0xC6362): старт → выбор → игра; смерть → длинная вспышка → возврат сюда с DECEASED.
    SelectState selState;           // курсор + флаги живых/мёртвых (ZT $FF1030 + $FF28EC)
    bool selectActive = false;      // экран выбора активен (вместо игры)
    // ⭐СТАРТОВЫЙ ФЛОУ (ROM 0x976): копирайт Technopop (fade) → 22-кадровая TECHNOPOP-заставка → интро-брифинг.
    int      bootPhase = -1;         // -1=нет; 0..4=release boot/title; 5=June title (sub_055402)
    int      bootFrame = 0;          // текущий кадр technopop (0..21)
    Uint32   bootPhaseMs = 0;        // старт фазы (реальное время, независимо от fps)
    bool     bootThenBrief = false;  // после boot → интро-брифинг (как обычный старт)
    bool     titleMenuOn = false;    // ⭐титул: меню START/OPTIONS показано (после первой кнопки)
    int      titleSel = 1;           // release: 1=START/2=OPTIONS; June: 0=START/1=OPTIONS
    bool     juneOptions = false;    // A8FD8/A8D20, entered only from the June title
    int      juneOptionsSel = 5;     // original A8FD8 power-on cursor: Exit
    int      juneOptionsSound = 0;   // FF29C6 is reset to 00 on each A8FD8 entry
    bool     juneOptionsTwoPlayers = false; // FF0016; UI only, link-cable mode is unavailable
    bool gameOver = false;          // все бойцы мертвы → GAME OVER
    bool juneStartBrief = false;    // 68F54[0]: DAY 1 sits between Start and 64958
    Uint32 juneStartBriefMs = 0;
    Uint32 juneStartBriefFadeMs = 0;
    bool juneStartBriefSkip = false;
    bool juneGameOver = false;      // June 1A06 → 68F54[5] → возврат к 53E28, не release bad-end
    Uint32 juneGameOverMs = 0;      // 696EE prints one 0x25-byte record every 16 VBlanks
    Uint32 juneGameOverFadeMs = 0;  // 1C5CC, called with D1=4 after 696EE returns
    bool juneGameOverSkip = false;  // START exits 696EE; the handler then fades out to 53E28
    // 696EE is a VBlank-driven loop, not a duration-based movie.  Its counter
    // is written to VSRAM by 697EA; holding Up shortens its wait to one VBlank,
    // while Down/A repeat the wait without advancing it.  Keep the two running
    // instances separate because DAY 1 and GAME OVER can begin independently.
    struct JuneTypewriterClock {
        int elapsedVblanks = 0;
        int waitVblanks = 0;
        int counter = 0;            // FF29C6 / the Plane-A VSRAM word
        bool began = false;
        bool returned = false;      // 696EE has reached its zero terminator / START
        bool startRequested = false;

        void reset() { elapsedVblanks = waitVblanks = counter = 0; began = returned = startRequested = false; }

        // Advance exactly as 6970C–697D2 does.  The caller supplies the number
        // of VBlanks since 1C5C4 finished, and the current logical pad state.
        void advance(int vblanks, int terminalCounter, bool fast, bool hold) {
            if (returned || vblanks < 0) return;
            if (!began) { began = true; waitVblanks = fast ? 1 : 4; }
            while (elapsedVblanks < vblanks && !returned) {
                ++elapsedVblanks;
                if (--waitVblanks > 0) continue;
                // 69734 checks a newly pressed START before Down/A.  The zero
                // record at terminalCounter is not printed: 697BA returns.
                if (startRequested || counter >= terminalCounter) { returned = true; break; }
                if (!hold) ++counter;       // 697EA: counter++, then 1C3FE(counter)
                waitVblanks = fast ? 1 : 4;
            }
        }
    };
    JuneTypewriterClock juneStartBriefType, juneGameOverType;
    int  deathAnim = 0;             // таймер анимации смерти (ZT 30 кадров -$721e; длинная вспышка $FF1072=0xFFF)
    bool selPending = false;        // после смерти: ждём выбора нового бойца, потом продолжить уровень (не сброс на спавн)
    int selFade = 0, selFadeOut = 0;
    // NTSC VBlanks from cold-boot Rev A. Loading the selector precedes its
    // seven WaitFrames(4) steps. The episode loader prepares a black screen
    // before the separate component-by-component gameplay palette transition.
    constexpr int selectLoadFrames = 20, selectFadeFrames = 28;
    constexpr int entryLoadFrames = 32, entryFadeFrames = 43;
    int entryClock = -1;  // 1000 units per VBlank, negative during ordinary play

    // ⭐ЗАСТАВКИ/БРИФИНГИ (ZT @0xCB1E4): очередь показа между эпизодами. briefQueue = список idx (BriefId) для показа подряд.
    BriefingState briefState;       // активная заставка (idx<0 = неактивна)
    std::vector<int> briefQueue;    // очередь СЛЕДУЮЩИХ заставок к показу
    int pendingEpisode = -1;        // ⭐после очереди заставок перейти на эпизод N (конец эпизода, ROM 1a40)
    // ⭐BZT June, step-on ct 0x81: отдельный от ZT-брифингов переход 1A6E.
    // 1C88 гасит текущую палитру к нулевой $54162, а 1C10 поднимает новую;
    // обычный BR_* поток здесь ошибочен (он стартует чужой трек 0x03).
    enum JuneTeleportPhase { JTP_NONE, JTP_FADE_OUT, JTP_FADE_IN };
    JuneTeleportPhase juneTeleportPhase = JTP_NONE;
    int juneTeleportFadeTick = 0;
    // Состояние обычной игровой музыки должно пережить фазу телепорта: иначе
    // автоплеер видит искусственную тишину и перезапускает старую тему.
    int gameMusicWant = -1;
    bool gameLiftMusic = false;
    // ⭐МУЗЫКА ЗАСТАВОК — СЕССИОННАЯ (юзер/ROM -$58f8): ОДИН общий трек на ВСЮ сессию заставок (сколько бы
    // экранов ни было в очереди), БЕЗ рестартов между экранами. Играется только при СТАРТЕ сессии.
    // Треки: интро-сессия=id0x00 (caade), межэпизодные=0x03, victory=0x89, bad-end=0x01/0x02 (предп.).
    auto briefMusic = [&](int idx) {
        // ⭐ZTU (verified прологи 0x9B490/9B5B6/9B6DC: move #id,d0 → плеер 96af6): текст-заставки
        //   (вкл. subway-интро) = УНИКАЛЬНЫЙ трек 0x01; victory 0x89 / badend 0x87 совпадают с ZT.
        int sid = (gd.build == Build::ZTU) ? 0x01 : 0x03;  // ZT: общий трек текст-заставок (id0 = тема эп0, НЕ интро)
        if (idx == BR_VICTORY)      sid = 0x89;
        else if (idx == BR_BADEND1 || idx == BR_BADEND2 || idx == BR_EXPLODE || idx == BR_EXIT)
            sid = 0x87;                                    // game-over/эпилог (caf1a; юзер: 0x01/0x02 неверны)
        snd::playSfx(sid);
    };
    bool briefThenSelect = false;   // после очереди заставок → экран выбора бойца (старт игры: intro→выбор)
    auto beginDefeat = [&]() {
        briefQueue.clear();
        // ZTU $18A6..$1ACE passes the zero squad mask to the briefing dispatcher.
        if (gd.build == Build::ZTU) {
            briefState = {BR_INTRO};
            briefQueue.push_back(BR_MISSION);
        } else {
            briefState = {ep == 0 ? BR_BADEND1 : ep == 1 ? BR_BADEND2 : BR_EXIT};
            if (ep != 0) briefQueue.push_back(BR_EXPLODE);
        }
        briefThenSelect = true;
        pendingEpisode = 0;
        snd::musicStop();
        if (gd.build == Build::ZTU) snd::playUndergroundDefeatMusic();
        else briefMusic(briefState.idx);
    };
    int spdMsg = 0;                 // показ «ENEMY SPEED» при регулировке (кадры)
    int szMsg  = 0;                 // показ «SPRITE SIZE» при регулировке (N/M)
    int lastHp = 100;               // HP прошлого кадра (детект пересечения порогов 50/15 для предупреждений)
    bool noclip = false;
    int lastCX = -1, lastCY = -1;   // клетка игрока (для триггера лифтов/лестниц по входу)
    // ── ВРЕМЕННО (пока дорабатываем reference-рендер): игра работает ТОЛЬКО в reference-режиме.
    //    DDA-рейкастер и фуллскрин-faithful отключены — клавиши F/R и кнопки меню Render/Reference
    //    заблокированы, режим форсится при старте и после загрузки настроек (перебивает ini).
    //    ВЕРНУТЬ ВСЕ РЕЖИМЫ — поставить REFERENCE_ONLY=false (одна строка). Код DDA/FPS не тронут.
    constexpr bool REFERENCE_ONLY = true;
    bool faithful = REFERENCE_ONLY ? true : (argInt(argc, argv, "--faithful", 1) != 0); // F — тумблер faithful/DDA
    bool reference = REFERENCE_ONLY ? true : (argInt(argc, argv, "--reference", 1) != 0); // R — референс-режим (дефолт ON, = ztpp_settings.ini)
    bool enemiesOn = (argInt(argc, argv, "--enemies", 1) != 0);  // настройка: спавн врагов на уровне (для отладки можно выкл.)
    gameMapMode() = (argInt(argc, argv, "--gamemap", 1) != 0);   // настройка: карта как в игре (vs классическая)

    CityPanoramaAnimation cityAnimation;
    auto tickPanorama = [&]() {
        if (isZtCampaign(gd.build) && activeBg() == &gd.bgCity)
            cityAnimation.tick(rom, gd.bgCity);
        else
            tickJuneBgMotion();
    };
    auto respawn = [&]() {
        if (usesZtGameplay(gd.build)) cam = Camera{};
        if (isZtCampaign(gd.build) && activeBg() == &gd.bgCity)
            cityAnimation.reset(rom, gd.bgCity);
        cam.floor = floor;
        meta.reset(&gd.levels[ep]);
        rcSpawn(cam, gd.levels[ep]);
    };
    // 145E compares the *horizontal* Plan-A scroll word with -$71D6.  Only a
    // change enters 14C2/1526, which happens to write the vertical floor
    // offset too.  Keep the same tick-driven latch; the BA8A2 train path
    // explicitly consumes its turn without committing a new Plan-A height.
    auto juneHscrollStamp = [&]() {
        const int angle = (cam.angI >= 0) ? cam.angI
            : (((int)std::lround(camDirToAng512(cam)) + 128) & 0x1FF);
        const int drift = juneBgMotion().active ? juneBgMotion().drift : 0;
        return (-angle * 2 + drift) & 0x3FF;
    };
    auto resetJuneVisual = [&]() {
        resetJuneVisualState(gd.build == Build::BZT_June, gd.levels[ep].env(cam.floor),
                             cam.floor, juneHscrollStamp());
    };
    auto tickJuneVisual = [&]() { tickJunePlanAScroll(cam.floor, juneHscrollStamp()); };
    // ⭐СТАРТОВЫЙ ИНВЕНТАРЬ бойца (ZT @0xF98): сброс + 2 пары {id,count}. VEST(id3)→броня. RAMOS(3)=кулаки.
    auto applyFighterStart = [&](int f) {
        inv.reset(); fullInv = false; player().armor = 0;
        if (f < 0 || f >= 5) { inv.syncCurrent(); return; }
        for (int i = 0; i < 2; ++i) {
            int id = gd.startInv[f][i * 2], cnt = gd.startInv[f][i * 2 + 1] >> 8;   // count 8.8 → целое
            if (id >= 1 && id <= 14) { inv.addItem(id); inv.ammo[id] = cnt;
                if (id == 3) { player().armor = cnt * 10; if (player().armor > 100) player().armor = 100; } }
        }
        inv.syncCurrent();
        if (argStr(argc, argv, "--actordbg")) { std::fprintf(stderr, "FIGHTER %d start-inv:", f);
            for (int id = 1; id <= 14; ++id) if (inv.has(id)) std::fprintf(stderr, " id%d(x%d)", id, inv.ammo[id]);
            std::fprintf(stderr, " armor=%d current=%d\n", player().armor, inv.current); }
    };
    // ⭐ВЫДАЧА стартового набора БЕЗ СБРОСА (ROM смерть→выбор, VERIFIED 2026-07-24: E78 снапшотит 5 слотов
    // погибшего → C6362 выбор → EB6 восстанавливает их новому бойцу, F2A добавляет его стартовый набор
    // (0xF98) через выдачу 11084 — ИНВЕНТАРЬ НАСЛЕДУЕТСЯ, applyFighterStart с inv.reset() тут неверен).
    auto grantFighterStart = [&](int f) {
        if (f < 0 || f >= 5) { inv.syncCurrent(); return; }
        for (int i = 0; i < 2; ++i) {
            int id = gd.startInv[f][i * 2], cnt = gd.startInv[f][i * 2 + 1] >> 8;
            if (id >= 1 && id <= 14) {
                if (!inv.has(id) && !inv.addItem(id)) continue;
                inv.ammo[id] = std::min(inv.ammo[id] + cnt, ITEMS[id].ammoCap);                       // как пикап (выдача 11084 суммирует боезапас)
                if (id == 3) player().armor = inv.ammo[id] * 10;
            }
        }
        inv.syncCurrent();
    };
    respawn();
    resetJuneVisual();
    wallAnim.init(gd.levels[ep], meta);   // живой texdef эпизода → MetaCache (анимация стен)
    train.init(gd.levels[ep]);            // ⭐поезд метро ZTU: ряды клеток + сброс FSM (ROM DE7F0)
    juneTrain.init(gd.levels[ep], cam.floor, gd.build == Build::BZT_June && ep == 2);

    // Тест-override позиции/угла камеры (для отладки граней): --px --py --ang(градусы)
    if (argStr(argc, argv, "--px")) cam.px = std::atof(argStr(argc, argv, "--px"));
    if (argStr(argc, argv, "--py")) cam.py = std::atof(argStr(argc, argv, "--py"));
    if (argStr(argc, argv, "--dir")) { double a = std::atof(argStr(argc, argv, "--dir")) * 3.14159265 / 180.0;
        cam.dirX = std::cos(a); cam.dirY = std::sin(a); cam.planeX = -cam.dirY * 0.66; cam.planeY = cam.dirX * 0.66; }
    if (argStr(argc, argv, "--hstretch")) faHStretch() = std::atof(argStr(argc, argv, "--hstretch"));
    if (argStr(argc, argv, "--weapscale")) weaponScale() = std::atof(argStr(argc, argv, "--weapscale")); // тюнинг размера ствола
    if (argStr(argc, argv, "--decor"))  faDecor()  = (std::atoi(argStr(argc, argv, "--decor")) != 0); // вкл/выкл декор
    if (argStr(argc, argv, "--intres")) faIntRes() = std::atoi(argStr(argc, argv, "--intres")); // эксперимент: внутр.разрешение вида
    if (argStr(argc, argv, "--edgeclamp")) faEdgeClamp() = (std::atoi(argStr(argc, argv, "--edgeclamp")) != 0); // тест клампа края грани
    if (argStr(argc, argv, "--wallsonly")) faWallsOnly() = (std::atoi(argStr(argc, argv, "--wallsonly")) != 0); // отладка: только стены на сплошном фоне
    if (argStr(argc, argv, "--nohand")) faHideHand() = (std::atoi(argStr(argc, argv, "--nohand")) != 0); // отладка: скрыть оружие в руках
    if (argStr(argc, argv, "--nowalls")) faNoWalls() = (std::atoi(argStr(argc, argv, "--nowalls")) != 0); // отладка: без стен → чистый пол/потолок-градиент
    if (argStr(argc, argv, "--decorfullres")) faDecorFullRes() = (std::atoi(argStr(argc, argv, "--decorfullres")) != 0); // декор/враги 256 (пост-блит) vs 128 (нат)
    if (argStr(argc, argv, "--spriteclampf")) faSpriteClampF() = std::atof(argStr(argc, argv, "--spriteclampf")); // кламп масштаба спрайта (0=выкл, дефолт 0.853=eda0 0x12C)
    if (argStr(argc, argv, "--walldither")) faWallDither() = (std::atoi(argStr(argc, argv, "--walldither")) != 0); // полный CLUT[band][byte] (дизер стен) vs диагональ
    const char* scalingFlag = hasFlag(argc, argv, "--mega-scaling") ? "--mega-scaling" : "--sega-cd";
    if (headless) megaScaling() = argInt(argc, argv, scalingFlag, 0) != 0;
    if (argStr(argc, argv, "--spriteclut")) faSpriteClut() = (std::atoi(argStr(argc, argv, "--spriteclut")) != 0); // CLUT-шейд спрайтов (как стены) vs готовый ARGB
    if (argStr(argc, argv, "--spritebandadj")) faSpriteBandAdj() = std::atoi(argStr(argc, argv, "--spritebandadj")); // сдвиг band спрайта (калибровка)
    if (argStr(argc, argv, "--spritescalec")) faSpriteScaleC() = std::atof(argStr(argc, argv, "--spritescalec")); // константа scale=C/дист (калибровка порога band)
    if (argStr(argc, argv, "--spritebandrom")) faSpriteBandRom() = (std::atoi(argStr(argc, argv, "--spritebandrom")) != 0); // ROM-band (ed50) vs как стена
    if (argStr(argc, argv, "--spritediscscale")) faSpriteDiscScale() = (std::atoi(argStr(argc, argv, "--spritediscscale")) != 0); // ДИСКРЕТНЫЙ размер спрайта (MD scale-ступени) vs плавный float
    if (argStr(argc, argv, "--spritesizek")) faSpriteSizeK() = std::atof(argStr(argc, argv, "--spritesizek")); // калибровка размера спрайта (1.0=ZT-доля)
    if (argStr(argc, argv, "--decorclut")) faDecorSpriteClut() = (std::atoi(argStr(argc, argv, "--decorclut")) != 0); // шейд декора спрайтовым CLUT vs стеновым
    if (argStr(argc, argv, "--wallditherd0")) faWallDitherD0() = (int)std::strtol(argStr(argc, argv, "--wallditherd0"), nullptr, 0); // порог D0 дизера стен (дефолт 0x28=40)
    if (argStr(argc, argv, "--affinetex")) faAffineTexU() = (std::atoi(argStr(argc, argv, "--affinetex")) != 0); // тест аффин/перспектива texU
    if (argStr(argc, argv, "--frustumclip")) faFrustumClip() = (std::atoi(argStr(argc, argv, "--frustumclip")) != 0); // тест фрустум-клип vs near-plane
    if (argStr(argc, argv, "--fixedpoint")) faFixedPoint() = (std::atoi(argStr(argc, argv, "--fixedpoint")) != 0); // тест fixed/float рендер
    if (argStr(argc, argv, "--snipers")) faSnipers() = (std::atoi(argStr(argc, argv, "--snipers")) != 0); // фоновый снайпер (вся система)
    if (argStr(argc, argv, "--wallband0")) faWallBand0() = (std::atoi(argStr(argc, argv, "--wallband0")) != 0); // тест: стены band 0 (как ROM)
    if (argStr(argc, argv, "--dbgbg")) faDbgBgIdx() = std::atoi(argStr(argc, argv, "--dbgbg")); // индекс сплошного фона для wallsonly
    if (argStr(argc, argv, "--striptexel")) faStripTexel() = (std::atoi(argStr(argc, argv, "--striptexel")) != 0); // тест полосы текселя
    if (argStr(argc, argv, "--drawdist")) faDrawDist() = std::atoi(argStr(argc, argv, "--drawdist")); // отладка дальности (cull)
    if (argStr(argc, argv, "--stairk")) faStairK() = std::atof(argStr(argc, argv, "--stairk")); // калибровка крутизны скоса лестницы
    if (argStr(argc, argv, "--stairpitch")) faStairPitchOverride() = std::atof(argStr(argc, argv, "--stairpitch")); // статик-тест наклона
    if (argStr(argc, argv, "--stairuni")) faStairUni() = std::atof(argStr(argc, argv, "--stairuni")); // тест равномерного псевдопитча
    if (argStr(argc, argv, "--stairoff")) faStairOff() = (std::atoi(argStr(argc, argv, "--stairoff")) != 0); // диаг: откл. спец-лестницу
    if (argStr(argc, argv, "--stairfixtex")) faStairFixedTex() = (std::atoi(argStr(argc, argv, "--stairfixtex")) != 0); // A/B: fixed-point тексель профиль-грани (ROM ccb6)
    if (argStr(argc, argv, "--stairfacelr")) faStairFaceLR() = (std::atoi(argStr(argc, argv, "--stairfacelr")) != 0); // A/B: фикс направления шира (L к texU=0, своп при flipU)
    if (argStr(argc, argv, "--stairfacemap")) faStairFaceMap() = (std::atoi(argStr(argc, argv, "--stairfacemap")) != 0); // A/B: ремап слов профиля по граням [0,2,3,1]
    if (argStr(argc, argv, "--stairsteps")) faStairSteps() = (std::atoi(argStr(argc, argv, "--stairsteps")) != 0); // A/B: ступени-сегменты (слой B) vs floor-cast legacy
    if (argStr(argc, argv, "--transitnogate")) faTransitNoCamGate() = (std::atoi(argStr(argc, argv, "--transitnogate")) != 0); // A/B: профиль/шахта по геометрии клетки vs гейт по клетке камеры
    if (argStr(argc, argv, "--seggate"))   faSegGate()   = (std::atoi(argStr(argc, argv, "--seggate")) != 0);   // A/B: канонич. ребро+направленный гейт транзит-сегментов (ROM 988a-9a4a)
    if (argStr(argc, argv, "--shaftprof")) faShaftProf() = (std::atoi(argStr(argc, argv, "--shaftprof")) != 0); // A/B: профиль шахты 0x30 = cabin|1 (ROM 9862) vs жёсткий pshift=0
    if (argStr(argc, argv, "--blued28e")) faBlueD28E() = (std::atoi(argStr(argc, argv, "--blued28e")) != 0); // A/B: синий-задник по ROM d28e (односторонний при |pshift|≥0x28) vs всегда оба
    if (argStr(argc, argv, "--fxproj")) fxProj() = (std::atoi(argStr(argc, argv, "--fxproj")) != 0); // A/B: fixed-point проекция стен DDA (этап 1, МД ca4c: D0=divs.w, тексель 8.8) vs double
    if (argStr(argc, argv, "--fxzquant")) fxZQuant() = (std::atoi(argStr(argc, argv, "--fxzquant")) != 0); // A/B: этап 2 — квант. глубина (D0-сетка) + спрайт-z-тест целыми скейлами (ef20) vs BIAS 0.40
    if (argStr(argc, argv, "--fxfan")) fxFan() = (std::atoi(argStr(argc, argv, "--fxfan")) != 0); // A/B: этап 3 — веер лучей ROM $9124 (512-квант углы) vs непрерывный dirX/planeX
    if (argStr(argc, argv, "--raydda")) faRayDDA() = (std::atoi(argStr(argc, argv, "--raydda")) != 0); // A/B: пер-колоночный DDA-рендер стен (в разработке)
    if (argStr(argc, argv, "--ang")) {
        double a = std::atof(argStr(argc, argv, "--ang")) * 3.14159265 / 180.0;
        cam.dirX = std::cos(a); cam.dirY = std::sin(a);
        cam.planeX = -cam.dirY * 0.66; cam.planeY = cam.dirX * 0.66;
        cam.ang512 = camDirToAng512(cam);
        cam.angI = ((int)std::lround(camDirToAng512(cam)) + 128) & 0x1FF;  // целочисл. camback как МД (для точной сверки)
    }

    if (argStr(argc, argv, "--pitch")) cam.pitch = std::atof(argStr(argc, argv, "--pitch")); // отладка питча
    if (argStr(argc, argv, "--cabin")) { cam.cabin = std::atof(argStr(argc, argv, "--cabin")); cam.pitch = -cam.cabin; } // отладка перехода (лестница)
    if (argStr(argc, argv, "--elev"))  { cam.cabin = std::atof(argStr(argc, argv, "--elev")); cam.pitch = -cam.cabin; cam.elevState = 1; } // отладка лифта

    // --- Отладка: найти клетки заданного celltype во всех этажах эпизода (--scanct 0x56) ---
    if (const char* sc = argStr(argc, argv, "--scanct")) {
        int want = (int)std::strtol(sc, nullptr, 0);
        const Level& L = gd.levels[ep];
        std::printf("scanct эп%d ct=0x%02X:\n", ep + 1, want);
        for (int f = 0; f < L.floors; ++f)
            for (int y = 0; y < L.H; ++y)
                for (int x = 0; x < L.W; ++x)
                    if (L.cellType(f, x, y) == want)
                        std::printf("  этаж %2d  (%2d,%2d)\n", f, x, y);
        return 0;
    }
    // --- Отладка: сетка celltype вокруг клетки (--celldump "x y floor" [радиус --cdr]) ---
    if (const char* cd = argStr(argc, argv, "--celldump")) {
        int cx = 0, cy = 0, cf = floor; std::sscanf(cd, "%d %d %d", &cx, &cy, &cf);
        int r = argInt(argc, argv, "--cdr", 8);
        const Level& L = gd.levels[ep];
        std::printf("celldump эп%d этаж%d центр(%d,%d) r=%d  (#=стена, *=центр)\n     ", ep + 1, cf, cx, cy, r);
        for (int x = cx - r; x <= cx + r; ++x) std::printf("%3d", x);
        std::printf("\n");
        for (int y = cy - r; y <= cy + r; ++y) {
            std::printf("y%3d ", y);
            for (int x = cx - r; x <= cx + r; ++x) {
                if (x < 0 || y < 0 || x >= L.W || y >= L.H) { std::printf("  ."); continue; }
                uint8_t ct = L.cellType(cf, x, y);
                char mark = (x == cx && y == cy) ? '*' : (cellRenderWall(ct) ? '#' : ' ');
                std::printf("%c%02X", mark, ct);
            }
            std::printf("\n");
        }
        return 0;
    }
    // --- Отладка: скан НЕОБРАБОТАННЫХ celltype по всем эпизодам/этажам (--ctscan) ---
    // Помечает celltype, которые НЕ рисуются ничем в порту (не стена/декор/пикап/враг/дверь/лифт/пусто) —
    // кандидаты в «декор-трупы/остатки», которые игра ставит на карту как окружение. Юзер: трупы/остатки = декор.
    if (argStr(argc, argv, "--ctscan")) {
        const bool full = argStr(argc, argv, "--ctfull") != nullptr;
        for (int e = 0; e < gd.episodes(); ++e) {
            const Level& L = gd.levels[e];
            int hist[256] = {0};
            for (int f = 0; f < L.floors; ++f)
                for (int y = 0; y < L.H; ++y)
                    for (int x = 0; x < L.W; ++x) {
                        uint8_t ct = L.cellType(f, x, y); DecorDef dd;
                        bool handled = (ct == 0) || cellRenderWall(ct) || cellRendersDoor(ct) ||
                                       decorForCt(ct, dd) || itemBillboardForCt(ct, dd) || (enemyGfxSlot(ct) >= 0) ||
                                       ctElevUp(ct) || ctElevDown(ct) || ctElevUpdn(ct) || (ct == 0x18);
                        if (full ? (ct != 0) : !handled) hist[ct]++;
                    }
            bool any = false; for (int c = 0; c < 256; ++c) if (hist[c]) any = true;
            if (!any) continue;
            std::printf("=== эп%d: celltype ===\n", e + 1);
            for (int c = 0; c < 256; ++c) if (hist[c]) {
                uint8_t ct = (uint8_t)c; DecorDef dd;
                const char* cls = cellRenderWall(ct) ? "WALL/DOOR" : decorForCt(ct, dd) ? "decor" :
                                  itemBillboardForCt(ct, dd) ? "pickup" : (enemyGfxSlot(ct) >= 0) ? "enemy" :
                                  (ct == 0x18) ? "map-fire" : (ctElevUp(ct)||ctElevDown(ct)||ctElevUpdn(ct)) ? "elev" : "??? НИЧЕГО";
                std::printf("  0x%02X : %4d клеток | maptype=%d icon=%d | %s\n", c, hist[c],
                            cellTable().maptype[ct], cellIcon(ct), cls);
            }
        }
        return 0;
    }
    // --- Отладка: найти все клетки лифта в эпизоде (--findelev), печатает floor/x/y/ct/класс ---
    if (argStr(argc, argv, "--findelev")) {
        const Level& L = gd.levels[ep];
        int total = 0;
        for (int f = 0; f < L.floors; ++f)
            for (int y = 0; y < L.H; ++y)
                for (int x = 0; x < L.W; ++x) {
                    uint8_t ct = L.cellType(f, x, y);
                    const char* cls = ctElevUp(ct) ? "UP-cabin" : ctElevDown(ct) ? "DOWN-cabin"
                                    : ctElevUpdn(ct) ? "UPDOWN" : ctElevArea(ct) ? "area"
                                    : (ct == 0x30) ? "shaft-wall"
                                    : isStairProfileCT(ct) ? "STAIR-wall" : isStairFloorCT(ct) ? "STAIR-floor" : nullptr;
                    if (cls) { std::printf("  этаж=%2d (%2d,%2d) ct=0x%02X %-11s renderWall=%d blocks=%d\n", f, x, y, ct, cls, cellRenderWall(ct)?1:0, cellBlocks(ct)?1:0); ++total; }
                }
        std::printf("ep%d: найдено клеток лифта: %d\n", ep, total);
        return 0;
    }
    // --- Отладка: трасса поездки лифта (--simelev "x y floor"), печатает cabin/floor/pitch по кадрам ---
    if (const char* se = argStr(argc, argv, "--simelev")) {
        int sx = 0, sy = 0, sf = 0; std::sscanf(se, "%d %d %d", &sx, &sy, &sf);
        Camera sc{}; sc.px = sx + 0.4; sc.py = sy + 0.5; sc.floor = sf; sc.dirX = 1; sc.dirY = 0;
        sc.pxI = (int)std::lround(sc.px * 256.0); sc.pyI = (int)std::lround(sc.py * 256.0);  // 8.8 (центрирование клампит их)
        const Level& L = gd.levels[ep];
        std::printf("simelev старт (%d,%d) этаж %d, ct=0x%02X\n", sx, sy, sf, L.cellType(sf, sx, sy));
        // первый кадр со «входом в клетку» — триггер старта
        rcUpdateTransit(sc, L, true);
        for (int i = 0; i < 200; ++i) {
            bool busy = rcUpdateTransit(sc, L, false);
            if (i % 4 == 0 || sc.elevState == 0 || sc.elevState == 2 || sc.elevState == -2)
                std::printf("  k%3d: cabin=%+5.0f pitch=%+5.0f этаж=%2d elev=%+d pos=(%.3f,%.3f) ang=%3.0f ct=0x%02X %s\n",
                            i, sc.cabin, sc.pitch, sc.floor, sc.elevState, sc.px, sc.py, sc.ang512,
                            L.cellType(sc.floor, (int)sc.px, (int)sc.py), busy ? "ride" : "");
            // СТОП: приехал (elevState ±2) или простаивает без наклона
            if ((sc.elevState == 2 || sc.elevState == -2) || (sc.elevState == 0 && i > 2 && sc.cabin == 0.0)) {
                std::printf("  СТОП на k%d, этаж=%d, elev=%+d\n", i, sc.floor, sc.elevState); break;
            }
        }
        return 0;
    }

    // --- Headless: дамп в PPM, без окна ---
    if (const char* mw = argStr(argc, argv, "--dumpmusic")) {   // отладка: "song:secs:out.wav" (headless, без аудио)
        int song = 0; double secs = 10; char path[512] = "music.wav";
        std::sscanf(mw, "%d:%lf:%511s", &song, &secs, path);
        dualYm2612() = hasFlag(argc, argv, "--dual-ym2612");
        snd::load(rom, gd.sndSamp, gd.sndPatch, gd.sndSeq, gd.sndSfx, gd.sndSfxCount);
        return snd::renderMusicWav(song, secs, path) ? 0 : 1;
    }
    if (const char* dump = argStr(argc, argv, "--dump")) {
        { int di = argInt(argc, argv, "--dooriter", 15);   // степень открытия дверей в дампе (отладка)
          if (mode == 3) for (int i = 0; i < di; ++i) rcUpdateDoors(cam.floor, cam.px, cam.py, gd.levels[ep]); }
        for (int i = 0, af = argInt(argc, argv, "--animframe", 0); i < af; ++i) {
            wallAnim.update();                              // прокрутить N игр.кадров анимации стен (отладка)
            if (isZtCampaign(gd.build)) tickPanorama();
        }
        for (int i = 0, tt = argInt(argc, argv, "--trainticks", 0); i < tt; ++i)   // ⭐прокрутить FSM поезда ZTU
            train.tick(gd.levels[ep], (int)cam.px, (int)cam.py, cam.floor);        //   (ROM-тики; отладка дампом)
        for (int i = 0, tt = argInt(argc, argv, "--junetrainticks", 0); i < tt; ++i) {
            const int floorBeforeTrain = cam.floor;
            juneTrain.tick(gd.levels[ep], cam);                                     // BZT June: BA258
            if (cam.floor != floorBeforeTrain) holdJunePlanAScroll(juneHscrollStamp());
            else                                tickJuneVisual();
        }
        decorFrame() = argInt(argc, argv, "--animframe", 0);  // фаза анимации декора (вентилятор/мигание)
        if (ztReleaseEffects() && mode == 3)
            decorFrame() = (decorFrame() - 1) & 0xffff;  // final update below publishes the requested first frame
        if (const char* w = argStr(argc, argv, "--weap")) {   // отладка: показать ствол N в руках
            int wi = (int)std::strtol(w, nullptr, 0);
            if (wi >= 1 && wi < 15) { inv.addItem(wi); inv.ammo[wi] = ITEMS[wi].ammoPickup;
                                      inv.sel = (int)inv.carried.size() - 1; inv.syncCurrent(); }
            else inv.current = -1;
        }
        if (argStr(argc, argv, "--fullinv")) {                // отладка: весь инвентарь (неогранич.) для HUD-карусели
            inv.unlimited = true;
            for (int i = 1; i < 15; ++i) { inv.addItem(i); inv.ammo[i] = 99; }
            inv.sel = argInt(argc, argv, "--sel", 0); inv.syncCurrent();
        }
        if (const char* fg = argStr(argc, argv, "--fighter")) { int v = std::atoi(fg); if (v >= 0 && v <= 4) { playerFighter() = v; applyFighterStart(v); } }  // боец 0..4 (перки + стартовый инвентарь; в дампе экрана выбора нет)
        if (const char* fr = argStr(argc, argv, "--fire")) {
            inv.fire = std::atoi(fr);
            if (usesZtGameplay(gd.build) && heldDisplayKind(inv.current) == 0) inv.heldRenderFire = inv.fire;
            if (inv.current == 11 || (usesZtGameplay(gd.build) && heldDisplayKind(inv.current) >= 2))
                inv.heldRenderFire = std::max(0, inv.fire - 1);
        }
        if (const char* pv = argStr(argc, argv, "--punchvar"))  inv.punchVariant = std::atoi(pv);  // отладка: тип удара 0/1/2
        if (const char* ps = argStr(argc, argv, "--punchside")) inv.punchSide = std::atoi(ps);     // отладка: рука 0/1
        if (const char* hp = argStr(argc, argv, "--hp")) player().hp = std::atoi(hp);  // отладка: HP игрока (полоска)
        if (const char* fl = argStr(argc, argv, "--testflash")) player().flashCram = (int)std::strtol(fl, nullptr, 0);  // отладка: CRAM-слово вспышки (8..15 урон, 0xFFF смерть)
        if (argStr(argc, argv, "--mapids")) mapShowIds() = true;        // карта: показать cell ID (для дампа)
        if (argStr(argc, argv, "--god")) player().godmode = true;       // отладка: бессмертие в дампе
        if (argStr(argc, argv, "--freeze")) enemiesFrozen() = true;     // отладка: враги замерли в дампе
        if (mode == 3 && enemiesOn) spawnEnemiesFromLevel(gd.levels[ep], floor);   // враги этажа (для дампа/отладки)
        if (mode == 3) spawnMapFires(gd.levels[ep], floor);                        // карта-огонь 0x18 (для дампа)
        if (const char* sa = argStr(argc, argv, "--spawnahead")) {                 // отладка: враг ПЕРЕД камерой (имя или hex celltype)
            static const std::pair<const char*, uint8_t> EN[] = {{"sgt",0x29},{"fh",0x2A},{"imp",0x2B},{"hydaca",0x65},
                {"revenant",0x66},{"boss1",0x67},{"dog",0x68},{"fhsf",0x69},{"boss3",0x6A},{"boss2",0x6B}};
            uint8_t ct = 0; std::string n = sa; for (auto& c : n) c = (char)tolower((unsigned char)c);
            for (auto& p : EN) if (n == p.first) { ct = p.second; break; }
            if (!ct) ct = (uint8_t)std::strtol(sa, nullptr, 0);
            double d = argStr(argc, argv, "--spawndist") ? std::atof(argStr(argc, argv, "--spawndist")) : 2.5;
            if (ct) spawnEnemyByType(cam.floor, cam.px + cam.dirX * d, cam.py + cam.dirY * d, ct);
        }
        for (int t = 0, n = argInt(argc, argv, "--simticks", 0); t < n; ++t) {
            updateJuneNicheWalls(gd.levels[ep], cam);
            updateActors(gd.levels[ep], cam, &inv);
            tickPanorama();
            tickJuneVisual();
        }  // отладка: прокрутить N игровых тиков
        if (argStr(argc, argv, "--poolstat")) {                        // отладка: занятость пула/статик-мира/маркеров
            int used = 0, en = 0, co = 0;
            for (auto& a : actors()) if (a.active) { ++used; if (a.think == AT_ENEMY) ++en; else if (a.think == AT_CORPSE) ++co; }
            std::printf("poolstat: pool=%d/%d enemies=%d corpses=%d static=%zu pending=%zu\n",
                        used, MAX_ACTORS, en, co, staticActors().size(), pendingSpawns().size());
        }
        if (int kt = argInt(argc, argv, "--killspawned", -1); kt >= 0) {   // отладка: убить ПОСЛЕДНЕГО заспавненного врага + прокрутить N тиков
            for (int i = (int)actors().size() - 1; i >= 0; --i) if (actors()[i].active && actors()[i].think == AT_ENEMY) {
                Actor& a = actors()[i]; hitEnemy(a, a.hp + 1, cam.px, cam.py, 0x400,
                                                argInt(argc, argv, "--hitweapon", -1)); break; }
            for (int t = 0; t < kt; ++t) { updateJuneNicheWalls(gd.levels[ep], cam); updateActors(gd.levels[ep], cam, &inv); }
            for (auto& a : actors()) if (a.active && (a.think == AT_ENEMY || a.think == AT_CORPSE) && a.srcType >= 0x60)
                std::printf("killspawned: think=%d hitT=%d hp=%d state=%d @(%.1f,%.1f)\n", a.think, a.hitT, a.hp, a.state, a.x, a.y);
        }
        if (argStr(argc, argv, "--desttest")) {                        // отладка: разрушить все разруш./секрет-клетки этажа
            Level& L = gd.levels[ep]; int n = 0, sx = -1, sy = -1; uint8_t sct = 0, sid = 0;
            for (int yy = 0; yy < L.H; ++yy) for (int xx = 0; xx < L.W; ++xx) {
                uint8_t ct = L.cellType(floor, xx, yy);
                if (wallIsDestructible(ct)) { if (sx < 0) { sx = xx; sy = yy; sct = ct; sid = L.cellId(floor, xx, yy); } requestDestruct(floor, xx, yy); ++n; }
            }
            applyDestruct(L);
            if (sx >= 0) std::printf("desttest: %d разруш.клеток; пример (%d,%d): cellId %d→%d, celltype 0x%02X→0x%02X\n",
                                     n, sx, sy, sid, L.cellId(floor, sx, sy), sct, L.cellType(floor, sx, sy));
        }
        if (argStr(argc, argv, "--shootray")) { double hx, hy; damageRay(gd.levels[ep], floor, cam.px, cam.py, cam.dirX, cam.dirY, 10, hx, hy);
            std::printf("shootray: hit (%.2f,%.2f), очередь разрушения=%zu\n", hx, hy, destructQueue().size()); }
        if (argStr(argc, argv, "--hydtest")) {   // отладка: 3 Hydaca в ряд, выстрел в ближнюю, 120 тиков — лог смертей
            inv.addItem(8); inv.ammo[8] = 99; inv.syncCurrent();
            double bx = cam.px + cam.dirX * 2.0, by = cam.py + cam.dirY * 2.0;
            spawnEnemyByType(cam.floor, bx, by, 0x65);
            spawnEnemyByType(cam.floor, bx + cam.dirX * 1.2, by + cam.dirY * 1.2, 0x65);
            spawnEnemyByType(cam.floor, bx + cam.dirX * 2.4, by + cam.dirY * 2.4, 0x65);
            { double hz = argInt(argc, argv, "--hydceil", 0) ? 1.0 : 0.0;   // --hydceil 1 → все на потолке
              for (auto& a : actors()) if (a.active && a.think == AT_ENEMY) { a.z = hz; a.variant = hz > 0.5 ? 1 : 0; a.state = 1; a.aimX = a.x; a.aimY = a.y; } }
            auto dumpHyd = [&](const char* tag) {
                std::printf("[%s]", tag);
                int i = 0;
                for (auto& a : actors()) { if (!a.active) { ++i; continue; }
                    if (a.think == AT_ENEMY && a.srcType == 0x65)
                        std::printf(" E#%d(hp=%d st=%d z=%.2f vz=%.3f pos=%.1f,%.1f)", i, a.hp, a.state, a.z, a.vz, a.x, a.y);
                    if (a.think == AT_CORPSE && a.srcType == 0x65)
                        std::printf(" C#%d(pos=%.1f,%.1f)", i, a.x, a.y);
                    ++i; }
                std::printf("\n"); };
            dumpHyd("spawn");
            fireSpawn(inv, gd.levels[ep], cam, true, gd.build == Build::BZT_June);
            dumpHyd("shot");
            for (int t = 0; t < 120; ++t) { updateJuneNicheWalls(gd.levels[ep], cam); updateActors(gd.levels[ep], cam, &inv);
                if (t == 0 || t == 5 || t == 20 || t == 60 || t == 119) { char b[8]; std::snprintf(b, 8, "t%d", t); dumpHyd(b); } }
            return 0;
        }
        const bool shot = argStr(argc, argv, "--shoot") != nullptr;
        const bool flame = shot && usesZtGameplay(gd.build) && inv.current == 13;
        const int holdTicks = argInt(argc, argv, "--holdticks", 1);
        if (flame) beginZtFlame(inv);
        else if (shot) fireSpawn(inv, gd.levels[ep], cam, true, gd.build == Build::BZT_June);
        const int steps = std::max(0, argInt(argc, argv, "--shoot", 0));
        auto dumpTick = [&](int tick) {
            updateActors(gd.levels[ep], cam, &inv);
            if (flame) {
                updateHeld(inv);
                updateZtFlame(inv, gd.levels[ep], cam, tick < holdTicks);
            }
        };
        for (int i = 0; i < steps; ++i) {
            updateJuneNicheWalls(gd.levels[ep], cam);
            dumpTick(i);
        }
        if (mode == 3) {
            collectAlarmCams(gd.levels[ep], floor);
            dumpTick(steps);
            applyDestruct(gd.levels[ep]);
            pushCameraBillboards(floor);
        }
        if (int nt = argInt(argc, argv, "--snipticks", 0)) {   // отладка: прокрутить N тиков снайпера (спавн+фазы), как если стоим на 0x27/0x28
            int angRam = ((int)std::lround(camDirToAng512(cam)) + 128) & 0x1FF;
            for (int i = 0; i < nt; ++i) snip::tick(true, angRam);
            std::printf("snip: active=%d phase=0x%02X lives=%d win=0x%02X ric=%d\n",
                        (int)snip::st().active, snip::st().phase, snip::st().lives, snip::st().window, (int)snip::st().ricOk);
        }
        if (argStr(argc, argv, "--probe")) { int cx = (int)(cam.px + cam.dirX * 0.7), cy = (int)(cam.py + cam.dirY * 0.7);
            std::printf("probe (%d,%d): cellId %d celltype 0x%02X\n", cx, cy, gd.levels[ep].cellId(floor, cx, cy), gd.levels[ep].cellType(floor, cx, cy)); }
        if (argStr(argc, argv, "--actordbg")) std::fprintf(stderr, "CAM @(%.2f,%.2f) dir(%.2f,%.2f) floor=%d HP=%d\n", cam.px, cam.py, cam.dirX, cam.dirY, cam.floor, player().hp);
        if (argStr(argc, argv, "--actordbg")) for (auto& a : actors()) if (a.active)
            std::fprintf(stderr, "actor think=%d state=%d ct=0x%02X hp=%d burned=%d timer=%d juneHit=%d/%d @(%.2f,%.2f)\n",
                a.think, a.state, a.srcType, a.hp, a.burned, a.timer, a.juneHitState, a.juneHitTimer, a.x, a.y);
        if (const char* pa = argStr(argc, argv, "--postang")) {   // отладка: развернуть камеру ПОСЛЕ симуляции (навестись на труп сзади)
            double a = std::atof(pa) * 3.14159265 / 180.0; cam.dirX = std::cos(a); cam.dirY = std::sin(a); }
        if (const char* px = argStr(argc, argv, "--postpx")) cam.px = std::atof(px);
        if (const char* py = argStr(argc, argv, "--postpy")) cam.py = std::atof(py);
        if (const char* di = argStr(argc, argv, "--dumpidx")) faDumpIdxPath() = di;  // почисленный дамп нат-индексов стен
        if (viewProfile && !custom::importProfile(viewProfile)) {
            std::fprintf(stderr,"Cannot read custom view profile: %s\n",viewProfile);
            return 2;
        }
        bool wideDump = mode == 3 && reference && usesZtGameplay(gd.build) && gameView() != GameView::Classic;
        for (auto flag : {"--selscreen","--brief","--segadump","--titledump","--gameover","--dayone",
                          "--juneoptions","--bootdump","--pause","--menu","--pwdump"})
            if (argStr(argc, argv, flag)) wideDump = false;
        if (wideDump) {
            int w = 1280, h = 720;
            if (auto size = argStr(argc, argv, "--view-size")) {
                if (std::sscanf(size, "%dx%d", &w, &h) != 2 || w < 1 || h < 1) return 2;
            }
            wideFrame.resize(gameview::layoutFor(gameView(), w, h));
        }
        render(fb, gd, ep, floor, mode, grid, cam, meta, zbuf, faithful, reference, inv, wideDump ? &wideFrame : nullptr);
        if (const char* ss = argStr(argc, argv, "--selscreen")) {  // отладка: дамп экрана выбора «N[:dead[:slideT[:dir]]]»
            SelectState dss; dss.cursor = std::atoi(ss); const char* d = std::strchr(ss, ':');
            if (d && std::atoi(d + 1)) dss.dead[dss.cursor] = true;   // ":1" → DECEASED
            if (d) { const char* d2 = std::strchr(d + 1, ':');       // ":T:dir" → форс слайд-перехода (для проверки анимации)
                if (d2) { dss.slideT = std::atoi(d2 + 1); const char* d3 = std::strchr(d2 + 1, ':');
                          dss.slideDir = d3 ? std::atoi(d3 + 1) : 1; dss.slidePrev = (dss.cursor - dss.slideDir + 5) % 5; } }
            if (gd.build == Build::BZT_June) drawJuneSelectScreen(fb, gd, dss);
            else drawSelectScreen(fb, gd, dss);
        }
        if (const char* br = argStr(argc, argv, "--brief")) {  // отладка: дамп заставки «N[:scroll]»
            BriefingState bs; bs.idx = std::atoi(br); const char* d = std::strchr(br, ':');
            if (d) bs.scroll = std::atoi(d + 1);
            drawBriefing(fb, gd, bs, 2);
        }
        if (const char* sd = argStr(argc, argv, "--segadump")) {    // отладка: дамп SEGA-заставки --segadump <кадр>
            fb.clear(0xFF000000u);
            double sc = (double)FBW / 320.0; { double sy = (double)FBH / 224.0; if (sy < sc) sc = sy; }
            int vpW = (int)(320 * sc), vpH = (int)(224 * sc), vpX = (FBW - vpW) / 2, vpY = (FBH - vpH) / 2;
            std::vector<uint32_t> sfr(320 * 224, 0xFF000000u);
            segai::renderSegaFrame(gd, std::atoi(sd), sfr.data());
            for (int y = 0; y < vpH; ++y) { int ny = (int)(y / sc); if (ny > 223) ny = 223;
                for (int x = 0; x < vpW; ++x) { int nx = (int)(x / sc); if (nx > 319) nx = 319;
                    fb.put(vpX + x, vpY + y, sfr[(size_t)ny * 320 + nx]); } }
        }
        if (const char* td = argStr(argc, argv, "--titledump")) {   // отладка: титул release=<frame>; June=<selected command 0/1>
            if (gd.build == Build::BZT_June) {
                drawJuneTitleScreen(fb, gd, true, std::atoi(td) & 1);
            } else {
            fb.clear(0xFF000000u);
            double sc = (double)FBW / 320.0; { double sy = (double)FBH / 224.0; if (sy < sc) sc = sy; }
            int vpW = (int)(320 * sc), vpH = (int)(224 * sc), vpX = (FBW - vpW) / 2, vpY = (FBH - vpH) / 2;
            std::vector<uint32_t> tf(320 * 224);
            ttl::renderTitleFrame(gd, std::atoi(td), 1, tf.data());
            for (int y = 0; y < vpH; ++y) { int ny = (int)(y / sc); if (ny > 223) ny = 223;
                for (int x = 0; x < vpW; ++x) { int nx = (int)(x / sc); if (nx > 319) nx = 319;
                    fb.put(vpX + x, vpY + y, tf[(size_t)ny * 320 + nx]); } }
            }
        }
        if (const char* go = argStr(argc, argv, "--gameover")) {   // June handler #5: "episode[:printed-lines]"
            int ge = std::atoi(go), lines = 7; const char* colon = std::strchr(go, ':');
            if (colon) lines = std::atoi(colon + 1);
            if (gd.build == Build::BZT_June) drawJuneGameOverScreen(fb, gd, ge, lines);
        }
        if (const char* db = argStr(argc, argv, "--dayone")) {    // June handler #0: stage[:VSRAM-scroll]
            int stage = std::atoi(db), scroll = 0; const char* colon = std::strchr(db, ':');
            if (colon) scroll = std::atoi(colon + 1);
            if (gd.build == Build::BZT_June) drawJuneTypewriterScreen(fb, gd.juneDayOne, stage, scroll);
        }
        if (const char* jo = argStr(argc, argv, "--juneoptions")) { // A8FD8: selected row (0..5)
            if (gd.build == Build::BZT_June)
                drawJuneOptionsScreen(fb, gd, std::atoi(jo), false, true, true, 0);
        }
        if (const char* bd = argStr(argc, argv, "--bootdump")) {   // отладка: дамп заставки (0=копирайт, 1..22=technopop, 100+N=accolade, 200+N=лого мода)
            fb.clear(0xFF000000u);
            int fi = std::atoi(bd);
            const std::vector<uint32_t>* img = (fi >= 200) ? (fi - 200 < (int)gd.logoFrames.size() ? &gd.logoFrames[fi - 200] : nullptr)
                : (fi >= 100) ? (fi - 100 < (int)gd.accoladeFrames.size() ? &gd.accoladeFrames[fi - 100] : nullptr)
                : (fi == 0) ? &gd.copyrightScreen
                : (fi - 1 < (int)gd.introFrames.size() ? &gd.introFrames[fi - 1] : nullptr);
            if (img && !img->empty()) {
                double sc = (double)FBW / 320.0; { double sy = (double)FBH / 224.0; if (sy < sc) sc = sy; }
                int vpW = (int)(320 * sc), vpH = (int)(224 * sc), vpX = (FBW - vpW) / 2, vpY = (FBH - vpH) / 2;
                for (int y = 0; y < vpH; ++y) { int ny = (int)(y / sc); if (ny > 223) ny = 223;
                    const uint32_t* src = &(*img)[(size_t)ny * 320];
                    for (int x = 0; x < vpW; ++x) { int nx = (int)(x / sc); if (nx > 319) nx = 319; fb.put(vpX + x, vpY + y, src[nx]); } }
            }
        }
        if (argStr(argc, argv, "--pause")) {                                    // отладка: дамп меню паузы (Tab)
            std::vector<std::string> pls;
            if (gd.build == Build::BZT_June) {
                pls = {floor > 0 ? "*SECURED*" : "", "*NOT SECURED*", ""};
            } else {
                pauseMap.open(floor);
                pls = pauseMap.lines(gd, ep, false, {}, {});
            }
            drawPauseMap(fb, gd, ep, floor, cam, &pls, &inv);
        }
        HudMessages dmsg;
        if (const char* tm = argStr(argc, argv, "--testmsg")) {   // отладка: HUD-сообщение в дампе
            dmsg.translation = translated;
            if (!std::strcmp(tm, "health-low")) dmsg.push(ztmsg::HEALTH_LOW);
            else if (!std::strcmp(tm, "health-critical")) dmsg.push(ztmsg::HEALTH_CRITICAL);
            else if (!std::strcmp(tm, "ammo-low")) dmsg.push(ztmsg::AMMO_LOW);
            else if (int id = std::atoi(tm); id > 0) dmsg.pushItem(id);
            if (const char* ef = argStr(argc, argv, "--testfloor")) {   // «ENTERING X»: --testfloor "ep:floor" (0-based)
                int te = 0, tf = 0; std::sscanf(ef, "%d:%d", &te, &tf);
                dmsg.pushFloor(te, tf - 1, tf);
            }
            if (dmsg.queue.empty()) dmsg.push(ztmsg::FLOOR_SECURED);
            dmsg.showFrames = 999; dmsg.update();
            if (reference && !wideDump) { const int msc = (HUD_W * 2) / HUD_W;             // как игровой цикл: ЖК-панель кокпита
                             const int vx0 = (FBW - HUD_W * 2) / 2, vy0 = (FBH - HUD_H * 2) / 2;
                             dmsg.draw(fb, vx0 + 16*msc, vy0 + 160*msc, msc, gd.hudIconPal.c[7], &gd.font); }
            else if (!wideDump) dmsg.draw(fb, 14, FBH - 188, 2, gd.hudIconPal.c[7], &gd.font);
        }
        if (argStr(argc, argv, "--menu")) { // отладка: наложить меню настроек (значение = номер страницы 0..NPAGE-1)
            initKeyBinds();                 // биндинги/имена (в --dump путь до обычной инициализации не доходит)
            int mp = std::atoi(argStr(argc, argv, "--menu"));   // -1=корень; 0..4=OPTIONS стр.; 10+N=DEBUG стр.N
            if (mp < 0)       { menuMode() = 0; mp = 0; }
            else if (mp >= 10){ menuMode() = 2; mp -= 10; if (mp >= menu::NPAGE_DBG) mp = 0; }
            else              { menuMode() = 1; if (mp > menu::CUSTOM_PAGE) mp = 0; }
            menuPreGame() = (menuMode() == 1);   // дамп опций с титульного экрана
            if (menuMode() == 1 && mp == menu::CUSTOM_PAGE) {
                menu::editor::page(argInt(argc,argv,"--section",0)%int(std::size(custom::pages)));
                menu::editor::draw(fb,"");
            } else if (menuMode() == 1 && mp == menu::PAD_PAGE) {
                pad::Gamepad gp;
                gp.settings.load(dataRoot() + "/ztpp_gamepad.ini");
                pad::Menu(gp).draw(fb, 0);
            } else drawMenu(fb, 0.07, 0.04, 60, 1.0, mp, noclip, true,
                     gd.build == Build::BZT_June, "");
        }
        if (argStr(argc, argv, "--pwdump")) {   // отладка: экран ввода пароля (значение = префилл буфера, опц.)
            pwscr::st().open();
            const char* pre = argStr(argc, argv, "--pwdump");
            if (pre && pre[0] && pre[0] != '-') pwscr::st().buf = pre;
            pwscr::st().cx = 3; pwscr::st().cy = 2;   // курсор на 'U' для наглядности
            if ((int)pwscr::st().buf.size() == pwscr::PW_LEN) {   // полный пароль → сообщение принят/ошибка
                ztpass::PwState pst;
                if (ztpass::decode(pwscr::st().buf.c_str(), pst)) pwscr::st().ok(); else pwscr::st().fail();
            }
            pwscr::render(fb, gd.selFont);
        }
        if (wideDump) {
            wideFrame.compose(fb,(FBW-HUD_W*2)/2,(FBH-HUD_H*2)/2);
            dmsg.drawExpanded(wideFrame.frame,wideFrame.layout,gd.font,gd.hudIconPal.c[7]);
        }
        if (!writePPM(wideDump ? wideFrame.frame : fb, dump)) { std::fprintf(stderr, "Не удалось записать %s\n", dump); return 1; }
        std::printf("Записано %s (эп %d, этаж %d, режим %d)\n", dump, ep + 1, cam.floor, mode);
        return 0;
    }

#ifdef ZTPP_NO_SDL
    std::fprintf(stderr, "Собрано без SDL. Используйте --dump out.ppm\n");
    return 1;
#else
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) { std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    const char* modeName[] = {"celltype", "textured", "wall-atlas", "fps-3d"};
    bool running = true, dirty = true;
    double moveSpd = 0.102875, turnSpd = 0.074; // настраиваемые: O/P движение, K/L вращение (дефолты = ztpp_settings.ini)
    int frameLimit = 15;                        // лимит кадров (5..60), регулируется в меню

    // --- Настройки: автозагрузка из файла (меню ESC сохраняет туда же) ---
    initKeyBinds();                               // дефолты биндингов ДО загрузки (авто-ini запишет реальные клавиши, не нули)
    static std::string cfgPathStr = profilePath("ztpp_settings.ini");   // ⭐контур данных: per-ROM профиль
    const char* CFG_PATH = cfgPathStr.c_str();
    { double st = faHStretch(); bool gm = gameMapMode();
      const bool loaded = loadSettings(CFG_PATH, moveSpd, turnSpd, st, frameLimit, enemySpeedScale(), faithful, noclip, reference, enemiesOn, gm);
      if (loaded) {
          faHStretch() = st; gameMapMode() = gm;
          if (frameLimit < 5) frameLimit = 5; if (frameLimit > 60) frameLimit = 60;
          // Legacy configs used 0.8 as the default enemy speed.
          if (std::fabs(enemySpeedScale() - 0.8) < 1e-6) enemySpeedScale() = 1.0;
          std::printf("Настройки загружены из %s\n", CFG_PATH);
      } else {
          soundOn() = true;
      }
      launcherAudio.apply(romId);
      if (viewProfile && !custom::importProfile(viewProfile)) {
          std::fprintf(stderr,"Cannot read custom view profile: %s\n",viewProfile);
          return 2;
      }
      if (viewOption) selectGameView(viewOption);
      if (shadingOption) selectShading(shadingOption);
      if (gradientOption) selectGradient(gradientOption);
      megaScaling() = argInt(argc, argv, scalingFlag, megaScaling()) != 0;
      if (!loaded) {
          saveSettings(CFG_PATH, moveSpd, turnSpd, faHStretch(), frameLimit, enemySpeedScale(),
                       faithful, noclip, reference, enemiesOn, gameMapMode());
      }
    }
    const auto size = fittedWindowSize();
    char wtitle[64]; std::snprintf(wtitle, sizeof wtitle, "ztpp v%s — Zero Tolerance", ztppVersion());
    SDL_Window* win = SDL_CreateWindow(wtitle,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, size.x, size.y, SDL_WINDOW_RESIZABLE);
    // ⭐macOS press-and-hold фикс: SDL2 стартует с АКТИВНЫМ text input → удержание буквы вызывало
    // системный попап альтернативных символов (юзер). Гасим; Start — только консоль/ввод пароля.
    SDL_StopTextInput();
    ztppApplyWindowIcon(win);                      // ⭐иконка ZTPP (logo_data.hpp): окно (Win/Linux) + Dock (macOS)
    // без vsync — лимит кадров регулируем вручную (настройка 5..60)
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING, FBW, FBH);

    if (!win || !ren || !tex) {
        std::fprintf(stderr, "SDL video: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    input::Router controls;
    controls.pad.start(dataRoot());
    pad::Menu gamepadMenu(controls.pad);
    if (firstUse && !rememberLevelHack(romId))
        std::fprintf(stderr, "Could not remember Level Hack approval for this ROM.\n");
    snd::pcm::configure(gd.build);
    snd::load(rom, gd.sndSamp, gd.sndPatch, gd.sndSeq, gd.sndSfx, gd.sndSfxCount);   // PCM/GEMS-банки билда + открытие аудио
    initKeyBinds();                               // биндинги клавиш: дефолты для незаданных ini + экранные имена
    if (REFERENCE_ONLY) { faithful = true; reference = true; }   // ВРЕМЕННО: держим reference-режим (перебиваем ini)
    applyFullscreen(win);                         // применить сохранённый режим фуллскрина
    msgs.showFrames = 20;                        // ⭐ROM -0x76f0=0x14=20 сим-тиков (фикс-timestep: тик=ROM-тик)
    snd::musicEnabled() = musicOn();            // тумблер Music из настроек (ini) → звуковая подсистема
    bool menu = false;                          // меню настроек открыто (ESC)
    // (ввод пароля вынесен в отдельный экран pwscr — сетка ROM 58054 + клавиатура)
    int menuPage = 0;                            // страница меню настроек (0..NPAGE-1)
    char menuStatus[192] = "";
    auto clampd = [](double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); };

    auto setFloor = [&](int nf) {
        if (nf < 0 || nf >= gd.levels[ep].floors) return;
        floor = nf; dirty = true;
        if (mode == 3) respawn();
        // Console/password floor selection is a fresh level load, not BA8A2:
        // the original init path clears the hscroll cache and loads this floor's env.
        resetJuneVisual();
    };
    std::vector<std::vector<uint8_t>> releaseEpisodeMaps;
    if (ztReleaseEffects())
        for (const Level& level : gd.levels) releaseEpisodeMaps.push_back(level.mapT);
    auto setEp = [&](int ne, bool keepCurrentMusic = false) {
        if (ne < 0 || ne >= gd.episodes()) return;
        if (ztReleaseEffects()) {
            deathAnim = 0;
            gd.levels[ne].mapT = releaseEpisodeMaps[ne];
            doorMap().clear(); doorHoldSet().clear();
            fireExtinguished().clear();
            decorFrame() = 0;
        }
        ep = ne; if (!keepCurrentMusic) snd::musicStop(); activeBg() = gd.bgForEpisode(ep);
        resetJuneBgMotion(gd.build == Build::BZT_June && ep == 0);
        dirty = true;
        if (mode == 3) respawn();
        gd.applyEpisodeAssets(ep);
        if (gd.build == Build::BZT_June) {
            resetBztPauseMapSeen();          // B951C: new episode data clears the packed seen-map.
            resetBztPauseMapScroll();        // B9828 floor transitions do not clear this; only a fresh episode does.
        }
        // wall/obj хранятся в самих объектах GameData, поэтому MetaCache видит их
        // после присваивания. CLUT и floor/ceiling — сырые буферы, их адрес меняется
        // при переключении эпизода June и должен быть обновлён явно.
        meta.shadeRampData = gd.shadeRamps.empty() ? nullptr : gd.shadeRamps.data();
        meta.fcTemplateData = gd.fcTemplates.empty() ? nullptr : gd.fcTemplates.data();
        ++meta.assetRevision;
        wallAnim.init(gd.levels[ep], meta); train.init(gd.levels[ep]);
        juneTrain.init(gd.levels[ep], cam.floor, gd.build == Build::BZT_June && ep == 2);
        resetJuneVisual();
        inv.reset(); fullInv = false; resetPlayerHP(); rcResetPickups(); clearActors(); clearWallState(); aEp = aFloor = -1;
    };  // новый эпизод → инвентарь/HP/актёры/стены с нуля (+поезд ZTU: ROM DE7F0)
    auto setMode = [&](int nm) { mode = nm; dirty = true; if (mode == 3) respawn(); };

    // ── ⭐ПАРОЛИ (ROM 58720/58a74, password.hpp — бит-в-бит): построение из текущего состояния + применение ──
    // status: −1 = ep·16+текущий этаж; иначе явный (ep<<4|floor; floor 0xF = «эпизод пройден», ROM 5801a)
    auto buildPasswordFor = [&](int status) -> std::string {
        ztpass::PwState st;
        for (int i = 0; i < 5; ++i) st.alive[i] = !selState.dead[i];
        for (int i = 0; i < 5; ++i) { st.weapons[i] = 0; st.ammoN[i] = 0; }
        for (int i = 0; i < 5 && i < (int)inv.carried.size(); ++i) {
            if (inv.carried[i] < 1) continue;
            st.weapons[i] = inv.carried[i];
            st.ammoN[i]   = inv.ammo[inv.carried[i]];
        }
        st.hp = player().hp;
        st.status = (status >= 0) ? status : ep * 16 + cam.floor;
        return ztpass::encode(st);
    };
    auto buildPassword = [&]() -> std::string { return buildPasswordFor(-1); };
    auto restoreSquad = [&](const ztpass::PwState& st) {
        for (int i = 0; i < 5; ++i) selState.dead[i] = !st.alive[i];
    };
    auto applyPassword = [&](const ztpass::PwState& st) {
        restoreSquad(st);
        // ⭐ROM 0x1062/0x107c: эпизод=(status>>4)&3, этаж=status&0xf — НАПРЯМУЮ (без ++nep; Boxing!!!=0x1f → эп1/эт15).
        int nep = (st.status >> 4) & 3, nfl = st.status & 15;
        if (nep >= gd.episodes()) nep = gd.episodes() - 1;
        if (nfl >= gd.levels[nep].floors) nfl = gd.levels[nep].floors - 1;
        // ⭐стек паролей (ROM 0x1094): слоты 0..N−1 = заглушки «*SECURED*», прогресс = N, эпизод-буфер пуст
        pwStack.assign((size_t)nfl, "*SECURED*");
        pwProgressFloor() = nfl; pwEpisodePass.clear();
        floor = nfl; cam.floor = nfl; msgFloor = nfl;
        setEp(nep);                                             // сброс инвентаря/актёров/стен
        floor = nfl; cam.floor = nfl; setFloor(nfl);            // respawn на этаж пароля
        inv.reset();
        if (!st.cheatFull)                                      // ⭐чит-слово = только варп, снаряжение бойца (не 5-ствольный лут)
            for (int i = 0; i < 5; ++i) if (st.weapons[i] > 0 && st.weapons[i] < 15) {
                inv.addItem(st.weapons[i]);
                inv.ammo[st.weapons[i]] = st.ammoN[i];
            }
        inv.syncCurrent();
        player().hp = st.hp;
        aEp = aFloor = -1; dirty = true;
    };
    // ⭐ПАРОЛЬ, ОЖИДАЮЩИЙ СТАРТА (ROM 0xfc0: буфер пароля декодируется при СТАРТЕ уровня, не сразу): применяется
    //   на переходе выбор→игра (ep/floor + снаряжение). Иначе START = обычная новая игра (этаж 0, инвентарь бойца).
    bool startPwPending = false; ztpass::PwState startPwState;
    const bool skipIntro = hasFlag(argc, argv, "--skip-intro") || hasFlag(argc, argv, "--nobrief");
    auto beginZtStart = [&]() {
        const int level = startPwPending ? startPwState.status : 0;
        const int page = skipIntro || gd.briefings.empty() ? -1 : ztStartingBriefing(gd.build, level);
        selState = {};
        if (startPwPending) restoreSquad(startPwState);
        selPending = false;
        gameOver = false;
        selFade = selFadeOut = 0;
        selectActive = page < 0;
        briefThenSelect = page >= 0;
        briefState = {page};
        briefQueue.clear();
        if (page == BR_INTRO) briefQueue.push_back(BR_MISSION);
        if (page == BR_DECOY) briefQueue.push_back(BR_CENTRAL);
    };
    auto closePassword = [&]() {
        auto& ps = pwscr::st();
        ps.close();
        SDL_StopTextInput();
        if (usesZtGameplay(gd.build) && selectActive && ps.doneClose && startPwPending) {
            beginZtStart();
            if (briefThenSelect) briefMusic(briefState.idx);
        }
    };
    // Обработчик действия экрана пароля (общий для клавиатуры и мыши).
    auto handlePwAct = [&](pwscr::Act a) {
        auto& ps = pwscr::st();
        if (a == pwscr::A_TYPED || a == pwscr::A_DELETED) snd::playSfx(0x69);
        else if (a == pwscr::A_CANCEL) closePassword();
        else if (a == pwscr::A_SUBMIT) {
            ztpass::PwState pst;
            if (ztpass::decode(ps.buf.c_str(), pst)) {   // ⭐валиден: НЕ стартуем игру (ROM: возврат в опции),
                startPwState = pst; startPwPending = true;  //  прогресс применится при СТАРТЕ уровня (ROM 0xfc0)
                int nep = (pst.status >> 4) & 3, nfl = pst.status & 15;
                std::snprintf(menuStatus, sizeof menuStatus, uiLang::tr("PASSWORD OK - EP %d FLOOR %d (press START)"), nep + 1, nfl);
                ps.ok(); snd::playSfx(0x69);              // зелёное «PASSWORD ACCEPTED», экран закроется сам
            } else { ps.fail(); snd::playSfx(0x6b); }    // «INCORRECT PASSWORD», буфер СОХРАНЯЕТСЯ
        }
    };

    // ── ⭐СЕЙВЫ DOOM-STYLE: ПОЛНОЕ состояние мира (грид уровня с разрушениями, актёры: враги/трупы/огни,
    // дорманты, двери, пикапы, камеры, потушенные огни, visited/floorSec и seen-карта June) + слоты 0..5. ──
    auto setVoice = [](bool enabled) {
        voiceOn() = enabled;
        if (!enabled) snd::stopVoice();
    };
    auto slotPath = [](int slot) {
        return profilePath(slot == 0 ? "ztpp_quick.sav" : "ztpp_save" + std::to_string(slot) + ".sav");
    };
    auto saveGameSlot = [&](int slot) -> bool {
        std::ofstream f(slotPath(slot)); if (!f) return false;
        const char* fn = (playerFighter() >= 0 && playerFighter() < (int)gd.fighters.size())
                            ? gd.fighters[playerFighter()].name.c_str() : "?";
        f << "ztppsave=3\n";
        if (ztReleaseEffects()) {
            f.precision(17);
            f << "worldtick=" << decorFrame() << "\n";
        }
        f << "desc=EP " << (ep + 1) << " FLOOR " << (cam.floor + 1) << "  " << fn << "  HP " << player().hp << "\n";
        f << "ep=" << ep << "\nfloor=" << cam.floor << "\nfighter=" << playerFighter()
          << "\nhp=" << player().hp << "\narmor=" << player().armor
          << "\npx=" << cam.px << "\npy=" << cam.py << "\ndirx=" << cam.dirX << "\ndiry=" << cam.dirY
          << "\nsel=" << inv.sel << "\nvisited=" << visitedFloors << "\nfloorsec=" << floorSecT << "\n";
        if (usesZtGameplay(gd.build)) f << "pickupcell=" << inv.pickupCell << "\npickupretry=" << inv.pickupRetry << "\n";
        if (usesZtGameplay(gd.build) && inv.laserUsed) f << "laserused=" << inv.laserUsed << "\n";
        if (usesZtGameplay(gd.build) && inv.flameUsed) f << "flameused=" << inv.flameUsed << "\n";
        for (int i = 0; i < 5; ++i) f << "dead" << i << "=" << (selState.dead[i] ? 1 : 0) << "\n";
        for (int i = 0; i < (int)inv.carried.size() && i < 5; ++i)
            if (inv.carried[i] > 0) f << "slot" << i << "=" << inv.carried[i] << "\nammo" << i << "=" << inv.ammo[inv.carried[i]] << "\n";
        if (gd.build == Build::BZT_June)
            for (int i = 0; i < 3; ++i) if (int id = inv.juneSpecial[(size_t)i])
                f << "juneslot" << i << "=" << id << "\njuneammo" << i << "=" << inv.ammo[id] << "\n";
        // грид уровня (cellId; cellType — производный) — фиксирует разрушенные стены/открытые навсегда двери
        static const char* HEX = "0123456789abcdef";
        for (int fl = 0; fl < gd.levels[ep].floors; ++fl) {
            f << "grid" << fl << "=";
            for (int y = 0; y < gd.levels[ep].H; ++y) for (int x = 0; x < gd.levels[ep].W; ++x) {
                uint8_t c = gd.levels[ep].cellId(fl, x, y); f << HEX[c >> 4] << HEX[c & 15]; }
            f << "\n";
        }
        if (gd.build == Build::BZT_June)
            for (int fl = 0; fl < gd.levels[ep].floors; ++fl)
                f << "seen" << fl << "=" << bztPauseMapSeenHex(gd.levels[ep], fl) << "\n";
        f << "pwprog=" << pwProgressFloor() << "\n";                    // ⭐стек паролей (ROM -$58C4/-$58CE/-$58D6)
        if (!pwEpisodePass.empty()) f << "pwep=" << pwEpisodePass << "\n";
        for (auto& s : pwStack)         f << "pwstk=" << s << "\n";
        for (auto& kv : doorMap())      f << "door=" << kv.first << ":" << kv.second << "\n";
        for (int k : pickedSet())       f << "picked=" << k << "\n";
        for (int k : fireExtinguished()) f << "fireout=" << k << "\n";
        for (auto& m : pendingSpawns()) f << "pend=" << m.x << ":" << m.y << ":" << m.floor << ":" << (int)m.ct << (m.alarmPending ? ":1" : "") << "\n";
        for (auto& c : alarmCams())     f << "cam=" << c.x << ":" << c.y << ":" << c.floor << ":" << c.state << ":" << c.timer << ":" << (c.dead?1:0) << "\n";
        for (int ap = 0; ap < 2; ++ap)
        for (auto& a : (ap ? staticActors() : actors())) {   // враги/трупы/огни, пул + статик-мир (transient снаряды/fx не сохраняем)
            if (!a.active || (a.think != AT_ENEMY && a.think != AT_CORPSE && a.think != AT_FIRE)) continue;
            f << "actor=" << a.think << ":" << a.x << ":" << a.y << ":" << a.floor << ":" << a.state << ":" << a.timer
              << ":" << a.hp << ":" << (int)a.variant << ":" << (int)a.srcType << ":" << a.drop << ":" << (a.burned?1:0)
              << ":" << a.aimX << ":" << a.aimY << ":" << a.homeX << ":" << a.homeY << ":" << (a.revived?1:0)
              << ":" << (int)a.tile << ":" << a.frameT;
            if (ztReleaseEffects() && !ap && (a.think == AT_CORPSE || a.think == AT_ENEMY))
                f << ":" << (&a - actors().data()) << ":" << a.z << ":" << a.meleeDamageRemainder
                  << ":" << a.vx << ":" << a.vy << ":" << a.vz << ":" << a.fireCd << ":" << a.hitT
                  << ":" << a.xformT << ":" << a.fireAnimT << ":" << int(a.atkPose);
            f << "\n";
        }
        return true;
    };
    auto loadGameSlot = [&](int slot) -> bool {
        std::ifstream f(slotPath(slot)); if (!f) return false;
        int worldTick=0, lep=0, lfl=0, lfg=0, lhp=100, larm=0, lsel=0, lsec=0; uint32_t lvis=0;
        double lpx=-1, lpy=-1, ldx=1, ldy=0;
        int slots[5] = {0,0,0,0,0}, ammo[5] = {0,0,0,0,0}; bool ldead[5] = {false,false,false,false,false};
        int laserUsed = 0, flameUsed = 0, pickupCell = -1;
        bool pickupRetry = false;
        int juneSlots[3] = {0,0,0}, juneAmmo[3] = {0,0,0};
        std::vector<std::string> grids(Level::MAXF);
        std::vector<std::string> seen(Level::MAXF);
        std::vector<std::pair<int,double>> doors; std::vector<int> picked, fireout;
        std::vector<PendingSpawn> pend; std::vector<AlarmCam> cams; std::vector<Actor> acts;
        std::vector<std::pair<int, Actor>> savedActorSlots;
        std::vector<std::string> lpwstk; std::string lpwep; int lpwprog = 0;
        std::string line; bool ok = false;
        while (std::getline(f, line)) {
            size_t eq = line.find('='); if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq); const char* v = line.c_str() + eq + 1;
            if      (k == "ztppsave") ok = true;
            else if (k == "ep") lep = std::atoi(v);      else if (k == "floor") lfl = std::atoi(v);
            else if (k == "fighter") lfg = std::atoi(v); else if (k == "hp") lhp = std::atoi(v);
            else if (k == "armor") larm = std::atoi(v);  else if (k == "sel") lsel = std::atoi(v);
            else if (k == "visited") lvis = (uint32_t)std::strtoul(v, nullptr, 10);
            else if (k == "worldtick") worldTick = std::atoi(v) & 0xffff;
            else if (k == "floorsec") lsec = std::atoi(v);
            else if (k == "pickupcell") pickupCell = std::atoi(v);
            else if (k == "pickupretry") pickupRetry = std::atoi(v) != 0;
            else if (k == "laserused") laserUsed = std::clamp(std::atoi(v), 0, 255);
            else if (k == "flameused") flameUsed = std::clamp(std::atoi(v), 0, 255);
            else if (k == "px") lpx = std::atof(v);      else if (k == "py") lpy = std::atof(v);
            else if (k == "dirx") ldx = std::atof(v);    else if (k == "diry") ldy = std::atof(v);
            else if (k.size() == 5 && !k.compare(0, 4, "dead")) { int i = k[4]-'0'; if (i>=0&&i<5) ldead[i] = std::atoi(v) != 0; }
            else if (k.size() == 5 && !k.compare(0, 4, "slot")) { int i = k[4]-'0'; if (i>=0&&i<5) slots[i] = std::atoi(v); }
            else if (k.size() == 5 && !k.compare(0, 4, "ammo")) { int i = k[4]-'0'; if (i>=0&&i<5) ammo[i] = std::atoi(v); }
            else if (k.size() == 9 && !k.compare(0, 8, "juneslot")) { int i = k[8]-'0'; if (i>=0&&i<3) juneSlots[i] = std::atoi(v); }
            else if (k.size() == 9 && !k.compare(0, 8, "juneammo")) { int i = k[8]-'0'; if (i>=0&&i<3) juneAmmo[i] = std::atoi(v); }
            else if (!k.compare(0, 4, "grid")) { int fl = std::atoi(k.c_str() + 4); if (fl >= 0 && fl < Level::MAXF) grids[fl] = v; }
            else if (!k.compare(0, 4, "seen")) { int fl = std::atoi(k.c_str() + 4); if (fl >= 0 && fl < Level::MAXF) seen[fl] = v; }
            else if (k == "door")   { int dk; double dv; if (std::sscanf(v, "%d:%lf", &dk, &dv) == 2) doors.push_back({dk, dv}); }
            else if (k == "picked") picked.push_back(std::atoi(v));
            else if (k == "fireout") fireout.push_back(std::atoi(v));
            else if (k == "pwprog") lpwprog = std::atoi(v);
            else if (k == "pwep")   lpwep = v;
            else if (k == "pwstk")  lpwstk.push_back(v);
            else if (k == "pend")   { PendingSpawn m{}; int mc = 0, alarm = 0;                     // ct опционален (старые сейвы — 3 поля)
                int nf = std::sscanf(v, "%d:%d:%d:%d:%d", &m.x, &m.y, &m.floor, &mc, &alarm);
                if (nf >= 3) { m.ct = (uint8_t)mc; m.alarmPending = alarm != 0; pend.push_back(m); } }
            else if (k == "cam")    { AlarmCam c{}; int d=0; if (std::sscanf(v, "%d:%d:%d:%d:%d:%d", &c.x,&c.y,&c.floor,&c.state,&c.timer,&d) == 6) { c.dead = d != 0; cams.push_back(c); } }
            else if (k == "actor")  { Actor a{}; int var=0, st=0, bu=0, rv=0, tl=0, poolSlot=-1, attack=0;
                const int fields = std::sscanf(v, "%d:%lf:%lf:%d:%d:%d:%d:%d:%d:%d:%d:%lf:%lf:%lf:%lf:%d:%d:%d:%d:%lf:%d:%lf:%lf:%lf:%d:%d:%d:%d:%d",
                                &a.think,&a.x,&a.y,&a.floor,&a.state,&a.timer,&a.hp,&var,&st,&a.drop,&bu,
                                &a.aimX,&a.aimY,&a.homeX,&a.homeY,&rv,&tl,&a.frameT,&poolSlot,&a.z,&a.meleeDamageRemainder,
                                &a.vx,&a.vy,&a.vz,&a.fireCd,&a.hitT,&a.xformT,&a.fireAnimT,&attack);
                if (fields >= 18) {
                    a.atkPose = uint8_t(attack);
                    if (fields < 20 && st == 0x65 && a.think == AT_ENEMY) a.z = var ? 1 : 0;
                    a.variant=(uint8_t)var; a.srcType=(uint8_t)st; a.burned=bu!=0; a.revived=rv!=0; a.tile=(uint8_t)tl;
                    a.active = true;
                    if (ztReleaseEffects() && (a.think == AT_CORPSE || a.think == AT_ENEMY) && poolSlot >= 0 && poolSlot < MAX_ACTORS)
                        savedActorSlots.emplace_back(poolSlot, a);
                    else acts.push_back(a); } }
        }
        if (!ok || lep < 0 || lep >= gd.episodes() || lfl < 0 || lfl >= gd.levels[lep].floors) return false;
        for (int i = 0; i < 5; ++i) selState.dead[i] = ldead[i];
        playerFighter() = lfg; selState.cursor = lfg;
        floor = lfl; cam.floor = lfl; msgFloor = lfl; mapOpen = false;
        setEp(lep); floor = lfl; cam.floor = lfl;                     // сброс контейнеров + базовая инициализация
        for (int fl = 0; fl < gd.levels[lep].floors; ++fl)            // грид (разрушения/двери-навсегда)
            if ((int)grids[fl].size() >= gd.levels[lep].W * gd.levels[lep].H * 2)
                for (int y = 0; y < gd.levels[lep].H; ++y) for (int x = 0; x < gd.levels[lep].W; ++x) {
                    const char* h = grids[fl].c_str() + (y * gd.levels[lep].W + x) * 2;
                    auto hv = [](char c){ return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
                    gd.levels[lep].setCell(fl, x, y, (uint8_t)((hv(h[0]) << 4) | hv(h[1])));
                }
        if (gd.build == Build::BZT_June)
            for (int fl = 0; fl < gd.levels[lep].floors; ++fl)
                loadBztPauseMapSeenHex(gd.levels[lep], fl, seen[fl]);
        clearActors(); clearFloorState(); alarmCams().clear();
        doorMap().clear();
        for (auto& kv : doors) {
            if (ztReleaseEffects() && doorMap().size() >= ZT_DOOR_CAPACITY) break;
            if (kv.second > 0) doorMap()[kv.first] = kv.second;
        }
        pickedSet().clear(); for (int k2 : picked) pickedSet().insert(k2);
        fireExtinguished().clear(); for (int k2 : fireout) fireExtinguished().insert(k2);
        pendingSpawns() = pend; alarmCams() = cams;
        for (const auto& [index, actor] : savedActorSlots) actors()[index] = actor;
        for (const Actor& a : acts) {                                 // трупы и вечные карта-огни → в СТАТИК-мир
            if (ztReleaseEffects() && a.think == AT_FIRE && a.timer < 0 &&
                fireExtinguished().count(cellKey(a.floor, int(a.x), int(a.y)))) continue;
            if (a.think == AT_CORPSE || (a.think == AT_FIRE && a.timer < 0)) { staticActors().push_back(a); continue; }
            if (Actor* na = allocActorPtr()) *na = a;
            else if (ztReleaseEffects() && a.think == AT_ENEMY && a.hp > 0)
                pendingSpawns().push_back({int(a.x), int(a.y), a.floor, a.srcType});
        }
        if (ztReleaseEffects()) decorFrame() = worldTick;
        visitedFloors = lvis; floorSecT = lsec; prevAlive = -1;
        pwStack = lpwstk; pwEpisodePass = lpwep;                      // ⭐стек паролей из сейва
        pwProgressFloor() = (lpwprog >= 0 && lpwprog < 16) ? lpwprog : (int)pwStack.size();
        aEp = lep; aFloor = lfl;                                      // мир восстановлен — НЕ пересобирать маркеры
        inv.reset();
        for (int i = 0; i < 5; ++i) if (slots[i] > 0 && slots[i] < 15) {
            if (ztReleaseEffects()) {
                inv.carried.resize(i + 1, -1);
                inv.carried[i] = slots[i];
                inv.owned[slots[i]] = true;
            } else inv.addItem(slots[i]);
            inv.ammo[slots[i]] = ammo[i];
        }
        if (gd.build == Build::BZT_June)
            for (int i = 0; i < 3; ++i) if (juneSlots[i] > 0 && juneSlots[i] < 15) {
                inv.addItem(juneSlots[i]); inv.ammo[juneSlots[i]] = juneAmmo[i]; }
        inv.pickupCell = pickupCell;
        inv.pickupRetry = pickupRetry;
        if (usesZtGameplay(gd.build) && inv.has(10)) inv.laserUsed = laserUsed;
        if (usesZtGameplay(gd.build) && inv.has(13)) inv.flameUsed = flameUsed;
        inv.sel = lsel < (int)inv.ring().size() ? lsel : 0; inv.syncCurrent();
        player().hp = lhp > 0 ? lhp : 1; player().armor = larm;
        if (lpx >= 0 && lpy >= 0) { cam.px = lpx; cam.py = lpy;
            double L = std::hypot(ldx, ldy); if (L > 1e-6) { cam.dirX = ldx/L; cam.dirY = ldy/L;
                cam.planeX = -cam.dirY * 0.66; cam.planeY = cam.dirX * 0.66; } }
        dirty = true;
        return true;
    };

    // ── РЕГИСТРАЦИЯ КОНСОЛЬНЫХ КОМАНД (захват состояния игры) ──
    {
        // имя→id предмета (оружие + предметы). Алиасы для удобства.
        static const std::vector<std::pair<const char*, int>> ITEMID = {
            {"scanner",1},{"bioscanner",1},{"mine",2},{"vest",3},{"fireext",4},{"extinguisher",4},
            {"suit",5},{"flashlight",6},{"grenade",7},{"handgun",8},{"pistol",8},{"nightvision",9},
            {"laser",10},{"rocket",11},{"rocketlauncher",11},{"shotgun",12},{"flamethrower",13},{"flame",13},{"pulse",14},{"pulselaser",14}};
        static const std::vector<std::pair<const char*, uint8_t>> ENEMYID = {
            {"sgt",0x29},{"sergeant",0x29},{"fh",0x2A},{"formerhuman",0x2A},{"imp",0x2B},{"hydaca",0x65},
            {"revenant",0x66},{"boss1",0x67},{"dog",0x68},{"fhsf",0x69},{"boss3",0x6A},{"boss2",0x6B}};
        auto findItem = [](const std::string& s)->int { std::string n=s; for(auto&c:n)c=(char)tolower((unsigned char)c);
            for (auto& p : ITEMID) if (n == p.first) return p.second; return -1; };
        auto giveItem = [&](int id){ if (id<1||id>=15) return; if (!inv.has(id)) inv.addItem(id);
            if (id == 10) inv.laserUsed = 0;
            if (id == 13) inv.flameUsed = 0;
            inv.owned[id]=true; inv.ammo[id]=ITEMS[id].ammoCap; inv.syncCurrent(); };

        con::registerCmd("give", "give <handgun|shotgun|all|weapons|items|ammo|...> - give weapon/item", [&,findItem,giveItem](const std::vector<std::string>& a){
            std::string what = a.empty() ? "all" : a[0]; for(auto&c:what)c=(char)tolower((unsigned char)c);
            if (what=="all")     { for(int i=1;i<15;++i) giveItem(i); con::log("gave all weapons and items"); }
            else if (what=="weapons"){ for(int i=1;i<15;++i) if(ITEMS[i].weapon) giveItem(i); con::log("gave all weapons"); }
            else if (what=="items")  { for(int i=1;i<15;++i) if(!ITEMS[i].weapon) giveItem(i); con::log("gave all items"); }
            else if (what=="ammo")   { inv.laserUsed = inv.flameUsed = 0; for(int i=1;i<15;++i) if(inv.has(i)) inv.ammo[i]=ITEMS[i].ammoCap; con::log("ammo refilled"); }
            else { int id=findItem(what); if(id>0){ giveItem(id); con::log(std::string("gave: ")+ITEMS[id].name); } else con::log("unknown item: "+what); }
        });
        con::registerCmd("spawn", "spawn <imp|fh|sgt|revenant|dog|hydaca|boss1..3|fhsf> [n] - spawn enemy ahead", [&](const std::vector<std::string>& a){
            if (a.empty()) { con::log("usage: spawn <enemy> [count]"); return; }
            std::string n=a[0]; for(auto&c:n)c=(char)tolower((unsigned char)c);
            uint8_t ct=0; for(auto&p:ENEMYID) if(n==p.first){ ct=p.second; break; }
            if(!ct){ con::log("unknown enemy: "+n); return; }
            int cnt = a.size()>1 ? std::atoi(a[1].c_str()) : 1; if(cnt<1)cnt=1; if(cnt>20)cnt=20;
            for(int i=0;i<cnt;++i){ double off=(i-cnt/2)*0.6;
                spawnEnemyByType(cam.floor, cam.px+cam.dirX*1.8 - cam.dirY*off, cam.py+cam.dirY*1.8 + cam.dirX*off, ct); }
            con::log("spawned "+std::to_string(cnt)+"x "+n);
        });
        con::registerCmd("clearinv","clearinv - clear inventory (back to fists)", [&](const std::vector<std::string>&){ inv.reset(); con::log("inventory cleared"); });
        con::registerCmd("playsnd","playsnd <n> - play PCM/DAC sample #n (find SFX index)", [&](const std::vector<std::string>& a){ if(a.empty()){con::log("PCM samples: "+std::to_string(snd::count()));return;} int n=std::atoi(a[0].c_str()); snd::play(n); con::log("play PCM "+std::to_string(n)+"/"+std::to_string(snd::count())); });
        con::registerCmd("playfm","playfm <patch> [note] - play FM patch as a note (find synth SFX)", [&](const std::vector<std::string>& a){ if(a.empty()){con::log("FM patches: "+std::to_string(snd::patchCount()));return;} int p=std::atoi(a[0].c_str()); int nt=a.size()>1?std::atoi(a[1].c_str()):60; snd::playFm(p,nt); con::log("play FM patch "+std::to_string(p)+" note "+std::to_string(nt)+"/"+std::to_string(snd::patchCount())); });
        con::registerCmd("playsfx","playsfx <id> - play game SFX by ID (ZT table @0xc5eb4; e.g. 0x1b=fire,0x6b=switch)", [&](const std::vector<std::string>& a){ if(a.empty()){con::log("SFX ids: "+std::to_string(snd::sfxCount()));return;} int id=(int)std::strtol(a[0].c_str(),nullptr,0); bool ok=snd::playSfx(id); con::log("SFX 0x"+std::to_string(id)+(ok?" played":" (music/empty)")); });
        con::registerCmd("music", "music <n|off> - play GEMS music sequence (ZT: 0..8) / stop", [&](const std::vector<std::string>& a){
            if(a.empty()){ con::log("songs: "+std::to_string(snd::musicSongCount())+", playing: "+std::to_string(snd::musicCurrent())); return; }
            if(a[0]=="off"||a[0]=="stop"){ snd::musicStop(); con::log("music stopped"); return; }
            int n=std::atoi(a[0].c_str());
            con::log(snd::musicPlay(n) ? ("music "+std::to_string(n)+" playing ("+std::to_string(snd::musicSongCount())+" songs)") : "music: bad index"); });
        con::registerCmd("autmus", "autmus <on|off> - auto-music from game sound ids (type0)", [&](const std::vector<std::string>& a){ if(!a.empty()) snd::musicEnabled()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("auto-music ")+(snd::musicEnabled()?"ON":"OFF")); });
        con::registerCmd("sfxtr","sfxtr <n> - transpose FM-SFX notes by n semitones (tune pitch; e.g. 12/-12)", [&](const std::vector<std::string>& a){ if(!a.empty()) snd::sfxTranspose()=std::atoi(a[0].c_str()); con::log("FM-SFX transpose = "+std::to_string(snd::sfxTranspose())); });
        con::registerCmd("dacremap","dacremap <on|off> - type2 DAC sample = p1-48 (GEMS remap, see ZT_SOUND_SUBSYSTEM.md)", [&](const std::vector<std::string>& a){ if(!a.empty()) snd::dacRemap48()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("DAC -48 remap ")+(snd::dacRemap48()?"ON":"OFF")); });
        con::registerCmd("noiseenv", "noiseenv <hz> - PSG NOISE GEMS envelope tick rate (default 150)", [&](const std::vector<std::string>& a){ if(!a.empty()) snd::noiseEnvHz()=std::atof(a[0].c_str()); con::log("PSG noise env = "+std::to_string(snd::noiseEnvHz())+" Hz"); });
        con::registerCmd("noisepeak","noisepeak <amp> - PSG NOISE peak amplitude (default 1300)", [&](const std::vector<std::string>& a){ if(!a.empty()) snd::noisePeak()=std::atof(a[0].c_str()); con::log("PSG noise peak = "+std::to_string(snd::noisePeak())); });
        con::registerCmd("noiserate","noiserate <n|0> - PSG NOISE LFSR period override in native samples (0=auto from ctrl)", [&](const std::vector<std::string>& a){ if(!a.empty()) snd::noiseRateOv()=std::atoi(a[0].c_str()); con::log("PSG noise rate override = "+std::to_string(snd::noiseRateOv())); });
        con::registerCmd("god",    "god - toggle invulnerability", [&](const std::vector<std::string>&){ player().godmode=!player().godmode; con::log(std::string("god ")+(player().godmode?"ON":"OFF")); });
        con::registerCmd("noclip", "noclip - toggle walk through walls", [&](const std::vector<std::string>&){ noclip=!noclip; con::log(std::string("noclip ")+(noclip?"ON":"OFF")); });
        con::registerCmd("revealmap", "revealmap - reveal every BZT June automap floor (radar and pause map)", [&](const std::vector<std::string>&){
            if (gd.build != Build::BZT_June) { con::log("revealmap is available only in BZT June"); return; }
            revealBztPauseMaps(gd.levels[ep]);
            con::log("BZT automap revealed: radar and pause map");
        });
        con::registerCmd("kill",   "kill - kill all enemies on floor", [&](const std::vector<std::string>&){ int n=0; for(auto&e:actors()) if(e.active&&e.think==AT_ENEMY){ e.hp=-9999; e.hitT=1; e.vx=e.vy=0; ++n; } con::log("killed "+std::to_string(n)+" enemies"); });
        con::registerCmd("heal",   "heal [n] - restore health (full by default)", [&](const std::vector<std::string>& a){ int amt=a.empty()?player().maxHp:std::atoi(a[0].c_str()); player().hp=std::min(player().maxHp, player().hp+amt); con::log("HP="+std::to_string(player().hp)); });
        con::registerCmd("freeze", "freeze - toggle enemy freeze", [&](const std::vector<std::string>&){ enemiesFrozen()=!enemiesFrozen(); con::log(std::string("freeze ")+(enemiesFrozen()?"ON":"OFF")); });
        con::registerCmd("pause",  "pause - toggle photo/pause mode (freeze simulation for a clean screenshot)", [&](const std::vector<std::string>&){ paused=!paused; con::log(std::string("pause ")+(paused?"ON":"OFF")); });
        con::registerCmd("save", "save [slot 0-5] - save game (0=quick)", [&,saveGameSlot](const std::vector<std::string>& a){ int sl = a.empty()?0:std::atoi(a[0].c_str()); con::log(saveGameSlot(sl) ? "saved slot "+std::to_string(sl) : "save failed"); });
        con::registerCmd("load", "load [slot 0-5] - load game (0=quick)", [&,loadGameSlot](const std::vector<std::string>& a) {
            const int sl=a.empty()?0:std::atoi(a[0].c_str());
            const bool loaded=loadGameSlot(sl);
            con::log(loaded ? "loaded slot "+std::to_string(sl) : "load failed");
        });
        con::registerCmd("password", "password [code] - show current password / apply a 9-char password (ROM 58720/58a74)", [&,applyPassword,buildPassword](const std::vector<std::string>& a){
            if (a.empty()) { con::log("PASSWORD: " + buildPassword()); return; }
            ztpass::PwState st;
            if (!ztpass::decode(a[0].c_str(), st)) { con::log("invalid password"); return; }
            applyPassword(st); con::log("password accepted: ep " + std::to_string(((st.status>>4)&3)+1) + " floor " + std::to_string(st.status&15)); });
        con::registerCmd("die", "die - kill the player (triggers death flash -> DECEASED -> select/bad end)", [&](const std::vector<std::string>&){
            player().godmode = false; player().hp = 0; player().dead = true; con::log("player killed"); });
        con::registerCmd("badend", "badend - trigger bad-end cutscene flow for current episode (as if all fighters died)", [&](const std::vector<std::string>&){
            if (gd.briefings.empty()) { con::log("no briefings"); return; }
            beginDefeat(); con::log("bad end (ep " + std::to_string(ep + 1) + ")"); });
        con::registerCmd("killall", "killall - kill all enemies on current floor (corpses+drops, clears dormant markers; triggers ZERO ENEMIES ticker)", [&](const std::vector<std::string>&){
            int n = 0;
            for (auto& a : actors()) if (a.active && a.think == AT_ENEMY && a.floor == cam.floor) {
                int dr = enemyWeaponDrop(a.srcType);                                    // как смерть в бою (actors.cpp)
                if (dr == -2) dr = (enemyRng() & 0x10) ? 10 : 7;                        // Sgt/FH-SF: laser/grenade
                a.vx = a.vy = 0;
                turnIntoCorpse(a, dr);
                if (!juneEnemies() && (a.srcType == 0x67 || a.srcType == 0x6A || a.srcType == 0x6B)) episodeEndT() = 15;   // босс → конец эпизода (как ROM)
                ++n;
            }
            int m = 0;                                                                   // дормантные маркеры ТЕКУЩЕГО этажа
            { auto& ps = pendingSpawns();
              for (size_t i = 0; i < ps.size(); ) { if (ps[i].floor == cam.floor) { ps[i] = ps.back(); ps.pop_back(); ++m; } else ++i; } }
            // ⭐явная регистрация зачистки (ROM 57e0c): тикер мог пропустить переход prevAlive→0
            if (aliveEnemies(cam.floor) == 0 && pendingOnFloor(cam.floor) == 0 && floorSecT == 0) {
                msgs.push(ztmsg::ZERO_ENEMIES);
                floorSecT = 0xE1;
            }
            prevAlive = 0;
            con::log("killed " + std::to_string(n) + " enemies, cleared " + std::to_string(m) + " markers");
        });
        con::registerCmd("perfstat", "perfstat [reset] - frame-time spike stats (stutter diagnosis)", [&](const std::vector<std::string>& a){
            if (!a.empty() && a[0] == "reset") { g_perf.reset(); con::log("perf counters reset"); return; }
            con::log("frames " + std::to_string(g_perf.frames) + ", spikes " + std::to_string(g_perf.spikes) +
                     ", worst " + std::to_string((int)g_perf.worstMs) + "ms (audio-wait " +
                     std::to_string((int)(g_perf.worstAudioMs * 10) / 10.0) + "ms)"); });
        con::registerCmd("perflog", "perflog <on|off> - log every frame-time spike to console", [&](const std::vector<std::string>& a){
            if (!a.empty()) g_perf.log = (a[0] != "off" && a[0] != "0");
            con::log(std::string("perf spike log ") + (g_perf.log ? "ON" : "OFF")); });
        con::registerCmd("blood",  "blood <on|off> - toggle hit blood/gibs (ZT 0x157ca, June 0x1816a)", [&](const std::vector<std::string>& a){ if(!a.empty()) faBlood()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("blood ")+(faBlood()?"ON":"OFF")); });
        con::registerCmd("transitzt", "transitzt <on|off> - ROM-exact transit render: D4A6 gradient resample + full-strength column pitch (d214)", [&](const std::vector<std::string>& a){ if(!a.empty()) faTransitZT()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("transitzt ")+(faTransitZT()?"ON (ROM-exact D4A6)":"OFF (tuned legacy)")); });
        con::registerCmd("camback", "camback <on|off> - render eye 1/8 cell behind player (ROM b9a6, always-on in game)", [&](const std::vector<std::string>& a){ if(!a.empty()) faCamBack()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("camback ")+(faCamBack()?"ON (ROM-true)":"OFF")); });
        con::registerCmd("elevzt", "elevzt <on|off> - ROM-exact elevator MOVEMENT automaton (b4e4/b768/e420/a3ec: elevState +/-1/2, cabin +/-4/frame, floor swap on +/-0x40, centering)", [&](const std::vector<std::string>& a){ if(!a.empty()) faElevZT()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("elevzt ")+(faElevZT()?"ON (ROM-exact automaton)":"OFF (reconstructed legacy)")); });
        con::registerCmd("stairflip", "stairflip <on|off> - A/B invert stair pitch sign (bug #1: descent looked like ascent)", [&](const std::vector<std::string>& a){ if(!a.empty()) faStairFlip()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("stairflip ")+(faStairFlip()?"ON (pitch inverted)":"OFF (default)")); });
        con::registerCmd("stairfacelr", "stairfacelr <on|off> - fix stair shear direction (align profile L to texU=0 end; swap on flipU faces N/E)", [&](const std::vector<std::string>& a){ if(!a.empty()) faStairFaceLR()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("stairfacelr ")+(faStairFaceLR()?"ON (L->texU=0, fixed)":"OFF (L->geom x0, legacy)")); });
        con::registerCmd("stairfacemap", "stairfacemap <on|off> - remap profile words to correct faces (N/S/W/E per disasm; fixes 'only one texture right')", [&](const std::vector<std::string>& a){ if(!a.empty()) faStairFaceMap()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("stairfacemap ")+(faStairFaceMap()?"ON (remap [0,2,3,1], fixed)":"OFF (identity, legacy scrambled)")); });
        con::registerCmd("stairsteps", "stairsteps <on|off> - stair step segments layer B (riser gradient / blue floor via d5ce) vs floor-cast legacy", [&](const std::vector<std::string>& a){ if(!a.empty()) faStairSteps()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("stairsteps ")+(faStairSteps()?"ON (segments, layer B)":"OFF (floor-cast legacy)")); });
        con::registerCmd("raydda", "raydda <on|off> - faithful per-column supercover-DDA wall render (default ON); off=legacy box-iteration", [&](const std::vector<std::string>& a){ if(!a.empty()) faRayDDA()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("raydda ")+(faRayDDA()?"ON (per-column DDA)":"OFF (box iteration)")); });
        con::registerCmd("transitnogate", "transitnogate <on|off> - stair profile / elevator shaft blue by CELL geometry+distance (no camera-cell gate; fixes 'blocky' pop-in); off=legacy cam-cell gate", [&](const std::vector<std::string>& a){ if(!a.empty()) faTransitNoCamGate()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("transitnogate ")+(faTransitNoCamGate()?"ON (by cell geometry)":"OFF (cam-cell gate)")); });
        con::registerCmd("seggate", "seggate <on|off> - transit segments only via canonical edge+side per celltype (ROM 988a-9a4a; kills wrong-side stripes / blue-before-door); off=any-entry legacy", [&](const std::vector<std::string>& a){ if(!a.empty()) faSegGate()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("seggate ")+(faSegGate()?"ON (canonical edge, ROM)":"OFF (any entry, legacy)")); });
        con::registerCmd("shaftprof", "shaftprof <on|off> - shaft wall 0x30 profile = cabin|1 (ROM 9862: moves with world on jump/crouch, frozen only during ride); off=hard pshift=0", [&](const std::vector<std::string>& a){ if(!a.empty()) faShaftProf()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("shaftprof ")+(faShaftProf()?"ON (cabin|1 profile, ROM)":"OFF (frozen, legacy)")); });
        con::registerCmd("snipers", "snipers <on|off> - background sniper system (building+sprite on panorama, ricochets, tracer; ROM 2404/2682/27f8; crouch dodges 0x27)", [&](const std::vector<std::string>& a){ if(!a.empty()) faSnipers()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("snipers ")+(faSnipers()?"ON":"OFF")); });
        con::registerCmd("voice", "voice <on|off> - HUD speech", [setVoice](const std::vector<std::string>& a) {
            if (!a.empty()) {
                if (a[0] == "on" || a[0] == "1") setVoice(true);
                else if (a[0] == "off" || a[0] == "0") setVoice(false);
                else { con::log("voice <on|off>"); return; }
            }
            con::log(voiceOn() ? "voice on" : "voice off");
        });
        con::registerCmd("blued28e", "blued28e <on|off> - blue backdrop per ROM d28e: one-sided when |pshift|>=0x28, full-blue column when strip off-screen (fixes up+down blue stripe on stair center / level bleed in elevator ride); off=always both sides", [&](const std::vector<std::string>& a){ if(!a.empty()) faBlueD28E()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("blued28e ")+(faBlueD28E()?"ON (ROM d28e one-sided)":"OFF (both sides, legacy)")); });
        con::registerCmd("fxproj", "fxproj <on|off> - fixed-point wall projection in DDA path (stage 1: MD ca4c integer D0=divs.w(0x10000,fwd>>6), texel from 8.8 sub-pos; z-buffer contract unchanged); default ON", [&](const std::vector<std::string>& a){ if(!a.empty()) fxProj()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("fxproj ")+(fxProj()?"ON (MD integer projection)":"OFF (double, legacy)")); });
        con::registerCmd("fxzquant", "fxzquant <on|off> - fixed-point stage 2: quantized column depth (integer D0 grid) + sprite z-test by integer scales (ROM ef20: sprite wins equality, replaces float BIAS 0.40); off=legacy BIAS (default)", [&](const std::vector<std::string>& a){ if(!a.empty()) fxZQuant()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("fxzquant ")+(fxZQuant()?"ON (integer scales, ef20 sprite-wins-tie)":"OFF (float BIAS 0.40, legacy)")); });
        con::registerCmd("fxfan", "fxfan <on|off> - fixed-point stage 3: ray fan from ROM table $9124 (per-column angle offset, 512-quant, atan FOV 90) instead of continuous dirX/planeX; off=float fan (default)", [&](const std::vector<std::string>& a){ if(!a.empty()) fxFan()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("fxfan ")+(fxFan()?"ON (ROM $9124 quantized fan)":"OFF (continuous fan, legacy)")); });
        con::registerCmd("fixedrender", "fixedrender <on|off> - master switch for all fixed-point render stages (fxproj + fxzquant + fxfan)", [&](const std::vector<std::string>& a){ if(!a.empty()){ bool v=(a[0]!="off"&&a[0]!="0"); fxProj()=v; fxZQuant()=v; fxFan()=v; } con::log(std::string("fixedrender: fxproj ")+(fxProj()?"ON":"OFF")+", fxzquant "+(fxZQuant()?"ON":"OFF")+", fxfan "+(fxFan()?"ON":"OFF")); });
        con::registerCmd("affinetex", "affinetex <on|off> - affine texU like ROM ccb6 (texture swims on near angled walls); off=perspective-correct", [&](const std::vector<std::string>& a){ if(!a.empty()) faAffineTexU()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("affinetex ")+(faAffineTexU()?"ON (ROM affine)":"OFF (perspective)")); });
        con::registerCmd("angle512", "angle512 <on|off> - quantize camera angle to 512 steps like ROM (LUT 0x8124); off=continuous", [&](const std::vector<std::string>& a){ if(!a.empty()) faAngle512()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("angle512 ")+(faAngle512()?"ON (512-step)":"OFF (continuous)")); });
        con::registerCmd("fixedpoint", "fixedpoint <on|off> - integer/fixed-point wall math like Mega Drive (no FPU); off=double (smooth but not authentic)", [&](const std::vector<std::string>& a){ if(!a.empty()) faFixedPoint()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("fixedpoint ")+(faFixedPoint()?"ON (MD integer)":"OFF (double)")); });
        con::registerCmd("fixedmove", "fixedmove <on|off> - integer movement like Mega Drive (DAB8): angle 0..511, pos 8.8, integer inertia; bit-exact trajectory", [&](const std::vector<std::string>& a){ if(!a.empty()) faFixedMove()=(a[0]!="off"&&a[0]!="0"); cam.angI=-1; con::log(std::string("fixedmove ")+(faFixedMove()?"ON (MD integer)":"OFF (double)")); });
        con::registerCmd("striptexel", "striptexel <on|off> - sample 2 adjacent texels per 2px column via full CLUT like ROM scaler (full horiz resolution); off=1 texel duplicated (blurrier)", [&](const std::vector<std::string>& a){ if(!a.empty()) faStripTexel()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("striptexel ")+(faStripTexel()?"ON (2-texel strip)":"OFF (1 texel)")); });
        con::registerCmd("edgeclamp", "edgeclamp <on|off> - clamp wall face screenX to viewport & compress texture at edges like ROM ccb6 (less texture swim on near grazing walls); off=clip texU (swims)", [&](const std::vector<std::string>& a){ if(!a.empty()) faEdgeClamp()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("edgeclamp ")+(faEdgeClamp()?"ON (ROM compress)":"OFF (clip/swim)")); });
        con::registerCmd("wallband0", "wallband0 <on|off> - walls always use CLUT band 0 like ROM (no per-distance dither; ROM has only 2 CLUT scalers, both band 0); off=distance bands (more dither far)", [&](const std::vector<std::string>& a){ if(!a.empty()) faWallBand0()=(a[0]!="off"&&a[0]!="0"); con::log(std::string("wallband0 ")+(faWallBand0()?"ON (band0, less dither)":"OFF (distance bands)")); });
        con::registerCmd("floor", "floor <n> - teleport to floor", [&](const std::vector<std::string>& a) {
            if (!a.empty()) {
                const int next=std::atoi(a[0].c_str());
                if (next>=0 && next<gd.levels[ep].floors) {
                    setFloor(next);
                }
            }
            con::log("floor="+std::to_string(floor));
        });
        con::registerCmd("ep", "ep <n> - change episode (1..)", [&](const std::vector<std::string>& a) {
            if (a.empty()) return;
            const int next=std::atoi(a[0].c_str())-1;
            if (next>=0 && next<gd.episodes()) {
                if (floor>=gd.levels[next].floors) floor=0;
                setEp(next);
            }
            con::log("episode="+std::to_string(ep+1));
        });
        con::registerCmd("tp",     "tp <x> <y> - teleport to cell", [&](const std::vector<std::string>& a){ if(a.size()<2){con::log("usage: tp x y");return;} cam.px=std::atof(a[0].c_str())+0.5; cam.py=std::atof(a[1].c_str())+0.5; con::log("tp"); });
        con::registerCmd("pos",    "pos - print player position", [&](const std::vector<std::string>&){ char b[96]; std::snprintf(b,sizeof(b),"ep%d floor%d  px=%.2f py=%.2f", ep+1, floor, cam.px, cam.py); con::log(b); });
        con::registerCmd("fighter","fighter <0-4> - select U-RON member (weapon perks)", [&](const std::vector<std::string>& a){ if(a.empty()){con::log("fighter="+std::to_string(playerFighter()));return;} int v=std::atoi(a[0].c_str()); if(v>=0&&v<=4){playerFighter()=v; con::log("fighter="+std::to_string(v));} else con::log("range 0..4"); });
        con::registerCmd("enemies","enemies <on|off> - enemy spawning", [&](const std::vector<std::string>& a){ if(!a.empty()) enemiesOn=(a[0]!="off"&&a[0]!="0"); con::log(std::string("enemies ")+(enemiesOn?"ON":"OFF")); if(!enemiesOn){for(auto&e:actors())if(e.think==AT_ENEMY)e.active=false;} else {clearActors(); aEp=aFloor=-1;} });
        con::registerCmd("brief","brief <0-7> - play cutscene (0=intro 1=mission 2=decoy 3=central 4=subbase 5=victory 6=badend1 7=badend2)", [&](const std::vector<std::string>& a){ if(a.empty()){con::log("cutscenes 0-7: intro/mission/decoy/central/subbase/victory/badend1/badend2");return;} int n=std::atoi(a[0].c_str()); if(n>=0&&n<(int)gd.briefings.size()){ briefState = {n}; briefQueue.clear(); briefThenSelect=false; con::log("cutscene "+std::to_string(n)); } else con::log("range 0..7"); });
        // ⭐ОТЛАДОЧНЫЕ команды (перенесены с горячих клавиш, чтобы не мешали игре):
        con::registerCmd("grid",   "grid - toggle debug grid overlay", [&](const std::vector<std::string>&){ grid=!grid; dirty=true; con::log(std::string("grid ")+(grid?"ON":"OFF")); });
        con::registerCmd("enemyspeed","enemyspeed <x> - enemy speed scale (0.2..2.5)", [&](const std::vector<std::string>& a){ if(!a.empty()){ double v=std::atof(a[0].c_str()); enemySpeedScale()=v<0.2?0.2:(v>2.5?2.5:v); spdMsg=90; } con::log("enemyspeed="+std::to_string(enemySpeedScale())); });
        con::registerCmd("spritesize","spritesize <x> - enemy sprite size K (0.5..3.5)", [&](const std::vector<std::string>& a){ if(!a.empty()){ double v=std::atof(a[0].c_str()); faSpriteSizeK()=v<0.5?0.5:(v>3.5?3.5:v); szMsg=90; } con::log("spritesize="+std::to_string(faSpriteSizeK())); });
        con::registerCmd("hstretch","hstretch <x> - horizontal stretch (0.5..4.0)", [&](const std::vector<std::string>& a){ if(!a.empty()){ double v=std::atof(a[0].c_str()); faHStretch()=v<0.5?0.5:(v>4.0?4.0:v); dirty=true; } con::log("hstretch="+std::to_string(faHStretch())); });
        con::registerCmd("quit",   "quit - exit the game", [&](const std::vector<std::string>&){ running=false; });
        con::log("Zero Tolerance port console - type 'help'. Open/close: backquote key");
    }

    auto beginJuneTitle = [&]() {
        juneOptions = false;
        juneStartBrief = false; juneStartBriefSkip = false;
        juneStartBriefMs = juneStartBriefFadeMs = 0;
        juneGameOver = false; juneGameOverSkip = false;
        juneGameOverMs = juneGameOverFadeMs = 0;
        juneStartBriefType.reset(); juneGameOverType.reset();
        gameOver = false; selectActive = false;
        bootPhase = 5; bootFrame = 0; bootPhaseMs = SDL_GetTicks();
        titleMenuOn = false; titleSel = 0;
        snd::playSfx(0x03);          // sub_053E28: title music id 3
    };
    auto beginJuneNewGame = [&](bool showDayOne = true) {
        for (bool& dead : selState.dead) dead = false;     // sub_000FD4: five alive flags = 1
        selState.cursor = 0; selState.slideT = 0; selPending = false;
        startPwPending = false; pwStack.clear(); pwEpisodePass.clear(); pwProgressFloor() = 0;
        floor = 0; cam.floor = 0; msgFloor = 0;
        setEp(0);                                         // 0FD4 executes before 64958
        inv.reset(); fullInv = false; player().armor = 0; resetPlayerHP();
        respawn(); aEp = aFloor = -1; prevAlive = -1; floorSecT = 0;
        selectActive = !showDayOne; selFade = 0; selFadeOut = 0;
        juneStartBrief = showDayOne; juneStartBriefSkip = false;
        juneStartBriefMs = showDayOne ? SDL_GetTicks() : 0;
        juneStartBriefFadeMs = 0;
        juneStartBriefType.reset();
        if (showDayOne) snd::playSfx(0x03);  // 68FF6 queues music event 3
    };

    // ⭐СТАРТ: ЗАСТАВКИ (intro+mission) → ЭКРАН ВЫБОРА БОЙЦА → игра (ZT flow: титул→брифинг→выбор→игра).
    //   ДЕБАГ-ФЛАГИ: --fighter N (0..4) = сразу в игру за бойца N (пропуск заставок+выбора).
    //               --skip-intro (=--nobrief) = пропуск заставок, сразу экран выбора.
    {
        const char* fg = argStr(argc, argv, "--fighter");
        if (fg) { int v = std::atoi(fg); if (v >= 0 && v <= 4) { playerFighter() = v; selState.cursor = v; } }
        bool wantSelect = (mode == 3 && !fg && !gd.fighters.empty());
        bool wantBrief  = (wantSelect && !skipIntro && !gd.briefings.empty());
        bool wantBoot   = (wantSelect && !skipIntro &&
                           (!gd.introFrames.empty() || !gd.logoFrames.empty() || !gd.titleGfxBlk.empty()));   // ⭐анимированный старт (ZT: technopop+титул; ZTU: лого мода+копирайт+титул)
        if (mode == 3 && !fg && !skipIntro && gd.build == Build::BZT_June) {
            // June sub_000DAE enters 53E28 directly; it does not use the
            // release SEGA/Technopop/briefing boot chain.
            beginJuneTitle();
        } else if (wantBoot) {                             // ⭐ROM 0x976: копирайт → TECHNOPOP-заставка → интро
            bootPhase = 0; bootFrame = 0; bootPhaseMs = SDL_GetTicks(); bootThenBrief = wantBrief;
            snd::playSfx(0x03);                           // ⭐ROM 976: jsr c6156(#3) — музыка id3 играет с самого старта
        } else if (wantBrief) {                           // старт → интро-заставка → потом выбор бойца
            // ⭐ZTU (verified 0xEB8: playCutscene(2)=subway): старт = ОДИН экран субвея (текст 0x9C96F),
            //   НЕ intro+mission. ZT-флоу: INTRO(0x9BD44)+MISSION(0x9C1C0).
            bool ztu = (gd.build == Build::ZTU);
            briefState = {ztu ? BR_SUBBASE : BR_INTRO};
            briefMusic(briefState.idx);                    // ⭐ROM caade: интро-заставка = музыка id0 (ZTU: id3)
            briefQueue.clear(); if (!ztu) briefQueue = { BR_MISSION };   // ZT: mission после intro; ZTU: очереди нет
            briefThenSelect = true;
        } else {
            selectActive = wantSelect;
            selFade = selectActive ? 0 : 16;
        }
        if (mode == 3 && fg) { applyFighterStart(playerFighter()); respawn(); }   // боец задан → стартовый инвентарь + игра сразу
    }
    // ⭐завершение стартовой заставки → интро-брифинг ИЛИ сразу экран выбора
    auto endBoot = [&]() {
        bootPhase = -1;
        if (gd.build == Build::BZT_June) { beginJuneNewGame(); return; }
        if (usesZtGameplay(gd.build)) {
            beginZtStart();
            if (gd.build == Build::ZTU && briefThenSelect) briefMusic(briefState.idx);
            return;
        }
        if (bootThenBrief && !startPwPending && !gd.briefings.empty()) {   // ⭐continue по паролю → БЕЗ интро-заставки, сразу выбор
            briefState = {BR_INTRO};
            briefQueue = {BR_MISSION};
            briefThenSelect = true;
        } else { selectActive = true; selFade = 0; }
    };
    // ⭐СКИП boot-фазы (кнопка/клик): ZTU-флоу (мод-лого, без SEGA) — с лого СРАЗУ титул (ROM 0xA2C:
    // 2638E → 0xE58 → титул; копирайт/Accolade/Technopop в ZTU-boot не показываются). ZT — по цепочке +1.
    auto skipBootPhase = [&]() {
        bootPhase = (bootPhase == 0 && !gd.hasSega && !gd.logoFrames.empty()) ? 4 : bootPhase + 1;
        bootFrame = 0; bootPhaseMs = SDL_GetTicks();
        if (bootPhase == 4) { titleMenuOn = false; titleSel = 1; }
        dirty = true;
    };

    // ⭐КОНЕЦ СЕССИИ ЗАСТАВОК (Start-скип И авто-доскролл — одна логика). ROM-флоу:
    //  межэпизодный переход (1a40): эпизод+1, снаряжение переносится (экрана пароля МЕЖДУ эпизодами
    //  в оригинале НЕТ — юзер 2026-07-23; эпизод-пароль виден на пауза-карте);
    //  финал/game over (976): возврат в BOOT-цикл (SEGA→…→титул), НЕ сразу выбор бойца.
    auto finishBriefSession = [&](bool keepCurrentMusic = false) {
        briefState.idx = -1;
        if (!keepCurrentMusic) snd::musicStop();                // конец сессии заставок → тишина
        bool restart   = (pendingEpisode == 0);                 // victory/badend → рестарт с начала
        if (restart && usesZtGameplay(gd.build)) {
            selState = {};
            selPending = false;
            startPwPending = false;
            deathAnim = 0;
        }
        if (pendingEpisode >= 0) { Inventory keep = inv; int keepHp = player().hp;
            floor = 0; cam.floor = 0; msgFloor = 0;             // старт с этажа 0
            setEp(pendingEpisode, keepCurrentMusic);            // пароль ROM (58720) переносит жизни/оружие/патроны
            if (pendingEpisode != 0) { inv = keep; inv.syncCurrent(); player().hp = keepHp; }
            pwStack.clear(); pwProgressFloor() = 0;             // новый эпизод: стек с нуля (pwEpisodePass остаётся)
            if (pendingEpisode == 0) pwEpisodePass.clear();
            pendingEpisode = -1; }
        if (briefThenSelect) { briefThenSelect = false;
            if (restart && (!gd.introFrames.empty() || !gd.logoFrames.empty() || !gd.titleGfxBlk.empty())) {
                bootPhase = 0; bootFrame = 0; bootPhaseMs = SDL_GetTicks(); bootThenBrief = true;   // заново с заставки
                snd::playSfx(0x03);                             // ROM 976: музыка id3 с самого старта
            } else { selectActive = true; selFade = 0; }
        }
        dirty = true;
    };

    auto nextBriefPage = [&]() {
        if (briefQueue.empty()) {
            finishBriefSession();
        } else {
            briefState = {briefQueue.front()};
            briefQueue.erase(briefQueue.begin());
            if (briefState.idx == BR_EXPLODE && !isZtCampaign(gd.build)) snd::playSfx(0x98);
        }
    };

    // ⭐ДЕЙСТВИЯ КОРНЕВОГО ESC-МЕНЮ — общие для клика мышью и клавиатуры (Enter по стрелке-курсору).
    auto doRoot = [&](MenuAction a) {
        switch (a) {
            case MA_RESUME:   menu = false; dirty = true; break;
            case MA_OPTIONS:  menuMode() = 1; menuPage = 0; menuStatus[0] = 0; dirty = true; break;
            case MA_DEBUG:    menuMode() = 2; menuPage = 0; menuStatus[0] = 0; dirty = true; break;
            case MA_SAVEGAME: menuMode() = 3; menuStatus[0] = 0; dirty = true; break;
            case MA_LOADGAME: menuMode() = 4; menuStatus[0] = 0; dirty = true; break;
            case MA_QUIT:     running = false; break;
            case MA_PASSWORD: pwscr::st().open(); SDL_StartTextInput(); dirty = true; break;   // ⭐экран ввода пароля
            case MA_ABOUT:    menuMode() = 5; menuStatus[0] = 0; dirty = true; break;          // ⭐ABOUT (версия/инфо)
            case MA_NEWGAME: {                                                // с начала игры: свежий отряд, эп 0, этаж 0
                for (bool& dd : selState.dead) dd = false; selState.cursor = 0; gameOver = false;
                startPwPending = false;                                       // ⭐новая игра отменяет ожидающий пароль
                pwStack.clear(); pwEpisodePass.clear(); pwProgressFloor() = 0;
                floor = 0; cam.floor = 0; msgFloor = 0; setEp(0);
                menu = false; menuMode() = 0; selPending = false;
                selectActive = true; selFade = 0; dirty = true; break; }
            default: break;
        }
    };

    auto editorOpen = [&] { return menu && menuMode()==1 && menuPage==menu::CUSTOM_PAGE; };
    auto menuRects = [&](int ww,int wh,SDL_Rect& src, SDL_Rect& dst) {
        presentRects(ww,wh,false,src,dst);
        if (editorOpen()) {
            // Keep the aim point unobstructed, and use identical coordinates for hit tests.
            if (presentAspect()!=Aspect16x9) dst.x=0;
            dst.w=std::min(dst.w,ww*8/9);
        }
    };
    auto backFromMenu = [&]() {
        // The title opens Options directly. Keep its current page and cursor
        // when backing out of the slot list. Pause submenus go to the root.
        if (bootPhase >= 0 && menuMode() == 4) {
            menuMode() = 1;
        } else {
            if (bootPhase >= 0) menu = false;
            menuMode() = 0;
        }
        menuStatus[0] = 0;
        rebindAction() = -1;
        dirty = true;
    };
    auto applyMenu = [&](MenuAction mact, double frac) {
        dirty = true;
        if (mact == MA_NONE) return;
        rebindAction() = -1;
        menuStatus[0] = 0;
        if (mact >= MA_KEYBIND && mact < MA_KEYBIND + GA_COUNT) {
            rebindAction() = mact - MA_KEYBIND;
            std::snprintf(menuStatus, sizeof(menuStatus), uiLang::tr("Press a key for %s  (Esc=cancel)"), uiLang::tr(gaLabel(rebindAction())));
            dirty = true;
        } else if (mact >= MA_PRESET && mact < MA_PRESET + NUM_PRESETS) {   // CONTROLS: выбор пресета управления
            curPreset() = mact - MA_PRESET; rebindAction() = -1; refreshAllKeyNames();
            std::snprintf(menuStatus, sizeof(menuStatus), uiLang::tr("Preset %d active"), curPreset() + 1);
            dirty = true;
        } else switch (mact) {
            case MA_MV_DEC: moveSpd = clampd(moveSpd - 0.005, 0.015, 0.30); break;
            case MA_MV_INC: moveSpd = clampd(moveSpd + 0.005, 0.015, 0.30); break;
            case MA_MV_BAR: moveSpd = clampd(0.015 + frac * (0.30 - 0.015), 0.015, 0.30); break;
            case MA_TN_DEC: turnSpd = clampd(turnSpd - 0.002, 0.008, 0.15); break;
            case MA_TN_INC: turnSpd = clampd(turnSpd + 0.002, 0.008, 0.15); break;
            case MA_TN_BAR: turnSpd = clampd(0.008 + frac * (0.15 - 0.008), 0.008, 0.15); break;
            case MA_ST_DEC: faHStretch() = clampd(faHStretch() - 0.1, 0.5, 4.0); break;
            case MA_ST_INC: faHStretch() = clampd(faHStretch() + 0.1, 0.5, 4.0); break;
            case MA_ST_BAR: faHStretch() = clampd(0.5 + frac * (4.0 - 0.5), 0.5, 4.0); break;
            case MA_FL_DEC: if (frameLimit > 5)  --frameLimit; break;
            case MA_FL_INC: if (frameLimit < 60) ++frameLimit; break;
            case MA_FL_BAR: frameLimit = (int)(5.5 + frac * (60 - 5)); if (frameLimit<5) frameLimit=5; if (frameLimit>60) frameLimit=60; break;
            case MA_ES_DEC: enemySpeedScale() = clampd(enemySpeedScale() - 0.1, 0.2, 2.5); break;  // СКОРОСТЬ ВРАГОВ
            case MA_ES_INC: enemySpeedScale() = clampd(enemySpeedScale() + 0.1, 0.2, 2.5); break;
            case MA_ES_BAR: enemySpeedScale() = clampd(0.2 + frac * (2.5 - 0.2), 0.2, 2.5); break;
            case MA_WA_DEC: wallAnimSlow() = clampd(wallAnimSlow() - 0.25, 1.0, 4.0); break;  // АНИМАЦИЯ СТЕН (множитель замедления)
            case MA_WA_INC: wallAnimSlow() = clampd(wallAnimSlow() + 0.25, 1.0, 4.0); break;
            case MA_WA_BAR: wallAnimSlow() = clampd(1.0 + frac * (4.0 - 1.0), 1.0, 4.0); break;
            case MA_MS_DEC: mouseSensitivity() = clampd(mouseSensitivity() - 0.1, 0.0, 2.0); break;  // ЧУВСТВИТЕЛЬНОСТЬ МЫШИ
            case MA_MS_INC: mouseSensitivity() = clampd(mouseSensitivity() + 0.1, 0.0, 2.0); break;
            case MA_MS_BAR: mouseSensitivity() = clampd(frac * 2.0, 0.0, 2.0); break;
            case MA_SOUND_HARDWARE: snd::setDual(!dualYm2612()); break;
            case MA_SND:    soundOn() = !soundOn(); break;                              // ЗВУК вкл/выкл
            case MA_SV_DEC: soundVolume() = clampd(soundVolume() - 0.1, 0.0, 1.0); break;  // ГРОМКОСТЬ
            case MA_SV_INC: soundVolume() = clampd(soundVolume() + 0.1, 0.0, 1.0); break;
            case MA_SV_BAR: soundVolume() = clampd(frac, 0.0, 1.0); break;
            case MA_PCM_VOL_DEC: pcmMusicVolume() = clampd(pcmMusicVolume() - 0.05, 0.0, 1.0); break;
            case MA_PCM_VOL_INC: pcmMusicVolume() = clampd(pcmMusicVolume() + 0.05, 0.0, 1.0); break;
            case MA_PCM_VOL_BAR: pcmMusicVolume() = std::round(clampd(frac, 0.0, 1.0) * 100) / 100; break;
            case MA_ET_DEC: enemyTimerScale() = clampd(enemyTimerScale() - 0.1, 0.3, 4.0); break;  // ТИК-ТАЙМЕРЫ ВРАГОВ (морф/атаки/cd)
            case MA_ET_INC: enemyTimerScale() = clampd(enemyTimerScale() + 0.1, 0.3, 4.0); break;
            case MA_ET_BAR: enemyTimerScale() = clampd(0.3 + frac * (4.0 - 0.3), 0.3, 4.0); break;
            case MA_VOICE: setVoice(!voiceOn()); break;
            case MA_MUSIC: snd::setMusicOptions(!musicOn(), pcmMusic()); break;
            case MA_PCM_MUSIC: snd::setMusicOptions(musicOn(), !pcmMusic()); break;
            case MA_CAMERA_INTERP: interpolateCamera() = !interpolateCamera(); break;
            case MA_INTRES: faIntRes() = faIntRes() % 4 + 1; std::snprintf(menuStatus, sizeof menuStatus, "Internal res %dx (experimental SSAA)", faIntRes()); break;
            case MA_SB_DEC: simBaseFps() = clampd(simBaseFps() - 1.0, 10.0, 60.0); break;
            case MA_SB_INC: simBaseFps() = clampd(simBaseFps() + 1.0, 10.0, 60.0); break;
            case MA_SB_BAR: simBaseFps() = clampd(10.0 + frac * 50.0, 10.0, 60.0); break;
            case MA_CUSTOM:
                menu = true; menuMode() = 1; menuPage = menu::CUSTOM_PAGE; menu::editor::open(); break;
            case MA_CUSTOM_BACK:
                menuPage = 0; menu::resetCursor(); break;
            case MA_PREV_PAGE: case MA_PAGE: {
                const int count = menuMode() == 2 ? menu::NPAGE_DBG : menu::NPAGE_OPT;
                menuPage = (menuPage + (mact == MA_PAGE ? 1 : -1) + count) % count;
                gamepadMenu.reset();
                menu::resetCursor();
                break;
            }
            case MA_REND:   if (!REFERENCE_ONLY) faithful = !faithful; break;   // ВРЕМЕННО заблок. (только reference)
            case MA_NOCLIP: noclip = !noclip; break;
            case MA_REFERENCE: if (!REFERENCE_ONLY) reference = !reference; break;   // ВРЕМЕННО заблок. (только reference)
            case MA_ENEMIES: enemiesOn = !enemiesOn;            // вкл/выкл врагов на уровне (для отладки)
                             if (!enemiesOn) { for (auto& a : actors()) if (a.think == AT_ENEMY) a.active = false; }  // убрать существующих
                             else { clearActors(); aEp = aFloor = -1; }   // принудит. респавн врагов этажа
                             break;
            case MA_MAP: gameMapMode() = !gameMapMode(); break; // переключить карту (игровая/классическая)
            case MA_MAPIDS: mapShowIds() = !mapShowIds(); dirty = true; break;  // cell ID на карте
            case MA_PAUSEFULLMAP: pauseFullMap() = !pauseFullMap(); dirty = true; break;  // TAB: меню паузы ↔ full map
            case MA_BZT_REVEALMAP: bztRevealAllMaps() = !bztRevealAllMaps(); dirty = true; break;
            case MA_PREV_VIEW: cycleGameView(-1); break;
            case MA_VIEW: cycleGameView(1); break;
            case MA_PREV_SHADING: case MA_SHADING: cycleShading(mact == MA_SHADING ? 1 : -1); break;
            case MA_PREV_GRADIENT: case MA_GRADIENT: cycleGradient(mact == MA_GRADIENT ? 1 : -1); break;
            case MA_PREV_ASPECT: case MA_ASPECT: {
                cycleAspect(mact==MA_ASPECT ? 1 : -1);
                if (presentAspect()!=AspectStretch &&
                    !(SDL_GetWindowFlags(win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED))) {
                    int width;
                    SDL_GetWindowSize(win,&width,nullptr);
                    const auto next=fittedWindowSize(SDL_GetWindowDisplayIndex(win),width);
                    SDL_SetWindowSize(win,next.x,next.y);
                }
                break;
            }
            case MA_FILTER: presentLinear() = !presentLinear(); break;                // nearest/linear
            case MA_MEGA_SCALING: megaScaling() = !megaScaling(); break;
            case MA_ENEMY_COUNT: hudCurrentFloor() = !hudCurrentFloor(); break;
            case MA_FULLSCREEN: presentFullscreen() = !presentFullscreen(); applyFullscreen(win); break;
            case MA_PHYSICS:  playerPhysics() = !playerPhysics();          // ZT-инерция ⇄ свободное движение
                              cam.turnVel = cam.fwdVel = cam.strafeVel = 0.0; break;
            case MA_GAMEDIST: gameDistOctagonal() = !gameDistOctagonal(); break;  // октаг. ⇄ Евклид
            case MA_INVUNLIM: inventoryUnlimited() = !inventoryUnlimited(); inv.unlimited = inventoryUnlimited(); break;  // безлимит инвентаря
            case MA_LANGUAGE:
                if (!uiLang::toggle())
                    std::snprintf(menuStatus, sizeof menuStatus, "%s", uiLang::russian()
                        ? "НЕ УДАЛОСЬ СОХРАНИТЬ ЯЗЫК" : "LANGUAGE COULD NOT BE SAVED");
                break;
            case MA_SAVE:   saveSettings(CFG_PATH, moveSpd, turnSpd, faHStretch(), frameLimit, enemySpeedScale(), faithful, noclip, reference, enemiesOn, gameMapMode());
                            std::snprintf(menuStatus, sizeof(menuStatus), "SETTINGS SAVED"); break;
            case MA_QUIT: case MA_RESUME: case MA_OPTIONS: case MA_DEBUG:    // ⭐корневые пункты → общий doRoot
            case MA_SAVEGAME: case MA_LOADGAME: case MA_NEWGAME: case MA_PASSWORD: case MA_ABOUT:
                doRoot(mact); break;
            case MA_BACK: backFromMenu(); break;
            default:
                if (mact >= MA_SLOT && mact < MA_SLOT + 6) {
                    int sl = mact - MA_SLOT;
                    if (menuMode() == 3) std::snprintf(menuStatus, sizeof menuStatus, saveGameSlot(sl) ? uiLang::tr("Saved to slot %d") : uiLang::tr("SAVE FAILED (slot %d)"), sl);
                    else if (menuMode() == 4) {
                        if (!loadGameSlot(sl)) {
                            std::snprintf(menuStatus, sizeof menuStatus, uiLang::tr("Slot %d: no save"), sl);
                            break;
                        }
                        if (bootPhase >= 0) {
                            // endBoot() would replace the restored squad with a new game.
                            bootPhase = -1;
                            bootThenBrief = titleMenuOn = menuPreGame() = false;
                            startPwPending = selPending = selectActive = gameOver = false;
                            briefThenSelect = false;
                            briefQueue.clear();
                            briefState.idx = pendingEpisode = -1;
                            gameMusicWant = -1;
                            gameLiftMusic = false;
                            mouseTurn = 0;
                        }
                        menu = false;
                        menuMode() = 0;
                    }
                    dirty = true;
                }
                break;
        }
        if (menuMode() != 0 && (mact == MA_OPTIONS || mact == MA_DEBUG ||
            mact == MA_SAVEGAME || mact == MA_LOADGAME || mact == MA_ABOUT))
            menu::resetCursor();
    };

    // 5548C/55502 do not depend on the host keyboard's autorepeat.  Bits
    // 0/1 of the Mega Drive pad are Up/Down, not Left/Right.  The loop
    // samples a held vertical direction once per VBlank: immediately on press,
    // then after 0x14 frames, and every 8 frames thereafter.
    struct JuneHeldRepeat { bool wasHeld = false; int untilNext = 0; };
    JuneHeldRepeat juneTitleUpRepeat, juneTitleDownRepeat;
    auto juneRepeatPressed = [](bool held, JuneHeldRepeat& state) {
        if (!held) { state.wasHeld = false; state.untilNext = 0; return false; }
        if (!state.wasHeld) { state.wasHeld = true; state.untilNext = 0x14; return true; }
        if (--state.untilNext > 0) return false;
        state.untilNext = 0x08;
        return true;
    };

    auto gameplayActive = [&] {
        return mode == 3 && bootPhase < 0 && !menu && !con::isOpen() && !mapOpen
            && !sndtest::open() && !paused && !selectActive && !gameOver && briefState.idx < 0
            && entryClock < 0 && !pwscr::st().active && !juneStartBrief && !juneGameOver && juneTeleportPhase == JTP_NONE;
    };
    int requestedWeaponStep = 0;
    auto requestWeaponStep = [&](int dir) {
        if (usesZtGameplay(gd.build)) requestedWeaponStep = dir;
        else { cycleWeapon(inv, dir); snd::ev(snd::SFX_SWITCH); }
    };
    auto padPage = [&] { return menu && menuMode() == 1 && menuPage == menu::PAD_PAGE; };
    auto inputScreen = [&] {
        using input::Screen;
        if (pwscr::st().active) return Screen::Password;
        if (con::isOpen() || entryClock >= 0) return Screen::Other;
        if (padPage()) return Screen::PadMenu;
        if (menu || sndtest::open() || juneOptions) return Screen::Menu;
        if (selectActive) return Screen::Fighter;
        if (briefState.idx >= 0 || juneStartBrief || juneGameOver) return Screen::Briefing;
        if (mapOpen) return Screen::Map;
        return gameplayActive() ? Screen::Game : Screen::Other;
    };
    auto toggleMap = [&] {
        mapOpen = !mapOpen;
        if (mapOpen) {
            pauseMap.open(pwProgressFloor());
            mouseTurn = 0;
        }
        dirty = true;
    };
    auto jump = [&] {
        if (mode == 3 && !(ztReleaseEffects() && player().dead) &&
            player().jumpY <= 0.0 && player().crouchY >= -1.0 &&
            (!ztReleaseEffects() || player().jumpVel == 0)) player().jumpVel = 9.0;
    };
    auto quickSave = [&] {
        if (mode == 3) { msgs.pushRaw(saveGameSlot(0) ? "QUICKSAVE OK" : "QUICKSAVE FAILED"); dirty = true; }
    };
    auto quickLoad = [&] {
        if (mode == 3) { msgs.pushRaw(loadGameSlot(0) ? "QUICKLOAD OK" : "NO QUICKSAVE"); dirty = true; }
    };
    WeaponWheel weaponWheel;
    Uint32 lastSimMs = SDL_GetTicks();
    double tickCredit = 0.0;  // 1000 units per simulation tick (elapsed milliseconds × Hz)
    SDL_Texture* wideTexture = nullptr;
    SDL_Rect wideTarget{};
    auto prepareGameView = [&]() -> gameview::Output* {
        if (!reference || !usesZtGameplay(gd.build) || gameView() == GameView::Classic) return nullptr;
        int w, h;
        if (SDL_GetRendererOutputSize(ren, &w, &h) || w <= 0 || h <= 0) return nullptr;
        // Keep the requested widescreen projection even on a taller desktop.
        // Older profiles retain the automatic field of view for expanded gameplay.
        wideTarget = presentAspect()==Aspect16x9 ? fitRect(w,h,16./9.) : SDL_Rect{0,0,w,h};
        auto plan = gameview::layoutFor(gameView(), wideTarget.w, wideTarget.h);
        if (!wideTexture || plan.width != wideFrame.frame.width || plan.height != wideFrame.frame.height) {
            if (wideTexture) SDL_DestroyTexture(wideTexture);
            wideTexture = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                            plan.width, plan.height);
            if (!wideTexture) return nullptr;
        }
        wideFrame.resize(plan);
        return &wideFrame;
    };
    while (running) {
        gameview::Output* expanded = nullptr;
        Uint32 frameStart = SDL_GetTicks();
        const uint64_t videoFrame = uint64_t(frameStart) * 60 / 1000;
        bool mapUp = false, mapDown = false;
        snd::pumpMusic();
        menuPreGame() = (bootPhase >= 0);   // Опции с титула включают ввод пароля и загрузку игры
        SDL_Event e;
        while (controls.poll(e, inputScreen(), frameStart)) {
            if (controls.pad.disconnected && gameplayActive()) controls.action = pad::Pause;
            if (controls.action >= 0) {
                switch (controls.action) {
                    case GA_MAP: toggleMap(); break;
                    case GA_JUMP: jump(); break;
                    case GA_WEAP_PREV: requestWeaponStep(-1); break;
                    case GA_WEAP_NEXT: requestWeaponStep(1); break;
                    case pad::QuickSave: quickSave(); break;
                    case pad::QuickLoad: quickLoad(); break;
                    case pad::Pause:
                        mapOpen = false;
                        menu = true;
                        menuMode() = menuPage = 0;
                        menu::resetCursor();
                        mouseTurn = 0;
                        dirty = true;
                        break;
                }
                continue;
            }
            if (e.type == SDL_QUIT) running = false;
            else if (e.type == SDL_TEXTINPUT && pwscr::st().active) {   // ⭐ВВОД ПАРОЛЯ С КЛАВИАТУРЫ (регистрозависимо, только 64-симв. алфавит)
                for (const char* c = e.text.text; *c;) {
                    char key = translated ? translated->passwordKey(c) : *c++;
                    if (pwscr::st().typeChar(key) == pwscr::A_TYPED) snd::playSfx(0x69);
                }
                dirty = true;
            }
            else if (e.type == SDL_TEXTINPUT && con::isOpen()) {  // ВВОД ТЕКСТА в консоль (раскладко-зависимый — правильно для печати)
                con::onText(e.text.text);
            }
            else if (e.type == SDL_KEYDOWN) {
                // ⚠ РАСКЛАДКО-НЕЗАВИСИМО: используем ФИЗИЧЕСКИЙ scancode, НЕ keysym.sym (рус.раскладка ломала клавиши).
                SDL_Scancode key = e.key.keysym.scancode;
                if (entryClock >= 0) continue;
                // ⭐ЭКРАН ВВОДА ПАРОЛЯ (модально, поверх меню/выбора): навигация сетки + Enter/Esc/Backspace.
                if (pwscr::st().active) {
                    auto& ps = pwscr::st();
                    switch (key) {
                        case SDL_SCANCODE_ESCAPE: closePassword(); break;
                        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: handlePwAct(pwscr::A_SUBMIT); break;   // Enter = DONE (QoL)
                        case SDL_SCANCODE_BACKSPACE: handlePwAct(ps.keyBackspace()); break;
                        case SDL_SCANCODE_LEFT:  ps.move(-1, 0); snd::playSfx(0x6b); break;
                        case SDL_SCANCODE_RIGHT: ps.move(+1, 0); snd::playSfx(0x6b); break;
                        case SDL_SCANCODE_UP:    ps.move(0, -1); snd::playSfx(0x6b); break;
                        case SDL_SCANCODE_DOWN:  ps.move(0, +1); snd::playSfx(0x6b); break;
                        case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RCTRL: handlePwAct(ps.activate()); break;   // выбор ячейки сетки
                        default: break;
                    }
                    dirty = true; continue;
                }
                if (juneStartBrief) {
                    const int age = (int)((SDL_GetTicks() - juneStartBriefMs) * 60 / 1000);
                    // 696EE recognises a newly pressed Start only.  A is not
                    // an exit button there: bit 6 deliberately pauses the
                    // typewriter, alongside Down (69756–69768).
                    if (!e.key.repeat && (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER)
                        && age >= 7 * 4 && !juneStartBriefSkip) {
                        juneStartBriefType.startRequested = true;
                    }
                    dirty = true; continue;
                }
                if (juneGameOver) {
                    const int age = (int)((SDL_GetTicks() - juneGameOverMs) * 60 / 1000);
                    if (!e.key.repeat && (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER)
                        && age >= 7 * 4 && !juneGameOverSkip) {
                        juneGameOverType.startRequested = true;
                    }
                    dirty = true; continue;
                }
                if (juneOptions) {
                    const bool confirm = (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER ||
                                          key == SDL_SCANCODE_SPACE || key == SDL_SCANCODE_RCTRL ||
                                          key == (SDL_Scancode)keyBind(GA_FIRE));
                    if (key == SDL_SCANCODE_UP) {
                        juneOptionsSel = (juneOptionsSel + 5) % 6; snd::playSfx(0x6b);
                    } else if (key == SDL_SCANCODE_DOWN) {
                        juneOptionsSel = (juneOptionsSel + 1) % 6; snd::playSfx(0x6b);
                    } else if ((key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT) && juneOptionsSel == 4) {
                        juneOptionsSound = (juneOptionsSound + (key == SDL_SCANCODE_RIGHT ? 1 : 0xFF)) & 0xFF;
                        snd::playSfx(0x6b);
                    } else if (confirm) {
                        // A91B8: Password has no immediate action; Players,
                        // Music, Voice and Sound Test alter the matching entry;
                        // Exit returns to the still-running 53E28 title loop.
                        if (juneOptionsSel == 1) { juneOptionsTwoPlayers = !juneOptionsTwoPlayers; snd::playSfx(0x6b); }
                        else if (juneOptionsSel == 2) {
                            snd::playSfx(0x6b); musicOn() = !musicOn(); snd::musicEnabled() = musicOn();
                            if (musicOn()) snd::playSfx(0x03); else snd::musicStop();
                        } else if (juneOptionsSel == 3) { setVoice(!voiceOn()); snd::playSfx(0x6b); }
                        else if (juneOptionsSel == 4) snd::playSfx(juneOptionsSound);
                        else if (juneOptionsSel == 5) { juneOptions = false; if (musicOn()) snd::playSfx(0x03); }
                    }
                    dirty = true; continue;
                }
                // ⭐СТАРТОВАЯ ЗАСТАВКА: START/ENTER/SPACE пропускает текущую фазу (копирайт→technopop→игра)
                if (bootPhase >= 0 && !menu) {
                    if (bootPhase == 4 || bootPhase == 5) {           // release title / June sub_055402
                        // The title consumes the same logical fire/movement controls as the
                        // game.  That keeps a rebound keyboard usable while preserving
                        // June 5548C/55502's up/down navigation and A/B/C/Start confirm.
                        const bool confirm = (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER ||
                                              key == SDL_SCANCODE_SPACE || key == SDL_SCANCODE_RCTRL ||
                                              key == (SDL_Scancode)keyBind(GA_FIRE));
                        const bool juneTitle = bootPhase == 5;
                        const bool titleUp = key == SDL_SCANCODE_UP || key == (SDL_Scancode)keyBind(GA_FORWARD);
                        const bool titleDown = key == SDL_SCANCODE_DOWN || key == (SDL_Scancode)keyBind(GA_BACK);
                        if (!titleMenuOn) {
                            // 55402 waits for START before installing its two-item cursor.
                            if (confirm || (!juneTitle && (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN))) {
                                titleMenuOn = true;
                                if (!juneTitle) snd::playSfx(0x6b);
                            }
                        } else if (juneTitle && (titleUp || titleDown)) {
                            // Direction is sampled below once per rendered VBlank.
                            // Do not let SDL's platform-specific autorepeat choose
                            // the title-menu cadence.
                        } else if (!juneTitle && key == SDL_SCANCODE_UP)   { titleSel = 1; snd::playSfx(0x6b); }
                        else if (!juneTitle && key == SDL_SCANCODE_DOWN) { titleSel = 2; snd::playSfx(0x6b); }
                        else if (confirm) {
                            // 55402 returns the selected command without a confirm SFX.
                            if (!juneTitle) snd::playSfx(0x69);
                            if ((juneTitle && titleSel == 0) || (!juneTitle && titleSel == 1)) endBoot();
                            else if (juneTitle) { juneOptions = true; juneOptionsSel = 5; juneOptionsSound = 0; }
                            else { menu = true; menuMode() = 1; menuPage = 0; menu::resetCursor(); }
                        }
                        dirty = true; continue;
                    }
                    if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE || key == SDL_SCANCODE_RCTRL)
                        skipBootPhase();                          // ⭐ZTU: с мод-лого сразу титул (не копирайт)
                    continue;   // заставка поглощает ввод
                }
                // ⭐ЗАСТАВКА (ZT @0xCB1E4): Start/Enter пропускает к следующей, остальной ввод поглощается.
                if (briefState.idx >= 0) {
                    if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE) {
                        if (isZtCampaign(gd.build) && briefState.idx == BR_EXPLODE) {
                            if (!e.key.repeat && briefState.endingFrame >= BriefingState::endingWait && briefState.fadeOut < 0)
                                briefState.fadeOut = 0;
                        } else if (briefState.usesZtReader(gd)) {
                            if (e.key.repeat || briefState.fadeOut >= 0) continue;
                            // Start exits the entire Space Station or Headquarters briefing.
                            if (briefState.idx == BR_INTRO || briefState.idx == BR_DECOY) briefQueue.clear();
                            briefState.fadeOut = 0;
                        } else {
                            nextBriefPage();
                        }
                        dirty = true;
                    }
                    continue;   // заставка поглощает ввод
                }
                // ⭐ЭКРАН ВЫБОРА БОЙЦА (ZT @0xC6362): перехват ввода. ВВЕРХ/ВНИЗ навигация (bit0/bit1 $ff002e), START — выбор.
                if (selectActive) {
                    int n = (int)gd.fighters.size();
                    const bool juneSelect = gd.build == Build::BZT_June;
                    const bool juneSelectUp = key == SDL_SCANCODE_UP || key == (SDL_Scancode)keyBind(GA_FORWARD);
                    const bool juneSelectDown = key == SDL_SCANCODE_DOWN || key == (SDL_Scancode)keyBind(GA_BACK);
                    const bool selectConfirm = key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER ||
                                               key == SDL_SCANCODE_SPACE || key == SDL_SCANCODE_RCTRL ||
                                               (juneSelect && key == (SDL_Scancode)keyBind(GA_FIRE));
                    if (usesZtGameplay(gd.build) && (e.key.repeat || selFadeOut > 0 || selFade < (selectLoadFrames + selectFadeFrames) * 1000)) continue;
                    if (!juneSelect && key == SDL_SCANCODE_P) { pwscr::st().open(); SDL_StartTextInput(); dirty = true; continue; }  // ⭐экран пароля (сетка ROM 58054)
                    if (gameOver) { if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE) { for (bool& d : selState.dead) d = false; gameOver = false; selState.cursor = 0;
                        startPwPending = false; pwStack.clear(); pwEpisodePass.clear(); pwProgressFloor() = 0;
                        floor = 0; cam.floor = 0; msgFloor = 0; setEp(0); dirty = true; } continue; }   // ⭐рестарт С НАЧАЛА ИГРЫ
                    if (selState.slideT > 0) continue;                   // слайд-переход блокирует ввод (ZT: c683c блокирующий)
                    // 64958 only accepts a newly pressed D-pad direction.  In
                    // particular, it has no title-screen-style autorepeat while
                    // the 32-VBlank page slide is running.
                    if (juneSelect && !e.key.repeat && juneSelectUp) { selState.move(+1, n); snd::playSfx(0x6b); dirty = true; }
                    else if (juneSelect && !e.key.repeat && juneSelectDown) { selState.move(-1, n); snd::playSfx(0x6b); dirty = true; }
                    else if (!juneSelect && key == SDL_SCANCODE_UP)        { selState.move(+1, n); snd::playSfx(0x6b); dirty = true; }   // ↑ следующий (ZT addq)
                    else if (!juneSelect && key == SDL_SCANCODE_DOWN) { selState.move(-1, n); snd::playSfx(0x6b); dirty = true; } // ↓ previous (ZT subq)
                    else if (selectConfirm) {  // START/A/B/C — выбор
                        if (juneSelect && !selState.dead[selState.cursor]) {
                            // 64958: accept only a byte==1 in $FF2BAC, play 6B and return.
                            // 17A6 continues with the respawn/music setup only after this return.
                            playerFighter() = selState.cursor; snd::playSfx(0x6b);
                            selectActive = false; selFade = selFadeOut = 0; resetPlayerHP();
                            if (selPending) { msgs.clear(); respawn(); aEp = ep; aFloor = cam.floor; prevAlive = -1; floorSecT = 0; }
                            else { inv.reset(); fullInv = false; player().armor = 0; respawn(); }
                            selPending = false; floor = cam.floor; gameMusicWant = -1;
                            dirty = true;
                        } else if (!juneSelect && !selState.dead[selState.cursor] && selFadeOut == 0) {   // ЖИВ → выбрать (ZT c6504: SFX 0x6b, fade-out в игру)
                            playerFighter() = selState.cursor; snd::playSfx(0x6b);
                            selFadeOut = usesZtGameplay(gd.build) ? 1 : 16;                             // плавный переход экран→игра (ZT 1f866 fade-out)
                            dirty = true;
                        } else if (selState.dead[selState.cursor]) snd::playSfx(0x69);  // МЁРТВ → отказ (ZT c64f8: SFX 0x69, остаться)
                    }
                    continue;   // экран выбора поглощает весь ввод
                }
                if (con::isOpen()) {                          // КОНСОЛЬ открыта — все клавиши ей (кроме ` / Esc закрывают)
                    if (key == SDL_SCANCODE_GRAVE || key == SDL_SCANCODE_ESCAPE) { con::toggle(); if (!con::isOpen()) SDL_StopTextInput(); }
                    else con::onKey(key, (SDL_GetModState() & KMOD_SHIFT) != 0);
                    continue;
                }
                if (editorOpen()) {
                    if (key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_F6) {
                        if (!e.key.repeat) {
                            applyMenu(MA_CUSTOM_BACK,0);
                            if (key==SDL_SCANCODE_F6 && bootPhase<0) { menu=false; menuMode()=0; }
                        }
                    } else if (key==SDL_SCANCODE_TAB) menu::editor::page(e.key.keysym.mod & KMOD_SHIFT ? -1 : 1);
                    else if (key==SDL_SCANCODE_UP || key==SDL_SCANCODE_DOWN)
                        menu::editor::move(key==SDL_SCANCODE_UP ? -1 : 1);
                    else if (key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT)
                        applyMenu(menu::editor::change(key==SDL_SCANCODE_LEFT ? -1 : 1,e.key.keysym.mod & KMOD_SHIFT ? 10 : 1),0);
                    else if (!e.key.repeat && (key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_SPACE || key==SDL_SCANCODE_KP_ENTER))
                        applyMenu(menu::editor::change(0),0);
                    else if (key==SDL_SCANCODE_F11 && !e.key.repeat) {
                        presentFullscreen()=!presentFullscreen(); applyFullscreen(win);
                    }
                    dirty=true;
                    continue;
                }
                if (key==SDL_SCANCODE_F6 && !e.key.repeat && usesZtGameplay(gd.build) &&
                    (gameplayActive() || (menu && rebindAction()<0)) && mode==3) {
                    gameView()=GameView::Customizable;
                    applyMenu(MA_CUSTOM,0);
                    continue;
                }
                if (padPage()) {
                    if (gamepadMenu.capturing()) controls.cancel();
                    const auto cmd = gamepadMenu.key(key, controls.control, e.key.repeat,
                                                     e.key.keysym.mod & KMOD_SHIFT, frameStart);
                    applyMenu(cmd, 0);
                    continue;
                }
                if (controls.control >= 0 && key == SDL_SCANCODE_UNKNOWN) continue;
                if (menu && rebindAction() >= 0) {
                    if (controls.control >= 0 && key != SDL_SCANCODE_ESCAPE) continue;           // РЕЖИМ ПЕРЕНАЗНАЧЕНИЯ: следующая клавиша → биндинг (ESC/` отменяют)
                    if (key != SDL_SCANCODE_ESCAPE && key != SDL_SCANCODE_GRAVE) { keyBind(rebindAction()) = key; refreshKeyName(rebindAction()); }
                    std::snprintf(menuStatus, sizeof(menuStatus), "%s = %s", uiLang::tr(gaLabel(rebindAction())), keyBindNames()[rebindAction()].c_str());
                    rebindAction() = -1; dirty = true; continue;   // клавиша поглощена (не идёт в геймплей)
                }
                if (key == SDL_SCANCODE_GRAVE) { con::toggle(); SDL_StartTextInput(); continue; }  // ` — открыть консоль (GZDoom-style)
                if (key == SDL_SCANCODE_ESCAPE) {            // ESC — Sound Test закрыть / подменю → корень / меню вкл-выкл
                    mapOpen = false;
                    if (sndtest::open()) { sndtest::close(); dirty = true; }
                    else if (menu && menuMode() != 0) backFromMenu();
                    else { menu = !menu; menuMode() = 0; menuPage = 0; menuStatus[0] = 0; rebindAction() = -1; dirty = true; }
                } else if (key == SDL_SCANCODE_F2) {         // F2 — Sound Test меню (сверка звуков на слух)
                    if (sndtest::open()) sndtest::close();
                    else { menu = false; sndtest::begin(); }
                    dirty = true;
                } else if (key == SDL_SCANCODE_F11) {        // F11 — фуллскрин (работает и в меню, и в игре)
                    presentFullscreen() = !presentFullscreen(); applyFullscreen(win); dirty = true;
                } else if (sndtest::open()) {                // SOUND TEST — UP/DN выбор id, ENTER играть, LEFT/RIGHT нота
                    switch (key) {
                        case SDL_SCANCODE_UP:        sndtest::moveCursor(-1); dirty = true; break;    // выбор id (БЕЗ авто-play)
                        case SDL_SCANCODE_DOWN:      sndtest::moveCursor(+1); dirty = true; break;
                        case SDL_SCANCODE_PAGEUP:    sndtest::moveCursor(-16); dirty = true; break;
                        case SDL_SCANCODE_PAGEDOWN:  sndtest::moveCursor(+16); dirty = true; break;
                        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: sndtest::play(); dirty = true; break;  // играть
                        case SDL_SCANCODE_LEFT:      sndtest::adjNote(-1); sndtest::play(); dirty = true; break;  // нота ниже (+проигрыш)
                        case SDL_SCANCODE_RIGHT:     sndtest::adjNote(+1); sndtest::play(); dirty = true; break;  // нота выше
                        case SDL_SCANCODE_D:         snd::setDual(!dualYm2612()); dirty = true; break;
                        case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_S:  sndtest::stop(); dirty = true; break;
                        case SDL_SCANCODE_R:         sndtest::resetNote(); sndtest::play(); dirty = true; break;
                        case SDL_SCANCODE_LEFTBRACKET:  { double h = snd::sfxHold() - 0.02; snd::sfxHold() = h < 0.02 ? 0.02 : h; dirty = true; } break;
                        case SDL_SCANCODE_RIGHTBRACKET: { double h = snd::sfxHold() + 0.02; snd::sfxHold() = h > 2.0  ? 2.0  : h; dirty = true; } break;
                        default: break;
                    }
                } else if (menu) {
                    const bool bzt = gd.build == Build::BZT_June;
                    if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN) {
                        menu::move(key == SDL_SCANCODE_UP ? -1 : 1, menuPage, bzt);
                        snd::playSfx(0x6b);
                        dirty = true;
                    } else if (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT) {
                        applyMenu(menu::activate(key == SDL_SCANCODE_LEFT ? -1 : 1, menuPage, bzt), 0);
                    } else if (key == SDL_SCANCODE_TAB && (menuMode() == 1 || menuMode() == 2)) {
                        applyMenu(e.key.keysym.mod & KMOD_SHIFT ? MA_PREV_PAGE : MA_PAGE, 0);
                    } else if (!e.key.repeat && (key == SDL_SCANCODE_RETURN ||
                               key == SDL_SCANCODE_KP_ENTER || key == SDL_SCANCODE_SPACE)) {
                        applyMenu(menu::activate(0, menuPage, bzt), 0);
                    }
                } else if (controls.control < 0 && key == keyBind(GA_MAP)) {
                    if (!e.key.repeat && (mapOpen || gameplayActive())) toggleMap();
                } else if (mapOpen) {
                    if (!e.key.repeat) {
                        mapUp |= key == SDL_SCANCODE_UP;
                        mapDown |= key == SDL_SCANCODE_DOWN;
                    }
                } else if (key == keyBind(GA_JUMP)) {
                    jump();
                } else if (key == keyBind(GA_WEAP_PREV)) {
                    if (gameplayActive() && (!ztReleaseEffects() || !e.key.repeat)) requestWeaponStep(-1);                            // оружие ← (переназначаемо)
                } else if (key == keyBind(GA_WEAP_NEXT)) {
                    if (gameplayActive() && (!ztReleaseEffects() || !e.key.repeat)) requestWeaponStep(+1);                            // оружие → (переназначаемо)
                } else switch (key) {
                    // ⭐Только QoL-клавиши. Отладка (ep/floor/god/noclip/give/grid/enemyspeed/spritesize/hstretch/quit/…)
                    //   перенесена в КОНСОЛЬ (клавиша `) — чтобы случайные нажатия не мешали игре.
                    case SDL_SCANCODE_F5:                        // ⭐QUICKSAVE (Doom-style)
                        quickSave();
                        break;
                    case SDL_SCANCODE_F9:                        // ⭐QUICKLOAD
                        quickLoad();
                        break;
                    case SDL_SCANCODE_PAUSE: case SDL_SCANCODE_F1: case SDL_SCANCODE_BACKSLASH:
                        if (mode == 3) paused = !paused; break;   // ФОТОРЕЖИМ: пауза симуляции (кадр застывает, курсор свободен — скринь)
                    default: break;
                }
            }
            else if (e.type == SDL_MOUSEMOTION) {            // ПОВОРОТ МЫШЬЮ (только в шутере; БЕЗ инерции — применяется прямо)
                if ((bootPhase == 4 || bootPhase == 5) && titleMenuOn && !menu && !juneOptions) { // ховер мыши по START/OPTIONS на титуле
                    int ww = FBW, wh = FBH; SDL_GetWindowSize(win, &ww, &wh);
                    SDL_Rect src, dst; presentRects(ww,wh,false,src,dst);
                    int mx = (dst.w > 0) ? (e.motion.x - dst.x) * src.w / dst.w + src.x : 0;
                    int my = (dst.h > 0) ? (e.motion.y - dst.y) * src.h / dst.h + src.y : 0;
                    const bool juneTitle = bootPhase == 5;
                    // June title is presented directly from its 640x448 viewport
                    // (g_viewY == 0).  The generic in-game conversion below assumes
                    // a 640x448 image centred in the 640x640 framebuffer, shifting
                    // title clicks by 48 native pixels and making both entries miss.
                    int tx, ty;
                    if (juneTitle) {
                        tx = mx / 2; ty = my / 2;
                    } else {
                        double sc = (double)FBW / 320.0; { double sy = (double)FBH / 224.0; if (sy < sc) sc = sy; }
                        int vpX = (FBW - (int)(320 * sc)) / 2, vpY = (FBH - (int)(224 * sc)) / 2;
                        tx = (int)((mx - vpX) / sc); ty = (int)((my - vpY) / sc);
                    }
                    const int top = juneTitle ? 112 : 146;
                    const int left = juneTitle ? 168 : 104;
                    const int right = juneTitle ? 280 : 220;
                    if (tx >= left && tx < right && ty >= top && ty < top + 32) {
                        int ns = juneTitle ? (ty < top + 16 ? 0 : 1) : (ty < 170 ? 1 : 2);
                        if (ns != titleSel) { titleSel = ns; snd::playSfx(0x6b); dirty = true; }
                    }
                }
                else if (menu && rebindAction() < 0) {
                    int ww = FBW, wh = FBH; SDL_GetWindowSize(win, &ww, &wh);
                    SDL_Rect src, dst; menuRects(ww,wh,src,dst);
                    int mx = (dst.w > 0) ? (e.motion.x - dst.x) * src.w / dst.w + src.x : 0;
                    int my = (dst.h > 0) ? (e.motion.y - dst.y) * src.h / dst.h + src.y : 0;
                    if (editorOpen()) menu::editor::mouse(mx,my,false);
                    else if (padPage()) gamepadMenu.mouse(mx, my, false, frameStart);
                    else if (menu::hover(mx, my, menuPage, gd.build == Build::BZT_June)) dirty = true;
                }
                else if (gameplayActive())
                    mouseTurn += e.motion.xrel;   // копим ТОЛЬКО в геймплее — иначе на выборе/заставке накопится и дёрнет при возврате
            }
            else if (e.type == SDL_MOUSEWHEEL && gameplayActive()) {
                if (int dir = weaponWheel.step(e.wheel)) {
                    requestWeaponStep(dir);
                }
            }
            else if (e.type == SDL_MOUSEBUTTONDOWN && pwscr::st().active && e.button.button == SDL_BUTTON_LEFT) {
                // ⭐МЫШЬ на экране пароля: клик по ячейке/действию = поставить курсор + активировать (набор/DEL/CANCEL/DONE).
                int ww = FBW, wh = FBH; SDL_GetWindowSize(win, &ww, &wh);
                SDL_Rect src, dst; presentRects(ww, wh, false, src, dst);
                int mx = (dst.w > 0) ? (e.button.x - dst.x) * src.w / dst.w + src.x : 0;
                int my = (dst.h > 0) ? (e.button.y - dst.y) * src.h / dst.h + src.y : 0;
                if (pwscr::hitTest(mx, my)) handlePwAct(pwscr::st().activate());
                dirty = true;
            }
            else if (e.type == SDL_MOUSEBUTTONDOWN && bootPhase >= 0 && !menu && !juneOptions && e.button.button == SDL_BUTTON_LEFT) {
                // ⭐МЫШЬ на стартовых заставках/титуле: клик = пропуск фазы; на титуле — выбор START/OPTIONS
                if (bootPhase < 4) skipBootPhase();               // ⭐ZTU: с мод-лого сразу титул (не копирайт)
                else {
                    int ww = FBW, wh = FBH; SDL_GetWindowSize(win, &ww, &wh);
                    SDL_Rect src, dst; presentRects(ww, wh, false, src, dst);
                    int mx = (dst.w > 0) ? (e.button.x - dst.x) * src.w / dst.w + src.x : 0;
                    int my = (dst.h > 0) ? (e.button.y - dst.y) * src.h / dst.h + src.y : 0;
                    const bool juneTitle = bootPhase == 5;
                    int tx, ty;
                    if (juneTitle) {
                        // See the hover path above: the June title has no 96px
                        // framebuffer letterbox, so its mouse coordinates are direct.
                        tx = mx / 2; ty = my / 2;
                    } else {
                        double sc = (double)FBW / 320.0; { double sy = (double)FBH / 224.0; if (sy < sc) sc = sy; }
                        int vpX = (FBW - (int)(320 * sc)) / 2, vpY = (FBH - (int)(224 * sc)) / 2;
                        tx = (int)((mx - vpX) / sc); ty = (int)((my - vpY) / sc);   // → координаты 320×224 титула
                    }
                    const int top = juneTitle ? 112 : 146;
                    if (!titleMenuOn) { titleMenuOn = true; titleSel = juneTitle ? 0 : 1; if (!juneTitle) snd::playSfx(0x6b); }
                    else if (tx >= (juneTitle ? 168 : 104) && tx < (juneTitle ? 280 : 220) && ty >= top && ty < top + (juneTitle ? 32 : 48)) { // rows of the active title menu
                        titleSel = juneTitle ? (ty < top + 16 ? 0 : 1) : (ty < 170 ? 1 : 2);
                        if (!juneTitle) snd::playSfx(0x69);
                        if ((juneTitle && titleSel == 0) || (!juneTitle && titleSel == 1)) endBoot();
                        else if (juneTitle) { juneOptions = true; juneOptionsSel = 5; juneOptionsSound = 0; }
                        else { menu = true; menuMode() = 1; menuPage = 0; menu::resetCursor(); }
                    }
                    dirty = true;
                }
            }
            else if (e.type == SDL_MOUSEBUTTONDOWN && menu && e.button.button == SDL_BUTTON_LEFT) {
                int ww = FBW, wh = FBH; SDL_GetWindowSize(win, &ww, &wh);
                SDL_Rect src, dst; menuRects(ww,wh,src,dst);
                int mx = (dst.w > 0) ? (e.button.x - dst.x) * src.w / dst.w + src.x : 0;   // окно → координаты FB
                int my = (dst.h > 0) ? (e.button.y - dst.y) * src.h / dst.h + src.y : 0;
                double frac = 0;
                MenuAction mact = editorOpen() ? menu::editor::mouse(mx,my,true) : padPage() ? gamepadMenu.mouse(mx, my, true, frameStart)
                                            : menuHit(mx, my, menuPage, gd.build == Build::BZT_June, frac);
                applyMenu(mact, frac);
            }
        }

        // June title navigation is polled at the same 60 Hz as 55402's
        // VBlank loop.  This makes Up/Down and rebound forward/back keys behave
        // identically on macOS, Windows and Linux.
        {
            const Uint8* keys = SDL_GetKeyboardState(nullptr);
            const bool juneTitleActive = bootPhase == 5 && titleMenuOn && !juneOptions && !menu;
            const bool upHeld = juneTitleActive &&
                (controls.direction(SDL_SCANCODE_UP) || keys[SDL_SCANCODE_UP] || keys[(SDL_Scancode)keyBind(GA_FORWARD)]);
            const bool downHeld = juneTitleActive &&
                (controls.direction(SDL_SCANCODE_DOWN) || keys[SDL_SCANCODE_DOWN] || keys[(SDL_Scancode)keyBind(GA_BACK)]);
            const bool upStep = juneRepeatPressed(upHeld, juneTitleUpRepeat);
            const bool downStep = juneRepeatPressed(downHeld, juneTitleDownRepeat);
            // 5548C tests Up before Down, so retain that precedence when
            // both directions are held.
            if (upStep) { titleSel = 1; snd::playSfx(0x6b); dirty = true; }
            else if (downStep) { titleSel = 0; snd::playSfx(0x6b); dirty = true; }
        }

        // ⭐FIRE-ЛАТЧ: пока открыт любой оверлей (меню/консоль/карта/пауза/выбор/брифинг), взводим блок огня —
        // при возврате в игру выстрел не сработает, пока кнопку огня не отпустят (клик по CONTINUE ≠ выстрел).
        if (menu || con::isOpen() || sndtest::open() || paused || mapOpen || selectActive || juneStartBrief || juneGameOver
            || briefState.idx >= 0 || pwscr::st().active)
            fireBlockUntilRelease = true;
        if (con::isOpen()) dirty = true;   // консоль открыта → перерисовывать (видеть ввод/лог) и в статичных режимах
        // ЗАХВАТ МЫШИ для поворота: ТОЛЬКО в активном геймплее И только если управление мышью включено (sens>0).
        // Не захватываем на бут-заставке/титуле (bootPhase>=0), экране выбора бойца (selectActive), брифингах
        // (briefState.idx>=0), GAME OVER (gameOver), в меню/консоли/карте/саунд-тесте/паузе — там нужен обычный курсор.
        const bool inGame = gameplayActive();
        if (!inGame) { weaponWheel = {}; requestedWeaponStep = 0; }
        if (!inGame && !menu && !pwscr::st().active) controls.cancel();
        SDL_SetRelativeMouseMode((inGame && mouseSensitivity() > 0.0) ? SDL_TRUE : SDL_FALSE);

        const Uint32 elapsedMs = std::min<Uint32>(frameStart - lastSimMs, 250);
        lastSimMs = frameStart;
        // Freeze the entire simulation, including transit, view motion and weapon timers.
        if (!mapOpen) tickCredit += elapsedMs * simBaseFps();
        const int nSimTics = static_cast<int>(tickCredit / 1000.0);
        tickCredit -= nSimTics * 1000.0;
        const double simAlpha = tickCredit / 1000.0;
        // June pause loop 2D7E samples the held D-pad once per VBlank.  It is independent of
        // frozen game simulation, has no menu cursor sound, and preserves scroll between opens.
        if (mapOpen && gd.build != Build::BZT_June && !pauseFullMap() && !con::isOpen() && !sndtest::open()) {
            const Uint8* keys = SDL_GetKeyboardState(nullptr);
            if (pauseMap.move(-1, videoFrame, mapUp, controls.direction(SDL_SCANCODE_UP) || keys[SDL_SCANCODE_UP])) snd::playSfx(0x6b);
            if (pauseMap.move(+1, videoFrame, mapDown, controls.direction(SDL_SCANCODE_DOWN) || keys[SDL_SCANCODE_DOWN])) snd::playSfx(0x6b);
        }
        { static Uint32 s_pauseScrollAt = 0;
          if (mapOpen && gd.build == Build::BZT_June && !pauseFullMap() && !con::isOpen()) {
              const Uint8* pks = SDL_GetKeyboardState(nullptr);
              const bool any = pks[SDL_SCANCODE_LEFT] || pks[SDL_SCANCODE_RIGHT] ||
                               pks[SDL_SCANCODE_UP] || pks[SDL_SCANCODE_DOWN];
              const Uint32 now = SDL_GetTicks();
              if (!any) s_pauseScrollAt = 0;
              else {
                  if (s_pauseScrollAt == 0) s_pauseScrollAt = now - 1000 / 60;
                  int repeats = (int)((now - s_pauseScrollAt) / (1000 / 60));
                  if (repeats > 4) repeats = 4;
                  for (int i = 0; i < repeats; ++i) {
                      bool changed = false;
                      // The ROM tests left, right, up, down in exactly this order.
                      if (pks[SDL_SCANCODE_LEFT])  changed |= moveBztPauseMapWindow(gd.levels[ep], cam, -1,  0);
                      if (pks[SDL_SCANCODE_RIGHT]) changed |= moveBztPauseMapWindow(gd.levels[ep], cam,  1,  0);
                      if (pks[SDL_SCANCODE_UP])    changed |= moveBztPauseMapWindow(gd.levels[ep], cam,  0, -1);
                      if (pks[SDL_SCANCODE_DOWN])  changed |= moveBztPauseMapWindow(gd.levels[ep], cam,  0,  1);
                      if (changed) dirty = true;
                  }
                  if (repeats) s_pauseScrollAt += (Uint32)repeats * (1000 / 60);
              }
          } else s_pauseScrollAt = 0;
        }
        // ⭐ПАУЗА МУЗЫКИ (ROM GEMS cmd 0x0C/0x0D при паузе игры): ESC-меню и Tab-карта замораживают секвенсер
        { static bool musPaused = false; bool want = menu || mapOpen || paused;
          if (want != musPaused) { musPaused = want; snd::musicSetPaused(want); } }
        // (затухание вспышки $FF1072 — в СИМ-ТИКЕ: B12 гейтится -$7FFE=2 и реально шагает 1×/игровой тик,
        //  не 60 Гц — см. блок в цикле фикс-timestep. Прежний 60Гц-декремент гасил вчетверо быстрее ROM.)
        if (player().flashCram > 0) dirty = true;

        if (pwscr::st().active) {
            // ⭐ЭКРАН ВВОДА ПАРОЛЯ (ROM 58054): сетка символов + курсор + буфер (поверх всего, мир на паузе).
            if (pwscr::st().msgT > 0 && --pwscr::st().msgT == 0) {           // сообщение погасло
                pwscr::st().msg.clear();
                if (pwscr::st().doneClose) closePassword();
            }
            pwscr::render(fb, gd.selFont);
            g_viewX = 0; g_viewY = 0; g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
            con::draw(fb, FBW, FBH, uiScale());
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            SDL_SetWindowTitle(win, "ztpp — Enter Password");
            dirty = true;
        } else if (juneStartBrief) {
            // 0DAE -> 68F54[0] -> 68FF6.  1C5C4 fades the still Plane-B image
            // in first; 696EE then waits four VBlanks per counter step,
            // scrolls Plane A by that counter and emits one record per 16 steps.
            constexpr int FADE_VBLANKS = 7 * 4;
            const int age = (int)((SDL_GetTicks() - juneStartBriefMs) * 60 / 1000);
            const int records = gd.juneDayOne.textRows + 16;
            const int typeEnd = records * 16;
            const Uint8* keys = SDL_GetKeyboardState(nullptr);
            const bool fast = controls.direction(SDL_SCANCODE_UP) || keys[SDL_SCANCODE_UP] || keys[keyBind(GA_FORWARD)];
            const bool hold = controls.direction(SDL_SCANCODE_DOWN) || keys[SDL_SCANCODE_DOWN] || keys[keyBind(GA_BACK)] || keys[keyBind(GA_FIRE)];
            if (!juneStartBriefSkip && age >= FADE_VBLANKS) {
                juneStartBriefType.advance(age - FADE_VBLANKS, typeEnd, fast, hold);
                if (juneStartBriefType.returned) {
                    juneStartBriefSkip = true;
                    juneStartBriefFadeMs = SDL_GetTicks();
                }
            }
            const int fade = juneStartBriefSkip
                ? (int)((SDL_GetTicks() - juneStartBriefFadeMs) * 60 / 1000) : 0;
            if (juneStartBriefSkip && fade > FADE_VBLANKS) {
                beginJuneNewGame(false);       // return from 68FF6 → 0E0C → 64958
                dirty = true;
                continue;
            }
            const int tick = juneStartBriefType.counter;
            // 6970C waits before the first record.  697EA writes the incremented
            // counter to VSRAM; at the final zero record 697BA returns without
            // another increment, so the terminal scroll really is typeEnd.
            const int stage = tick ? std::min(records, (tick - 1) / 16 + 1) : 0;
            drawJuneTypewriterScreen(fb, gd.juneDayOne, stage, tick);
            if (age < FADE_VBLANKS) fbFadeInMD(fb, age / 4);
            else if (juneStartBriefSkip) fbFadeOutMD(fb, fade / 4);
            g_viewX = 0; g_viewY = 0; g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
            con::draw(fb, FBW, FBH, uiScale());
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            SDL_SetWindowTitle(win, "ztpp — Beyond Zero Tolerance: DAY 1");
            dirty = true;
        } else if (juneGameOver) {
            // 69424 also uses 1C5C4 -> 696EE -> 1C5CC.  The same sequence is
            // kept here rather than replacing its scrolling text with a card.
            constexpr int FADE_VBLANKS = 7 * 4;
            const int age = (int)((SDL_GetTicks() - juneGameOverMs) * 60 / 1000);
            const JuneTypewriterScreen& screen = gd.juneGameOver[(size_t)std::clamp(ep, 0, 2)];
            const int records = screen.textRows + 16;
            const int typeEnd = records * 16;
            const Uint8* keys = SDL_GetKeyboardState(nullptr);
            const bool fast = controls.direction(SDL_SCANCODE_UP) || keys[SDL_SCANCODE_UP] || keys[keyBind(GA_FORWARD)];
            const bool hold = controls.direction(SDL_SCANCODE_DOWN) || keys[SDL_SCANCODE_DOWN] || keys[keyBind(GA_BACK)] || keys[keyBind(GA_FIRE)];
            if (!juneGameOverSkip && age >= FADE_VBLANKS) {
                juneGameOverType.advance(age - FADE_VBLANKS, typeEnd, fast, hold);
                if (juneGameOverType.returned) {
                    juneGameOverSkip = true;
                    juneGameOverFadeMs = SDL_GetTicks();
                }
            }
            const int fade = juneGameOverSkip
                ? (int)((SDL_GetTicks() - juneGameOverFadeMs) * 60 / 1000) : 0;
            if (juneGameOverSkip && fade > FADE_VBLANKS) {
                beginJuneTitle();
                dirty = true;
                continue;
            }
            const int tick = juneGameOverType.counter;
            const int stage = tick ? std::min(records, (tick - 1) / 16 + 1) : 0;
            drawJuneGameOverScreen(fb, gd, ep, stage, tick);
            if (age < FADE_VBLANKS) fbFadeInMD(fb, age / 4);
            else if (juneGameOverSkip) fbFadeOutMD(fb, fade / 4);
            g_viewX = 0; g_viewY = 0; g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
            con::draw(fb, FBW, FBH, uiScale());
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            SDL_SetWindowTitle(win, "ztpp — Beyond Zero Tolerance: Game Over");
            dirty = true;
        } else if (juneOptions) {
            drawJuneOptionsScreen(fb, gd, juneOptionsSel, juneOptionsTwoPlayers,
                                  musicOn(), voiceOn(), juneOptionsSound);
            g_viewX = 0; g_viewY = 0; g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
            con::draw(fb, FBW, FBH, uiScale());
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            SDL_SetWindowTitle(win, "ztpp — Beyond Zero Tolerance: Options");
            dirty = true;
        } else if (bootPhase >= 0 && !menu) {
            // ⭐СТАРТОВАЯ ЗАСТАВКА (ROM-тайминги): копирайт (1cdee: fade-in 180 к 0x1CD8E,
            // fade-out 60 кадров) → TECHNOPOP 22 кадра (1efd2: задержки в VBLANK-кадрах из числа jsr 1f5fe×6).
            fb.clear(0xFF000000u);
            double sc = (double)FBW / 320.0; { double sy = (double)FBH / 224.0; if (sy < sc) sc = sy; }
            int vpW = (int)(320 * sc), vpH = (int)(224 * sc), vpX = (FBW - vpW) / 2, vpY = (FBH - vpH) / 2;
            g_viewX = vpX; g_viewY = vpY; g_viewW = vpW; g_viewH = vpH;   // ⭐единый 448-регион (было «битое» растяжение)
            const std::vector<uint32_t>* img = nullptr;
            Uint32 el = SDL_GetTicks() - bootPhaseMs;
            int fadeT = -1; bool fadeIn = false;
            if (bootPhase == 0) {                                    // ⭐SEGA (sub_05711e): вращающийся логотип —
                // «стена» движка с текстурой из банка стен (тайлы 0xF7..0xFE), зум+вращение по sin-LUT 0x8124,
                // палитро-анимация кольца @0x570CA. Рендер sega_intro.hpp; кончился → копирайт.
                static std::vector<uint32_t> segaFrame(320 * 224);
                int sf = (int)(el * 60 / 1000);
                if (gd.hasSega && segai::renderSegaFrame(gd, sf, segaFrame.data())) {
                    for (int y = 0; y < vpH; ++y) { int ny = (int)(y / sc); if (ny > 223) ny = 223;
                        const uint32_t* srcp = &segaFrame[(size_t)ny * 320];
                        for (int x = 0; x < vpW; ++x) { int nx = (int)(x / sc); if (nx > 319) nx = 319;
                            fb.put(vpX + x, vpY + y, srcp[nx]); } }
                } else if (!gd.hasSega && !gd.logoFrames.empty()) {
                    // ⭐ЛОГО МОДА (ZTU 0x2638E): экраны по 0xB4=180 кадров (счётчик @0x26484), палитро-фейд
                    // 0x1d5d0 (рампа к целевой палитре; порт: in/out по 30 кадров, длительность из дизасма).
                    const Uint32 DUR = 180 * 1000 / 60, RAMP = 30 * 1000 / 60;
                    int li = (int)(el / DUR);
                    // ⭐ROM ZTU 0xA2C: jsr 2638E (ДВА лого: PIKO на белом + разработчик) → bra 0xE58 → ТИТУЛ.
                    // Копирайта/Accolade/Technopop в boot ZTU НЕТ (данные в ROM есть, но показ отключён —
                    // аудит: «1d7ba кончается RTS») — после лого сразу титул (юзер 2026-07-24).
                    if (li >= (int)gd.logoFrames.size()) { bootPhase = 4; titleMenuOn = false; titleSel = 1; bootFrame = 0; bootPhaseMs = SDL_GetTicks(); el = 0; }
                    else {
                        img = &gd.logoFrames[li];
                        Uint32 pe = el - (Uint32)li * DUR;
                        if (pe < RAMP)            { fadeT = (int)(pe * 8 / RAMP); if (fadeT > 7) fadeT = 7; fadeIn = true; }
                        else if (pe > DUR - RAMP) { fadeT = (int)((DUR - pe) * 8 / RAMP); if (fadeT > 7) fadeT = 7; fadeIn = false; }
                    }
                } else { bootPhase = 1; bootFrame = 0; bootPhaseMs = SDL_GetTicks(); el = 0; }
            }
            if (bootPhase == 1) {                                    // КОПИРАЙТ (ROM 1cdee): цикл in 180 кадров, out 60;
                // ⭐фейд-функция 1cc04 идёт ЧЕРЕЗ КАДР по одному каналу (R→G→B) шагом 1 DAC-уровень → полный
                // фейд ≈ 42 кадра, остаток 180-кадрового цикла = ХОЛД (было: фейд растянут на все 180 — медленно).
                img = &gd.copyrightScreen;
                const Uint32 IN = 180 * 1000 / 60, OUT = 60 * 1000 / 60, RAMP = 42 * 1000 / 60;
                if (el < IN)            { fadeT = (int)(el * 8 / RAMP); if (fadeT > 7) fadeT = 7; fadeIn = true; }
                else if (el < IN + OUT) { fadeT = 7 - (int)((el - IN) * 8 / RAMP); if (fadeT < 0) fadeT = 0; fadeIn = false; }
                else { bootPhase = 2; bootFrame = 0; bootPhaseMs = SDL_GetTicks(); el = 0; }
            }
            if (bootPhase == 2) {                                    // ⭐ACCOLADE (sub_052C7E): 15 шагов «печатной
                // машинки» по 5 VBLANK (~83мс), финальная выдержка 61 VBLANK (~1.02с). Звука нет (в ROM нет).
                const Uint32 STEP = 5 * 1000 / 60, HOLD = 61 * 1000 / 60;
                int ns = (int)gd.accoladeFrames.size();
                if (ns == 0 || el >= (Uint32)ns * STEP + HOLD) { bootPhase = 3; bootFrame = 0; bootPhaseMs = SDL_GetTicks(); el = 0; }
                else { int fi = (int)(el / STEP); if (fi >= ns) fi = ns - 1; img = &gd.accoladeFrames[fi]; }
            }
            if (bootPhase == 3) {                                    // TECHNOPOP: ROM-задержки per-кадр (VBLANK-кадры)
                static const int DUR[22] = {27,6,6,6,6,6,6,6,6,6,6,6,6,6,36,6,6,6,6,6,6,12};
                Uint32 acc = 0; int fi = 0;
                for (; fi < 22; ++fi) { acc += (Uint32)(DUR[fi] * 1000 / 60); if (el < acc) break; }
                bootFrame = fi;
                if (bootFrame >= (int)gd.introFrames.size()) { bootPhase = 4; titleMenuOn = false; titleSel = 1; bootPhaseMs = SDL_GetTicks(); }
                else img = &gd.introFrames[bootFrame];
            }
            if (bootPhase == 4) {                                    // ⭐ТИТУЛ (ROM 1cf36): ПОЛНАЯ анимация —
                // лента ZERO TOLERANCE + санбёрст-лучи с пульсом + глоу силуэта + меню (рендерер title_fx.hpp).
                static std::vector<uint32_t> ttlFrame(320 * 224);
                int tf = (int)(el * 60 / 1000);                      // кадр 60Гц от старта фазы
                ttl::renderTitleFrame(gd, tf, titleMenuOn ? titleSel : 0, ttlFrame.data());
                for (int y = 0; y < vpH; ++y) { int ny = (int)(y / sc); if (ny > 223) ny = 223;
                    const uint32_t* srcp = &ttlFrame[(size_t)ny * 320];
                    for (int x = 0; x < vpW; ++x) { int nx = (int)(x / sc); if (nx > 319) nx = 319;
                        fb.put(vpX + x, vpY + y, srcp[nx]); } }
                // демо-таймаут ROM (-$7928=0x564≈23с): демо-плейбека нет — аттракт-петля на Technopop
                if (SDL_GetTicks() - bootPhaseMs > 23000 && !titleMenuOn) {
                    bootPhase = 3; bootFrame = 0; bootPhaseMs = SDL_GetTicks();
                }
            }
            if (bootPhase == 5) {                                    // June sub_055402
                // The initial 0x79-VBlank wait accepts START early, then the
                // two vertical commands appear by themselves.
                if (!titleMenuOn && el >= (Uint32)(0x79 * 1000 / 60)) titleMenuOn = true;
                drawJuneTitleScreen(fb, gd, titleMenuOn, titleSel);
                g_viewX = 0; g_viewY = 0; g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
            }
            if (bootPhase >= 0 && img && !img->empty()) {
                for (int y = 0; y < vpH; ++y) { int ny = (int)(y / sc); if (ny > 223) ny = 223;
                    const uint32_t* src = &(*img)[(size_t)ny * 320];
                    for (int x = 0; x < vpW; ++x) { int nx = (int)(x / sc); if (nx > 319) nx = 319; fb.put(vpX + x, vpY + y, src[nx]); } }
                if (fadeT >= 0) { if (fadeIn) fbFadeInMD(fb, fadeT); else fbFadeOutMD(fb, 7 - fadeT); }
            }
            con::draw(fb, FBW, FBH, uiScale());
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            SDL_SetWindowTitle(win, "ztpp — Zero Tolerance");
            dirty = true;
        } else if (briefState.idx >= 0) {
            // ⭐ЗАСТАВКА/БРИФИНГ (ZT @0xCB1E4): скроллящийся текст поверх фона. Up ускоряет, Start пропускает.
            const Uint8* ks = con::isOpen() ? nullptr : SDL_GetKeyboardState(nullptr);
            const bool fast = ks && (controls.direction(SDL_SCANCODE_UP) || ks[SDL_SCANCODE_UP]);
            const bool hold = ks && (controls.direction(SDL_SCANCODE_DOWN) || controls.pad.held(SDL_CONTROLLER_BUTTON_X) ||
                                     ks[SDL_SCANCODE_DOWN] || ks[SDL_SCANCODE_A]);
            const int priorFrame = briefState.endingFrame;
            const bool pageFinished = briefState.advance(gd, elapsedMs, fast, hold);
            drawBriefing(fb, gd, briefState, 2);
            if (isZtCampaign(gd.build) && briefState.idx == BR_EXPLODE) {
                int t = briefState.endingFrame;
                for (int cue : {BriefingState::whiteFrame, BriefingState::pictureFrame, BriefingState::endingWait})
                    if (priorFrame < cue && t >= cue) snd::playSfx(0x98);
                if (t < BriefingState::whiteFrame) {
                    fb.clear(0xff000000u | (0x010101u * MD_DAC[t]));
                } else if (t < BriefingState::pictureFrame) {
                    const int minimum = MD_DAC[7 - (t - BriefingState::whiteFrame) / 4];
                    for (auto& pixel : fb.px) {
                        auto channel = [&](int shift) { return std::max<int>((pixel >> shift) & 255, minimum); };
                        pixel = 0xff000000u | (channel(16) << 16) | (channel(8) << 8) | channel(0);
                    }
                } else if (briefState.fadeOut >= 0) fbFadeOutMD(fb, briefState.fadeOut / 4);
            } else if (briefState.usesZtReader(gd)) {
                if (briefState.fadeIn < BriefingState::fadeFrames) fbFadeInMD(fb, briefState.fadeIn / 4);
                else if (briefState.fadeOut >= 0) fbFadeOutMD(fb, briefState.fadeOut / 4);
            } else if (briefState.fadeIn < 16) {
                fbFadeInMD(fb, briefState.fadeIn * 7 / 16);
            }
            if (pageFinished) nextBriefPage();
            g_viewX = 0; g_viewY = 0; g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
            con::draw(fb, FBW, FBH, uiScale());
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            SDL_SetWindowTitle(win, "ztpp — Zero Tolerance");
            dirty = true;
        } else if (selectActive) {
            // ⭐ЭКРАН ВЫБОРА БОЙЦА (ZT @0xC6362): портрет + карточка + DECEASED. Симуляция мира пропущена.
            const bool juneSelect = gd.build == Build::BZT_June;
            const bool fadingOut = !juneSelect && (selFadeOut > 0);   // ПОДТВЕРЖДЕНИЕ: fade-out → игра (ZT 1f866)
            const bool releaseSelect = usesZtGameplay(gd.build);
            const int vblankCredit = int(elapsedMs) * 60;
            if (!fadingOut && !paused) selState.tickSlide(gd.build, elapsedMs);
            if (releaseSelect) {
                int frame = fadingOut ? (selFadeOut - 1) / 1000 : selFade / 1000 - selectLoadFrames;
                drawSelectScreen(fb, gd, selState, std::clamp(frame / 4, 0, 7), fadingOut);
                if (fadingOut) selFadeOut += vblankCredit;
                else selFade = std::min((selectLoadFrames + selectFadeFrames) * 1000, selFade + vblankCredit);
            } else if (juneSelect) drawJuneSelectScreen(fb, gd, selState);
            else {
                if (!fadingOut && selFade < 16) ++selFade;
                drawSelectScreen(fb, gd, selState);
                int fade = fadingOut ? selFadeOut - 1 : selFade;
                if (fadingOut) fbFadeOutMD(fb, 7 - fade * 7 / 16);
                else if (fade < 16) fbFadeInMD(fb, fade * 7 / 16);
            }
            if (gameOver) drawTextC(fb, FBW / 2, FBH / 2 + 100, "ALL SOLDIERS DECEASED - GAME OVER  (ENTER: RESTART)", 0xFFFF4040u, 1);
            if (!juneSelect && (!releaseSelect || (!fadingOut && selFade >= (selectLoadFrames + selectFadeFrames) * 1000))) drawTextC(fb, FBW / 2, FBH - 14*uiScale(), "P: PASSWORD", 0xFF8090A0u, uiScale());   // ⭐P → экран ввода пароля (сетка)
            dirty = true;                             // экран выбора перерисовывается (слайд/fade-анимация)
            // РЕГИОН презентации = верхняя reference-область (0,0,640,448); экран рисуется в (0,0), НЕ смещён как игра
            // (иначе после смерти g_viewY=96 от игрового рендера обрезал экран выбора). Фикс: свой g_view.
            g_viewX = 0; g_viewY = 0; g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
            con::draw(fb, FBW, FBH, uiScale());
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            SDL_SetWindowTitle(win, "ztpp — Select Soldier");
            // ПЕРЕХОД после презентации кадра (fade-out дошёл до чёрного) → инициализация игры, следующий кадр = игра.
            if (fadingOut && (releaseSelect ? selFadeOut >= 1 + selectFadeFrames * 1000 : --selFadeOut == 0)) {     // ZT: после выбора, НЕ раньше
                selectActive = false; resetPlayerHP();
                if (startPwPending) {                            // ⭐СТАРТ ПО ПАРОЛЮ: ep/floor (+снаряжение, ROM 0xfc0)
                    applyPassword(startPwState);
                    if (releaseSelect && !(ep == 1 && cam.floor == 15)) grantFighterStart(playerFighter());
                    else if (!releaseSelect && startPwState.cheatFull) applyFighterStart(playerFighter());   // чит-слово: снаряжение бойца по умолчанию
                    startPwPending = false;
                } else if (selPending) {              // ⭐СМЕРТЬ→НОВЫЙ БОЕЦ (ROM 17F8..19D4, VERIFIED 2026-07-24):
                    if (releaseSelect) {
                        placePlayerDeathMarker(gd.levels[ep], cam);
                        inheritZtInventory(inv, gd, playerFighter(), ep, cam.floor);
                    } else grantFighterStart(playerFighter());
                    msgs.clear();                     // ROM 1910: jsr 1E0DE — очередь HUD-сообщений в ноль
                    respawn();
                } else { applyFighterStart(playerFighter()); respawn(); }   // старт игры: стартовый инвентарь (сброс)
                if (releaseSelect) {
                    selFadeOut = 0;
                    entryClock = 0;
                    mouseTurn = 0;
                    nvActive() = inv.has(9);
                    flActive() = inv.has(6) && !nvActive();
                    inv.unlimited = inventoryUnlimited();
                    inv.slide = 1.0;
                    inv.switching = 1;
                    inv.current = -2;  // $FF: first held tile bank has yet to be loaded
                    if (musicOn()) {
                        snd::musicStop();
                        snd::playSfx(ep);
                        gameMusicWant = ep;
                    }
                }
                floor = cam.floor;                    // синхронизировать внешний floor с загруженным этажом
                // СМЕРТЬ → новый боец: мир ПЕРСИСТЕНТЕН (ROM: респавн ct0x77 без reload — убитые/разбуженные/
                // позиции сохраняются; пул чистится только на загрузке уровня 133a4). Прежний clearActors+re-collect
                // дублировал маркеры при персистентности этажей.
                if (selPending) {
                    selPending = false; aEp = ep; aFloor = cam.floor;
                    if (!releaseSelect) { prevAlive = -1; floorSecT = 0; }
                }
            }
        } else if (entryClock >= 0) {
            const int frame = entryClock / 1000 - entryLoadFrames;
            g_viewW = reference ? HUD_W * 2 : FBW;
            g_viewH = reference ? HUD_H * 2 : FBH;
            g_viewX = (FBW - g_viewW) / 2;
            g_viewY = (FBH - g_viewH) / 2;
            if (frame < 0) fb.clear(0xff000000u);
            else {
                const Palette& pal = nvActive() ? gd.nvPal : gd.wallPal;
                expanded = prepareGameView();
                if (reference) renderReference(fb, gd, gd.levels[ep], pal, cam, meta, zbuf, inv, true,
                    usesZtGameplay(gd.build) ? ztHudEnemyCount(gd.levels[ep], cam.floor, visitedFloors, enemiesOn) : -1, expanded);
                else renderFPStoFB(fb, gd, gd.levels[ep], pal, cam, meta, zbuf, faithful, inv, true);
                if (expanded) expanded->compose(fb,g_viewX,g_viewY);
                fbFadeGameplayIn(expanded ? expanded->frame : fb, frame, expanded != nullptr);
            }
            if (!expanded) SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            entryClock += int(elapsedMs) * 60;
            if (entryClock >= (entryLoadFrames + entryFadeFrames) * 1000) {
                entryClock = -1;
                tickCredit = 1000;
            }
        } else if (sndtest::open() || menu) {
            g_viewX = 0; g_viewY = menu::OY(); g_viewW = HUD_W * 2; g_viewH = HUD_H * 2;
            if (sndtest::open()) sndtest::draw(fb);
            else {
                if (menuMode() == 0 || editorOpen()) {
                    if (mode == 3) expanded = prepareGameView();
                    render(fb, gd, ep, floor, mode, grid, cam, meta, zbuf, faithful, reference, inv, expanded);
                    if (expanded) {
                        expanded->compose(fb,g_viewX,g_viewY);
                        msgs.drawExpanded(expanded->frame,expanded->layout,gd.font,gd.hudIconPal.c[7]);
                        fb.clear(0); // transparent pause overlay, using the normal menu hit rectangles
                    }
                }
                if (editorOpen()) menu::editor::draw(fb,menuStatus);
                else if (padPage()) gamepadMenu.draw(fb, frameStart);
                else {
                    std::string hint;
                    if (!*menuStatus && menuMode() && controls.pad.settings.enabled && controls.pad.connected())
                        hint = gamepadMenu.hints(menuMode() <= 2);
                    drawMenu(fb, moveSpd, turnSpd, frameLimit, enemySpeedScale(), menuPage, noclip,
                             enemiesOn, gd.build == Build::BZT_June, hint.empty() ? menuStatus : hint.c_str());
                }
            }
            if (expanded) con::draw(expanded->frame, expanded->frame.width, expanded->frame.height, uiScale());
            else con::draw(fb, FBW, FBH, uiScale());
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            SDL_SetWindowTitle(win, sndtest::open() ? "ztpp — Sound Test" : "ztpp — Settings");
        } else if (mode == 3) {
          // ⭐ИНТЕРПОЛЯЦИЯ КАМЕРЫ: помним позу камеры ПЕРЕД тиками этого кадра; при рендере, если тиков
          // не было или кадр «между тиками», рисуем камеру в lerp(prev,cur,simAlpha) — 30/60fps плавные,
          // мир при этом бит-точно шагает на simBaseFps Гц. static: поза живёт между кадрами.
          static Camera previousView = rcWalkingView(cam);
          // ⭐ЦИКЛ ФИКС-TIMESTEP: тело симуляции крутится nSimTics раз (частота = simBaseFps, не frameLimit).
          // Останавливаемся, если тик переключил экран (смерть→селект, конец эпизода→заставка) — не симить дальше.
          for (int _simStep = 0; _simStep < nSimTics && !paused && !selectActive && !juneStartBrief && !juneGameOver && briefState.idx < 0 && juneTeleportPhase == JTP_NONE; ++_simStep) {
            if (requestedWeaponStep) {
                if (!(ztReleaseEffects() && player().dead)) {
                    cycleWeapon(inv, requestedWeaponStep);
                    snd::ev(snd::SFX_SWITCH);
                }
                requestedWeaponStep = 0;
            }
            previousView = rcWalkingView(cam);
                           // ⏸ ФОТОРЕЖИМ: при паузе весь этот блок не выполняется (nSimTics в расчёте участвует, но
                           // цикл сразу отсекается по !paused); камера/мир застывают, кадр рисуется ниже как есть.
            if (!mapOpen) {
                // ZTU GameplayLoop $1522 advances the train before movement and door collision.
                train.tick(gd.levels[ep], int(cam.px), int(cam.py), cam.floor);
                tickPanorama();
            }
            // ⭐ЗАТУХАНИЕ ВСПЫШКИ $FF1072 = 1 ШАГ ЗА ИГРОВОЙ ТИК [VERIFIED 2026-07-28, AA2/B12]: цикл 0x1442
            // ставит -$7FFE=2 на тик; VBlank: 2→1 → B12 (затухание), 1→0 → DMA-путь БЕЗ B12, 0 → пропуск.
            // Итого B12 отрабатывает РОВНО РАЗ на игровой тик (~10-15 Гц), НЕ 60 Гц (порт гасил вчетверо
            // быстрее — юзер: «в оригинале медленнее»). Ветки B12: -$721e≠0 (смерть/i-frame): >15 → −0x110,
            // ≤15 → −1; -$721e==0 (обычный урон): −3. На паузе -$7FFE=0 → затухание замирает (тут сим стоит ✓).
            { int& fcv = player().flashCram;
              if (fcv > 0) {
                  // -$721e≠0 (смерть/нокдаун-стан) → медленная ветка; иначе −3 (обычный урон)
                  if (player().dead || deathAnim > 0 || (!ztReleaseEffects() && player().knockTimer > 0))
                      fcv = (fcv > 15) ? fcv - 0x110 : fcv - 1;
                  else fcv -= 3;
                  if (fcv < 0) fcv = 0;
              } }
            // непрерывное движение по зажатым клавишам (скорости настраиваемые: O/P, K/L)
            const bool dying = usesZtGameplay(gd.build) && deathAnim > 0;
            const int hpAtTickStart = player().hp;
            const auto held = controls.sample(con::isOpen() || mapOpen || dying, SDL_GetKeyboardState(nullptr),
                                               SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON(SDL_BUTTON_LEFT));
            const bool halveMove = (player().knockPitch < -1) || (player().crouchY < -1.0);  // нокдаун/присед ÷2
            // Движение разрешено всегда: в поездке лифта rcUpdateTransit центрирует кабину в середине
            // перехода, а у этажа отпускает — можно «выскочить» вперёд на промежуточный этаж.
            PlayerMotion motion = ztReleaseEffects()
                ? advanceZtPlayerPose(held[GA_CROUCH] != 0, dying) : PlayerMotion{};
            motion.stickMove = held.stickMove;
            if (playerPhysics()) {
                // ZT-ФИЗИКА (DAB8): инерция поворота (разгон/выбег), раздельные вперёд/назад, стрейф.
                // Раскладка: W/S(↑/↓) = вперёд/назад · A/D = стрейф влево/вправо · ←/→ = поворот (всё независимо).
                const double fwd = held[GA_FORWARD], back = held[GA_BACK];   // переназначаемые клавиши (CONTROLS)
                rcMovePhysics(cam, gd.levels[ep], fwd, back,
                              held[GA_STRAFE_R], held[GA_STRAFE_L], // стрейф вправо/влево
                              held[GA_TURN_L],   held[GA_TURN_R],   // поворот ←/→
                              /*runMod*/ usesZtGameplay(gd.build) && playerFighter() == 3, halveMove, noclip, motion);
            } else {
                // «КАРТА БЕЗ ФИЗИКИ»: мгновенная скорость (свободный облёт для навигации/отладки).
                const double mv = moveSpd * (halveMove ? 0.5 : 1.0), rot = turnSpd;
                const double sx = cam.dirY, sy = -cam.dirX;   // «влево» (исправлено направление стрейфа)
                if (held[GA_FORWARD])  rcMove(cam, gd.levels[ep],  cam.dirX * mv * held[GA_FORWARD],  cam.dirY * mv * held[GA_FORWARD], noclip);
                if (held[GA_BACK])     rcMove(cam, gd.levels[ep], -cam.dirX * mv * held[GA_BACK], -cam.dirY * mv * held[GA_BACK], noclip);
                if (held[GA_STRAFE_R]) rcMove(cam, gd.levels[ep],  sx * mv * held[GA_STRAFE_R],  sy * mv * held[GA_STRAFE_R], noclip);
                if (held[GA_STRAFE_L]) rcMove(cam, gd.levels[ep], -sx * mv * held[GA_STRAFE_L], -sy * mv * held[GA_STRAFE_L], noclip);
                if (held[GA_TURN_L])   rcRotate(cam, -rot * held[GA_TURN_L]);
                if (held[GA_TURN_R])   rcRotate(cam,  rot * held[GA_TURN_R]);
                cam.turnVel = cam.fwdVel = cam.strafeVel = 0.0;   // сброс инерции (чтобы при возврате не «дёрнуло»)
            }
            // ПОВОРОТ МЫШЬЮ — ПРЯМОЙ, БЕЗ ИНЕРЦИИ: сразу на целый МД-угол angI (без camSetAngleU/ре-синка,
            // которые давали лаг = «инерцию»). dir пересчитывается тут же, чтобы кадр отрисовался с новым углом.
            if (mouseTurn != 0.0 && !con::isOpen() && !mapOpen && !dying) {
                double da = mouseTurn * mouseSensitivity() * 0.004;              // рад
                if (faFixedMove() && cam.angI >= 0) {
                    cam.angI = (cam.angI + (int)std::lround(da * (512.0 / 6.28318530717958648))) & 0x1FF;
                    int cs = zAngLUT()[cam.angI * 2], sn = zAngLUT()[cam.angI * 2 + 1];   // cos/sin ×256 (LUT 0x8124)
                    cam.dirX = cs / 256.0; cam.dirY = sn / 256.0;
                    cam.planeX = -cam.dirY * 0.66; cam.planeY = cam.dirX * 0.66;
                    cam.ang512 = (double)((cam.angI - 128) & 0x1FF);
                } else { rcRotate(cam, da); cam.ang512 = camDirToAng512(cam); cam.angI = -1; }
            }
            mouseTurn = 0.0;
            // Only free movement and prototype builds lack a ROM walking phase.
            if ((!ztReleaseEffects() || !playerPhysics()) && !mapOpen && !con::isOpen()) {
                if (!footInit) { footPrevX = cam.px; footPrevY = cam.py; footInit = true; }
                double ddx = cam.px - footPrevX, ddy = cam.py - footPrevY;
                footAccum += std::sqrt(ddx * ddx + ddy * ddy);
                footPrevX = cam.px; footPrevY = cam.py;
                if (footAccum >= 1.2) { footAccum = 0.0; snd::playSfx(footToggle ? 0x66 : 0x65); footToggle ^= 1; }  // шаг каждые ~1.2 кл (замедлено — было слишком часто)
            } else { footPrevX = cam.px; footPrevY = cam.py; footAccum = 0.0; }
            // ОТСКОК от урона (d800: вектор от источника, затухание) — двигаем игрока с коллизией.
            if (ztReleaseEffects() && !playerPhysics()) {
                rcMove(cam, gd.levels[ep], player().knockVx, player().knockVy, noclip);
            } else if (!ztReleaseEffects()) { PlayerState& pl = player();
              if (pl.knockVx != 0.0 || pl.knockVy != 0.0) {
                  rcMove(cam, gd.levels[ep], pl.knockVx, pl.knockVy, noclip);
                  // ⭐В fixed-move (дефолт) авторитетна ЦЕЛАЯ позиция pxI/pyI, а cam.px выводится из неё КАЖДЫЙ кадр
                  //   (rcMovePhysics). rcMove двигает только float px → без синка нокбэк ОТКАТЫВАЛСЯ следующим кадром
                  //   («отталкивает и обратно возвращает»). Синхронизируем целую позицию (ROM dd9e: нокбэк в дельту движения).
                  if (faFixedMove()) { cam.pxI = (int)std::lround(cam.px * 256.0); cam.pyI = (int)std::lround(cam.py * 256.0); }
                  pl.knockVx *= 0.75; pl.knockVy *= 0.75;               // ZT dd46: затухание ×¾/кадр (asr#2: v−=v/4)
                  if (std::fabs(pl.knockVx) < 0.004 && std::fabs(pl.knockVy) < 0.004) pl.knockVx = pl.knockVy = 0.0;
              } }
            if (ztReleaseEffects() && !noclip) {
                rcCenterOnStair(cam, gd.levels[ep]);
                constrainPlayerInLift(cam, gd.levels[ep]);
                const int x = int(cam.px), y = int(cam.py);
                if (cellIsDoor(gd.levels[ep].cellType(cam.floor, x, y)) &&
                    rcTryOpenDoor(doorKey(cam.floor, x, y))) snd::ev(snd::SFX_DOOR);
            }
            // ПРЫЖОК / ПРИСЕД (питч = верт. положение камеры): прыжок — парабола импульса (ZT -0x71e0→-0x71e6,
            // импульс 9 / гравитация 2); присед — питч вниз пока держишь C (ZT вниз+A, -0x71e4=-0x10).
            if (!ztReleaseEffects()) { PlayerState& pl = player();
              if (pl.jumpVel != 0.0 || pl.jumpY > 0.0) {                  // в полёте: гравитация
                  pl.jumpY += pl.jumpVel; pl.jumpVel -= 2.0;
                  if (pl.jumpY <= 0.0) { pl.jumpY = 0.0; pl.jumpVel = 0.0; }   // приземление
              }
              double cTgt = dying && pl.jumpY <= 0.0 ? -28.0 :
                            (held[GA_CROUCH] && pl.jumpY <= 0.0) ? -16.0 : 0.0;
              if (pl.crouchY > cTgt) { pl.crouchY -= 4; if (pl.crouchY < cTgt) pl.crouchY = cTgt; }
              else if (pl.crouchY < cTgt) { pl.crouchY += 4; if (pl.crouchY > cTgt) pl.crouchY = cTgt; } }
            // ОГОНЬ: SPACE или ЛКМ. Стреляет ТЕКУЩИМ оружием (inv.current = carried[sel]); тратит патрон.
            bool fireHeld = held[GA_FIRE] != 0;
            // ⭐латч возврата из меню/паузы: гасим огонь, пока кнопку не отпустят (иначе клик по CONTINUE = выстрел)
            if (fireBlockUntilRelease) { if (fireHeld) fireHeld = false; else fireBlockUntilRelease = false; }
            const bool firePressed = fireHeld && !prevFireHeld;
            const int itemBefore = inv.current;
            const int ammoBefore = itemBefore >= 0 && itemBefore < 15 ? inv.ammo[itemBefore] : 0;
            const int fireBefore = inv.fire;
            const int ztShot = usesZtGameplay(gd.build) && isZtHitscan(inv.current) ? inv.current : -1;
            if (fireHeld && usesZtGameplay(gd.build) && inv.current == 13) {
                if (!prevFireHeld && beginZtFlame(inv) && ztFlameFuelLow(inv))
                    msgs.push(ztmsg::AMMO_LOW);
            } else if (fireHeld && ztShot < 0) {
                int wid = inv.current;
                bool isW    = (wid >= 0 && wid < 15 && ITEMS[wid].weapon);
                bool ammoOk = !isW || inv.ammo[wid] > 0;
                // не-авто оружие (пистолет/дробовик/ПУЛЬС/ракета/граната/кулаки) — semi-auto: выстрел ТОЛЬКО на свежее нажатие.
                // Иначе при удержании inv.fire циклится 1..4→0 и перестреливает каждые 5 кадров → pulse звучит 3× за «тап».
                const bool juneBuild = gd.build == Build::BZT_June;
                // В June 11762 вызывает 129B2 только на фронте кнопки. Удержание
                // лазера и огнемёта продолжает уже экранный handler (123AE/12770),
                // а не общий вводный цикл порта.
                bool start  = (inv.fire == 0) && ((!juneBuild && fireAuto(wid)) || !prevFireHeld);
                bool autoRe = !juneBuild && fireAuto(wid) && inv.fire >= 3;
                // ⭐МЁРТВЫЙ НЕ СТРЕЛЯЕТ (ROM 11c2c: tst -$721e = счётчик смерти → ввод оружия отрублен;
                // юзер: «после смерти всё равно можно бить/стрелять» — гейт отсутствовал в порте)
                if (!player().dead &&
                    (start || autoRe) && inv.slide <= 0 && inv.switching == 0 && ammoOk) {   // смена оружия запрещает выстрел (ZT 12a78)
                    if (isW) { --inv.ammo[wid];                                  // расход боезапаса
                        if (usesZtGameplay(gd.build) ? ztAmmoLow(inv, wid) : (inv.ammo[wid] == 5 || inv.ammo[wid] == 0))
                            msgs.push(ztmsg::AMMO_LOW); }  // «мало патронов»
                    const bool melee = wid < 0 || heldDisplayKind(wid) == 0;
                    if (melee) {                                                 // КУЛАКИ (ZT -$6fa4): и при ПАССИВНОМ ПРЕДМЕТЕ
                                                                                // (ID-карта/медпак и т.п. display=0x11f3c → кулачный бой)
                        if (gd.build == Build::BZT_June) {
                            // sub_12AFC: d2=3; ветка Up намеренно пропущена bra.s,
                            // затем Down вычитает 2, Right — 1. Left на вид удара не влияет.
                            const bool down = held[GA_BACK];
                            const bool right = held[GA_TURN_R];
                            inv.junePunchMode = down ? (right ? 0 : 1) : (right ? 2 : 3);
                            inv.punchVariant = inv.junePunchMode < 2 ? 2 : 0;  // только для звука контакта fireSpawn
                        } else if (!usesZtGameplay(gd.build)) {
                            inv.punchSide ^= 1;                                 // рука чередуется (лев/прав)
                            bool up = held[GA_FORWARD];  // «вперёд» зажат → ВЕРХНИЙ удар (+2)
                            bool dn = held[GA_BACK];     // «назад» зажат → НОГА-кик (−2)
                            inv.punchVariant = up ? 1 : (dn ? 2 : 0);
                        }
                    }
                    // Обычные стволы June хранят один лишний тик для своих экранных
                    // handler'ов. У кулаков другой автомат: handler рисует текущую
                    // фазу, затем инкрементирует её и сразу сбрасывается после f=3/7.
                    const bool releaseGrenade = usesZtGameplay(gd.build) && wid == 7;
                    inv.fireEnd = releaseGrenade ? 6 : 5;
                    const bool juneInstantUse = gd.build == Build::BZT_June && wid == 2;
                    if (juneBuild) {
                        inv.fireEnd = 6;                         // специальные June-ветки ниже используют прежний рендер-сдвиг
                        if (!melee && wid != 7) inv.fireEnd = 5; // 1218E/12222/12296/12338: f=1..4, затем reset
                        if (wid == 7) inv.fireEnd = 7;            // граната: f=1..5 (11AAA)
                        else if (melee) inv.fireEnd = inv.junePunchMode < 2 ? 4 : 8; // 11E70: f=1..3; 11AD2: f=1..7
                    }
                    // sub_12B50 (mine) не трогает $6F76: мина ставится сразу, без
                    // экранной анимации и без следующей искусственной паузы оружия.
                    inv.fire = juneInstantUse ? 0 : 1;
                    if (usesZtGameplay(gd.build) && melee) {
                        startZtMelee(inv, held[GA_FORWARD], held[GA_BACK], held[GA_TURN_R]);
                    } else if (gd.build == Build::BZT_June && melee) {
                        // sub_12AFC даёт звук замаха сразу, а loc_11F20 наносит урон
                        // только в фазе контакта: кик f=2, кулак f=4.
                        snd::playSfxForce(0x1B, 0x0F);
                        inv.meleeImpactAt = inv.junePunchMode < 2 ? 2 : 4;
                    } else if (wid == 11 || releaseGrenade || (juneBuild && wid == 7)) {
                        // The held handler launches the rocket at advanced phase 2 and the grenade at 4.
                        inv.projectileShotAt = wid == 11 ? 2 : 4;
                        inv.projectileShotItem = wid;
                    } else if (!(juneBuild && wid == 13)) {
                        // 12F9E только ставит $6F76=1 и списывает заряд. Сама
                        // частица огня создаётся экранным handler 12770.
                        fireSpawn(inv, gd.levels[ep], cam, true, juneBuild);
                    }
                    switch (wid) {                                              // ЗВУК выстрела по типу оружия
                        case 8:  snd::ev(snd::SFX_HANDGUN); break;
                        case 12: snd::ev(snd::SFX_SHOTGUN); break;
                        case 10: snd::ev(snd::SFX_LASER); break;
                        case 14: snd::ev(snd::SFX_PULSE); pulseSndBurst = 2; pulseSndNext = SDL_GetTicks() + 70; break;  // 1 выстрел = звук 3× (тут 1-й, ещё 2 по таймеру), 1 патрон
                        case 11: snd::ev(snd::SFX_ROCKET); break;
                        case 7:  snd::ev(snd::SFX_GRENADE); break;
                        case 2:  snd::playSfx(0x6C); break;   // ⭐МИНА — звук установки (ROM 12c06: move #$6c,d0; jsr d760, ДО alloc)
                        case 13: if (!juneBuild && SDL_GetTicks() >= flameSndNext) { snd::ev(snd::SFX_FLAME); flameSndNext = SDL_GetTicks() + 1000; } break;  // ZTU: ретриггер ~1/сек
                        case 4:  if (inv.fire == 1) snd::ev(snd::SFX_FOAM); break;
                        default: break;
                    }
                    // Rev A clears the last grenade's slot immediately. The held weapon
                    // still completes its throw before updateHeld starts lowering it.
                    if (isW && inv.ammo[wid] <= 0 && (inv.projectileShotAt == 0 || releaseGrenade)) {
                        // Последняя June-струя создаётся не fire-handler'ом, а
                        // экранным 12770 уже после расхода 12F9E.
                        if (juneBuild && wid == 13) inv.spentItem = wid;
                        else inv.dropItem(wid);
                    }
                }
            }
            // loc_11F20 вызывается дисплейными обработчиками кулаков June, а не
            // обработчиком нажатия. Этот момент проверяем до updateHeld: текущий
            // fire соответствует оригинальному $6F76 перед инкрементом рендера.
            if (!usesZtGameplay(gd.build) && inv.meleeImpactAt > 0 && inv.fire == inv.meleeImpactAt) {
                fireSpawn(inv, gd.levels[ep], cam, false, gd.build == Build::BZT_June);
                inv.meleeImpactAt = 0;
            }
            // ПУЛЬС: доиграть очередь звука 0x1e (2 повтора после выстрела, ~70мс) — 1 выстрел звучит 3×, патрон 1
            if (pulseSndBurst > 0 && SDL_GetTicks() >= pulseSndNext) { snd::playSfxForce(0x1e, 0x0F); --pulseSndBurst; pulseSndNext = SDL_GetTicks() + 70; }   // ROM 12f7c/130f8: форс-сайт оружия
            prevFireHeld = fireHeld;                          // edge-детект для semi-auto (следующий кадр)
            // ⭐ПЕРСИСТЕНТНОСТЬ ЭТАЖЕЙ (ROM b8fc): смена этажа НЕ переинициализирует мир. Пул актёров
            // глобальный (чистится только на загрузке уровня, ROM 133a4), убитые/разбуженные/позиции
            // сохраняются; маркеры/огни/камеры собираются ОДИН РАЗ на первый визит этажа. Возврат на
            // зачищенный этаж → перезачёт (b8fc: clr -$58d4 + jsr 57e0c) → «ZERO ENEMIES» заново.
            auto countSubwayEnemies = [&]() {
                if (floorSecT) return;
                prevAlive = ztEnemiesRemaining(gd.levels[ep], pwProgressFloor(), visitedFloors, enemiesOn);
                if (prevAlive == 0) {
                    msgs.push(ztmsg::ZERO_ENEMIES);
                    floorSecT = 0xe1;
                }
            };
            if (ep != aEp) {                                 // смена ЭПИЗОДА/уровня = полный сброс (ROM 133a4)
                clearActors(); clearFloorState(); alarmCams().clear(); visitedFloors = 0;
            }
            if (ep != aEp || cam.floor != aFloor) {
                if (!(visitedFloors & (1u << (cam.floor & 31)))) {   // ПЕРВЫЙ визит этажа
                    visitedFloors |= 1u << (cam.floor & 31);
                    if (enemiesOn) collectEnemyMarkers(gd.levels[ep], cam.floor);
                    spawnMapFires(gd.levels[ep], cam.floor);         // карта-огонь (celltype 0x18) → вечные AT_FIRE
                    collectAlarmCams(gd.levels[ep], cam.floor);      // камеры-тревоги 0x26 этажа
                }
                // ⭐ФИКСАЦИЯ ПАРОЛЯ (ROM b8fc→57ec4): при смене этажа, если прогресс-этаж ЗАЧИЩЕН
                // (-$58d4≠0), пароль этажа pwProgress (снапшот состояния СЕЙЧАС) кладётся в стек и
                // прогресс++ — пароль больше НЕ меняется. Без зачистки прогресс стоит (пароль не выдан).
                // $BB38 checks the old frontier even between the scheduled 64-tick samples.
                if (gd.build == Build::ZTU && aEp == ep && aFloor >= 0) countSubwayEnemies();
                if (aFloor >= 0 && floorSecT > 0 && (int)pwStack.size() == pwProgressFloor()) {
                    pwStack.push_back(buildPasswordFor(ep * 16 + pwProgressFloor()));
                    ++pwProgressFloor();
                }
                aEp = ep; aFloor = cam.floor;
                prevAlive = -1;                              // «только пришли» → перезачёт объявит ZERO ENEMIES при 0
                floorSecT = 0;                               // как ROM: clr -$58d4 перед пересчётом нового этажа
                snip::reset();                               // ⭐снайпер: ROM 1054/1058 на level load (жизни=3, неактивен)
            }
            // ⭐РАСХОД ПАССИВОК (ROM sub_013182): 1.0 заряда каждые 128 тиков ПОКА ПРЕДМЕТ В ИНВЕНТАРЕ.
            // Ночник(9) приоритетнее фонаря(6) — при ночнике фонарь НЕ тратится (и конус не ставится);
            // сканер(1) независим (фаза +0x30). При 0 — предмет исчезает (10bd8: clr слота). Кап 10 ≈ 85с.
            if (usesZtGameplay(gd.build)) {
                if (!mapOpen) {
                    const int tick = decorFrame() + 1; // updateActors advances rGameTick below
                    updateZtLighting(inv, tick);
                    if ((tick & 127) == 80 && inv.has(1) && --inv.ammo[1] <= 0) inv.dropItem(1);
                }
            } else {
                static unsigned passiveT = 0;
                ++passiveT;
                auto drain = [&](int id) { if (inv.has(id) && --inv.ammo[id] <= 0) inv.dropItem(id); };
                if (passiveT % 128 == 0) drain(inv.has(9) ? 9 : 6);
                if (passiveT % 128 == 80) drain(1);
            }
            // Rev A consumes fire suit charges directly in ApplyFireDamage.
            if (!usesZtGameplay(gd.build)) {
                while (suitBurnAbsorbs() > 0) {
                    --suitBurnAbsorbs();
                    if (inv.has(5) && --inv.ammo[5] <= 0) inv.dropItem(5);
                }
                player().fireImmune = inv.has(5);
            }
            // ⭐флаги пассивок КАЖДЫЙ тик (баг: ставились только в render(), а игровой цикл зовёт
            // renderReference НАПРЯМУЮ → ночник/фонарь «включались» лишь после захода в меню ESC)
            nvActive() = inv.has(9);
            flActive() = inv.has(6) && !inv.has(9);
            if (!mapOpen) {                                   // ПАУЗА-КАРТА: мир заморожен (не обновляем актёров/спавн/разрушение)
            if (gd.build == Build::ZTU && (prevAlive < 0 || (decorFrame() & 63) == 0))
                countSubwayEnemies();
            if (enemiesOn) updateEnemySpawns(gd.levels[ep], cam);  // спавн врагов рядом с игроком
            updateAlarmCams(gd.levels[ep], cam.floor, cam.px, cam.py);  // камера-тревога: детект→взвод→разрушение стен/дверей 11×11 + будильник
            // БРОНЯ из инвентаря (перед уроном): жилет (3) → пул брони = заряд·10 (поглощает урон, −10%/попадание).
            player().armor      = inv.has(3) ? inv.ammo[3] * 10 : 0;
            updateJuneNicheWalls(gd.levels[ep], cam);           // 13792: три перехода стены по 8 игровых тиков
            Camera actorView = cam;
            if (ztReleaseEffects()) actorView.pitch = player().jumpY + player().crouchY;
            const bool enemyDied = updateActors(gd.levels[ep], actorView, &inv);
            if (gd.build == Build::ZTU && enemyDied) countSubwayEnemies();
            inv.tickBlink();                                  // ⭐мигание иконок после подбора (ZT 0108d6, 1/тик)
            pushCameraBillboards(cam.floor);                  // ЖИВЫЕ камеры-тревоги → билборды (после updateActors: worldFx уже очищен/заполнен)
            if (applyDestruct(gd.levels[ep])) snd::ev(snd::SFX_WALL);   // разрушаемые/секрет-стены + ЗВУК разрушения (0x3b)
            syncArmorCharges(inv);
            // ⭐ТИКЕР ЗАЧИЩЕННОГО ЭТАЖА (ROM 57e0c + 1e0fa): при нуле врагов -$58d4=0xE1 + «ZERO ENEMIES
            // REMAINING»; дальше счётчик тикает вниз КАЖДЫЙ игровой кадр: на 0x69=105 → «PROCEED TO NEXT
            // LEVEL» (cmpi #$69 @1e0fa), на 0 → «FLOOR SECURED» + перезаряд 0xE1=225 — напоминания чередуются
            // по кругу (~120 тиков между). floorSecT масштабируем по frameLimit (ROM-цикл ~15 fps).
            // ⭐считается ЭТАЖ ПРОГРЕССА -$58D6 (ROM 57e0c: d5=-$58d6), НЕ этаж камеры: спуск без зачистки
            // оставляет счёт на прежнем этаже — SECURED/пароль не выдаются, пока прогресс-этаж не зачищен.
            if (gd.build != Build::ZTU) {
              static uint32_t zeCnt = 0;
              const bool release = isZtCampaign(gd.build);
              if (release || (zeCnt++ & 63) == 0) {
                  const int alive = release ? (floorSecT ? 0 : ztEnemiesRemaining(gd.levels[ep], pwProgressFloor(), visitedFloors, enemiesOn))
                                            : aliveEnemies(cam.floor);
                  if (prevAlive != 0 && alive == 0 && (release ? !floorSecT : pendingOnFloor(cam.floor) == 0)) {
                      msgs.push(ztmsg::ZERO_ENEMIES);
                      floorSecT = 0xE1;                         // старт цикла напоминаний (ROM 0xE1, сим-тики)
                  }
                  prevAlive = alive;
              } }
            // ⭐КОНЕЦ ЭПИЗОДА (ROM 1728→1a40): смерть босса дотикивает episodeEndT → слайд-заставка →
            // эпизод+1 → загрузка нового с этажа 0 (setEp по концу очереди заставок). Маппинг заставок
            // (ROM-слайды 1/2/4 после эп 0/1/2): эп1→DECOY, эп2→CENTRAL+SUBBASE, эп3→VICTORY→выбор бойца.
            if (episodeEndT() > 0 && --episodeEndT() == 0) {
                // ⭐ЭПИЗОД-ПАРОЛЬ (ROM 0x1A62: a0=-$58CE → 57f98→5801a, status = ep<<4|0xF): генерится ЗДЕСЬ,
                // со снапшотом состояния конца эпизода; отобразится на карте след. эпизода НАД этажом 0.
                pwEpisodePass = buildPasswordFor(ep * 16 + 15);
                // ⭐ПОРЯДОК = ROM-секвенсер (блоки: intro,mission,decoy,central,subbase,intro,victory;
                // вход caa4e: d0=1→[DECOY,CENTRAL], d0=2→[SUBBASE], d0=4→[VICTORY+титры в конце текста])
                if (gd.build == Build::ZTU) {   // ⭐ZTU одноэпизодный (verified 0x1B44 playCutscene(4)→victory,
                                                //   0x1B62 ep+1==1→ребут): завершение субвея = ПОБЕДА → рестарт
                    briefState = {BR_VICTORY}; briefQueue = {}; pendingEpisode = 0; briefThenSelect = true;
                }
                else if (ep == 0) { briefState = {BR_DECOY};   briefQueue = { BR_CENTRAL }; pendingEpisode = 1; }
                else if (ep == 1) { briefState = {BR_SUBBASE}; briefQueue = {}; pendingEpisode = 2; }
                else              { briefState = {BR_VICTORY}; briefQueue = {}; pendingEpisode = 0; briefThenSelect = true; }  // финал: победа+титры → заново
                snd::stopAllSfx(); briefMusic(briefState.idx);
            }
            if (floorSecT > 0) {
                --floorSecT;
                if (floorSecT == 0x69) msgs.push(ztmsg::PROCEED_NEXT);   // отметка 0x69 (сим-тики)
                else if (floorSecT == 0) { msgs.push(ztmsg::FLOOR_SECURED); floorSecT = 0xE1; }
            }
            // ⭐СМЕРТЬ (ZT @0x1742): длинная вспышка ($FF1072=0xFFF, ~30 кадров, pitch пикирует −28) → пометить бойца DECEASED
            //   ($FF28EC[боец]=0) → все мертвы? GAME OVER : экран выбора нового бойца → продолжение уровня (HP=100).
            if (!usesZtGameplay(gd.build) && player().dead) {
                if (deathAnim == 0) {                          // 1-й кадр смерти: старт длинной вспышки + пикирование вида
                    deathAnim = 30;                          // ROM ~30 сим-тиков (-$721e)
                    player().flashCram = 0xFFF;              // ⭐ROM 1756: $FF1072=0xFFF (белый→красный→чёрный за 30 VBlank, затухает в 0xB12-логике ниже)
                    player().knockTimer = deathAnim; player().knockPitch = -16;   // вид падает (ZT pitch-цель −28)
                } else if (--deathAnim <= 0) {                 // анимация завершена → DECEASED + переход
                    if (!gd.fighters.empty()) selState.dead[playerFighter()] = true;
                    player().dead = false;
                    if (con::isOpen()) { con::toggle(); SDL_StopTextInput(); }   // ⭐консоль закрывается при переходе на селект (висела)
                    if (gd.build == Build::BZT_June) {
                        // 17A6 stops the song, clears $FF2BAC[current], and
                        // calls 64958 before its later respawn/setup.  Do not
                        // teleport the camera until an alive dossier is chosen.
                        snd::musicStop(); gameMusicWant = -1;
                        if (selState.allDead()) {
                            // 1A06 immediately dispatches 68F54 handler #5.  69424 queues
                            // sound event 0x87 and starts its own text/fade sequence.
                            selectActive = false; juneGameOver = true; juneGameOverSkip = false;
                            juneGameOverMs = SDL_GetTicks(); juneGameOverFadeMs = 0;
                            juneGameOverType.reset();
                            snd::playSfx(0x87);
                        } else {
                            selPending = true; selectActive = true;
                            selState.cursor = playerFighter(); selState.slideT = 0;
                        }
                    } else {
                        // ⭐ROM: смерть НЕ сбрасывает уровень (respawn ct0x77 без reload, пул чистится только на
                        // загрузке уровня 133a4) — убитые/двери/трупы/позиции остаются (был clearActors+re-collect = сброс)
                        respawn();
                        aEp = ep; aFloor = cam.floor; prevAlive = -1; floorSecT = 0;
                        if (gd.fighters.empty()) { resetPlayerHP(); }          // нет карточек → просто респаун (старое поведение)
                        else if (selState.allDead()) {                          // ВСЕ бойцы мертвы → BADEND (ZT screen 5, по эпизоду) → рестарт отряда
                        for (bool& d : selState.dead) d = false; selState.cursor = 0;   // рестарт: отряд снова жив
                        if (!gd.briefings.empty()) {
                            // ZT hendler5: эп0→badend1(космос); эп1→badend2(central)+взрыв; эп2→EXIT(badend2 на EXIT-фоне)+взрыв
                            if (ep == 0)      { briefState = {BR_BADEND1}; briefQueue = {}; }
                            else if (ep == 1) { briefState = {BR_BADEND2}; briefQueue = { BR_EXPLODE }; }
                            else              { briefState = {BR_EXIT};    briefQueue = { BR_EXPLODE }; }
                            briefThenSelect = true;   // после → выбор бойца
                            pendingEpisode = 0;                             // ⭐GAME OVER = рестарт С НАЧАЛА ИГРЫ (эп 0, этаж 0),
                            briefMusic(briefState.idx);                     //  не с этажа смерти (юзер 2026-07-17)
                        } else { gameOver = true; selectActive = true; selFade = 0; }
                        }
                        // ⭐ROM 0x17AE (VERIFIED 2026-07-24): jsr C62E8 = СТОП текущей музыки перед выбором
                        // (-$58F8 = id последней ПРЯМО-играной музыки: SFX идут через d796→c615a МИМО записи;
                        // c62e8 по типу 0 шлёт GEMS cmd 0x12 STOPSONG). На экране выбора после смерти — ТИШИНА.
                        else { selPending = true; selectActive = true; selState.cursor = playerFighter(); selFade = 0;
                               snd::musicStop(); }
                    }
                }   // затухание вспышки — VBlank-правило 0xB12 в главном цикле (не сим-тик)
            }

            // ⭐BZT June: step-on ct 0x81 (E03A) — не межэтажный лифт, а выходной
            // телепорт. Он ставит -$561E, после чего 1A6E выполняет СВОЙ палитровый
            // переход (1C88 -> 1040 -> 1C10), без ZT-бридинга и его музыки 0x03.
            // Клетка срабатывает ровно один раз, при входе в неё.
            {
                const int tcx = (int)cam.px, tcy = (int)cam.py;
                const bool enteredTeleportCell = tcx != lastCX || tcy != lastCY;
                if (enteredTeleportCell && juneTeleportPhase == JTP_NONE && gd.build == Build::BZT_June &&
                    tcx >= 0 && tcy >= 0 && tcx < gd.levels[ep].W && tcy < gd.levels[ep].H &&
                    gd.levels[ep].cellType(cam.floor, tcx, tcy) == 0x81) {
                    juneTeleportPhase = JTP_FADE_OUT;
                    juneTeleportFadeTick = 0;
                    // E03A лишь ставит флаг перехода. В 1A6E нет команды
                    // запуска/перезапуска темы: текущий трек живёт до 1040,
                    // где 1120 вызывает 64726 уже с НОВЫМ номером эпизода.
                }
            }

            // лифты (авто-поездка с иллюзией питча) и лестницы (наклон по ходьбе + своп на переходе)
            if (ztReleaseEffects()) {
                const int footstep = rcTickWalkingView(cam);
                if (footstep && !con::isOpen()) snd::playSfx(footstep);
            }
            int ccx = (int)cam.px, ccy = (int)cam.py;
            bool entered = (ccx != lastCX || ccy != lastCY);
            int prevElev = cam.elevState;
            const int floorBeforeTransit = cam.floor;
            rcUpdateTransit(cam, gd.levels[ep], entered);
            // AB00 ends with 1D12, so ordinary lifts/stairs reload the current
            // floor's gradient/CLUT.  BA8A2 below deliberately does not.
            if (cam.floor != floorBeforeTransit)
                setJuneVisualEnv(gd.levels[ep].env(cam.floor));
            // ⭐BZT June ep.3: BA258 runs after the normal step-on dispatcher.  It may transfer
            // the camera to a route stop on another floor; do it before collision/HUD bookkeeping.
            const int floorBeforeTrain = cam.floor;
            juneTrain.tick(gd.levels[ep], cam);
            // Experimentally, the original keeps Plan A vertically fixed for
            // the whole BA8A2 transfer, even on the 0→5 route where BAA3E
            // rotates the view.  Do not let that rotation commit floor*4.
            if (cam.floor != floorBeforeTrain) holdJunePlanAScroll(juneHscrollStamp());
            else                                tickJuneVisual();
            if (!noclip) rcDecorPush(cam, gd.levels[ep]);   // ⭐солидный декор (ROM a33a/a38c): выталкивание из деревьев/столов/столбов
            // СТАРТ поездки: ОДНА длинная нота 0x6f (гудение по огибающей, не пульс). ROM e69e/e6fe играет её на
            // КАЖДОМ старте (гейт только cabin==0). Порт гейтил prevElev==0, но после прибытия elevState=±2
            // держится, пока стоишь на area → повторная поездка (±2→±1) шла БЕЗ звука (BACKLOG «звук только раз»).
            { const bool rideNow  = (cam.elevState == 1 || cam.elevState == -1);
              const bool ridePrev = (prevElev      == 1 || prevElev      == -1);
              if (rideNow && !ridePrev) {
                  snd::playElevatorHum();
                  // ⭐«FLOOR NOT SECURED» при старте лифта на НЕзачищенном этаже (ROM render3d e69e/e6fe/e75e:
                  // tst -0x58d4; bne skip). floorSecT — прямой аналог -$58d4 (0 = не зачищен).
                  if (floorSecT == 0) msgs.push(ztmsg::FLOOR_NOT_SEC);
              }
              }
            cam.pitch += player().knockPitch + player().jumpY + player().crouchY;  // нокдаун + ПРЫЖОК (вверх) + ПРИСЕД (вниз) — верт. положение камеры (поверх лифт/лестница-питча)
            lastCX = (int)cam.px; lastCY = (int)cam.py;   // после возможной центровки в кабине
            if (cam.floor != floor) floor = cam.floor;    // синхрон заголовка (без respawn)
            if (cam.floor != msgFloor) {                  // смена этажа (ZT: ↑ индекс=вниз по зданию)
                // BZT June хранит в ROM старые строки «ENTERING …» и «STEPPING ONE FLOOR …»,
                // но его обработчики переходов AB00 и поезда BA8A2 не ставят их в очередь
                // sub_1AE28. Поэтому June здесь только синхронизирует маркер этажа: ни лифт,
                // ни поезд не должны порождать HUD-сообщение. Остальные билды используют
                // таблицу level_load как прежде.
                if (gd.build != Build::BZT_June) {
                    msgs.pushFloor(ep, msgFloor, cam.floor);
                }
                msgFloor = cam.floor;
            }
            if (rcUpdateDoors(cam.floor, cam.px, cam.py, gd.levels[ep])) snd::ev(snd::SFX_DOOR);  // анимация дверей + ЗВУК 0x67: открытие (b2f2) И дозакрытие (b3f4 — тот же звук)
            // ⭐МУЗЫКА ГЕЙМПЛЕЯ (ROM level_load 119c/1826: id = НОМЕР ЭПИЗОДА → seq0/7/2). В ЛИФТЕ (клетки
            // кабины/area) — музыка кабины 0x88 ВСЁ ВРЕМЯ пребывания, тема эпизода вернётся ТОЛЬКО по выходе
            // (юзер). want-модель: смена желаемого трека → стоп+старт; тишина (трек кончился) → перезапуск.
            {
              const int pcx = (int)cam.px, pcy = (int)cam.py;
              const uint8_t pct2 = (pcx >= 0 && pcy >= 0 && pcx < gd.levels[ep].W && pcy < gd.levels[ep].H)
                                   ? gd.levels[ep].cellType(cam.floor, pcx, pcy) : 0;
              // ⭐ЛИФТ (ROM e69e/e6fe): музыка кабины стартует С ПОЕЗДКОЙ (elevState ±1) и держится, пока
              // игрок остаётся на клетках лифта; ушёл с клеток → тема эпизода (юзер).
              if (cam.elevState == 1 || cam.elevState == -1) gameLiftMusic = true;
              if (!rcElevCell(pct2)) gameLiftMusic = false;
              int want = gameLiftMusic ? 0x88 : (ep <= 2 ? ep : -1);
              // Во время 1A6E не трогаем текущий трек и не сбрасываем его id:
              // новый id лишь ставится 64726, а проигрывается диспетчером после
              // блокирующего 1C10. Поэтому старая тема не должна рестартовать.
              if (juneTeleportPhase != JTP_NONE) { gameLiftMusic = false; }
              else if (briefState.idx >= 0 || selectActive || juneStartBrief || juneGameOver || !musicOn()) { gameMusicWant = -1; }
              else if (want >= 0) {
                  if (want != gameMusicWant) { snd::musicStop(); snd::playSfx(want); gameMusicWant = want; }
                  else if (snd::musicCurrent() < 0) snd::playSfx(want);      // трек дозвучал → заново (луп)
              } }
            // ⭐ФОНОВЫЙ СНАЙПЕР (sniper_overlay.hpp; ROM 2682/27f8/26da/28b4/28f6 VERIFIED): спавн пока
            // игрок СТОИТ на ct 0x27/0x28 (диспетчер celltype @E420), жизни 3 на уровень (-$6f89@1058);
            // фазы: 1..9 вылезает, 0xA..0xF очередь (звук 0x68+0x97 КАЖДЫЙ тик — ROM ретриггерит канал),
            // хит-чеки 0xA/0x10 (0x28 всегда, 0x27 без приседа → 15 HP), 0x20 спрятался → респавн в новом
            // окне; рикошеты по крыше + трассер ракеты (звук долёта 0x18). Тумблер `snipers`.
            if (faSnipers() && ep == 1) {
                const int scx = (int)cam.px, scy = (int)cam.py;
                uint8_t pct = (scx >= 0 && scy >= 0 && scx < gd.levels[ep].W && scy < gd.levels[ep].H)
                              ? gd.levels[ep].cellType(cam.floor, scx, scy) : 0;
                bool onCell = (pct == 0x27 || pct == 0x28);
                // ⭐спавн = СОБЫТИЕ ВХОДА в клетку (ROM e870/e88a: step-on e3f8 только при смене кэша
                // клетки игрока -$71ea), не «пока стоит» — иначе снайпер зациклен без пауз.
                static int prevCx = -1, prevCy = -1;
                bool entered = onCell && (scx != prevCx || scy != prevCy);
                prevCx = scx; prevCy = scy;
                int angRam = cam.angI >= 0 ? cam.angI
                             : (((int)std::lround(camDirToAng512(cam)) + 128) & 0x1FF);
                snip::TickEv sev = snip::tick(entered, angRam);
                if (sev.burst) { snd::playSfx(0x68); snd::playSfx(0x97); }   // очередь (2822/284a)
                if (sev.shot)  snd::playSfxForce(0x18, 0x32);                // трассер долетел (2922); взрыв = форс-сайт ROM 1413c (arm 0x32)
                if (sev.hitCheck && onCell) {
                    // 0x27: укрытие если камера НИЗКО (2882: -71e6 ≤ −10) — присед ИЛИ нокдаун (ROM
                    // берёт полный -71e6). Порт: crouchY+knockPitch (jumpY>0 не спасает — только выше).
                    double camH = player().crouchY + player().knockPitch;
                    if (pct == 0x28 || camH > -10.0) {
                        if (ztReleaseEffects()) {
                            player().armor = inv.has(3) ? inv.ammo[3] * 10 : 0;
                            damagePlayerAtDistance(100, camH + player().jumpY, cam.px, cam.py,
                                                   cam.px + 100 / 256.0, cam.py);
                            syncArmorCharges(inv);
                        } else damagePlayer(15, cam.px, cam.py, cam.px + 2.0, cam.py);
                    }
                }
            }
            wallAnim.update();                              // анимация текстур стен (1 игр.кадр)
            if (!ztReleaseEffects()) ++decorFrame();                                 // анимация декора (вентилятор/мигание ламп)
            { bool wasUnlim = inv.unlimited; inv.unlimited = inventoryUnlimited();   // тумблер «безлимитный инвентарь»
              if (wasUnlim != inv.unlimited) inv.syncCurrent(); }                    // смена режима → кольцо меняет размер, пере-клампить sel
            // Экранный handler June сперва рисует текущий $6F76 и лишь затем его
            // инкрементирует/сбрасывает. Запоминаем прединкрементную фазу, иначе
            // исчезают последний кадр отдачи и завершающие кадры рукопашного удара.
            const bool juneScreenWeapon = gd.build == Build::BZT_June && inv.fire > 0 &&
                inv.current >= 0 && inv.current != 2 && inv.current != 7 && inv.current != 11;
            { static double s_hpx = cam.px, s_hpy = cam.py;  // ФАКТИЧЕСКАЯ скорость игрока (для покачивания ствола ∝ скорости)
              double sp = std::hypot(cam.px - s_hpx, cam.py - s_hpy);
              s_hpx = cam.px; s_hpy = cam.py;
              if (ztShot >= 0 && inv.current == ztShot) {
                  if (updateZtHitscan(inv, gd.levels[ep], cam, fireHeld, firePressed))
                      msgs.push(ztmsg::AMMO_LOW);
              } else updateHeld(inv, sp); }                         // анимация выезда/боба(∝скорость)/выстрела ствола

            if (usesZtGameplay(gd.build) && inv.current == 13)
                updateZtFlame(inv, gd.levels[ep], cam, fireHeld);
            if (juneScreenWeapon) {
                const int frame = inv.heldRenderFire;
                const int wid = inv.current;
                auto consumeAutoAmmo = [&](int id) {
                    if (id < 0 || id >= 15 || inv.ammo[id] <= 0) return false;
                    --inv.ammo[id];
                    if (inv.ammo[id] == 5 || inv.ammo[id] == 0) msgs.push(ztmsg::AMMO_LOW);
                    if (inv.ammo[id] == 0) inv.spentItem = id;
                    return true;
                };

                // 123AE: laser gun повторяет выстрел внутри screen-handler'а.
                // f=1→2 и f=2→3 оба стреляют при удержании; после второго
                // кадра handler возвращает $6F76 к 1. Начальный выстрел уже
                // сделал 12EC8 на фронте кнопки.
                if (wid == 10 && fireHeld && frame >= 1 && frame <= 2 && consumeAutoAmmo(wid)) {
                    // 1249A: в экранном повторе у бойца 0 конус шире (d1=5),
                    // тогда как первоначальный 12EC8 всегда использует d1=3.
                    fireSpawn(inv, gd.levels[ep], cam, true, true,
                              playerFighter() == 0 ? 5 : 3);
                    snd::ev(snd::SFX_LASER);
                    if (frame == 2) inv.fire = 1;             // 1244E..12516
                }

                // 12770: 12F9E только взводит анимацию. Частицы создаются
                // дисплеем на f=1,2,3; на f=3 при удержании остаёмся в этой
                // фазе и списываем следующий заряд (127FE..12878).
                if (wid == 13 && frame >= 1 && frame <= 3) {
                    if (frame == 1) snd::ev(snd::SFX_FLAME);  // звук 0x96 только в первом кадре струи
                    fireSpawn(inv, gd.levels[ep], cam, true, true);
                    if (frame == 3 && fireHeld && consumeAutoAmmo(wid)) inv.fire = 3;
                }
            }

            // Held projectiles spawn after the world tick and first move on the next one.
            if (usesZtGameplay(gd.build) && inv.meleeImpactAt && inv.heldRenderFire == inv.meleeImpactAt) {
                fireSpawn(inv, gd.levels[ep], cam, false);
                inv.meleeImpactAt = 0;
            }
            if (inv.projectileShotAt > 0 && inv.fire == inv.projectileShotAt && inv.projectileShotItem >= 0) {
                const int shot = inv.projectileShotItem;
                fireSpawn(inv, gd.levels[ep], cam, true, gd.build == Build::BZT_June);
                inv.projectileShotAt = 0; inv.projectileShotItem = -1;
                // FUN_10B00 не должен срезать анимацию броска/выстрела последнего
                // снаряда: запоминаем слот и убираем его, когда display уже закончил.
                if (shot < 15 && inv.has(shot) && inv.ammo[shot] <= 0) inv.spentItem = shot;
            }
            if (inv.fire == 0 && inv.spentItem >= 0) {
                const int spent = inv.spentItem;
                inv.spentItem = -1;
                if (inv.ammo[spent] <= 0) inv.dropItem(spent);
            }

            if (ztReleaseEffects()) {
                if (player().lowHealthWarning) msgs.push(ztmsg::HEALTH_LOW);
                if (player().criticalHealthWarning) msgs.push(ztmsg::HEALTH_CRITICAL);
                player().lowHealthWarning = player().criticalHealthWarning = false;
            }
            if (!dying && player().hp < hpAtTickStart) controls.pad.rumble(95, 160);
            else if (!dying && ((ammoBefore > 0 && inv.ammo[itemBefore] < ammoBefore) ||
                               (firePressed && !fireBefore && inv.fire > 0))) controls.pad.rumble(45, 70);
            int got = dying ? -1 : rcTryPickup(inv, gd.levels[ep], cam.floor, cam.px, cam.py);  // подбор пикапа под игроком
            if (got == PICK_MEDKIT)   { msgs.push(ztmsg::MEDIPACK); con::log("picked up: medipack"); snd::playSfx(0x6a); }   // медпак (+HP) — звук 0x6a (дизасм objdef 011b7c; общий предмет COLLECTED=0x69)
            else if (got >= 0)        { msgs.pushItem(got); con::log(std::string("picked up: ") + ITEMS[got].name); snd::ev(snd::SFX_PICKUP); }  // «<предмет> COLLECTED»
            int dropped = dying ? -1 : rcTryCorpsePickup(inv, cam);             // подбор оружия с трупа солдата (шаг на труп)
            if (dropped >= 0) { msgs.pushItem(dropped); con::log(std::string("looted: ") + ITEMS[dropped].name); snd::ev(snd::SFX_PICKUP); }  // «<оружие> COLLECTED»
            // предупреждения о здоровье (ZT текст.asm d952<0x32 / d970<0xf): по пересечению порогов 50/15
            if (!ztReleaseEffects()) {
                const int hp = player().hp;
                if (hp > 0 && hp <= 15 && lastHp > 15) msgs.push(ztmsg::HEALTH_CRITICAL);
                else if (hp > 0 && hp <= 50 && lastHp > 50) msgs.push(ztmsg::HEALTH_LOW);
                lastHp = hp;
            }
            msgs.update(rcLiftFrame(cam));
            // $173A is the final check of the tick. An episode exit wins over death.
            if (usesZtGameplay(gd.build) && briefState.idx < 0 && player().hp <= 1) {
                player().dead = true;
                if (++deathAnim == 1) {
                    player().flashCram = 0xfff;
                    player().crouchY = std::max(-28.0, player().crouchY + player().knockPitch);
                    player().knockPitch = 0;
                    player().knockTimer = 0;
                }
                if (deathAnim == 30) {
                    deathAnim = 0;
                    selState.dead[playerFighter()] = true;
                    if (con::isOpen()) { con::toggle(); SDL_StopTextInput(); }
                    if (selState.allDead()) {
                        beginDefeat();
                    } else {
                        snd::musicStop();
                        selPending = true;
                        selectActive = true;
                        selState.cursor = playerFighter();
                        selState.slideT = 0;
                        selFade = selFadeOut = 0;
                    }
                    break;
                }
            }
            }   // !mapOpen (конец заморозки мира на пауза-карте)
          }   // конец ЦИКЛА ФИКС-TIMESTEP (nSimTics тиков симуляции)

            // выставить регион игры в fb (для аспект-блита И позиционирования оверлеев в видимой части)
            if (mapOpen) {
                const double sc = std::min(FBW / 320.0, FBH / 224.0);
                g_viewW = int(320 * sc);
                g_viewH = int(224 * sc);
                g_viewX = (FBW - g_viewW) / 2;
                g_viewY = (FBH - g_viewH) / 2;
                if (pauseFullMap()) {
                    drawFullMap(fb, gd, ep, floor, cam);
                } else if (gd.build == Build::BZT_June) {
                    const std::vector<std::string> rows = {cam.floor > 0 ? "*SECURED*" : "",
                        floorSecT > 0 ? "*SECURED*" : "*NOT SECURED*", ""};
                    drawPauseMap(fb, gd, ep, cam.floor, cam, &rows, &inv);
                } else {
                    const auto rows = pauseMap.lines(gd, ep, floorSecT > 0, pwStack, pwEpisodePass);
                    drawPauseMap(fb, gd, ep, cam.floor, cam, &rows, &inv, (videoFrame & 16) != 0);
                }
            } else {
                if (usesZtGameplay(gd.build)) {
                    // A pickup can change the active palette after the simulation's lighting step.
                    nvActive() = inv.has(9);
                    flActive() = !nvActive() && inv.has(6);
                }
                Camera view = rcWalkingView(cam);
                if (interpolateCamera() && frameLimit > simBaseFps() && !paused)
                    view = rcInterpolateView(previousView, view, gd.levels[ep], simAlpha);
                if (megaScaling() && frameLimit > simBaseFps() && !paused && previousView.floor == cam.floor)
                    view.spriteAlpha = simAlpha;
                // ⭐ВСПЫШКА урона/смерти НЕ красит сцену (ROM 0xB12: $FF1072 → CRAM-слот 63 = чёрный фон
                // КОКПИТА) — перекраска в renderReference. Сцена всегда обычной палитрой.
                Palette scenePal = nvActive() ? gd.nvPal : gd.wallPal;
                if (reference) { g_viewW = HUD_W * 2; g_viewH = HUD_H * 2; g_viewX = (FBW - g_viewW) / 2; g_viewY = (FBH - g_viewH) / 2;
                             expanded = prepareGameView();
                             renderReference(fb, gd, gd.levels[ep], scenePal, view, meta, zbuf, inv, false,
                                             usesZtGameplay(gd.build) ? ztHudEnemyCount(gd.levels[ep], cam.floor,
                                                 visitedFloors, enemiesOn, prevAlive) : -1, expanded); }
                else           { g_viewX = 0; g_viewY = 0; g_viewW = FBW; g_viewH = FBH;
                             renderFPStoFB(fb, gd, gd.levels[ep], scenePal, view, meta, zbuf, faithful, inv); }
            }
            // ОВЕРЛЕИ — внутри РЕГИОНА ИГРЫ (g_viewX/Y..+W/H); текст в координатах интерфейса
            FB& display = expanded ? expanded->frame : fb;
            const int VX = expanded ? 0 : g_viewX, VY = expanded ? 0 : g_viewY;
            const int VW = expanded ? display.width : g_viewW, VH = expanded ? display.height : g_viewH, US = uiScale();
            if (!mapOpen) {                                     // на пауза-карте HUD-оверлеи не нужны
            // HUD-СООБЩЕНИЯ: ROM печатает в ЧЁРНУЮ ЖК-ПАНЕЛЬ кокпита (тайлы col2/row20-23 = пиксель 16,160
            // экрана 320×224; messages.hpp шапка). В reference-режиме кладём ТУДА (координата кокпита ×
            // масштаб региона); без кокпита (reference off) — старое место (низ-лево вида, над оружием).
            // June sub_01aeaa uses VDP attr 0xE514: palette line 3, not the line-1 held-weapon palette.
            const uint32_t msgColor = gd.hudIconPal.c[7];
            if (expanded) {
                expanded->compose(fb,g_viewX,g_viewY);
                msgs.drawExpanded(display,expanded->layout,gd.font,gd.hudIconPal.c[7]);
            } else if (reference) {
                const int msc = g_viewW / HUD_W;
                msgs.draw(fb,g_viewX+16*msc,g_viewY+160*msc,msc,msgColor,&gd.font);
            } else msgs.draw(fb,VX+14*US,VY+VH-188*US,2*US,msgColor,&gd.font);
            (void)deathTimer;   // ZT: смерти НЕТ надписи (был нефейтфул «WASTED», не срабатывал) — только white-out + DECEASED
            { int cy = VY + 8*US;                            // индикаторы читов (отладка) — верх региона
              if (player().godmode)   { drawText(display, VX + VW - 130*US, cy, "GOD MODE",  0xFF50FF50u, US); cy += 12*US; }
              if (enemiesFrozen())    { drawText(display, VX + VW - 130*US, cy, "ENEMIES FROZEN", 0xFF50FF50u, US); cy += 12*US; }
              if (spdMsg > 0) { char sb[40]; std::snprintf(sb, sizeof sb, "ENEMY SPEED %.1f [Y/U]", enemySpeedScale());
                  drawText(display, VX + VW - 190*US, cy, sb, 0xFFFFD050u, US); cy += 12*US; --spdMsg; }
              if (szMsg > 0) { char sb[48]; std::snprintf(sb, sizeof sb, "SPRITE SIZE %.2f [T/B]", faSpriteSizeK());
                  drawText(display, VX + VW - 190*US, cy, sb, 0xFFFFD050u, US); cy += 12*US; --szMsg; } }
            if (fullInv) {                                  // индикатор тест-режима «неогранич. инвентарь»
                char vb[80]; int wv = inv.current;
                std::snprintf(vb, sizeof(vb), "FULL INV (%d/%d)  %s", int(std::count_if(inv.carried.begin(), inv.carried.end(), [](int id) { return id > 0; })),
                              inv.unlimited ? 99 : inv.capacity, wv < 0 ? "FISTS" : ITEMS[wv].name);
                drawTextC(display, VX + VW / 2, VY + 70*US, vb, 0xFF80E0FFu, 2*US);
                drawTextC(display, VX + VW / 2, VY + 90*US, "[Z/X] select   [SPACE] fire   [V] exit", 0xFF80C0FFu, US);
            }
            }   // !mapOpen
            // 1C88/1C10: $54078 меняет один из R/G/B через VBlank, затем ждёт
            // ещё 0x14 пустых обновлений. Это не общий линейный screen fade.
            if (juneTeleportPhase != JTP_NONE) {
                fbFadeJunePaletteMD(fb, juneTeleportFadeTick,
                                    juneTeleportPhase == JTP_FADE_OUT);
            }
            con::draw(display, display.width, display.height, uiScale());
            if (!expanded) SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            if (juneTeleportPhase != JTP_NONE) {
                ++juneTeleportFadeTick;
                if (juneTeleportFadeTick >= JUNE_PALETTE_FADE_VBLANKS) {
                    if (juneTeleportPhase == JTP_FADE_OUT) {
                        // Сохраняем инвентарь/HP, но заменяем все ресурсы эпизода: ровно
                        // это делает путь 1A6E -> episode+1 -> 1040. finishBriefSession
                        // уже содержит тот же безопасный перенос для межэпизодной загрузки.
                        if (ep + 1 < gd.episodes()) {
                            pendingEpisode = ep + 1;
                            // До этого момента 1A6E не останавливает активный
                            // канал. После 1040 (1120: 64726) новый запрос уже
                            // доступен аудиодиспетчеру: начинаем его вместе с
                            // 1C10 fade-in, как в оригинальном игровом цикле.
                            finishBriefSession(true);
                            gameLiftMusic = false;
                            snd::musicStop();
                            gameMusicWant = -1;
                            if (musicOn() && ep >= 0 && ep <= 2) {
                                snd::playSfx(ep);
                                gameMusicWant = ep;
                            }
                            juneTeleportPhase = JTP_FADE_IN;
                            juneTeleportFadeTick = 0;
                        } else {
                            juneTeleportPhase = JTP_NONE;     // в June-картах финального ct 0x81 нет
                        }
                    } else {
                        juneTeleportPhase = JTP_NONE;
                        juneTeleportFadeTick = 0;
                    }
                }
            }
            // ⭐чистый заголовок (дебаг-инфа убрана по просьбе юзера; поза/режим — в консоли)
            char title[96];
            std::snprintf(title, sizeof(title), "%sztpp v%s — Zero Tolerance",
                paused ? "\xE2\x8F\xB8 PAUSED — " : "", ztppVersion());
            SDL_SetWindowTitle(win, title);
        } else if (dirty) {
            render(fb, gd, ep, floor, mode, grid, cam, meta, zbuf, faithful, reference, inv);
            con::draw(fb, FBW, FBH, uiScale());   // оверлей консоли (поверх всего)
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), FBW * sizeof(uint32_t));
            char title[96];
            std::snprintf(title, sizeof(title), "ztpp v%s — Zero Tolerance", ztppVersion());
            SDL_SetWindowTitle(win, title);
            dirty = false;
        }

        SDL_RenderClear(ren);
        if (expanded) {
            const auto& output = expanded->frame;
            SDL_UpdateTexture(wideTexture, nullptr, output.px.data(), output.width * sizeof(uint32_t));
            SDL_SetTextureScaleMode(wideTexture, presentLinear() ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
            SDL_RenderCopy(ren, wideTexture, nullptr, &wideTarget);
        }
        if (!expanded || menu) {
            SDL_SetTextureBlendMode(tex, expanded ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            SDL_SetTextureScaleMode(tex, presentLinear() ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);  // фильтр
            int ww = FBW, wh = FBH;
            SDL_GetWindowSize(win, &ww, &wh);
            SDL_Rect src, dst;
            menuRects(ww,wh,src,dst);
            SDL_RenderCopy(ren, tex, &src, &dst);
        }
        SDL_RenderPresent(ren);
        // Лимит кадров: все экраны, чей код шагает VBlank-регистр (выбор,
        // заставки, Day 1/Game Over и телепорт June), обязаны выводиться в
        // 60 fps.  Иначе 696EE успевал прокрутить 4 пикселя между двумя
        // кадрами при игровом лимите 15 fps: строка появлялась уже обрезанной
        // у верхней границы и скролл выглядел рваным.
        int fps = (editorOpen() || mapOpen || entryClock >= 0 || selectActive || briefState.idx >= 0 || bootPhase >= 0 || juneStartBrief || juneGameOver
                   || juneTeleportPhase != JTP_NONE) ? 60 : (frameLimit < 5 ? 5 : frameLimit);
        Uint32 target = (Uint32)(1000 / fps);
        Uint32 spent = SDL_GetTicks() - frameStart;
        // ⭐ПЕРФ-ДИАГНОСТИКА СТАТТЕРОВ (`perfstat`/`perflog` в консоли): работа кадра (без сна) vs бюджет +
        // худшее ожидание аудио-лока (главный поток ждёт коллбек Nuked-OPN2 при коллизии playSfx/mix).
        { double aw = snd::takeAudioLockWaitMs();
          g_perf.frames++;
          if (spent > g_perf.worstMs) { g_perf.worstMs = spent; g_perf.worstAudioMs = aw; }
          if (spent > target + target / 2) {                    // всплеск: работа кадра > 1.5 бюджета
              g_perf.spikes++;
              if (g_perf.log) con::log("perf: spike " + std::to_string(spent) + "ms (budget " +
                                       std::to_string(target) + "ms, audio-wait " + std::to_string((int)(aw * 10) / 10.0) + "ms)");
          } }
        if (spent < target) SDL_Delay(target - spent);
    }
    saveSettings(CFG_PATH, moveSpd, turnSpd, faHStretch(), frameLimit, enemySpeedScale(), faithful, noclip, reference, enemiesOn, gameMapMode()); // автосохранение при выходе
    controls.pad.stop();
    snd::musicStop();
    if (wideTexture) SDL_DestroyTexture(wideTexture);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
#endif
}
