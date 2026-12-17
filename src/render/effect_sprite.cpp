#include "effect_sprite.hpp"

int frameAnchorOffset(int mode, int nativeExtent) {
    if (mode == 0) return 0;
    return mode == 1 ? nativeExtent / 2 : nativeExtent;
}

namespace {
// Use the same proportions in both paths. Keep the exact signed shifts of
// the cartridge for integer dimensions and retain fractions for Mega Scaling.
int reduce(int n, int bits) { return n >> bits; }
double reduce(double n, int bits) { return n / (1 << bits); }

// $115A0..$11A66. Preserve the order of ASR and SUB, including odd scales.
// The baseline is the projected floor. Ceiling objects start a full cell above it.
template<class T>
SpriteDimensions<T> mapSize(int cell, int layer, T depth, T pitch) {
    const T half = reduce(depth, 1), quarter = reduce(depth, 2);
    switch (cell) {
        case 0x18: return effectExtent(EffectSprite::MapFire, depth, 0);
        case 0x19: case 0x82: return {half, quarter, half};
        case 0x1d: return {quarter, half, quarter};
        case 0x26: {
            const T rows = half - reduce(half, 2);
            return {rows, reduce(rows, 1), depth};
        }
        case 0x37: case 0x5c: return {depth, half, depth};
        case 0x5d: {
            const T rows = depth - quarter;
            return {rows, reduce(rows, 1), rows};
        }
        case 0x62: case 0x63: return {quarter, reduce(quarter, 1), depth};
        case 0x64: // Dome cap, then the light on the floor.
            if (layer == 0) return {reduce(quarter, 1), quarter, depth};
            [[fallthrough]];
        case 0x78: {
            const T rows = reduce(quarter * (32 + pitch), 6);
            return {rows, half, reduce(rows, 1)};
        }
        case 0x60: case 0x61: case 0x76: return {depth, quarter, depth};
        case 0x5f: return {half, reduce(half, 2), half};
        case 0x5e: {
            const T rows = half - reduce(half, 2);
            return {rows, half, rows};
        }
        case 0x75: return {reduce(half, 2), half, depth};
        default: return {quarter, quarter, quarter};
    }
}

template<class T>
SpriteDimensions<T> effectSize(EffectSprite effect, T depth, int phase) {
    switch (effect) {
        case EffectSprite::Rocket:
            return {reduce(depth, 1), reduce(depth, 2), reduce(depth, 2)};
        case EffectSprite::Grenade:
        case EffectSprite::BloodDrop:
        case EffectSprite::BossShot:
            return {reduce(depth, 2), reduce(depth, 3), reduce(depth, 3)};
        case EffectSprite::Mine:
            return {reduce(depth, 2), reduce(depth, 2), reduce(depth, 2)};
        case EffectSprite::MapFire:
            return {depth, reduce(depth, 1) + reduce(depth, 3), depth};
        case EffectSprite::FadingFire: {
            const T rows = reduce(depth * (16 - phase), 4);
            return {rows, reduce(rows, 1), rows};
        }
        case EffectSprite::BloodWall:
            return {reduce(depth * (256 + phase), 11), reduce(depth * (256 - phase), 12), 0};
        case EffectSprite::BloodFloor: {
            T rows = reduce(depth * (256 - phase), 12);
            return {rows, reduce(depth * (128 + phase), 10), reduce(rows, 1)};
        }
        default: return {};
    }
}
}

SpriteExtent mapSpriteExtent(int cell, int layer, int depth, int pitch) {
    return mapSize(cell, layer, depth, pitch);
}
FractionalExtent mapSpriteExtent(int cell, int layer, double depth, double pitch) {
    return mapSize(cell, layer, depth, pitch);
}
SpriteExtent effectExtent(EffectSprite effect, int depth, int phase) {
    return effectSize(effect, depth, phase);
}
FractionalExtent effectExtent(EffectSprite effect, double depth, int phase) {
    return effectSize(effect, depth, phase);
}
