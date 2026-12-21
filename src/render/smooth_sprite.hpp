#pragma once
#include "shading.hpp"
#include <cstdint>
#include <functional>

struct EnemySprite;
struct Palette;

struct SpriteRect {
    double left, top, width, height;
};

SpriteRect spriteFrameRect(const EnemySprite& frame, double centerX, double originY,
                           double scale, double size);

struct SpriteSource {
    const EnemySprite* frame;  // Whole animation grid, or one object tile.
    const uint8_t* tile;
    bool mirror;
};

void drawSmoothSprite(int width, int height, SpriteRect rect, SpriteSource source,
                      const Palette& palette,
                      const std::function<TexelLight(int)>& shadeTable,
                      const std::function<bool(int)>& occluded,
                      const std::function<void(int,int,uint32_t)>& put);
