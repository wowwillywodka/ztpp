#include "custom_view.hpp"
#include "profile.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace custom {
const Page pages[] = {
    {"Camera", "Камера"},
    {"Geometry", "Геометрия"},
    {"Environment", "Окружение"},
    {"Shading", "Шейдинг"},
    {"HUD", "Интерфейс"},
    {"Presets", "Пресеты"},
};
const Field fields[] = {
#define FIELD(page,key,initial,lo,hi,step,en,ru,values,translated) \
    {page,#key,&Settings::key,lo,hi,step,en,ru,values,translated},
#include "custom_fields.inc"
#undef FIELD
};

// Preserve the numeric IDs already used in settings and Space Lab profiles.
constexpr std::array<int,8> shadeModes={0,1,2,3,4,9,10,originalSmooth};
int shadeIndex(int mode) {
    const auto it=std::find(shadeModes.begin(),shadeModes.end(),mode);
    return it==shadeModes.end() ? int(shadeModes.size())-1 : int(it-shadeModes.begin());
}

namespace {
Settings shared;
struct Texture {
    std::string path;
    std::array<unsigned char,128*128*3> rgb{};
    bool load(const std::string& file) {
        std::ifstream input(std::filesystem::u8path(file),std::ios::binary);
        std::string header;
        if (!std::getline(input,header) || header != "P6" ||
            !std::getline(input,header) || header != "128 128" ||
            !std::getline(input,header) || header != "255" ||
            !input.read(reinterpret_cast<char*>(rgb.data()),rgb.size())) return false;
        path = file;
        return true;
    }
};
using Textures=std::array<Texture,2>;
Textures textures;

void save(std::ostream& out,const std::string& prefix,const Settings& settings) {
    for (const auto& field : fields) {
        const double value = settings.*field.member;
        out << prefix << field.key << '=' << (field.color() ? std::to_string(int(value)) : std::to_string(value)) << '\n';
    }
}
bool assign(Settings& s,const std::string& name,const std::string& text) {
    for (const auto& f : fields) if (name == f.key) {
        char* end = nullptr;
        double v = std::strtod(text.c_str(),&end);
        if (end == text.c_str() || *end || !std::isfinite(v)) return false;
        v = std::clamp(v,f.minimum,f.maximum);
        if (f.step >= 1) v = std::round(v);
        if (name == "width" && v) v = std::max(128.,v);
        if (name == "height" && v) v = std::max(64.,v);
        if (name=="shade_mode") v=shadeModes[shadeIndex(int(v))];
        s.*f.member = v;
        return true;
    }
    return false;
}
}

Settings& current() { return shared; }
void reset() { shared = {}; for(auto& t : textures) t.path.clear(); }
void write(std::ostream& out) {
    save(out,"custom.",shared);
    for (int i=0;i<2;++i) if (!textures[i].path.empty())
        out << (i ? "custom.floor_image=" : "custom.ceiling_image=") << textures[i].path << '\n';
}
namespace {
bool parse(Settings& target,Textures* images,const std::string& key,const std::string& value) {
    if (key.rfind("custom.",0)) return false;
    auto name = key.substr(7);
    if (name=="floor_image" || name=="ceiling_image")
        return !images || (*images)[name=="floor_image"].load(value);
    // Validate old atmosphere slots without applying them to the shared view.
    const auto pos=name.find('.');
    const bool legacy=pos!=std::string::npos;
    if (legacy) {
        if (!pos || pos>2 || name.find_first_not_of("0123456789")!=pos ||
            std::atoi(name.c_str())>=20) return false;
        name.erase(0,pos+1);
    }
    if (name=="separate" || name=="original_atmosphere" || name=="muzzle_light" ||
        name=="explosion_light" || name=="fog_motion" || name=="shade_start" ||
        name=="shade_end" || name=="shade_strength" || name=="wall_band_width" ||
        name.rfind("gouraud_",0)==0 || name.rfind("material",0)==0) return true;
    if (!legacy) return assign(target,name,value);
    Settings ignored;
    return assign(ignored,name,value);
}
bool readFile(const std::filesystem::path& path,Settings& target,Textures* images) {
    std::ifstream input(path);
    if (!input) return false;
    target={};
    bool any = false;
    for (std::string line; std::getline(input,line); ) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (line.empty() || line[0]=='#') continue;
        auto i=line.find('=');
        if (i==std::string::npos || !parse(target,images,line.substr(0,i),line.substr(i+1))) return false;
        any = true;
    }
    return any && input.eof();
}
std::filesystem::path presetPath(int slot) {
    return std::filesystem::u8path(profilePath("view_presets"))/("preset"+std::to_string(slot)+".ini");
}

bool applyFile(const std::filesystem::path& path) {
    // A broken file or missing texture must not partially replace the live view.
    Settings next;
    Textures images;
    if (!readFile(path,next,&images)) return false;
    shared=next;
    textures=std::move(images);
    return true;
}
} // namespace

bool read(const std::string& key,const std::string& value) {
    return parse(shared,&textures,key,value);
}
bool importProfile(const std::string& path) {
    return applyFile(std::filesystem::u8path(path));
}

PresetState inspectPreset(int slot,Settings& preview) {
    if (slot<1 || slot>presetCount) return PresetState::Invalid;
    const auto path=presetPath(slot);
    std::error_code ec;
    if (!std::filesystem::exists(path,ec) && !ec) return PresetState::Empty;
    return readFile(path,preview,nullptr) ? PresetState::Saved : PresetState::Invalid;
}
bool savePreset(int slot,bool overwrite) {
    if (slot<1 || slot>presetCount) return false;
    const auto path=presetPath(slot);
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(),ec);
    if (ec || (!overwrite && std::filesystem::exists(path,ec)) || ec) return false;
    auto temp=path;
    temp+=".tmp";
    std::ofstream out(temp);
    if (!out) return false;
    write(out);
    out.close();
    if (out) std::filesystem::rename(temp,path,ec);
    if (out && !ec) return true;
    std::filesystem::remove(temp,ec);
    return false;
}
bool loadPreset(int slot) {
    return slot>=1 && slot<=presetCount && applyFile(presetPath(slot));
}
bool deletePreset(int slot) {
    std::error_code ec;
    return slot>=1 && slot<=presetCount && std::filesystem::remove(presetPath(slot),ec);
}

uint32_t texturePixel(bool floor,int u,int v) {
    const auto& t = textures[floor];
    if (t.path.empty()) return 0;
    const auto* c = t.rgb.data()+((v&127)*128+(u&127))*3;
    return 0xff000000u | (c[0]<<16) | (c[1]<<8) | c[2];
}
void adjust(const Field& f,int dir) {
    double& v = current().*f.member;
    if (f.member==&Settings::shade_mode) {
        const int count=int(shadeModes.size());
        v=shadeModes[(shadeIndex(int(v))+(dir>0 ? 1 : -1)+count)%count];
    } else if (*f.choices || (f.maximum==1 && f.step==1)) {
        v += dir>0 ? 1 : -1;
        if (v>f.maximum) v=f.minimum;
        if (v<f.minimum) v=f.maximum;
    } else {
        v=std::clamp(v+dir*f.step,f.minimum,f.maximum);
        int minimum = f.member==&Settings::width ? 128 : f.member==&Settings::height ? 64 : 0;
        if (minimum && v<minimum) v=dir>0 ? minimum : 0;
    }
}
} // namespace custom
