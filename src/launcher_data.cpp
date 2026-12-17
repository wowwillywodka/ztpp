#include "launcher_data.hpp"
#include "profile.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace launcher {
const char* riskWarning() {
    if (uiLang::russian())
        return "Это изменённый ROM Zero Tolerance. Некоторые уровни могут быть непроходимы, возможны сбои. "
               "Вы запускаете игру на свой риск. Выбор запомнится только для этого ROM.";
    return
    "This is a modified Zero Tolerance ROM. Some levels may be unplayable or cause crashes. "
    "Play at your own risk. This choice will be remembered for this ROM only.";
}

const char* buildLabel(const Entry& e) {
    if (e.isHack() && e.translated()) return uiLang::russian() ? "ZT: ХАК УРОВНЕЙ (RU)" : "ZT LEVEL HACK (RU)";
    switch (e.translation) {
        case ZtTranslation::SeregaZ: return uiLang::russian() ? "ZT RU - SeregaZ (озвучка)" : "ZT RU - SeregaZ (Russian voice)";
        case ZtTranslation::Pirate: return "ZT RU - Pirate";
        case ZtTranslation::NewGame: return "ZT RU - SergeyK (NewGame)";
        case ZtTranslation::SergeyKPirate: return "ZT RU - SergeyK & Pirate";
        default: break;
    }
    if (e.isHack()) return uiLang::tr("ZT LEVEL HACK");
    if (!e.supported() && usesZtGameplay(e.build)) return uiLang::tr("UNRECOGNIZED ROM");
    switch (e.build) {
        case Build::ZT:        return uiLang::tr("ZERO TOLERANCE (RELEASE)");
        case Build::ZTU:       return uiLang::tr("ZT UNDERGROUND V1.5");
        case Build::ZT_German: return uiLang::tr("ZERO TOLERANCE (GERMAN)");
        case Build::BZT_June:  return uiLang::tr("BEYOND ZT PROTO 1995-06-23");
        case Build::BZT_July:  return uiLang::tr("BEYOND ZT PROTO 1995-07-14");
        default:               return uiLang::tr("UNKNOWN MEGA DRIVE ROM");
    }
}
TextTone buildTextTone(const Entry& e) {
    if (e.isHack()) return TextTone::Yellow;
    return e.supported() ? TextTone::Green : TextTone::Default;
}
const char* buildStatus(const Entry& e) {
    if (e.isHack()) return e.remembered ? uiLang::tr("APPROVED") : uiLang::tr("UNVERIFIED");
    return e.supported() ? uiLang::tr("SUPPORTED") : uiLang::tr("UNSUPPORTED");
}

bool probeRom(const std::string& path, Entry& out, bool keepUnknown) {
    std::error_code ec;
    auto size = std::filesystem::file_size(path, ec);
    if (ec || size < 0x20000 || size > 0x800000) return false;
    Rom rom;
    if (!rom.load(path) || rom.size() != size) return false;
    const auto* hdr = rom.data.data();
    const auto n = rom.size();
    if (std::string_view(reinterpret_cast<const char*>(hdr + 0x100), 16).find("SEGA") == std::string_view::npos)
        return false;
    out = Entry{identifyRom(rom)};
    if (out.build == Build::Unknown && !keepUnknown) return false;
    out.path = path;
    out.file = std::filesystem::path(path).filename().string();
    out.size = n;
    out.remembered = knownLevelHack(out);
    auto ascii = [&](size_t off, size_t len) {
        std::string s;
        for (size_t i = off; i < off + len && i < n; ++i) {
            char c = (char)hdr[i];
            s += (c >= 0x20 && c < 0x7F) ? c : ' ';
        }
        while (!s.empty() && s.back() == ' ') s.pop_back();          // хвостовые пробелы
        std::string t; bool sp = false;                              // схлопнуть повторные пробелы
        for (char c : s) { if (c == ' ') { if (!sp) t += c; sp = true; } else { t += c; sp = false; } }
        while (!t.empty() && t.front() == ' ') t.erase(t.begin());
        return t;
    };
    out.title  = ascii(0x150, 0x30);                       // overseas-название
    if (out.title.empty()) out.title = ascii(0x120, 0x30); // fallback: domestic
    out.serial = ascii(0x180, 0x0E);
    return true;
}

// ---- Скан каталога рядом с исполняемым файлом ----
// ROM для релиза кладётся рядом с ztpp. Не обходим cwd и его родителей: при запуске
// из build/ это легко захватывает личные ROM'ы и посторонние файлы из дерева проекта.
static std::vector<Entry> scanRoms() {
    namespace fs = std::filesystem;
    std::vector<fs::path> dirs;
    std::error_code ec;
    if (char* bp = SDL_GetBasePath()) {
        fs::path base(bp); SDL_free(bp);
        dirs.push_back(base);
        // .app-бандл: SDL_GetBasePath = …/ztpp.app/Contents/MacOS → ROM лежит рядом с .app.
        if (base.string().find(".app/Contents/MacOS") != std::string::npos)
            dirs.push_back(base.parent_path().parent_path().parent_path());
    } else {
        // SDL_GetBasePath почти всегда доступен; fallback оставляет портативную
        // сборку рабочей, но всё равно не поднимается в родительские каталоги.
        fs::path cwd = fs::current_path(ec);
        if (!ec) dirs.push_back(cwd);
    }

    const auto baseDirs = dirs;
    for (const auto& base : baseDirs) {
        dirs.push_back(base / "hacks");
        dirs.push_back(base / "hacks" / "zt");
        dirs.push_back(base / "zt_rus_roms");
    }
    std::vector<Entry> out;
    std::vector<std::string> seenDirs, seenFiles;
    for (const fs::path& d : dirs) {
        std::string dkey = fs::weakly_canonical(d, ec).string();
        if (ec || dkey.empty()) continue;
        if (std::find(seenDirs.begin(), seenDirs.end(), dkey) != seenDirs.end()) continue;
        seenDirs.push_back(dkey);
        for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            std::string ext = it->path().extension().string();
            for (char& c : ext) c = (char)std::tolower((unsigned char)c);
            if (ext != ".gen" && ext != ".bin" && ext != ".md") continue;   // .smd (чересстрочный) Rom::load не умеет
            std::string fkey = fs::weakly_canonical(it->path(), ec).string();
            if (ec || std::find(seenFiles.begin(), seenFiles.end(), fkey) != seenFiles.end()) continue;
            Entry e;
            if (probeRom(it->path().string(), e, /*keepUnknown=*/false)) {
                seenFiles.push_back(fkey);
                out.push_back(e);
            }
        }
        ec.clear();
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
        if (a.supported() != b.supported()) return a.supported();
        if (a.isHack() != b.isHack()) return !a.isHack();
        if (a.translated() != b.translated()) return !a.translated();
        return a.file < b.file;
    });
    return out;
}

// ---- Память последнего выбора (свой файл: см. шапку launcher.hpp) ----
constexpr const char* LAUNCHER_INI = "ztpp_launcher.ini";
static std::filesystem::path launcherIniPath() { return std::filesystem::path(dataRoot()) / LAUNCHER_INI; }
static std::string loadLastRom() {
    std::ifstream f(launcherIniPath());
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("last_rom=", 0) == 0) return line.substr(9);
    return "";
}
void saveLastRom(const std::string& p) {
    uiLang::rememberRom(p);
}

// ---- Общая инициализация состояния (нативное окно, SDL-фолбэк, headless-дамп) ----
State makeState(const std::string& preselect) {
    State st;
    st.entries = scanRoms();
    // Приоритет предвыбора: last_rom из ini -> preselect (дефолт findRom) -> первый поддерживаемый
    namespace fs = std::filesystem;
    std::error_code ec;
    auto indexOf = [&](const std::string& p) -> int {
        if (p.empty()) return -1;
        std::string key = fs::weakly_canonical(p, ec).string();
        for (int i = 0; i < (int)st.entries.size(); ++i)
            if (fs::weakly_canonical(st.entries[i].path, ec).string() == key) return i;
        return -1;
    };
    const auto last = loadLastRom();
    int pre = indexOf(last);
    if (pre < 0 && !last.empty()) {
        Entry previous;
        if (probeRom(last, previous, false) && previous.supported()) {
            st.entries.push_back(previous);
            pre = int(st.entries.size()) - 1;
        }
    }
    if (pre < 0) pre = indexOf(preselect);
    if (pre < 0)
        for (int i = 0; i < (int)st.entries.size(); ++i)
            if (st.entries[i].supported()) { pre = i; break; }
    std::printf("launcher: found %d ROM(s)\n", (int)st.entries.size());
    for (const Entry& e : st.entries)
        std::printf("  [%s] %s - %s\n", buildStatus(e), e.file.c_str(), buildLabel(e));
    st.sel = pre < 0 ? 0 : pre;
    if (st.sel >= VIS_ROWS) st.scroll = st.sel - VIS_ROWS + 1;
    return st;
}

void clampScroll(State& st) {
    int n = (int)st.entries.size();
    if (st.sel < 0) st.sel = 0;
    if (st.sel >= n) st.sel = n ? n - 1 : 0;
    if (st.sel < st.scroll) st.scroll = st.sel;
    if (st.sel >= st.scroll + VIS_ROWS) st.scroll = st.sel - VIS_ROWS + 1;
    if (st.scroll < 0) st.scroll = 0;
}

// Keep approval tied to the bytes displayed in the launcher, even if a file
// is replaced between selecting it and loading the game.
LaunchChoice selectedRom(const State& st, const std::string& path) {
    for (const auto& e : st.entries)
        if (e.path == path && e.supported()) return {path, e.digest};
    return {};
}

void addDropped(State& st, const char* path) {
    Entry e;
    if (!probeRom(path, e, /*keepUnknown=*/true)) {
        st.msg = uiLang::tr("NOT A MEGA DRIVE ROM");
        st.msgTimer = 180;
        return;
    }
    namespace fs = std::filesystem;
    std::error_code ec;
    std::string key = fs::weakly_canonical(path, ec).string();
    for (int i = 0; i < (int)st.entries.size(); ++i)
        if (fs::weakly_canonical(st.entries[i].path, ec).string() == key) { st.sel = i; clampScroll(st); return; }
    st.entries.insert(st.entries.begin(), e);
    st.sel = 0; st.scroll = 0;
}
} // namespace launcher
