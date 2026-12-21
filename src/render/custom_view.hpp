#pragma once

#include <iosfwd>
#include <string>
#include <cstdint>

namespace custom {
inline constexpr int originalSmooth = 11;
struct Settings {
#define FIELD(page,key,initial,...) double key = initial;
#include "custom_fields.inc"
#undef FIELD
};
struct Field {
    int page;
    const char* key;
    double Settings::*member;
    double minimum, maximum, step;
    const char *label, *russian, *choices, *ruChoices;
    bool color() const { return maximum == 0xffffff; }
};
struct Page { const char *label, *russian; };
inline constexpr int presetsPage=5, presetCount=8;
extern const Page pages[presetsPage+1];
enum class PresetState { Empty, Saved, Invalid };
PresetState inspectPreset(int slot,Settings& preview);
bool savePreset(int slot,bool overwrite);
bool loadPreset(int slot);
bool deletePreset(int slot);
int shadeIndex(int mode);
inline constexpr int fieldCount = 0
#define FIELD(...) + 1
#include "custom_fields.inc"
#undef FIELD
;
extern const Field fields[fieldCount];

Settings& current();
void write(std::ostream& stream);
bool read(const std::string& key,const std::string& value);
bool importProfile(const std::string& path);
void reset();
void adjust(const Field& field,int direction);
uint32_t texturePixel(bool floor,int u,int v);
} // namespace custom
