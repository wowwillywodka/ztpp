#pragma once
// Original builds retain profiles/zt and profiles/ztu. Only level hacks use
// profiles/hacks/<SHA-256>. Launcher preferences stay outside game profiles.
#include "rom_identity.hpp"   // Build/buildKey
#include <filesystem>
#include <string>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#ifdef __APPLE__
#include <mach-o/dyld.h>   // _NSGetExecutablePath (детект запуска из .app-бандла)
#endif

// ⭐КАТАЛОГ ДАННЫХ (настройки/сейвы/лаунчер-ini). Портативный режим = cwd (как раньше: бинарь+данные рядом).
// macOS .app-БАНДЛ: внутрь бандла писать нельзя (и cwd у .app = "/") → стандарт опенсорса:
// ~/Library/Application Support/ztpp. Детект — путь исполняемого содержит ".app/Contents/MacOS".
inline std::string dataRoot() {
    static std::string r;
    if (!r.empty()) return r;
    r = ".";
#ifdef __APPLE__
    char exe[4096]; uint32_t n = sizeof exe;
    if (_NSGetExecutablePath(exe, &n) == 0 && std::strstr(exe, ".app/Contents/MacOS")) {
        if (const char* home = std::getenv("HOME")) {
            std::string d = std::string(home) + "/Library/Application Support/ztpp";
            std::error_code ec; std::filesystem::create_directories(d, ec);
            if (!ec) { r = d; std::printf("data: app bundle -> %s\n", r.c_str()); }
        }
    }
#endif
    return r;
}

inline std::string& profileDirRef() { static std::string d; return d; }   // пусто = профиль не инициализирован

// Путь файла данных в активном профиле; до initProfile — прежнее поведение (корень).
inline std::string profilePath(const std::string& name) {
    const std::string& d = profileDirRef();
    if (!d.empty()) return d + "/" + name;
    const std::string root = dataRoot();
    return root == "." ? name : root + "/" + name;   // до initProfile: dataRoot (бандл) или cwd (портативно)
}

std::filesystem::path profileDirectory(const RomIdentity& id);
bool initProfile(const RomIdentity& id);
bool knownLevelHack(const RomIdentity& id);
bool rememberLevelHack(const RomIdentity& id);
