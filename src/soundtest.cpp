#include "soundtest.hpp"

namespace sndtest {
namespace {
int savedSong = -1, savedEvent = -1;
bool preview = false;
}

void begin() {
    init();
    savedSong = snd::musicCurrent();
    savedEvent = snd::musicEvent();
    preview = false;
    open() = true;
    snd::stopAllSfx();
}
void stop() {
    preview = true;
    snd::musicStop();
    snd::stopAllSfx();
}
void close() {
    open() = false;
    snd::stopAllSfx();
    if (preview || savedSong != snd::musicCurrent() || savedEvent != snd::musicEvent()) {
        snd::musicStop();
        if (savedEvent >= 0) snd::playSfx(savedEvent);
        else if (savedSong >= 0) snd::musicPlay(savedSong);
    }
}

void drawChannels(FB& fb, Rect panel, int k) {
    const auto voices = snd::channelMonitor();
    const int cx = panel.x + panel.w / 2;
    const char* mode = dualYm2612() ? "DUAL YM2612" :
                       snd::usingRomDriver() ? "ORIGINAL  /  ROM GEMS" : "ORIGINAL  /  SINGLE YM2612";
    drawTextBigC(fb, cx, panel.y + 64*k, mode, 0xffffffffu, k, false, g_uiOptPal);
    constexpr const char* labels[] = {"---", "MUS", "SFX", "DAC", "VOX"};
    constexpr uint32_t colors[] = {0xff53657bu,0xff69deffu,0xff84e596u,0xffffae66u,0xffef98ffu};
    for (int i = 0; i < (dualYm2612() ? 2 : 1); ++i) {
        int x = cx + (dualYm2612() ? (i ? 10 : -278) : -134)*k;
        drawText(fb, x, panel.y + 87*k, i ? "YM2" : "YM1", 0xffcbd9eeu, k);
        for (int j = 0; j < 6; ++j) {
            int v = voices[i*6+j];
            int pos = x + (32 + j*40)*k;
            char ch[] = {'C', char('1'+j), 0};
            drawText(fb, pos + 4*k, panel.y + 80*k, ch, 0xff8598b2u, k);
            drawText(fb, pos, panel.y + 91*k, labels[v], colors[v], k);
        }
    }
}

void draw(FB& fb) {
    init();
    const int k = uiScale();
    fb.clear(0xff000000u);
    const Rect panel{24*k, menu::RY(8), FBW - 48*k, 432*k};
    const int cx = FBW / 2;
    auto center = [&](int y, const char* text, int scale = 1) {
        drawTextBigC(fb, cx, panel.y + y*k, text, 0xffffffffu, scale*k, false, g_uiOptPal);
    };
    center(0, "SOUND TEST", 2);
    if (!count()) {
        center(48, "NO SOUND BANK");
        return;
    }
    int id = cursor();
    const snd::SfxDesc& d = snd::sfxTable()[id];

    // строка деталей текущего звука
    char det[96];
    if (d.type == 1 && d.p1 < snd::patchTypes().size() && snd::patchTypes()[d.p1] == 3)
        std::snprintf(det, sizeof det, "id 0x%02X  PSG NOISE  patch %d", id, d.p1);
    else if (d.type == 1 && d.p1 < snd::patchTypes().size() && snd::patchTypes()[d.p1] == 1)
        std::snprintf(det, sizeof det, "id 0x%02X  DAC  sample %d", id, (d.p2 + 48) % 96);
    else if (d.type == 1)
        std::snprintf(det, sizeof det, "id 0x%02X  FM  patch %d   note %d %s", id, d.p1, curNote(id),
                      (noteOv()[id] >= 0 ? "(tuned)" : "(rom)"));
    else if (d.type == 0)
        std::snprintf(det, sizeof det, "id 0x%02X  MUSIC song %d", id, d.p1);
    else
        std::snprintf(det, sizeof det, "id 0x%02X  DAC  p1=%d -> sample %d%s", id, d.p1, snd::dacSampleIdx(d),
                      snd::dacRemap48() ? " (swap 0x30)" : " (raw)");
    center(32, det);
    center(48, label(id));
    drawChannels(fb, panel, k);

    constexpr int rows = 16;
    const int first = std::clamp(id - rows/2, 0, std::max(0, count() - rows));
    for (int r = 0; r < rows; ++r){
        int i = first + r; if (i < 0 || i >= count()) continue;
        const snd::SfxDesc& e = snd::sfxTable()[i];
        const int y = panel.y + (112 + r*16)*k;
        if (i == id) drawMenuArrow(fb, cx - 200*k, y + 4*k, k);
        char line[128];
        if (e.type == 1)
            std::snprintf(line, sizeof line, "#%02X   %s  p%-2d  n%-3d %s", i, typeName(e.type), e.p1, curNote(i), label(i));
        else if (e.type == 0)
            std::snprintf(line, sizeof line, "#%02X   %s  song%-2d       %s", i, typeName(e.type), e.p1, label(i));
        else
            std::snprintf(line, sizeof line, "#%02X   %s  s%-3d        %s", i, typeName(e.type), snd::dacSampleIdx(e), label(i));
        drawTextBig(fb, cx - 176*k, y, line, 0xffffffffu, k, false, g_uiOptPal);
    }

    char foot[76];
    if (snd::usingRomDriver())
        std::snprintf(foot, sizeof foot, "PGUP/DN 16   L/R NOTE   R RESET   ROM NOTE LENGTH");
    else
        std::snprintf(foot, sizeof foot, "PGUP/DN 16   L/R NOTE   R RESET   [ ] HOLD %.2fs", snd::sfxHold());
    center(392, foot);
    center(408, "UP/DN ID  ENTER PLAY  BKSP STOP  D HARDWARE  F2 EXIT");
}

} // namespace sndtest
