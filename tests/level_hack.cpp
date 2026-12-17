#undef NDEBUG
#include "launcher_data.hpp"
#include "profile.hpp"
#include <fstream>
#include <cassert>

int main(int argc, char** argv) {
    assert(argc == 5);
    // Runs in the Python test's isolated directory.
    uiLang::load();
    assert(!uiLang::russian());
    launcher::saveLastRom(argv[1]);
    assert(uiLang::toggle());
    launcher::saveLastRom(argv[1]);
    uiLang::load();
    assert(uiLang::russian() && std::string(uiLang::tr("Play")) == "Играть");
    assert(uiLang::toggle());
    std::ifstream prefs("ztpp_launcher.ini");
    std::string line;
    assert(std::getline(prefs, line) && line == std::string("last_rom=") + argv[1]);
    assert(std::getline(prefs, line) && line == "language=en");
    launcher::Entry original, first, second, copy;
    assert(launcher::probeRom(argv[1], original, false));
    assert(original.kind == RomKind::Original && original.canPlay(false));
    assert(profileDirectory(original).generic_string() == "profiles/zt");
    assert(launcher::probeRom("first.bin", first, false));
    assert(launcher::probeRom("second.bin", second, false));
    assert(first.isHack() && second.isHack() && first.digest == argv[2] && second.digest == argv[3]);
    assert(first.needsConsent() && !first.canPlay(false) && first.canPlay(true));
    assert(!knownLevelHack(first) && !knownLevelHack(second));
    assert(profileDirectory(first).generic_string() == "profiles/hacks/" + first.digest);

    // Launcher drafts are separate even before either hack has a profile.
    launcher::AudioProfiles drafts;
    assert(drafts.get(original).volume == 0.39);
    assert(drafts.get(first).volume == 0.7);
    drafts.get(first).volume = 0.24;
    assert(drafts.get(second).volume == 0.7);
    assert(!std::filesystem::exists(profileDirectory(first)));
    assert(initProfile(first));
    assert(!knownLevelHack(first));
    assert(!std::filesystem::exists(profilePath("ztpp_quick.sav")));
    assert(!std::filesystem::exists(profilePath("ztpp_settings.ini")));
    assert(rememberLevelHack(first));

    assert(launcher::probeRom("renamed.bin", copy, false));
    assert(copy.remembered && copy.canPlay(false) && copy.digest == first.digest);
    assert(drafts.get(copy).volume == 0.24);
    assert(!knownLevelHack(second) && !second.canPlay(false));
    assert(!knownLevelHack(original));

    launcher::Entry invalid;
    assert(launcher::probeRom("broken.bin", invalid, true));
    assert(!invalid.canPlay(true) && !invalid.canPlay(false));
    if (std::string(argv[4]) != "-") {
        launcher::Entry underground;
        assert(launcher::probeRom(argv[4], underground, false));
        assert(underground.kind == RomKind::Original && underground.canPlay(false));
        assert(profileDirectory(underground).generic_string() == "profiles/ztu");
        assert(launcher::probeRom("modified-ztu.bin", invalid, true));
        assert(!invalid.canPlay(true));
    }
}
