#include "profile.hpp"
#include <fstream>

namespace fs = std::filesystem;

fs::path profileDirectory(const RomIdentity& id) {
    const auto root = dataRoot();
    const auto dir = (root == "." ? fs::path{} : fs::path(root)) / "profiles";
    if (id.isHack() || id.translated()) return dir / "hacks" / id.digest;
    return dir / buildKey(id.build);
}

// Listing ROMs and editing launcher drafts must never grant consent.
bool knownLevelHack(const RomIdentity& id) {
    if (!id.isHack()) return false;
    std::ifstream input(profileDirectory(id) / "level_hack.ok");
    std::string digest;
    return std::getline(input, digest) && digest == id.digest;
}

bool rememberLevelHack(const RomIdentity& id) {
    if (!id.isHack()) return false;
    std::ofstream output(profileDirectory(id) / "level_hack.ok");
    output << id.digest << '\n';
    output.close();
    return bool(output);
}

bool initProfile(const RomIdentity& id) {
    if (!id.supported()) return false;
    std::error_code ec;
    const std::string dir = profileDirectory(id).string();
    fs::create_directories(dir, ec);
    if (ec) {
        std::fprintf(stderr, "profile: cannot create %s (%s)\n", dir.c_str(), ec.message().c_str());
        return false;
    }
    profileDirRef() = dir;
    if (id.kind == RomKind::Original && id.build == Build::ZT) {                                    // миграция старых файлов релиза из корня
        const char* files[] = { "ztpp_settings.ini", "ztpp_quick.sav",
                                "ztpp_save1.sav", "ztpp_save2.sav", "ztpp_save3.sav",
                                "ztpp_save4.sav", "ztpp_save5.sav" };
        for (const char* f : files) {
            fs::path src = f, dst = fs::path(dir) / f;
            if (fs::exists(src, ec) && !fs::exists(dst, ec)) {
                fs::copy_file(src, dst, ec);
                if (!ec) std::printf("profile: migrated %s -> %s\n", f, dst.string().c_str());
            }
        }
    }
    std::printf("profile: %s\n", dir.c_str());
    return true;
}
