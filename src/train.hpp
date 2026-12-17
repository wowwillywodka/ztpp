// ztpp — src/train.hpp: ⭐ПОЕЗД МЕТРО ZTU (в ZT подсистемы нет). VERIFIED по дизасму 2026-07-24:
// FSM 0xDE8DA (тик каждый кадр игровой петли 0x150C..0x1AAA, хук @0x1522), инит 0xDE7F0 (хук @0x1506
// на ВХОДЕ в петлю = вход на уровень), state-запись $FFCCDE {+0 укз. d0-байта, +4 state, +6 таймер,
// +8 укз. скрипта}, указатель записи $FFCD26.
//
// ПОЕЗД = РЯД ИЗ 8 КЛЕТОК в RAM-карте ($FF7CDA); врайтеры (этаж = 0xA5−d0, смещение ряда @0xDE572):
//   DE83E: 22 02 6F 22 22 6F 02 22 (стены + ДВЕ ДВЕРИ 0x02/ct6) = поезд СТОИТ, двери работают;
//   DE88C: клетки 0x67..0x6E (ct1, сплошные)                    = поезд УШЁЛ (барьер путей).
// Текстуры: аниматоры-близнецы DEA8E/DEAF8 (байт-в-байт одинаковы) пишут 8 байт скрипта за тик в
// ПЕРВОЕ слово texorder-записей клеток 0x67..0x6E ($FF73CA+0x338..0x370 → texorderT[cell*4+0]).
// Скрипты (ROM 0xDE578..0xDE7E0, обе фазы в одном буфере 0x268):
//   off 0x000 (DE578, 40 строк, state 1): поезд ПРИБЫВАЕТ (e8/f0/f4 заполняют слева + кадры дверей
//     fc/f9/fd/fa/fe/fb); 40-я строка заезжает в DE6B0[0] → финал «полный состав, двери закрыты»;
//   off 0x138 (DE6B0, 38 строк, state 3): двери закрываются → состав уезжает → пустой туннель (f8×8).
// ФАЗОВЫЙ ЦИКЛ (тик = кадр петли ~15fps):
//   2 СТОИТ (ряд-двери; гейт: игрок «внутри» [сторона этажа @DE7E0] → таймер=10 — НЕ УЕДЕТ с игроком;
//     иначе таймер--, на 0 → 6) → 6 (ряд-барьер + скрипт 0x138) → 3 отъезд-анимация (0x25) →
//   4 путей пусто (0x37; ряд-барьер остаётся — «не выходить на пути») → 1 прибытие (скрипт 0, 0x27;
//     в конце DE83E ставит ряд-двери) → 5 → 2 (таймер 0x37).
// Стороны по этажам @0xDE7E0: {4,3,4,2,3,2,2, 0×9} — 1: y≤2 · 2: x≤2 · 3: x≥29 · 4: y≥29 (оси
//   заякорены рядами этажей 0/2: юг y=29 ⇒ сторона 4 = y≥29 ⇒ -0x7212=Y). Сторона 0 (этажи 7+,
//   реактор) = FSM ЗАМОРОЖЕНА (таймер не тикает — ROM bra done без subq).
// Этаж 0: ряд x10..17 y29 (динамика; DE572[0]=0x3AA). Этаж 2: x11..18 y29 (DE572[2]=0x3AB) — состав
//   0x67..0x6E ставится ИНИТОМ НАВСЕГДА (декорация; его текстуры листаются ТЕМИ ЖЕ скриптами — как в
//   ROM: texorder глобален на уровень, стоящий состав «мигает» фазами цикла — воспроизводим как есть).
// Звука в FSM НЕТ (хуки 0xDEB62/0xDEB64 = голые rts).
#pragma once
#include "level.hpp"      // Level: setCell / texorderT
#include "raycaster.hpp"  // Camera / camSetAngleU for BZT June train transfer
#include <vector>
#include <cstdint>
#include <cmath>

struct SubwayTrain {
    // ── данные ROM (байт-в-байт) ──
    static constexpr uint8_t ROW_STAND[8] = {0x22,0x02,0x6F,0x22,0x22,0x6F,0x02,0x22}; // DE86A..DE886
    static constexpr uint8_t ROW_GONE[8]  = {0x67,0x68,0x69,0x6A,0x6B,0x6C,0x6D,0x6E}; // DE8B8..DE8D4
    static constexpr uint8_t SIDES[16]    = {4,3,4,2,3,2,2,0, 0,0,0,0,0,0,0,0};        // DE7E0
    static constexpr int F0_X = 10, F0_Y = 29;   // DE572[0] = 0x3AA = y29·32+x10 (этаж 0)
    static constexpr int F2_X = 11, F2_Y = 29;   // DE572[2] = 0x3AB (этаж 2, декорация)
    static constexpr int SCR_ARRIVE = 0x000;     // DE578 (фаза 1: прибытие)
    static constexpr int SCR_DEPART = 0x138;     // DE6B0 (фаза 3: отъезд)

    std::vector<uint8_t> script;   // ROM 0xDE578..0xDE7E0 (0x268 Б); ПУСТО = подсистемы нет (не-ZTU)
    int  state = 2, timer = 0x37, off = SCR_DEPART;
    uint16_t def0[8] = {0};        // дефолт face0-texorder клеток 0x67..0x6E (восстановление на init:
    bool haveDef = false;          //  ROM переливает texorder из ROM на КАЖДОЙ загрузке уровня)

    bool active() const { return !script.empty(); }

    void rowTo(Level& lv, int fl, int x, int y, const uint8_t* ids) {
        for (int k = 0; k < 8; ++k) lv.setCell(fl, x + k, y, ids[k]);
    }
    void scriptRow(Level& lv) {    // аниматор DEA8E/DEAF8: 8 байт скрипта → texorder face0 0x67..0x6E
        if (off + 8 > (int)script.size()) return;   // ROM в буфер укладывается ровно; страховка
        for (int k = 0; k < 8; ++k) lv.texorderT[(size_t)(0x67 + k) * 4 + 0] = script[(size_t)off + k];
        off += 8;
    }
    void init(Level& lv) {         // DE7F0 (вход на уровень); texorder-дефолт = как level-load ROM
        if (!active()) return;
        if (!haveDef) { for (int k = 0; k < 8; ++k) def0[k] = lv.texorderT[(size_t)(0x67 + k) * 4]; haveDef = true; }
        else          { for (int k = 0; k < 8; ++k) lv.texorderT[(size_t)(0x67 + k) * 4] = def0[k]; }
        rowTo(lv, 0, F0_X, F0_Y, ROW_STAND);        // DE7F8: d0=*DE546(0xA5) → DE83E, этаж 0
        rowTo(lv, 2, F2_X, F2_Y, ROW_GONE);         // DE826-цикл: группа @DE547 (0xA3) → DE88C, этаж 2
        state = 2; timer = 0x37; off = SCR_DEPART;  // DE80C..DE81E: state=2, таймер=0x37, +8=DE6B0
    }
    // ОДИН ROM-тик FSM DE8DA. px/py/floor — КЛЕТКА игрока и его текущий этаж (ROM -0x7214/-0x7212>>8,
    // -0x6FD4). Звать 1×/сим-тик (сим-тик порта = ROM-тик, simDt()=1).
    void tick(Level& lv, int px, int py, int floor) {
        if (!active()) return;
        switch (state) {
        case 1:                                     // ПРИБЫТИЕ (скрипт SCR_ARRIVE)
            scriptRow(lv);                          // de928: jsr DEA8E
            if (--timer >= 0) break;                // de934: subq/bpl
            state = 5; rowTo(lv, 0, F0_X, F0_Y, ROW_STAND);   // de940/de946: state=5 + DE83E
            break;
        case 2: {                                   // СТОИТ: гейт по позиции игрока (de94e)
            int side = (floor >= 0 && floor < 16) ? SIDES[floor] : 0;
            if (!side) break;                       // de96e: сторона 0 → FSM заморожена
            bool inside = false;
            switch (side) { case 1: inside = (py <= 2);    break;   // de996: d1≤2
                            case 2: inside = (px <= 2);    break;   // de9a2: d0≤2
                            case 3: inside = (px >= 0x1D); break;   // de9ae: d0≥0x1D
                            case 4: inside = (py >= 0x1D); break; } // de9ba: d1≥0x1D
            if (inside) { timer = 0x0A; break; }    // de9dc: игрок внутри → поезд не уедет
            if (--timer == 0) state = 6;            // de9c6: subq/beq → 6 (иначе ждём дальше)
            break; }
        case 3:                                     // ОТЪЕЗД-анимация (скрипт SCR_DEPART)
            scriptRow(lv);                          // de9ec: jsr DEAF8
            if (--timer >= 0) break;
            state = 4; timer = 0x37;                // dea00: стоянка «пусто»
            break;
        case 4:                                     // ПУТЕЙ ПУСТО (ряд-барьер стоит)
            if (--timer != 0) break;                // dea10: subq/bne
            state = 1; off = SCR_ARRIVE; timer = 0x27;   // dea18: скрипт=DE578
            break;
        case 5: state = 2; timer = 0x37; break;     // dea30 (deb62=rts, звука нет)
        case 6:                                     // СТАРТ ОТЪЕЗДА
            state = 3; timer = 0x25; off = SCR_DEPART;   // dea4c: скрипт=DE6B0
            rowTo(lv, 0, F0_X, F0_Y, ROW_GONE);     // dea70: DE88C(0xA5) — ряд-барьер
            break;
        }
    }
};

// ⭐BZT June — функциональный межэтажный поезд из третьего эпизода.  Это НЕ SubwayTrain
// выше: BA1AE строит запись по второй таблице заголовка карты, BA258 ведёт автомат, а BA8A2
// переносит игрока на следующий stop.  Route entry = {line, floor, dir, anchor-x, anchor-y}.
// Маршрут retail-прототипа: floor 0 -> 5 -> 6 -> 0.
struct JuneTrain {
    static constexpr int ANIM_TICKS = 0x17;  // BA258: DA..E1 script frames 0..22
    static constexpr int WAIT_TICKS = 0x37;

    std::vector<Level::TrainStop> stops;
    std::vector<uint8_t> arrive, depart;     // 24 rows × 8, BA03E / BA0F6
    std::vector<uint8_t> baseMap;            // чистая ROM-карта до RAM-клеток поезда
    const Level* bound = nullptr;
    int current = -1;
    int state = 0, timer = 0;

    bool active() const { return current >= 0 && current < (int)stops.size() && !arrive.empty() && !depart.empty(); }

    const Level::TrainStop& stop() const { return stops[(size_t)current]; }

    // BA536/BA65A/BA77E: восьмиклеточная полоса поезда.  Direction определяет сторону
    // двери и ось ряда; reverse нужен BA77E для правильной последовательности DA..E1.
    template <class F> void forCells(const Level::TrainStop& s, F&& fn) const {
        int x = s.x, y = s.y, dx = 0, dy = 0;
        switch (s.dir) {
        case 1: x += 12; y += 1; dx = 1; break;
        case 2: x += 12; y -= 1; dx = 1; break;
        case 3: x += 1;  y += 12; dy = 1; break;
        default:x -= 1;  y += 12; dy = 1; break;  // dir 4
        }
        for (int k = 0; k < 8; ++k) fn(x + dx * k, y + dy * k, k);
    }

    void solid(Level& lv, const Level::TrainStop& s) const { // BA65A — состав/барьер закрыт
        forCells(s, [&](int x, int y, int) { lv.setCell(s.fl, x, y, 0xD9); });
    }
    void open(Level& lv, const Level::TrainStop& s) const {  // BA536 — двери с двумя проходами
        const uint8_t door = (s.dir == 1) ? 0xE3 : (s.dir == 2) ? 0xE2 : (s.dir == 3) ? 0xE4 : 0xE5;
        static constexpr uint8_t ROW[8] = {1,1,0,1,1,0,1,1};
        forCells(s, [&](int x, int y, int k) { lv.setCell(s.fl, x, y, ROW[k] ? door : 0); });
    }
    void animate(Level& lv, const std::vector<uint8_t>& script, int frame) const { // BA430 + BA77E
        if (!active() || script.size() < 8) return;
        int row = frame < 0 ? 0 : frame;
        int rows = (int)script.size() / 8; if (row >= rows) row = rows - 1;
        for (int k = 0; k < 8; ++k)
            for (int face = 0; face < 4; ++face)
                lv.texorderT[(size_t)(0xDA + k) * 4 + face] = script[(size_t)row * 8 + k];
        const Level::TrainStop& s = stop();
        const bool reverse = s.dir == 2 || s.dir == 4;
        forCells(s, [&](int x, int y, int k) { lv.setCell(s.fl, x, y, (uint8_t)(0xDA + (reverse ? 7 - k : k))); });
    }

    int firstStopOnFloor(int floor) const {
        for (int i = 0; i < (int)stops.size(); ++i) if (stops[(size_t)i].fl == floor) return i;
        return -1;
    }
    void advance() { // BA4E8: next entry of the same line, wrapping at the line boundary
        if (!active()) return;
        const uint8_t line = stop().line;
        int next = current + 1;
        if (next >= (int)stops.size() || stops[(size_t)next].line != line) {
            next = 0;
            while (next < (int)stops.size() && stops[(size_t)next].line != line) ++next;
        }
        if (next < (int)stops.size()) current = next;
    }
    void routeToPlayerFloor(int floor) {
        if (!active()) return;
        const int first = current;
        do { if (stop().fl == floor) return; advance(); } while (current != first);
    }

    // BAA3E: перенос между сторожевыми окнами карты.  Важно: June хранит координату
    // игрока в 32×32 рабочем окне; поэтому это НЕ обычный rotate(x-anchor,y-anchor).
    // Формулы ниже повторяют восемь ветвей BAAFA..BAB5E, включая только дробную
    // часть одной оси при поворотах на 90°.
    void transfer(Camera& cam, const Level::TrainStop& from, const Level::TrainStop& to) const {
        static constexpr int ROT[4][4] = {
            {   0,  256,  128, -128 }, { 256,    0, -128,  128 },
            { 128, -128,    0,  256 }, {-128,  128,  256,    0 }
        };
        int oi = from.dir - 1, ni = to.dir - 1;
        if (oi < 0 || oi >= 4 || ni < 0 || ni >= 4) return;
        const int r = ROT[ni][oi];
        const double rx = cam.px - from.x, ry = cam.py - from.y;
        auto frac = [](double v) { return v - std::floor(v); };
        auto negFrac = [&](double v) { double f = frac(v); return f == 0.0 ? 0.0 : 1.0 - f; };
        const double fx = frac(rx), fy = frac(ry), nfx = negFrac(rx), nfy = negFrac(ry);
        double tx = rx, ty = ry;
        switch (from.dir) {
        case 1:
            if      (to.dir == 2) { tx = 32.0 - rx; ty = nfy; }
            else if (to.dir == 3) { tx = fx;        ty = 32.0 - rx; }
            else if (to.dir == 4) { tx = fx;        ty = rx; }
            break;
        case 2:
            if      (to.dir == 1) { tx = 32.0 - rx; ty = nfy; }
            else if (to.dir == 3) { tx = fx;        ty = rx; }
            else if (to.dir == 4) { tx = fx;        ty = 32.0 - rx; }
            break;
        case 3:
            if      (to.dir == 1) { tx = 32.0 - ry; ty = fy; }
            else if (to.dir == 2) { tx = ry;        ty = fy; }
            else if (to.dir == 4) { tx = nfx;       ty = 32.0 - ry; }
            break;
        default: // 4
            if      (to.dir == 1) { tx = ry;        ty = fy; }
            else if (to.dir == 2) { tx = 32.0 - ry; ty = fy; }
            else if (to.dir == 3) { tx = nfx;       ty = 32.0 - ry; }
            break;
        }
        cam.px = to.x + tx; cam.py = to.y + ty;
        cam.floor = to.fl;
        cam.pxI = (int)std::lround(cam.px * 256.0); cam.pyI = (int)std::lround(cam.py * 256.0);
        cam.turnVel = cam.fwdVel = cam.strafeVel = 0.0; cam.turnV = cam.fwdV = cam.strafeV = 0;
        cam.cabin = cam.pitch = 0.0; cam.elevState = 0;
        camSetAngleU(cam, cam.ang512 + r);
        cam.angI = ((int)std::lround(cam.ang512) + 128) & 0x1FF;
    }

    // BA8A2: the two doorway cells hold the train for ten ticks.  Otherwise only a player
    // who has crossed the anchor plane is carried to the next stop.
    bool playerInDoor(const Camera& cam, const Level::TrainStop& s) const {
        const int cx = (int)std::floor(cam.px), cy = (int)std::floor(cam.py);
        int x1 = s.x, y1 = s.y, x2 = s.x, y2 = s.y;
        switch (s.dir) {
        case 1: x1 += 14; y1 += 1; x2 += 17; y2 += 1; break;
        case 2: x1 += 14; y1 -= 1; x2 += 17; y2 -= 1; break;
        case 3: x1 += 1;  y1 += 14; x2 += 1;  y2 += 17; break;
        default:x1 -= 1;  y1 += 14; x2 -= 1;  y2 += 17; break;
        }
        return (cx == x1 && cy == y1) || (cx == x2 && cy == y2);
    }
    bool playerBoarded(const Camera& cam, const Level::TrainStop& s) const {
        const int cx = (int)std::floor(cam.px), cy = (int)std::floor(cam.py);
        switch (s.dir) {
        case 1: return cy <= s.y;
        case 2: return cy >= s.y;
        case 3: return cx <= s.x;
        default:return cx >= s.x;
        }
    }

    // Call whenever a June episode is loaded.  Only ep.3 passes enabled=true.  The saved
    // base map makes a later return to the episode restart the train cleanly, as level_load does.
    void init(Level& lv, int floor, bool enabled) {
        state = timer = 0; current = -1; stops.clear();
        if (!enabled || lv.trainStopsT.empty() || arrive.size() < 8 || depart.size() < 8) return;
        if (bound != &lv || baseMap.size() != lv.mapT.size()) { bound = &lv; baseMap = lv.mapT; }
        else lv.mapT = baseMap;
        stops = lv.trainStopsT;
        current = firstStopOnFloor(floor); if (current < 0) current = 0;
        state = 2; timer = WAIT_TICKS; open(lv, stop());   // BA1AE initial state: doors open on current floor
    }

    // One BA258 tick.  state 7 is the hidden ride: the player arrived inside the next car,
    // waits 0x37 ticks, then its doors open.  When nobody boarded, the visible departure,
    // empty tunnel and arrival phases continue on the regular route.
    void tick(Level& lv, Camera& cam) {
        if (!active()) return;
        switch (state) {
        case 1: // arrival
            if (stop().fl != cam.floor) { routeToPlayerFloor(cam.floor); break; }
            animate(lv, arrive, timer);
            if (++timer >= ANIM_TICKS) { state = 2; timer = WAIT_TICKS; open(lv, stop()); }
            break;
        case 2: // car is standing open
            if (stop().fl != cam.floor) { state = 4; timer = WAIT_TICKS; break; }
            if (--timer >= 0) break;
            if (playerInDoor(cam, stop())) { timer = 10; break; }
            if (playerBoarded(cam, stop())) {
                const Level::TrainStop from = stop(); solid(lv, from); advance();
                const Level::TrainStop to = stop(); solid(lv, to); transfer(cam, from, to);
                state = 7; timer = 0;
            } else { state = 3; timer = 0; animate(lv, depart, 0); }
            break;
        case 3: // departure
            animate(lv, depart, timer);
            if (++timer >= ANIM_TICKS) { state = 4; timer = WAIT_TICKS; }
            break;
        case 4: // tracks empty / journey between stops
            if (--timer >= 0) break;
            advance(); routeToPlayerFloor(cam.floor); state = 1; timer = 0;
            if (stop().fl == cam.floor) animate(lv, arrive, 0);
            break;
        case 7: // successful ride; destination doors open after travel time
            if (++timer >= WAIT_TICKS) { state = 2; timer = WAIT_TICKS; open(lv, stop()); }
            break;
        }
    }
};
