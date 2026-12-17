#pragma once

enum class EffectSprite { Legacy, Grenade, Mine, Rocket, BossShot, MapFire, FadingFire, BloodDrop, BloodWall, BloodFloor, AlarmCamera };

template<class T>
struct SpriteDimensions {
    T rows;
    T columns;  // Each native framebuffer column holds two pixels.
    T aboveOrigin;
};
using SpriteExtent = SpriteDimensions<int>;
using FractionalExtent = SpriteDimensions<double>;

SpriteExtent mapSpriteExtent(int cell, int layer, int depth, int pitch);
SpriteExtent effectExtent(EffectSprite effect, int depth, int phase);
FractionalExtent mapSpriteExtent(int cell, int layer, double depth, double pitch);
FractionalExtent effectExtent(EffectSprite effect, double depth, int phase);
int frameAnchorOffset(int mode, int nativeExtent);
