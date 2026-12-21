#include "messages.hpp"

// The cockpit stores four fixed-width lines. Reflow the active entry only,
// leaving the original text, queue and voice timing untouched.
void HudMessages::drawExpanded(FB& fb,const gameview::Layout& layout,const ZtFont& font,uint32_t color) const {
    if (timer<=0 || queue.empty()) return;
    const auto& msg=queue.front();
    const bool localized=translation && !msg.service;
    std::string text;
    for (const auto& row:msg.row) {
        const char* start=row;
        while (*start==' ') ++start;
        if (!*start) continue;
        if (!text.empty()) {
            // NewGame uses '-' for Б. SeregaZ moves the hyphen to 'J'.
            const auto version=localized ? translation->variant : ZtTranslation::None;
            const bool hyphen=version==ZtTranslation::SeregaZ ? text.back()=='J' :
                (version==ZtTranslation::None || version==ZtTranslation::Pirate) && text.back()=='-';
            const bool prefix=(version==ZtTranslation::NewGame || version==ZtTranslation::SergeyKPirate)
                && !std::strcmp(msg.row[1],"JUYT") && &row==&msg.row[2]; // ОГНЕ...
            if (hyphen) text.pop_back();
            else if (!prefix) text+=' ';
        }
        text+=start;
    }
    if (text.empty()) return;
    const auto hudScale=layout.hudScale;
    const int pad=std::max(6,int(std::lround(16*hudScale)));
    const int sc=std::max(1,std::min(int(std::lround(2*hudScale)),
                                     (fb.width-2*pad)/int(8*text.size())));
    int x=pad, y=layout.panelTop-pad-8*sc;
    const auto radar=layout.radar();
    if (radar.opacity && y<=radar.y+radar.size) {
        const int lineWidth=int(text.size())*8*sc;
        if (radar.x==pad && radar.x+radar.size+pad+lineWidth<=fb.width-pad)
            x=radar.x+radar.size+pad;
        else if (x+lineWidth+pad>radar.x)
            y=radar.y-pad-8*sc;
    }
    FB strip(int(text.size())*8,8);
    strip.clear(0);
    for (int i=0;i<int(text.size());++i) {
        if (localized && translation->drawHudChar(strip,i*8,0,1,text[i])) continue;
        drawCharFont(strip,i*8,0,text[i],color,1,msg.service && translation ? nullptr : &font);
    }
    // A dark keyline keeps the HUD lettering readable over bright scenery.
    for (int pass=0;pass<2;++pass) {
        for (int v=0;v<8;++v) for (int u=0;u<strip.width;++u) {
            auto ink=strip.px[v*strip.width+u];
            if (!ink) continue;
            if (pass==0) fb.rect(x+u*sc-1,y+v*sc-1,sc+2,sc+2,0xff000000);
            else fb.rect(x+u*sc,y+v*sc,sc,sc,ink);
        }
    }
}
