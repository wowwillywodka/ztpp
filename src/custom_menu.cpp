#include "ui.hpp"
#include "language.hpp"
#include "custom_view.hpp"
#include <iterator>

namespace menu::editor {
namespace {
using namespace custom;
int section=0, selected=0;
enum PresetRow { Slot=1, Store, Load, Remove, DefaultView, Back };
int slot=1, confirm=0;
PresetState state=PresetState::Empty;
Settings preview;
std::string feedback;
void cancelAction() { confirm=0; feedback.clear(); }
void inspect() { state=inspectPreset(slot,preview); }
MenuAction presetAction(int d) {
    const bool ru=uiLang::russian();
    if (selected==Slot) {
        slot=(slot-1+(d<0 ? -1 : 1)+presetCount)%presetCount+1;
        cancelAction();
        inspect();
        return MA_NONE;
    }
    if (d) return MA_NONE;
    if (selected==Back) return MA_CUSTOM_BACK;
    if (selected==DefaultView) {
        custom::reset();
        feedback=ru?"Стандартный пресет применён":"Default preset applied";
        return MA_NONE;
    }
    const bool occupied=state!=PresetState::Empty;
    if (selected!=Store && !occupied) {
        feedback=ru?"Слот пуст":"Empty slot";
        return MA_NONE;
    }
    if (occupied && (selected==Store || selected==Remove) && confirm!=selected) {
        confirm=selected;
        feedback=ru?"Нажмите ещё раз для подтверждения":"Activate again to confirm";
        return MA_NONE;
    }
    confirm=0;
    if (selected==Store) {
        const bool ok=savePreset(slot,occupied);
        feedback=ok ? (ru?"Пресет сохранён":"Preset saved") : (ru?"Ошибка записи":"Save failed");
    } else if (selected==Load) {
        const bool ok=loadPreset(slot);
        feedback=ok ? (ru?"Пресет применён":"Preset applied") : (ru?"Ошибка загрузки":"Load failed");
    } else if (selected==Remove) {
        const bool ok=deletePreset(slot);
        feedback=ok ? (ru?"Пресет удалён":"Preset deleted") : (ru?"Ошибка удаления":"Delete failed");
    }
    inspect();
    return MA_NONE;
}
constexpr int width=344, first=54, spacing=26;
// Leave both corners visible while positioning the radar.
int panelLeft() { return section==4 ? (FBW-width)/2 : 10; }
bool visible(const Field& f) {
    if (f.page!=section) return false;
    if (section!=3 || f.member==&Settings::shade_mode) return true;
    const bool rom=f.member==&Settings::rom_smoothness || f.member==&Settings::rom_range ||
                   f.member==&Settings::rom_dither;
    return (current().shade_mode==originalSmooth)==rom;
}
const Field* rowField(int row) {
    for (const auto& f:fields) if (visible(f) && --row==0) return &f;
    return nullptr;
}
int rows() {
    if (section==presetsPage) return Back+1;
    return 4+int(std::count_if(std::begin(fields),std::end(fields),
        visible));
}
int rowSpacing(int row) {
    const int controls=rows()-4;
    return row>0 && row<=controls ? std::min(spacing,(272-first)/controls) : spacing;
}
int actionsTop() { return first+std::min(218,(rows()-4)*spacing)+20; }
int yFor(int row) {
    if (!row) return 16;
    if (section==presetsPage) return row==Slot ? first : 156+(row-Store)*spacing;
    if (row>=rows()-3) return actionsTop()+(row-rows()+3)*spacing;
    return first+(row-1)*rowSpacing(row);
}
std::string displayValue(const Field& f,const Settings& values) {
    double v = values.*f.member;
    if (f.member==&Settings::shade_mode) v=shadeIndex(int(v));
    const bool ru = uiLang::russian();
    if (*f.choices) {
        std::string labels=ru?f.ruChoices:f.choices;
        for (int i=0;i<int(v-f.minimum);++i) labels.erase(0,labels.find(',')+1);
        return labels.substr(0,labels.find(','));
    }
    if (f.step==1 && f.maximum==1) return uiLang::tr(v ? "ON" : "OFF");
    if (!v && (f.member==&Settings::width || f.member==&Settings::height)) return ru?"АВТО":"AUTO";
    char buf[48];
    if (f.member==&Settings::rom_smoothness || f.member==&Settings::rom_range ||
        f.member==&Settings::rom_dither || f.member==&Settings::radar_size ||
        f.member==&Settings::radar_transparency) return std::to_string(int(v))+"%";
    if (f.step>=1) std::snprintf(buf,sizeof buf,"%d",int(v));
    else std::snprintf(buf,sizeof buf,"%.2f",v);
    return buf;
}
}
void open() {
    selected=0;
    cancelAction();
    if (section==presetsPage) inspect();
}
void page(int d) {
    section=(section+d+int(std::size(pages)))%int(std::size(pages));
    open();
}
void move(int d) { cancelAction(); selected=(selected+d+rows())%rows(); }
MenuAction change(int d,int multiplier) {
    if (!selected) { page(d<0?-1:1); return MA_NONE; }
    if (section==presetsPage) return presetAction(d);
    if (auto f=rowField(selected)) {
        adjust(*f,(d?d:1)*multiplier);
    } else if (!d && selected==rows()-3) {
        Settings defaults;
        Settings restored=current();
        for (const auto& f:fields) if (visible(f)) restored.*f.member=defaults.*f.member;
        current()=restored;
        open();
    } else if (!d && selected==rows()-2) return MA_SAVE;
    else if (!d && selected==rows()-1) return MA_CUSTOM_BACK;
    return MA_NONE;
}
MenuAction mouse(int x,int y,bool click) {
    const int left=panelLeft();
    if (x<left || x>=left+width) return MA_NONE;
    for (int i=0;i<rows();++i) {
        int dy=y-RY(yFor(i));
        if (dy<0 || dy>=rowSpacing(i)) continue;
        if (selected!=i) cancelAction();
        selected=i;
        if (!click) break;
        if (section==presetsPage ? i>=Store : i>=rows()-3) return change(0);
        return change(x<left+width-145 ? -1 : x>=left+width-34 ? 1 : 0);
    }
    return MA_NONE;
}
void draw(FB& fb,const char* status) {
    const bool ru = uiLang::russian();
    const int left=panelLeft();
    auto text=[&](int x,int y,const std::string& s) {
        drawMenuText(fb,x,RY(y),s.c_str(),1);
    };
    const int hint=yFor(rows()-1)+32;
    fb.rect(left,RY(8),width,hint+41,0xe4081018);
    fb.rect(left,RY(8),width,2,0xff83adbb);
    for (int i=0;i<rows();++i) {
        int y=yFor(i);
        if (i==selected) fb.rect(left+3,RY(y-2),width-6,23,0xff255266);
        if (!i) {
            const auto& p=pages[section];
            std::string title="< "+std::string(ru?p.russian:p.label)+" >";
            text(left+12,y,title);
            text(left+width-72,y,std::to_string(section+1)+"/"+std::to_string(std::size(pages)));
            continue;
        }
        if (section==presetsPage) {
            if (i==Slot) {
                text(left+12,y,ru?"Слот":"Slot");
                text(left+186,y,"<");
                text(left+240,y,std::to_string(slot)+"/"+std::to_string(presetCount));
                text(left+width-16,y,">");
                if (state==PresetState::Saved) {
                    for (const auto& f:fields) {
                        if (f.member==&Settings::shade_mode)
                            text(left+12,88,(ru?"Шейдинг  ":"Shading  ")+displayValue(f,preview));
                        if (f.member==&Settings::radar_size)
                            text(left+12,114,(ru?"Размер карты  ":"Map size  ")+displayValue(f,preview));
                    }
                } else if (state==PresetState::Empty) text(left+12,88,ru?"Пустой слот":"Empty slot");
                else text(left+12,88,ru?"Ошибка чтения":"Cannot read preset");
            }
            if (i==Store) text(left+12,y,state==PresetState::Empty ?
                (ru?"Создать пресет":"Create preset") : (ru?"Перезаписать пресет":"Overwrite preset"));
            if (i==Load) text(left+12,y,ru?"Применить пресет":"Load preset");
            if (i==Remove) text(left+12,y,ru?"Удалить пресет":"Delete preset");
            if (i==DefaultView) text(left+12,y,ru?"Загрузить стандартный пресет":"Load default preset");
            if (i==Back) text(left+12,y,uiLang::tr("BACK"));
            continue;
        }
        if (const auto* f=rowField(i)) {
            text(left+12,y,ru?f->russian:f->label);
            auto v=displayValue(*f,current());
            text(left+186,y,"<");
            text(left+260-menuTextWidth(v.c_str(),1)/2,y,v);
            text(left+width-16,y,">");
        } else {
            if (i==rows()-3) text(left+12,y,ru?"Сбросить раздел":"Reset page");
            if (i==rows()-2) text(left+12,y,uiLang::tr("SAVE SETTINGS"));
            if (i==rows()-1) text(left+12,y,uiLang::tr("BACK"));
        }
    }
    text(left+12,hint,ru?"TAB Раздел  SHIFT Быстро":"TAB Page  SHIFT Fast");
    if (!feedback.empty()) text(left+12,hint+24,feedback);
    else if (status && *status) text(left+12,hint+24,uiLang::tr(status));
    else text(left+12,hint+24,ru?"F6 В игру  ESC Назад":"F6 Play  ESC Back");
}
} // namespace menu::editor
