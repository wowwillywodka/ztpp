#pragma once
// Shared ROM selection model for Cocoa, GTK, Win32 and SDL.
#include <SDL.h>
#include "audio_settings.hpp"
#include "language.hpp"
#include <string>
#include <vector>

namespace launcher {

struct Entry : RomIdentity {
    Entry() = default;
    explicit Entry(const RomIdentity& identity) : RomIdentity(identity) {}
    std::string path;      // полный путь к файлу
    std::string file;      // имя файла (для списка)
    std::string title;     // overseas-название из заголовка ROM (0x150)
    std::string serial;    // серийник (0x180, 14 символов)
    size_t size = 0;
    bool remembered = false;
    bool needsConsent() const { return isHack() && !remembered; }
    bool canPlay(bool checked) const { return supported() && (!needsConsent() || checked); }
};

struct LaunchChoice {
    std::string path, digest;
};

const char* riskWarning();

enum class TextTone { Default, Green, Yellow, Red };
const char* buildLabel(const Entry& e);
TextTone buildTextTone(const Entry& e);
const char* buildStatus(const Entry& e);
bool probeRom(const std::string& path, Entry& out, bool keepUnknown);
void saveLastRom(const std::string& path);

struct State {
    std::vector<Entry> entries;
    int sel = 0, scroll = 0;
    std::string checkedHash;
    std::string msg;           // мигающее сообщение SDL-фолбэка (ENTER на неподдерживаемом билде)
    int msgTimer = 0;
};

// Число видимых строк в SDL-списке (нужно и makeState/clampScroll для инициализации scroll).
inline constexpr int VIS_ROWS = 9;

State makeState(const std::string& preselect);
void clampScroll(State& st);
LaunchChoice selectedRom(const State& st, const std::string& path);
void addDropped(State& st, const char* path);

// ---- Точка входа: выбор реализации окна выбора ROM по платформе ----
// (реализации: runSdl + dispatcher run в launcher.hpp; runNative в launcher_{osx.mm/win.cpp/gtk.cpp})
//   macOS  → launcher_osx.mm (Cocoa)        — __APPLE__
//   Windows→ launcher_win.cpp (Win32)       — _WIN32
//   Linux  → launcher_gtk.cpp (GTK3)        — ZTPP_GTK_LAUNCHER (CMake ставит, если найден gtk+-3.0)
//   иначе  → SDL-фолбэк runSdl
#if !defined(ZTPP_NO_SDL) && (defined(__APPLE__) || defined(_WIN32) || defined(ZTPP_GTK_LAUNCHER))
#  define ZTPP_HAS_NATIVE_LAUNCHER 1
#endif

#ifdef ZTPP_HAS_NATIVE_LAUNCHER
LaunchChoice runNative(const std::string& preselect, AudioProfiles& audio);   // определяется в платформенном файле
#endif

} // namespace launcher
