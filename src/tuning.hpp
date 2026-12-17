#pragma once
#include <cmath>
#include <atomic>
// ── НАСТРАИВАЕМЫЕ РАСХОЖДЕНИЯ ПОРТ↔ROM (ZT_PHYSICS §11), КРОМЕ КРОВИ ──
// Лёгкий общий заголовок: тумблеры geymplay-точности доступны и движку (actors/weapons → raycaster),
// и презентации (меню в ui.hpp). По умолчанию ВСЁ в reference-режиме (как оригинал).

// Физика игрока: true = ZT-инерция (разгон/выбег поворота, раздельные вперёд/назад, стрейф) [DAB8];
//                false = «движение без физики» — мгновенная скорость (свободный облёт уровня для навигации/отладки).
inline bool& playerPhysics()     { static bool v = true; return v; }

// Метрика дистанции для геймплея (урон-фолофф / радиусы взрыва / дальности): true = октагональная d7c0 (как ROM),
// false = Евклид (hypot — прежнее поведение порта). Расхождение ~5-10% по диагонали.
inline bool& gameDistOctagonal() { static bool v = true; return v; }

// Снять лимит инвентаря (5 несомых, как в ZT). true = безлимит (любое число слотов; пикапы всегда берутся).
inline bool& inventoryUnlimited() { static bool v = false; return v; }   // ⭐ДЕФОЛТ = ZT 5 слотов (юзер); тумблер в меню/ini снимает лимит

// Замедление анимации стен (множитель периода). ZT-аниматор шёл per-frame, но рейкастер ~30fps; на 60fps порт вдвое
// быстрее → дефолт 2.0. Больше = медленнее. Настраивается в меню (1.0..4.0).
inline double& wallAnimSlow() { static double v = 1.25; return v; }

bool& hudCurrentFloor();

// МЫШЬ: поворот мышью (без инерции) + чувствительность. 0 = выкл (только клавиши). Угол = xrel·sens·0.004 рад/px.
inline double& mouseSensitivity() { static double v = 0.7; return v; }

// Выбор оборудования в настройках. Аудиопоток применяет его через snd::setDual.
inline bool& dualYm2612() { static bool enabled = false; return enabled; }
inline std::atomic<bool>& soundOn() { static std::atomic<bool> b{false}; return b; }   // ДЕФОЛТ: звук ВЫКЛ
inline std::atomic<double>& soundVolume() { static std::atomic<double> v{0.7}; return v; }
// HUD speech follows the ROM's Voice on/off option.
inline bool& voiceOn() { static bool enabled = true; return enabled; }
// МУЗЫКА (заставки/лифт/победа): вкл/выкл. Синхронится с snd::musicEnabled в main; OFF = немедленный стоп.
inline bool& musicOn() { static bool b = true; return b; }
inline bool& pcmMusic() { static bool enabled = false; return enabled; }
inline constexpr double defaultPcmMusicVolume = 0.33;
inline std::atomic<double>& pcmMusicVolume() { static std::atomic<double> v{defaultPcmMusicVolume}; return v; }
// ⭐НОЧНИК/ФОНАРЬ активны = ЛЕЖАТ в инвентаре (ROM 13182/10cc6: скан слотов по id, наличие = активность;
// ночник приоритетнее). Ставит main каждый тик. Эффекты: ночник = зелёная палитра 0x2072 на всю сцену
// (ROM 29ee); фонарь = конус 16 колонн ярких рамп вокруг прицела (13182: $FF6196+прицел·4, ширина 0x20).
inline bool& nvActive() { static bool b = false; return b; }
inline bool& flActive() { static bool b = false; return b; }

// ⭐ГЛОБАЛЬНЫЙ МНОЖИТЕЛЬ ДЛИТЕЛЬНОСТИ ТИК-ТАЙМЕРОВ врагов (2026-07-15). ВСЕ таймеры на тик (=кадр порта, updateActors
// 1×/кадр при frameLimit): морф Sgt, advance-таймер, fire-окно, кулдауны атак, Dog-цикл, Boss3-притворство, Hydaca укус/климб.
// 1.0 = как есть (при frameLimit=15 ≈ ROM-тик). >1 = ДОЛЬШЕ (реже атакуют/морфят — компенсация высокого рендер-fps).
// Ползунок «Enemy timers (fps comp)» в меню настроек (стр.4 Accuracy) + ini `enemy_timer_scale`. Через ticks() (actors.hpp).
inline double& enemyTimerScale() { static double v = 1.0; return v; }

// КРОВЬ: брызги при попадании во врага (ZT 0x157ca / June 0x1816a). true = показывать. Консоль: `blood on/off`.
inline bool&   faBlood()     { static bool b = true; return b; }

// texU СТЕН: true = АФФИННЫЙ (шаг Δu·256/ncols, DDA, без деления на глубину) — как ROM ccb6 (cd8c divs.w
// ОДИН раз). false = перспективно-корректный (u/z). ⚠ Аффин корректен ТОЛЬКО с faFrustumClip: тогда ближний
// край косой грани клипится к screenX 0/NW (texU взят в мире) → компактно, как оригинал. Без frustum-clip аффин
// растягивает (был near-plane clip). Консоль `affinetex`. Дефолт true = как оригинал (аффин+фрустум).
inline bool& faAffineTexU() { static bool b = true; return b; }

// ФРУСТУМ-КЛИП граней (ROM ca4c): концы ребра клипятся к плоскостям 90°-обзора (l=−f → screenX 0; l=+f →
// screenX NW), при этом forward/lateral/texU/depth интерполируются ЛИНЕЙНО ВДОЛЬ РЕБРА (в мире). texU в точке
// клипа => перспективно-верный, заливка внутри аффинная. Заменяет near-plane clip (тот оставлял ближний край
// далеко за экраном → аффин по огромному span → РАСТЯГИВАНИЕ, e3l5 соты). Дефолт true = механизм оригинала.
inline bool& faFrustumClip() { static bool b = true; return b; }

// УГОЛ КАМЕРЫ: true = КВАНТОВАННЫЙ в 512 шагов, как ROM (угол 0..511 andi #$1ff, LUT sin/cos @0x8124) —
// дискретный поворот оригинала; false = непрерывный (гладкий). Консоль `angle512`.
inline bool& faAngle512() { static bool b = true; return b; }

// ЦЕЛОЧИСЛЕННЫЙ РЕНДЕР СТЕН как Мегадрайв (68000 БЕЗ FPU): проекция/screenX/D0/texU в fixed-point с усечением
// (ca4c: divs.w целое; ccb6: texU шаг (Δu·256)/ncols целый) — числа «прилипают к сетке», не плывут суб-пиксельно.
// false = double (гладко, но не как оригинал). Консоль `fixedpoint`. Дефолт ON = аутентичная квантизация МД.
inline bool& faFixedPoint() { static bool b = true; return b; }

// ЦЕЛОЧИСЛЕННОЕ ДВИЖЕНИЕ как Мегадрайв (DAB8): угол — целый аккумулятор 0..511 (+= целый turnVel, andi #$1ff),
// позиция 8.8 fixed, скорости целые (инерция ÷8 поворот / ÷16 вперёд·стрейф / ÷2 затухание), вектор
// dx=(cos·fwd−sin·strafe)>>8. Траектория бит-в-бит с оригиналом (не только кадр). Консоль `fixedmove`. Дефолт ON.
inline bool& faFixedMove() { static bool b = true; return b; }

// ПОЛОСА ТЕКСТУРЫ (гориз.разрешение стен): ROM рисует КАЖДУЮ 2px-колонку из ПОЛОСЫ = 2 РАЗНЫХ соседних текселя
// (тайл column-major, байт=строка полосы: hi-ниббл=левый px, lo=правый), затеняя пару через полную CLUT[band][byte]
// (скейлер 0x578e move.b (a3,d0.w)). Порт БЕЗ этого брал 1 тексель/колонку (диагональ CLUT) = вдвое грубее гориз.
// текстура (мыльнее + сильнее «уплывание»). ON = сэмпл 2 текселей полосы + полная CLUT. Консоль `striptexel`. Дефолт ON.
inline bool& faStripTexel() { static bool b = true; return b; }

// ⛔ ДЕД-ЭНД (2026-07-07): КЛАМП КРАЯ ГРАНИ. Гипотеза: ROM ccb6 (ccd0-ccec) клампит screenX концов грани в
// вьюпорт и СЖИМАЕТ текстуру у края (u0..u1 по клампнутому ncols). РЕАЛИЗОВАЛ → пользователь: «стены при повороте
// искажаются по бокам» (ХУЖЕ). Решающая MAME-сверка (порт-CLIP vs порт-CLAMP vs оригинал в одной позе у стены,
// уходящей за левый край): ОРИГИНАЛ СОВПАЛ С CLIP, НЕ с CLAMP. Причина ошибки: роли аккумуляторов ccb6 (texU
// -$71a4/-$71a2=0..0xff vs высота -$719a/-$7196=invDepth) я перепутал дважды — разбор ненадёжен; реальный
// side-клип грани, видимо, уже даёт эффект CLIP (ca48 near-clip + аффинный per-column). ДЕРЖАТЬ OFF (=clip). См. dead_ends.md.
inline bool& faEdgeClamp() { static bool b = false; return b; }

// ОТЛАДКА: РЕЖИМ «ТОЛЬКО СТЕНЫ» — стены+двери на СПЛОШНОМ фоне (индекс faDbgBgIdx), без пол/потолок-градиента,
// без фона-панорамы, без декора/спрайтов/оружия. Для ЧИСЛОВОЙ сверки рендера стен с ромхаком оригинала (где
// пол/потолок тоже сплошные). Консоль `wallsonly`/`--wallsonly`. Индекс фона `--dbgbg N`. Дефолт OFF.
inline bool& faWallsOnly() { static bool b = false; return b; }
inline bool& faHideHand()  { static bool b = false; return b; }   // отладка: скрыть только оружие в руках (труп/декор остаются)
inline int&  faDbgBgIdx()  { static int i = 5; return i; }

// ОТЛАДКА: РЕЖИМ «БЕЗ СТЕН» — пропуск отрисовки стен/дверей → весь вид = чистый пол/потолок-градиент (+фон).
// Для ЧИСЛОВОЙ сверки градиента с оригиналом (виден весь дизер 80 строк × все колонки). Консоль/`--nowalls`. OFF.
inline bool& faNoWalls() { static bool b = false; return b; }

// ДЕКОР/ВРАГИ-БИЛБОРДЫ в ПОЛНОМ 256-разрешении вида (ПОСЛЕ блита прямо в выход, как VDP-спрайты оригинала),
// а не в нат.буфере 128 с удвоением (2px-блочно). Дефолт ON. `--decorfullres 0` = старый 128-путь (для сверки).
inline bool& faDecorFullRes() { static bool b = true; return b; }

// CLUT-ШЕЙД СПРАЙТОВ (eda0/0x10d1be, как стены): вместо готового ARGB — сырой тексель → байт(2 текселя) →
// CLUT[band][byte] → палитра. Даёт дистанц.дизер/затенение как у стен (близкий труп дизерит края деталей).
// `--spriteclut 0/1`. Дефолт ON (ROM-верно). ⚠ band калибруется по SAT оригинала.
inline bool& faSpriteClut() { static bool b = true; return b; }
inline int&  faSpriteBandAdj() { static int a = 0; return a; }   // сдвиг band спрайта (калибровка), `--spritebandadj N`
// scale спрайта = C/дистанция_в_клетках (ROM: scale=0x10000/depth). C калибрует, где по дистанции переключаются
// band'ы (t=max(0,5-(scale>>3))). C=64 ВЕРИФИЦИРОВАН по ROM: depth=(dx·cos+dy·sin)>>6, cos/sin амплитуда 256
// (LUT 0x8124), позиция 256/клетка → scale=65536/(F·1024)=64/F. `--spritescalec N` (калибровка). [проекция 0x1139c/0xca94]
inline double& faSpriteScaleC() { static double c = 64.0; return c; }
// band спрайта: true = ROM-формула ed50 (база по освещению этажа envMode + scale-модуляция); false = как стена.
inline bool& faSpriteBandRom() { static bool b = true; return b; }

// КЛАМП МАСШТАБА СПРАЙТА (ограничение железа: MD НЕ умеет hw-скейл спрайтов → eda0 софт-растеризует с
// пределом scale≤0x12C=300, дальше не растёт). scale=0x10000/depth; depth=f·256 (256/клетка) → кламп при
// f<256/300≈0.853. Размер (S/cw) при f<этого держим как на f_min (позиция — по реальному f). 0 = без клампа.
// ⚠ Точный порог требует замера SAT оригинала (depth-единицы предположены f·256); тумблер для калибровки.
// ⛔ДЕФОЛТ 0 (ВЫКЛ, 2026-07-09): при 0.853 фиксировал НИЗ спрайта (ступни) при D0-капе, а пол-каст продолжал
// опускаться → спрайт ОТРЫВАЛСЯ от пола = враг/труп «отлетает» при приближении (фидбэк). Порог был неоткалиброван.
inline double& faSpriteClampF() { static double f = 0.0; return f; }
// ДИСКРЕТНЫЙ РАЗМЕР СПРАЙТА (MD-архитектура: MD НЕ умеет hw-скейл — eda0 масштабирует ЦЕЛОЧИСЛЕННЫМ scale=0x10000/
// (depth>>6)=64/F клам 0x12c; W=drawW·scale>>5, H=drawH·scale>>4 = ЦЕЛЫЕ пиксели → размер меняется СТУПЕНЯМИ с
// дистанцией, НЕ плавно). Порт считал размер от float S (высота стены) → «слишком хорошо/плавно скейлятся» (фидбэк).
// true = квантовать дистанцию к ступеням scale (размер прыгает дискретно как MD); false = плавный float S. `--spritediscscale`.
inline bool& faSpriteDiscScale() { static bool b = true; return b; }
bool& megaScaling();
// Existing profiles store 2.1. In Rev A this selects native 256x80 sprite dimensions.
inline constexpr double ZT_SPRITE_SIZE = 2.1;
inline double& faSpriteSizeK() { static double k = ZT_SPRITE_SIZE; return k; }
// ШЕЙД ДЕКОРА/ПОЛ-ОБЪЕКТОВ спрайтовым CLUT (0x10d1be) как ZT (eda0), а не стеновым CLUT (0x3392, ramps). Унификация:
// все спрайты (враги/объекты/декор) шейдятся одним спрайтовым CLUT по band освещения этажа. `--decorclut`.
inline bool& faDecorSpriteClut() { static bool b = true; return b; }

// БАНД CLUT СТЕН: ROM грузит указатель CLUT (-$7176=0x3392) ФИКСИРОВАННО, без смещения по расстоянию (grep всего
// ROM: 2 CLUT-скейлера, оба band 0). Значит дистанц.дизер стен (bandForHeight 0-7) — вероятно ЛИШНИЙ vs оригинал.
// ON = стены всегда band 0 (меньше дизера вдаль, как ROM). OFF = прежние дистанц.банды. Консоль/`--wallband0`. Тест.
inline bool& faWallBand0() { static bool b = false; return b; }

// WITHIN-STRIP ДИЗЕР СТЕН (⭐ИСПРАВЛЕНО 2026-07-09): true = ПОЛНАЯ CLUT `full[band][(texL<<4)|texR]`, hi=лев.px/
// lo=прав.px = **точный ROM-путь** (ccb6/скейлер `move.b (a3,d0.w),(a0)`). Оригинальный CLUT 0x3392 САМ содержит
// дизер в диагональных записях (band1 тексель2→0x21, band0 тексель4→0x43 …) → однородная стена шейдится в
// ДИЗЕР-байт = **ВЕРТ.ПОЛОСЫ на средних/дальних стенах** (сверено с MAME VRAM e1l1: дизер-колонок full 33% ≈
// оригинал 39%; diagonal лишь 11% — терял шейд-дизер). false = диагональ hi[band][t] (одному текселю — один
// оттенок, БЕЗ дизера): полос НЕТ. Прежний вывод «оригинал не дизерит» был ошибкой калибровки БАНДА на
// диагностич.текстуре 0x44 (band0 vs band1+). Дефолт TRUE (полосы как в оригинале). `--walldither 0/1`.
inline bool& faWallDither() { static bool b = true; return b; }

// ПОРОГ ДИСТАНЦИИ ДИЗЕРА СТЕН (высота колонны D0): дизер ТОЛЬКО при D0 ≤ порог (дальние), иначе СЫРАЯ (близкие).
// ⭐Откалибровано по MAME (телепорт-свип к стене e1l1, 6 дистанций): оригинал СЫРОЙ до D0≈46 (дист~1.3кл),
// ДИЗЕР от D0≈39 (~1.8кл) → порог **0x28=40** (НЕ 0x50=80: ce74-скейлер D0>0x50 — не переключатель дизера,
// реальный переход band-зависимый ниже). D0=64/forward, порог 40 ≈ дист 1.6 клетки. `--wallditherd0 N`.
inline int& faWallDitherD0() { static int d = 0x28; return d; }

// ЛЕСТНИЦА (переходы): тюнинги вида/поведения (доки требуют live-MAME валидации — слайдеры в меню).
inline double& faStairK()   { static double k = 1.0; return k; }   // ТЕКСТУРНЫЙ СКОС лестницы (texVShift=(d1−d0)·t·k); 0=плоско
inline double& faStairUni() { static double v = 0.35; return v; }  // СИЛА СПУСКА камеры (per-column D0·pitch·v/64); 0=без спуска

// ROM-ТОЧНЫЙ ПИТЧ/переходы (вскрыто 2026-07-02, ZT_TRANSIT_RENDER §4.5): D4A6-ресемпл градиент-полос по питчу
// + питч-сдвиг СТЕН полной силы `D0·pitch/64` (d214) + СПРАЙТОВ `scale·pitch/64` (1bcaa), вместо whole-view
// viewShiftPx + faStairUni-ослабления. Консоль: `transitzt on/off`. ⭐ДЕФОЛТ ON (2026-07-09, по запросу ROM-питча):
// при pitch=0 (стоя) — тождество (D4A6 identity, viewShiftPx=0) → обычная игра не меняется; влияет на прыжок/
// присед/лестницы (полная сила как ROM, стены+пол+спрайты согласованы). OFF = прежний faStairUni-ослабленный.
inline bool& faTransitZT() { static bool b = true; return b; }
// ⚠ОТМЕНЕНО (2026-07-24, адверсарная перепроверка): «June стены ×2» было ОШИБКОЙ разбора c812 —
// скейлер-блок d0 пишет РОВНО d0 строк (посчитано по таблице 0x3B58: блоки 8/16/32 = 8/16/32 записей);
// c812 = сверхвысокая ветка «из центра наружу» (аналог ZT cfb2). June высота стены = D0 = 64/perp = ZT.
inline int&  faWallHMul() { static int m = 1; return m; }
// ⭐BZT June: ЛЕСТНИЦА БАНД ЗАТЕНЕНИЯ СТЕН зашита в скейлер-блоки таблицы 0x3B58 [VERIFIED скан всех
// 82 блоков: какой -$71xx LUT грузит блок d0]: d0>=42 БЕЗ LUT (полная яркость!), 38-40→b0, 34-36→b1,
// 30-32→b2, 26-28→b3, 22-24→b4, 16-20→b5, 10-14→b6, 2-8→b7. Таблица 0x3BFC (env0 Bright/фонарь) —
// все блоки без LUT. −1 = не затенять колонну.
inline bool& faJuneBands() { static bool b = false; return b; }
inline bool& undergroundMovement() { static bool enabled = false; return enabled; }
inline bool& germanEnemies() { static bool enabled = false; return enabled; }
inline bool& ztReleaseEffects() { static bool enabled = false; return enabled; }
// ⭐BZT June: June-думалки врагов (роли пака RedRobo/кружение/материализация 0xCD) вместо ZT-аналогий.
// Ставится в main по билду (вместе с faJuneBands).
inline bool& juneEnemies() { static bool b = false; return b; }
inline int juneBandForHeight(int d0) {
    if (d0 >= 42) return -1;
    if (d0 >= 38) return 0;
    if (d0 >= 34) return 1;
    if (d0 >= 30) return 2;
    if (d0 >= 26) return 3;
    if (d0 >= 22) return 4;
    if (d0 >= 16) return 5;
    if (d0 >= 10) return 6;
    return 7;
}

// ROM-ТОЧНЫЙ АВТОМАТ ДВИЖЕНИЯ ЛИФТА (вскрыто 2026-07-10 по дизасму b4e4/b768/b7aa/e69e-e7d6/a3ec, тройная
// сверка ROM+2 агента). Заменяет самодельный автомат порта (роли departure/arrival, нет ±2, жёсткий блок ввода).
// Точная модель: elevState 0/±1(едет)/±2(приехал-стоп); cabin ±4/кадр до ±0x40 → своп этажа; старт-таблица
// step-on @e420 с гейтом cabin==0; центрирование a3ec клампит суб-позицию pxI/pyI в [0x20,0xdf] + гасит скорость;
// ввод НЕ блокируется. Консоль: `elevzt on/off`. ⭐ДЕФОЛТ ON. OFF = прежний реконструированный автомат.
inline bool& faElevZT() { static bool b = true; return b; }

// A/B-ТУМБЛЕР ЗНАКА ПИТЧА ЛЕСТНИЦЫ (баг №1: спуск выглядел как подъём). Инвертирует питч-часть pshift
// профиль-грани. Консоль `stairflip on/off`. Дефолт off; пользователь выберет верный на спуске/подъёме.
inline bool& faStairFlip() { static bool b = false; return b; }

// A/B: fixed-point (ROM ccb6) тексель-путь для ПРОФИЛЬ-граней лестницы вместо float. ROM юзает ОДИН путь
// ccb6 (fixed) и для профиля, и для обычных стен; порт форсил float для профиля (прошлая сессия — «хаос»
// был ДО фикса геометрии). ON = fx-путь как у обычных стен (крепче/точнее texU). Консоль `stairfixtex`.
inline bool& faStairFixedTex() { static bool b = false; return b; }

// ⭐ФИКС НАПРАВЛЕНИЯ ШИРА ПРОФИЛЯ: ROM (d0c4/ccb6) применяет L (старший байт слова грани) на конце texU=0
// (P1), R на texU=255 (P2). Порт кладёт L на геом. x0, но у граней с flipU (N/E) texU=0 на x1 → L/R
// инвертированы → шир идёт в НЕВЕРНУЮ сторону (юзер: «текстуры не идут вниз со спуском»). Выравниваем L к
// texU=0 концу (своп при flipU). Консоль `stairfacelr`.
// ⭐ДЕФОЛТ ON (после faStairFaceMap): дизасм P1=texU=0 — N(c71e) L на востоке, E(c7d4) L на юге, а порт
// кладёт L на x0 (запад/север) → нужен своп; S(c758)/W(c798) уже верны. N,E = ровно flipU-грани. Раньше
// «хуже» было ТОЛЬКО из-за скремблённой раскладки граней (faStairFaceMap OFF); с ремапом ON — этот своп верен.
inline bool& faStairFaceLR() { static bool b = true; return b; }

// ⭐⭐ФИКС РАСКЛАДКИ СЛОВ ПРОФИЛЯ ПО ГРАНЯМ (настоящий баг «только одна текстура верна»). Дизасм рендера
// граней (c71e/c758/c798/c7d4, база=угол NW): слово -6e8c=N (рёбра NW-NE), -6e8a=S (SW-SE), -6e88=E (NE-SE),
// -6e86=W (NW-SW). Массив STAIR_PROF/ZERO4 хранит слова в порядке записи handler'ом = [N,S,W,E] (индексы 0..3).
// Порт-грань [0=N,1=W,2=E,3=S] РАНЬШЕ читала индекс = face напрямую → W брал слово S, E брал W, S брал E
// (верна ТОЛЬКО N). Ремап face→arrayIndex = [0,2,3,1]. Консоль `stairfacemap`. Дефолт ON (фикс).
inline bool& faStairFaceMap() { static bool b = true; return b; }

// ⭐СЛОЙ B — СТУПЕНИ-СЕГМЕНТЫ ЛЕСТНИЦЫ (ROM 988a-9a4a→9d42/9d4a→d5ce): клетки-пол 0x12-0x17/0x3c-0x4f рисуют
// ОДНО ребро (риза-градиент 9d42 / синий пол 9d4a) отложенным сегментом (deferFC: 2 спана над/под срубом D0,
// сдвиг D0·pitch/64). Порт РАНЬШЕ floor-cast'ил (синий void) — ступеней не было. Консоль `stairsteps`. Дефолт ON.
inline bool& faStairSteps() { static bool b = true; return b; }

// ⭐БЕЗ ГЕЙТА ПО КЛЕТКЕ КАМЕРЫ (dead_ends Тупик 11): профиль-скос лестницы + синий над/под стены шахты лифта
// рисуются по ГЕОМЕТРИИ КЛЕТКИ (издалека, по расстоянию, с z-тестом DDA), а НЕ только когда камера НА
// клетке лестницы/лифта. Гейт camOnStair/camInElevZT давал «блочность» (резкое появление при шаге на клетку,
// фидбэк юзера). В ROM гейта нет: издалека -0x6e92=0 → ==0-ветка профиля (как порт вне лестницы), z-тест по
// дистанции решает видимость. Консоль `transitnogate`. Дефолт ON. OFF = старый гейт по клетке камеры (A/B).
inline bool& faTransitNoCamGate() { static bool b = true; return b; }

// ⭐ДОСТОВЕРНЫЙ ПЕР-КОЛОНОЧНЫЙ SUPERCOVER-DDA (как оригинал bc90): вместо бокс-обхода стен — веер лучей, по
// одному на колонку; каждый шагает по клеткам до 1-й стены (supercover: два маршера, углы), рисует текстуру
// колонки; транзит-клетки метит достижимыми. Чинит: диагонали (тонкая гипотенуза), боковые полосы, единый
// z. Консоль `raydda`. ШАГИ 1-4 РЕАЛИЗОВАНЫ (осевые+диагонали+двери+профиль лестницы; 2026-07-11, faithful.hpp).
// ⭐ДЕФОЛТ ON (2026-07-11, сверено юзером живьём: осевые/двери/supercover ок, диагональ-нутро пофикшено).
// OFF = legacy бокс-обход (перебор клеток + faDrawSeg + z-тест) — для A/B-сравнения.
inline bool& faRayDDA() { static bool b = true; return b; }
// ⭐FIXED-POINT РЕНДЕР, этап 1 из 3 (2026-07-21, план BACKLOG «Математика/точность»): целочисленная ПРОЕКЦИЯ
// стен в DDA-пути — как МД ca4c/ccb6 (68000 без FPU): forward 16.16, D0 = divs.w(0x10000, forward>>6) с
// усечением к нулю и клампом 0x7FFF (bvs), тексель из суб-позиции 8.8 (снап к сетке 1/256). Контракт
// z-буфера НЕ меняется (zc = непрерывная 1/perp) — граница со спрайтами/BIAS 0.40 не двигается.
// ⭐ДЕФОЛТ ON (2026-07-21, юзер живьём OK; A/B: диффы ≤0.08% = ±1px кромки). Консоль: `fxproj`, мастер `fixedrender`.
inline bool& fxProj() { static bool b = true; return b; }
// ⭐FIXED-POINT РЕНДЕР, этап 2 (fxzquant): КВАНТОВАННАЯ ГЛУБИНА + ROM-правило спрайтов. (1) zc хранит iv на
// сетке целого D0 (=D0/64 — ROM держит per-column СКЕЙЛ стены в буфере $FF6126..6226, см. разбор 167b0);
// (2) z-тест спрайтов = ЦЕЛЫЕ скейлы, «стена режет только СТРОГО ближе» (ef20: спрайт выигрывает равенство)
// — заменяет float-BIAS 0.40 (тот компенсировал непрерывную глубину; на целых скейлах равенство естественно).
// ⭐ДЕФОЛТ ON (2026-07-21, юзер живьём: «все вроде получилось»; чинит просвечивание спрайта сквозь чуть более
// близкую стену — BIAS прощал 0.4кл). Консоль: `fxzquant`. Этап 3 (fxfan: веер из ROM-наклонов $9124) — ниже.
inline bool& fxZQuant() { static bool b = true; return b; }
// ⭐FIXED-POINT РЕНДЕР, этап 3 (fxfan): ВЕЕР ЛУЧЕЙ КАК ROM bb00 — угол луча колонки = ($9124[col] +
// угол камеры) & 0x1ff (атан-таблица −64..+64, FOV 90°), направление из zAngLUT (cos/sin ×256) ВМЕСТО
// непрерывного dirX/planeX·pcol. Направление квантуется к 512-сетке; для per-column порта луч нормируется
// к forward=1 (bookkeeping дистанций прежний, tCross=perp). Самый деликатный этап: сдвигает, какую клетку
// задевает граничный луч (supercover-углы, диагонали 0x02-05). Дефолт OFF до живой сверки. Консоль: `fxfan`.
inline bool& fxFan() { static bool b = false; return b; }

// ⭐КАНОНИЧЕСКОЕ РЕБРО + НАПРАВЛЕННЫЙ ГЕЙТ транзит-сегментов в DDA-марше (дизасм хендлеров 988a-9a4a,
// 2026-07-16): каждый транзит-celltype пакует сегмент ТОЛЬКО с одной стороны камеры (строгий tst d0/d1)
// и ТОЛЬКО одно СВОЁ ребро (0x12/14=S при dy<0, 0x13=N при dy>0, 0x54=N при dy>0, 0x31=E при dx<0, ... =
// таблица shaftSeg, сверена со всеми 16 хендлерами). Колонка красится ⟺ луч пересекает это ребро = вход
// в клетку именно через него (эквивалент [X1..X2] d5ce). Портовый DDA рисовал с ЛЮБОЙ стороны на дистанции
// ЛЮБОГО ребра → «полосы с противоположной стороны», «синий виден ДО прохода через дверь» (гейты ROM
// ориентируют синий пол ВНУТРЬ шахты — снаружи его не видно). Консоль `seggate`. Дефолт ON. OFF = старый.
inline bool& faSegGate() { static bool b = true; return b; }

// ⭐СИНИЙ-ЗАДНИК ПО ROM d28e (2026-07-16, дизасм d202/d28e/d278/d35c/d3b6): для профиль-грани/шахты синий
// НЕ льётся с обеих сторон всегда. Сдвинутая колонна: pshift≥+0x28 → синий ТОЛЬКО сверху (текстура до низа);
// pshift≤−0x28 → ТОЛЬКО снизу; сруб полностью за экраном (D0/2±pshift≤−0x28) → ВСЯ колонка синяя (d278).
// До фикса порт лил оба зазора всегда → «синяя полоса вверх и вниз» на центральной ячейке лестницы (сверено
// MAME-скрином 12.29.14: над профилем синий, ПОД — пол) + просвет уровня при поездке лифта. Консоль `blued28e`.
inline bool& faBlueD28E() { static bool b = true; return b; }

// ⭐ФОНОВЫЙ СНАЙПЕР ct 0x27/0x28 (ROM 2404/2682/26da/27f8/28b4/28f6, эп2 крыша): ПОЛНАЯ система —
// здание+снайпер на панораме, фазы вылез/очередь/спрятался (жизни 3/уровень), рикошеты по крыше,
// урон 15 HP (0x27 избегается приседом), убийство хитсканом (X±3) и ракетой за восточный край
// (трассер 28f6 → навсегда). Реализация: render/sniper_overlay.hpp. `snipers` = вся система.
inline bool& faSnipers() { static bool b = true; return b; }

// ⭐ПРОФИЛЬ СТЕНЫ ШАХТЫ 0x30 = cabin|1 (ROM 9862): pshift = (D0·pitch + D0·(cabin|1))/64. При поездке
// pitch=−cabin → шахта неподвижна на экране (остаток ±D0/64 — как ROM, бит0=маркер профиля); при прыжке/
// приседе ПЕРЕД лифтом (cabin=0) шахта едет ВМЕСТЕ с миром. Раньше порт жёстко морозил (pshift=0) → при
// прыжке шахта «двигалась» относительно мира (BACKLOG «лифт двигается при прыжке/приседе»). Консоль
// `shaftprof`. Дефолт ON. OFF = legacy (жёсткий pshift=0).
inline bool& faShaftProf() { static bool b = true; return b; }

// КАМЕРА-ОФФСЕТ РЕНДЕРА (ROM b9a6, безусловно в игре): на время рендера глаз сдвигается НАЗАД на
// (sin,cos)/8 = 1/8 клетки позади позиции игрока («за плечом» — стены вплотную не клипают вид).
// Консоль: `camback on/off`. Дефолт ON (это всегда-включённое поведение оригинала).
inline bool& faCamBack() { static bool b = true; return b; }

// Октагональная дистанция ZT (d7c0): (|dx|+|dy|+max(|dx|,|dy|))/2. Переключается gameDistOctagonal().
inline double gameDist(double dx, double dy) {
    if (!gameDistOctagonal()) return std::sqrt(dx * dx + dy * dy);
    double ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    double mx = ax > ay ? ax : ay;
    return (ax + ay + mx) * 0.5;
}

// ⭐FPS-ИНВАРИАНТНОСТЬ СИМУЛЯЦИИ (2026-07-17): per-frame механики (двери/лифт/скорости/тик-таймеры/очереди)
// выражены в «ROM-тиках». ⭐ФИКС-TIMESTEP (2026-07-18): симуляция крутится с ЧАСТОТОЙ simBaseFps() Гц
// НЕЗАВИСИМО от frameLimit (кадр рендера). Аккумулятор в main запускает нужное ЧИСЛО тиков по РЕАЛЬНОМУ
// времени → скорость игры не зависит от fps. simBaseFps задаёт частоту симуляции,
// frameLimit задаёт частоту вывода. Интерполяция камеры действует только при рендере.
// simDt() ВСЕГДА 1.0 (каждый тик = полный ROM-тик; частоту держит аккумулятор, а не масштаб дельт).
inline bool&   interpolateCamera() { static bool b = true; return b; }
inline double& simBaseFps()   { static double v = 12.0; return v; }   // Гц симуляции (скорость игры)
inline double  simDt()        { return 1.0; }                         // фикс-тик = полный ROM-тик
// ⭐ЭКСПЕРИМЕНТ (2026-07-18): ВНУТРЕННЕЕ РАЗРЕШЕНИЕ 3D-вида (суперсэмплинг). 1 = как оригинал (бит-точно,
// дефолт, НЕ трогает пайплайн). 2/3/4 = рендер вида в M× больше колонн/строк, downsample → сглаживание
// (меньше алиасинга стен/спрайтов/дизера). Только reference-режим (кокпит). Не ломает M=1.
inline int& faIntRes() { static int m = 1; return m; }
