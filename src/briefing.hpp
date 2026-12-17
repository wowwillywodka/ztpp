#pragma once

struct FB;
struct GameData;
enum class Build;

enum BriefId { BR_INTRO = 0, BR_MISSION = 1, BR_DECOY = 2, BR_CENTRAL = 3, BR_SUBBASE = 4, BR_VICTORY = 5,
               BR_BADEND1 = 6, BR_BADEND2 = 7, BR_EXPLODE = 8, BR_EXIT = 9 };

struct BriefingState {
    static constexpr int fadeFrames = 7 * 4;  // ZT fades one palette step every four VBlanks
    // $CB0BE: black to white, white to the picture, two impacts ten VBlanks apart.
    static constexpr int whiteFrame = 7;
    static constexpr int pictureFrame = whiteFrame + fadeFrames;
    static constexpr int endingWait = pictureFrame + 10;
    static constexpr int endingHold = 0x384 + 1; // DBRA includes zero
    int idx = -1;
    int scroll = 0;
    int fadeIn = 0;
    int fadeOut = -1;
    int frameCredit = 0;
    int waitFrames = 4;
    int endingFrame = 0;

    bool usesZtReader(const GameData& gd) const;
    bool advance(const GameData& gd, unsigned elapsedMs, bool fast, bool paused);
};

int ztStartingBriefing(Build build, int level);
void drawBriefing(FB& fb, const GameData& gd, const BriefingState& state, int scale);
