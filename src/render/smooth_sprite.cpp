#include "smooth_sprite.hpp"
#include "enemy_sprites.hpp"

SpriteRect spriteFrameRect(const EnemySprite& frame, double centerX, double originY,
                           double scale, double size) {
    const double unit = scale * size / (16 * 32);
    const double w = frame.w * (frame.drawW > 0 ? frame.drawW : 6) * unit;
    const double h = frame.h * (frame.drawH > 0 ? frame.drawH : 6) * unit;
    return {centerX - w * std::min<int>(frame.anchorX, 2) * .5,
            originY - h * std::min<int>(frame.anchorY, 2) * .5, w, h};
}

namespace {
// A scanline starts on a 1/8-texel grid and advances in 1/2048-texel
// steps. Keep extra integer range for very small, distant sprites.
constexpr int startUnit = 8;
constexpr int stepUnit = 2048;

int pixelBoundary(double edge, int limit) {
    return int(std::ceil(std::clamp(edge - .5, 0., double(limit))));
}
}

void drawSmoothSprite(int width, int height, SpriteRect rect, SpriteSource source,
                      const Palette& palette,
                      const std::function<const uint8_t*(int)>& shadeTable,
                      const std::function<bool(int)>& occluded,
                      const std::function<void(int,int,uint32_t)>& put) {
    if (!(rect.width > 0 && rect.height > 0)) return;
    const auto* frame = source.frame;
    const int w = frame ? frame->w : 32, h = frame ? frame->h : 32;
    if (frame && (w <= 0 || h <= 0 || w % 32 || h % 32 ||
                  frame->tiles.size() < size_t(w/32) * (h/32))) return;
    if (!frame && !source.tile) return;
    const int x0 = pixelBoundary(rect.left, width);
    const int x1 = pixelBoundary(rect.left + rect.width, width);
    const int y0 = pixelBoundary(rect.top, height);
    const int y1 = pixelBoundary(rect.top + rect.height, height);
    if (x0 >= x1 || y0 >= y1) return;

    const double du = w / rect.width, dv = h / rect.height;
    const int64_t step = std::llround(du * stepUnit);
    int64_t u = std::llround((x0 + .5 - rect.left) * du * startUnit) * (stepUnit / startUnit);
    // Every row has the same horizontal trace. Walk columns to share the
    // wall test and light table. Sample one palette index per output pixel.
    for (int x = x0; x < x1; ++x, u += step) {
        if (occluded(x)) continue;
        const auto* lut = shadeTable(x);
        const int column = std::clamp(int(u / stepUnit), 0, w - 1);
        const int sx = source.mirror ? w - 1 - column : column;
        const int shift = (sx & 1) ? 0 : 4;
        for (int y = y0; y < y1; ++y) {
            const int sy = std::clamp(int((y + .5 - rect.top) * dv), 0, h - 1);
            const uint8_t pair = frame
                ? frame->tiles[(sy/32)*(w/32) + sx/32].pairs[sy%32][(sx%32)/2]
                : source.tile[sx/2*32 + sy];
            if (!((pair >> shift) & 15)) continue;
            const int index = ((lut ? lut[pair] : pair) >> shift) & 15;
            put(x, y, palette.c[index]);
        }
    }
}
