#include "language.hpp"
#include "profile.hpp"
#include <fstream>
#include <string_view>
#include <vector>

namespace uiLang {
namespace {
bool ru = false;
struct Phrase { std::string_view english; const char* russian; };
constexpr Phrase phrases[] = {
    {"CONTINUE", "ПРОДОЛЖИТЬ"},
    {"NEW GAME", "НОВАЯ ИГРА"},
    {"SAVE GAME", "СОХРАНИТЬ"},
    {"LOAD GAME", "ЗАГРУЗИТЬ"},
    {"OPTIONS", "НАСТРОЙКИ"},
    {"ABOUT", "О ПРОЕКТЕ"},
    {"EXIT", "ВЫХОД"},
    {"*DEBUG*", "*ОТЛАДКА*"},
    {"PAUSED", "ПАУЗА"},
    {"BACK", "НАЗАД"},
    {"DEBUG:", "ОТЛАДКА:"},
    {"OPTIONS:", "НАСТРОЙКИ:"},
    {"ENEMY SPEED:", "ХОД ВРАГОВ:"},
    {"ENEMY TIMERS:", "ТАЙМЕРЫ ВРАГА:"},
    {"WALL DELAY:", "ЗАДЕРЖКА СТЕН:"},
    {"NOCLIP:", "СКВОЗЬ СТЕНЫ:"},
    {"ENEMIES:", "ВРАГИ:"},
    {"MAP CELL IDS:", "КОДЫ КЛЕТОК:"},
    {"CAMERA INTERP:", "ПЛАВН. КАМЕРЫ:"},
    {"FRAME LIMIT:", "ЛИМИТ КАДРОВ:"},
    {"FULLSCREEN:", "ПОЛНЫЙ ЭКРАН:"},
    {"GAME VIEW:", "ВИД ИГРЫ:"},
    {"CUSTOMIZABLE", "НАСТРАИВАЕМЫЙ"},
    {"CUSTOMIZE VIEW", "НАСТРОИТЬ ВИД"},
    {"SHADING:", "ШЕЙДИНГ:"},
    {"GRADIENT:", "ГРАДИЕНТ:"},
    {"SMOOTH", "ПЛАВНЫЙ"},
    {"DISTANCE", "ПО ДАЛЬНОСТИ"},
    {"DITHER", "ДИЗЕРИНГ"},
    {"EXTENDED", "РАСТЯНУТЫЙ"},
    {"FLAT", "ОДНОТОННЫЙ"},
    {"ASPECT:", "ФОРМАТ ЭКРАНА:"},
    {"FILTER:", "ФИЛЬТР:"},
    {"LANGUAGE:", "ЯЗЫК:"},
    {"VOLUME:", "ГРОМКОСТЬ:"},
    {"PCM VOLUME:", "ГРОМКОСТЬ PCM:"},
    {"SOUND:", "ЗВУК:"},
    {"MUSIC:", "МУЗЫКА:"},
    {"PCM MUSIC:", "МУЗЫКА PCM:"},
    {"VOICE:", "ГОЛОС:"},
    {"MOVE SPEED:", "СКОРОСТЬ ХОДА:"},
    {"TURN SPEED:", "ПОВОРОТ:"},
    {"MOUSE SENS:", "ЧУВСТВ. МЫШИ:"},
    {"GAME SPEED:", "СКОРОСТЬ ИГРЫ:"},
    {"INVENTORY:", "ИНВЕНТАРЬ:"},
    {"ENEMY COUNT:", "ВРАГИ НА HUD:"},
    {"CURRENT FLOOR", "ТЕКУЩИЙ ЭТАЖ"},
    {"BZT MAPS:", "КАРТЫ BZT:"},
    {"PRESET:", "НАБОР КЛАВИШ:"},
    {"FORWARD", "ВПЕРЁД"},
    {"STRAFE L", "ШАГ ВЛЕВО"},
    {"STRAFE R", "ШАГ ВПРАВО"},
    {"TURN L", "ПОВ. ВЛ."},
    {"TURN R", "ПОВ. ВПР."},
    {"FIRE", "ОГОНЬ"},
    {"JUMP", "ПРЫЖОК"},
    {"CROUCH", "ПРИСЕСТЬ"},
    {"PREV WPN", "ОРУЖИЕ -"},
    {"NEXT WPN", "ОРУЖИЕ +"},
    {"MAP", "КАРТА"},
    {"ENTER PASSWORD", "ВВЕСТИ ПАРОЛЬ"},
    {"SAVE SETTINGS", "СОХРАНИТЬ НАСТРОЙКИ"},
    {"QUIT GAME", "ВЫЙТИ ИЗ ИГРЫ"},
    {"QUICK", "БЫСТР."},
    {"EMPTY", "ПУСТО"},
    {"ON", "ВКЛ"},
    {"OFF", "ВЫКЛ"},
    {"VIDEO", "ВИДЕО"},
    {"AUDIO", "ЗВУК"},
    {"GAME", "ИГРА"},
    {"GAMEPAD", "ГЕЙМПАД"},
    {"BUTTON MAPPING", "НАЗНАЧЕНИЯ"},
    {"STICKS", "СТИКИ"},
    {"GAMEPAD TEST", "ТЕСТ ГЕЙМПАДА"},
    {"DEVICE", "УСТРОЙСТВО"},
    {"MODE", "РЕЖИМ"},
    {"CLASSIC", "КЛАССИКА"},
    {"MODERN", "СОВРЕМЕННЫЙ"},
    {"CUSTOM 1", "СВОЙ 1"},
    {"CUSTOM 2", "СВОЙ 2"},
    {"VIBRATION", "ВИБРАЦИЯ"},
    {"STRENGTH", "СИЛА ВИБРАЦИИ"},
    {"RESET PRESET", "СБРОС НАБОРА"},
    {"LEFT DEADZONE", "МЁРТВ. ЗОНА Л"},
    {"RIGHT DEADZONE", "МЁРТВ. ЗОНА П"},
    {"TURN SENS.", "ЧУВСТВ. ПОВОР."},
    {"RESPONSE", "ОТКЛИК"},
    {"QUADRATIC", "КВАДРАТИЧНЫЙ"},
    {"SWAP STICKS", "ОБМЕН СТИКОВ"},
    {"TEST VIBRATION", "ТЕСТ ВИБРАЦИИ"},
    {"VIBRATING", "ТЕСТ ЗАПУЩЕН"},
    {"VIBRATION UNAVAILABLE", "ВИБРАЦИЯ ОТКЛЮЧЕНА ИЛИ НЕДОСТУПНА"},
    {"PAUSE", "ПАУЗА"},
    {"QUICK SAVE", "БЫСТР.СОХР"},
    {"QUICK LOAD", "БЫСТР.ЗАГР"},
    {"PRESET", "РАСКЛАДКА"},
    {"PAGE", "СТРАНИЦА"},
    {"SAVE FAILED", "ОШИБКА СОХРАНЕНИЯ"},
    {"AUTO", "АВТО"},
    {"OFFLINE", "НЕТ СВЯЗИ"},
    {"SELECT", "ВЫБОР"},
    {"CLEAR", "ОЧИСТИТЬ"},
    {"CANCELLED", "ОТМЕНЕНО"},
    {"NO GAMEPAD", "ГЕЙМПАД НЕ ПОДКЛЮЧЁН"},
    {"PRESS A BUTTON", "НАЖМИТЕ КНОПКУ"},
    {"ENTER SELECT   ESC BACK", "ENTER ВЫБОР   ESC НАЗАД"},
    {"CLASSIC USES DIGITAL DIRECTIONS", "В КЛАССИЧЕСКОМ РЕЖИМЕ НАПРАВЛЕНИЯ ДИСКРЕТНЫЕ"},
    {"PRESS A CONTROL   ESC OR CLICK TO CANCEL", "НАЖМИТЕ КНОПКУ ИЛИ ОТКЛОНИТЕ СТИК   ESC ИЛИ КЛИК ДЛЯ ОТМЕНЫ"},
    {"CONFIRM RESET OF THIS PRESET", "ПОДТВЕРДИТЕ СБРОС ТЕКУЩЕГО НАБОРА"},
    {"PRESS AGAIN TO SWAP", "НАЖМИТЕ ЕЩЁ РАЗ ДЛЯ ОБМЕНА"},
    {"CONTROLS", "УПРАВЛЕНИЕ"},
    {"DISPLAY", "ЭКРАН"},
    {"WORLD", "МИР"},
    {"1:1 (square)", "1:1 (КВАДР)"},
    {"Stretch", "РАСТЯНУТЬ"},
    {"4:3 (CRT)", "4:3 (ЭЛТ)"},
    {"LINEAR", "ЛИНЕЙНЫЙ"},
    {"NEAREST", "ПИКСЕЛЬНЫЙ"},
    {"DUAL", "ДВОЙНОЙ"},
    {"ORIGINAL", "ОРИГИНАЛ"},
    {"UNLIMITED", "БЕЗ ЛИМИТА"},
    {"5 SLOTS", "5 ЯЧЕЕК"},
    {"REVEAL ALL", "ОТКРЫТЬ ВСЁ"},
    {"EXPLORE", "ИССЛЕДОВАТЬ"},
    {"SETTINGS SAVED", "НАСТРОЙКИ СОХРАНЕНЫ"},
    {"FAITHFUL PORT OF ZERO TOLERANCE", "ПОРТ ИГРЫ ZERO TOLERANCE"},
    {"REIMPLEMENTATION IN C++ / SDL2", "РЕАЛИЗАЦИЯ НА C++ / SDL2"},
    {"ALL GAME DATA IS READ FROM YOUR ORIGINAL ROM", "ИГРОВЫЕ ДАННЫЕ ЧИТАЮТСЯ ИЗ ВАШЕГО ROM"},
    {"MECHANICS RECONSTRUCTED FROM THE DISASSEMBLY", "МЕХАНИКА ВОССОЗДАНА ПО ДИЗАССЕМБЛЕРУ"},
    {"PROJECT LEAD: WILLY WODKA", "РУКОВОДИТЕЛЬ ПРОЕКТА: WILLY WODKA"},
    {"REVERSE ENGINEERING AND CODE: CLAUDE (ANTHROPIC)", "АНАЛИЗ И КОД: CLAUDE (ANTHROPIC)"},
    {"LICENSE: LGPL-2.1   YM2612: NUKED-OPN2 (LGPL-2.1)", "ЛИЦЕНЗИЯ: LGPL-2.1   YM2612: NUKED-OPN2 (LGPL-2.1)"},
    {"ZERO TOLERANCE IS A TRADEMARK OF ITS OWNERS", "ПРАВА НА МАРКУ ZERO TOLERANCE ПРИНАДЛЕЖАТ ЕЁ ВЛАДЕЛЬЦАМ"},
    {"THIS PROJECT IS NOT AFFILIATED WITH THEM", "ПРОЕКТ С НИМИ НЕ СВЯЗАН"},
    {"Move forward", "ВПЕРЁД"},
    {"Move back", "НАЗАД"},
    {"Strafe left", "ШАГ ВЛЕВО"},
    {"Strafe right", "ШАГ ВПРАВО"},
    {"Turn left", "ПОВОРОТ ВЛЕВО"},
    {"Turn right", "ПОВОРОТ ВПРАВО"},
    {"Fire", "ОГОНЬ"},
    {"Jump", "ПРЫЖОК"},
    {"Crouch", "ПРИСЕСТЬ"},
    {"Weapon prev", "ПРЕДЫДУЩЕЕ ОРУЖИЕ"},
    {"Weapon next", "СЛЕДУЮЩЕЕ ОРУЖИЕ"},
    {"Map / Pause", "КАРТА / ПАУЗА"},
    {"PASSWORD OK - EP %d FLOOR %d (press START)", "ПАРОЛЬ ПРИНЯТ - ЭП. %d ЭТАЖ %d (НАЖМИТЕ START)"},
    {"Press a key for %s  (Esc=cancel)", "НАЖМИТЕ КЛАВИШУ ДЛЯ %s  (ESC - ОТМЕНА)"},
    {"Preset %d active", "ВЫБРАН НАБОР %d"},
    {"Saved to slot %d", "ИГРА СОХРАНЕНА В ЯЧЕЙКЕ %d"},
    {"SAVE FAILED (slot %d)", "ОШИБКА СОХРАНЕНИЯ (ЯЧЕЙКА %d)"},
    {"Slot %d: no save", "ЯЧЕЙКА %d ПУСТА"},
    {"%.0f HZ", "%.0f ГЦ"},
    {"%.0f FPS", "%.0f К/С"},

    // Launcher
    {"ZT LEVEL HACK", "ZT: ХАК УРОВНЕЙ"},
    {"UNRECOGNIZED ROM", "НЕИЗВЕСТНЫЙ ROM"},
    {"ZERO TOLERANCE (RELEASE)", "ZERO TOLERANCE (РЕЛИЗ)"},
    {"ZERO TOLERANCE (GERMAN)", "ZERO TOLERANCE (НЕМ.)"},
    {"UNKNOWN MEGA DRIVE ROM", "НЕИЗВЕСТНЫЙ ROM MEGA DRIVE"},
    {"APPROVED", "ОДОБРЕН"},
    {"UNVERIFIED", "НЕ ПРОВЕРЕН"},
    {"SUPPORTED", "ПОДДЕРЖИВАЕТСЯ"},
    {"UNSUPPORTED", "НЕ ПОДДЕРЖАН"},
    {"NOT A MEGA DRIVE ROM", "НЕ ROM MEGA DRIVE"},
    {"Audio", "Звук"},
    {"Browse…", "Обзор…"},
    {"Build", "Версия"},
    {"Cancel", "Отмена"},
    {"Choose a Mega Drive ROM", "Выберите ROM Mega Drive"},
    {"Dual YM2612", "Два YM2612"},
    {"Enable for an unverified Zero Tolerance level hack.", "Разрешить запуск непроверенного хака уровней Zero Tolerance."},
    {"File", "Файл"},
    {"Launch this level hack?", "Запустить этот хак уровней?"},
    {"Level Hack", "Хак уровней"},
    {"Music", "Музыка"},
    {"No Zero Tolerance ROMs found — use Browse… or drag & drop a .gen/.bin/.md file", "ROM не найдены. Нажмите «Обзор…» или перетащите файл .gen, .bin или .md в окно."},
    {"Not a Mega Drive ROM", "Неизвестный формат ROM"},
    {"Original YM2612", "Один YM2612"},
    {"PCM MUSIC", "Музыка PCM"},
    {"PCM music volume", "Громкость PCM"},
    {"PCM music volume (%)", "Громкость PCM (%)"},
    {"Path: %s", "Путь: %s"},
    {"Path: ", "Путь: "},
    {"Play", "Играть"},
    {"Quit ZTPP", "Выйти из ZTPP"},
    {"Quit", "Выход"},
    {"Select a ROM to launch  ·  drag & drop or Browse to add one", "Выберите ROM, перетащите файл в окно или нажмите «Обзор…»"},
    {"Size", "Размер"},
    {"Sound hardware", "Звуковой чип"},
    {"Sound", "Звук"},
    {"Status", "Статус"},
    {"The file does not look like a Sega Mega Drive / Genesis ROM.", "Файл не похож на ROM Sega Mega Drive / Genesis."},
    {"Title: %s    Serial: %s", "Игра: %s    Код: %s"},
    {"Title: ", "Игра: "},
    {"    Serial: ", "    Код: "},
    {"Voice", "Голос"},
    {"Volume", "Громкость"},
    {"Volume (%)", "Громкость (%)"},
    {"ZTPP v%s — Select a ROM", "ZTPP v%s — Выбор ROM"},
    {"Zero Tolerance — CPP Port  v%s", "Zero Tolerance — Порт на C++  v%s"},
    {"%.1f MB", "%.1f МБ"},
    {"_Cancel", "_Отмена"},
    {"_Open", "_Открыть"},
    {"ZTPP v%hs — Select a ROM", "ZTPP v%hs — Выбор ROM"},
    {"ENABLE LEVEL HACK FIRST (H)", "СНАЧАЛА ВКЛЮЧИТЕ ХАК УРОВНЕЙ (H)"},
    {"H TO TOGGLE", "КЛАВИША H"},
    {"NO ZERO TOLERANCE ROMS FOUND", "ROM ZERO TOLERANCE НЕ НАЙДЕНЫ"},
    {"OR DRAG & DROP A ROM FILE INTO THIS WINDOW", "ИЛИ ПЕРЕТАЩИТЕ ФАЙЛ ROM В ЭТО ОКНО"},
    {"PATH: ", "ПУТЬ: "},
    {"PUT A ROM (.GEN/.BIN/.MD) NEXT TO THE ZTPP BINARY", "ПОЛОЖИТЕ ROM (.GEN/.BIN/.MD) РЯДОМ С ZTPP"},
    {"SELECT A ROM TO LAUNCH", "ВЫБЕРИТЕ ROM ДЛЯ ЗАПУСКА"},
    {"TITLE: %s   SERIAL: %s", "ИГРА: %s   КОД: %s"},
    {"UNSUPPORTED ROM", "ROM НЕ ПОДДЕРЖИВАЕТСЯ"},
    {"UP/DOWN: SELECT   ENTER: LAUNCH   ESC: QUIT   DRAG & DROP: ADD ROM", "ВВЕРХ/ВНИЗ: ВЫБОР   ENTER: ЗАПУСК   ESC: ВЫХОД   ПЕРЕТАЩИТЕ ROM В ОКНО"},
    {"ZERO TOLERANCE PORT", "ПОРТ ZERO TOLERANCE"},
    {"[ ] LEVEL HACK", "[ ] ХАК УРОВНЕЙ"},
    {"[X] LEVEL HACK", "[X] ХАК УРОВНЕЙ"},
    {"ztpp v%s - select ROM", "ztpp v%s - Выбор ROM"},
    {"-   VOLUME  %.0f%%   +", "-  ГРОМКОСТЬ %.0f%%  +"},
    {"<   PCM VOLUME  %.0f%%   >", "< ГРОМКОСТЬ PCM %.0f%% >"},
    {"[D] DUAL YM2612", "[D] ДВА YM2612"},
    {"[D] ORIGINAL YM2612", "[D] ОДИН YM2612"},
    {"[M] MUSIC OFF", "[M] МУЗЫКА ВЫКЛ"},
    {"[M] MUSIC ON", "[M] МУЗЫКА ВКЛ"},
    {"[P] PCM MUSIC OFF", "[P] МУЗЫКА PCM ВЫКЛ"},
    {"[P] PCM MUSIC ON", "[P] МУЗЫКА PCM ВКЛ"},
    {"[S] SOUND OFF", "[S] ЗВУК ВЫКЛ"},
    {"[S] SOUND ON", "[S] ЗВУК ВКЛ"},
    {"[V] VOICE OFF", "[V] ГОЛОС ВЫКЛ"},
    {"[V] VOICE ON", "[V] ГОЛОС ВКЛ"},
};

auto iniPath() { return std::filesystem::path(dataRoot()) / "ztpp_launcher.ini"; }

bool update(const std::string& key, const std::string& value) {
    std::vector<std::string> lines;
    const auto path = iniPath();
    std::ifstream input(path);
    for (std::string line; std::getline(input, line); )
        if (line.rfind(key, 0) != 0) lines.push_back(line);
    if (input.bad()) return false;
    input.close();
    std::ofstream output(path);
    for (const auto& line : lines) output << line << '\n';
    output << key << value << '\n';
    output.close();
    return bool(output);
}
}

bool russian() { return ru; }

const char* tr(const char* english) {
    if (ru) {
        const std::string_view key(english);
        for (const auto& phrase : phrases)
            if (phrase.english == key) return phrase.russian;
    }
    return english;
}

void load() {
    ru = false;
    std::ifstream input(iniPath());
    for (std::string line; std::getline(input, line); )
        if (line.rfind("language=", 0) == 0) ru = line == "language=ru" || line == "language=ru\r";
}

bool toggle() {
    ru = !ru;
    return update("language=", ru ? "ru" : "en");
}

bool rememberRom(const std::string& path) {
    return update("last_rom=", path);
}
} // namespace uiLang
