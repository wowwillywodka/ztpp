#pragma once
#include "gamedata.hpp"

enum class RomKind { Unsupported, Original, Translation, LevelHack };
enum class ZtTranslation { None, Pirate, NewGame, SergeyKPirate, SeregaZ };

struct RomIdentity {
    Build build = Build::Unknown;
    RomKind kind = RomKind::Unsupported;
    std::string digest;
    ZtTranslation translation = ZtTranslation::None;

    bool supported() const { return kind != RomKind::Unsupported; }
    bool isHack() const { return kind == RomKind::LevelHack; }
    bool translated() const { return translation != ZtTranslation::None; }
};

RomIdentity identifyRom(const Rom& rom);
