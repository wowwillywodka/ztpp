#include "briefing.hpp"
#include "framebuffer.hpp"
#include "gamedata.hpp"

int ztStartingBriefing(Build build, int level) {
    // Underground $EB8 keeps the same scene selector checks but always requests subway.
    if (build == Build::ZTU)
        return level == 0 || level == 0x10 || level == 0x20 ? BR_SUBBASE : -1;
    switch (level) {
        case 0x00: return BR_INTRO;
        case 0x10: return BR_DECOY;
        case 0x20: return BR_SUBBASE;
        default:   return -1;
    }
}

bool BriefingState::usesZtReader(const GameData& gd) const {
    return usesZtGameplay(gd.build) && idx != BR_EXPLODE;
}

bool BriefingState::advance(const GameData& gd, unsigned elapsedMs, bool fast, bool paused) {
    if (idx < 0 || idx >= (int)gd.briefings.size()) return true;
    const int lines = (int)gd.briefings[idx].lines.size();
    if (idx == BR_EXPLODE && isZtCampaign(gd.build)) {
        frameCredit += elapsedMs * 60;
        while (frameCredit >= 1000) {
            frameCredit -= 1000;
            ++endingFrame;
            if (fadeOut >= 0) {
                if (++fadeOut >= fadeFrames) return true;
            } else if (endingFrame == endingWait + endingHold) fadeOut = 0;
        }
        return false;
    }
    if (!usesZtReader(gd)) {
        if (fadeIn < 16) ++fadeIn;
        if (fadeIn == 16 && !paused) scroll += fast ? 3 : 1;
        return scroll > 224 + lines * 16 + 16;
    }

    // $CB2B0 replaces the final (blank) record with the first of 16 blank
    // records. The last tail record returns without incrementing VSRAM.
    const int endScroll = (lines + 14) * 16;
    frameCredit += elapsedMs * 60;
    while (frameCredit >= 1000) {
        frameCredit -= 1000;
        if (fadeIn < fadeFrames) {
            ++fadeIn;
        } else if (fadeOut >= 0) {
            if (++fadeOut >= fadeFrames) return true;
        } else if (--waitFrames == 0) {
            waitFrames = fast ? 1 : 4;
            if (paused) continue;
            if (scroll == endScroll) fadeOut = 0;
            else ++scroll;
        }
    }
    return false;
}

void drawBriefing(FB& fb, const GameData& gd, const BriefingState& st, int K) {
    if (st.idx < 0 || st.idx >= (int)gd.briefings.size()) { for (auto& p : fb.px) p = 0xFF000000u; return; }
    const GameData::Briefing& b = gd.briefings[st.idx];
    // ФОН (native 320×224 → ×K); если нет — чёрный
    for (int y = 0; y < 224 * K; ++y) for (int x = 0; x < FBW; ++x)
        fb.px[(size_t)y * FBW + x] = (!b.bg.empty() && x < 320 * K) ? b.bg[(size_t)(y / K) * 320 + (x / K)] : 0xFF000000u;
    for (int y = 224 * K; y < FBH; ++y) for (int x = 0; x < FBW; ++x) fb.px[(size_t)y * FBW + x] = 0xFF000000u;
    const bool zt = st.usesZtReader(gd);
    const int top = zt ? 25 : 0;
    const int bottom = zt ? 201 : 224;
    // At $CB288 a new row enters the 256px plane at the current scroll position.
    // It wraps into view from below. $CAAC2 masks rows outside the text window.
    const int baseY = (zt ? 256 : 224) - st.scroll;
    for (int i = 0; i < (int)b.lines.size(); ++i) {
        int ny = baseY + i * 16;
        const int firstRow = std::max(0, top - ny);
        const int endRow = std::min(16, bottom - ny);
        if (firstRow >= endRow) continue;
        int px = (zt ? 16 : 8) * K;
        for (char chc : b.lines[i]) {
            int e = (unsigned char)chc - 0x20;
            if (e >= 0 && e < 96) {
                const uint8_t* g = gd.selFont.idx[e];
                for (int r = firstRow; r < endRow; ++r) for (int c = 0; c < 8; ++c) {
                    uint8_t n = g[r * 8 + c]; if (n == 0) continue;           // прозрачный
                    uint32_t col = b.textCol[n];                             // цвет из палитры брифинга (линия 3)
                    for (int sy = 0; sy < K; ++sy) for (int sx = 0; sx < K; ++sx)
                        fb.put(px + c * K + sx, ny * K + r * K + sy, col);
                }
            }
            px += 8 * K;
        }
    }
}
