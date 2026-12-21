#pragma once
#include <bitset>
#include <cstdint>
#include <vector>

struct Camera;
struct Level;
struct MetaCache;
struct Palette;
struct ShadeRamps;

namespace transit {
constexpr uint32_t windowPixel = 2;  // Transparent nibble, including the right half of a column.

struct Face {
    int x, y, side;  // N, W, E, S, then the four diagonals in cell-class order.
    int first, last; // Signed endpoint offsets.
    bool shaft;
    int leaf;  // -1 for a full face, otherwise the door's first or second texture half.
};
struct Endpoint { int forward, lateral; };
struct Segment { Endpoint a,b; };
Segment cameraSegment(const Camera& eye, int x, int y, int side, bool door, int leaf, int opening);
struct Edge { int x, y, side, mode; };

// Keep the discovery order. The ROM draws a complete span for each discovered face.
struct Geometry {
    std::vector<Face> walls;
    std::vector<Edge> edges;
    void traceWalls(const Camera& eye, const Level& level, int distance, int env, int halfAngle = 0, bool doorFrames = false);
    void discoverWall(const Camera& eye, const Level& level, int x, int y, int face,
                      int stepX, int stepY, uint8_t type, bool ordered = false);
    void discoverDoor(const Camera& eye, int x, int y, bool horizontal, bool sliding);
    void wall(int x, int y, int side, int first, int last, bool shaft, int leaf = -1);
    void edge(int x, int y, int side, int mode);
};

// $1131E / $1329A. The queue owns indices into the current frame only.
class BillboardQueue {
public:
    void reset(const Level& level);
    void mapObject(int index, int x, int y, int scale);
    void actor(int index, int scale);
    const std::vector<int>& drawOrder(const Camera& eye, const Level& level, int distance, int halfAngle = 0);
private:
    struct Entry { int index = -1, scale = 0; };
    int width = 0;
    std::vector<Entry> cells, heap;
    std::vector<int> order;
    void removeActor();
};

// Rev A tests dormant markers within eight cells of the camera.
using WakeCells = std::bitset<17 * 17>;
WakeCells traceWakeCells(const Camera& eye, const Level& level);

bool bordersStairs(const Level& level, int floor, int x, int y);
int centerWallScale(const Camera& eye, const Level& level);

void draw(const Geometry& geometry, const Camera& eye, const Level& level,
          MetaCache& meta, const Palette& palette, const ShadeRamps& ramps,
          int width, int rows, std::vector<double>& depth,
          std::vector<uint32_t>& high, std::vector<uint32_t>& low);
}
