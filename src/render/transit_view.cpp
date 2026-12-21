#include "transit_view.hpp"
#include <array>
#include "raycaster.hpp"

namespace transit {
bool bordersStairs(const Level& level, int floor, int cx, int cy) {
    for (int y = cy - 1; y <= cy + 1; ++y) {
        for (int x = cx - 1; x <= cx + 1; ++x) {
            const int type = level.cellType(floor, x, y);
            if ((type >= 0x0c && type <= 0x17) || (type >= 0x38 && type <= 0x4f))
                return true;
        }
    }
    return false;
}

void Geometry::discoverWall(const Camera& eye, const Level& level, int x, int y, int face,
                            int stepX, int stepY, uint8_t type, bool ordered) {
    const int camCX = int(eye.px), camCY = int(eye.py);
    const bool shaft = type == 0x30;
    const int cabinSign = (eye.cabin > 0) - (eye.cabin < 0);
    const bool horizontal = face == 0 || face == 3;
    auto discover = [&](int visibleSide) {
        int left = 0, right = 0;
        if (shaft) {
            int cabin = int(std::lround(eye.cabin));
            int marker = eye.shaftMarker < 0 ? 1 - (cabin & 1) : eye.shaftMarker;
            left = right = cabin + marker;
        } else {
            stairProfile(type, visibleSide, cabinSign, x - camCX, y - camCY, left, right);
        }
        // C70E..C804 redirect the two open sides of a triangular cell to
        // its hypotenuse. The solid sides keep their cardinal descriptors.
        static constexpr int diagonals[] = {0b1010, 0b0011, 0b0101, 0b1100};
        if (type >= 2 && type <= 5 && (diagonals[type - 2] & (1 << visibleSide)))
            visibleSide = 4 + type - 2;
        if (ordered) walls.push_back({x, y, visibleSide, left, right, shaft, -1});
        else wall(x, y, visibleSide, left, right, shaft);
    };
    discover(face);
    // The quadrant walkers can also emit the adjoining face. Its
    // neighboring cell suppresses it for four of the five solid classes.
    const bool second = horizontal == (stepX == stepY);
    if (second && stepX && stepY && (ordered || (x != camCX && y != camCY))) {
        const int neighbor = horizontal ? level.cellType(eye.floor, x - stepX, y)
                                  : level.cellType(eye.floor, x, y - stepY);
        const int passes = horizontal ? (stepX > 0 ? 4 : 2) : (stepY > 0 ? 5 : 3);
        if (neighbor < 1 || neighbor > 5 || neighbor == passes)
            discover(horizontal ? (stepX > 0 ? 1 : 2) : (stepY > 0 ? 0 : 3));
    }
}

void Geometry::discoverDoor(const Camera& eye, int x, int y, bool horizontal, bool sliding) {
    const int side = horizontal ? (eye.py < y + 0.5 ? 0 : 3) : (eye.px < x + 0.5 ? 1 : 2);
    if (sliding) {
        const int firstLeaf = (side == 0 || side == 2) ? 1 : 0;
        wall(x, y, side, 0, 0, false, firstLeaf);
        wall(x, y, side, 0, 0, false, 1 - firstLeaf);
    } else {
        wall(x, y, side, 0, 0, false);
    }
}

void Geometry::wall(int x, int y, int side, int first, int last, bool shaft, int leaf) {
    for (const auto& face : walls)
        if (face.x == x && face.y == y && face.side == side && face.leaf == leaf) return;
    walls.push_back({x, y, side, first, last, shaft, leaf});
}

void Geometry::edge(int x, int y, int side, int mode) {
    for (const auto& edge : edges)
        if (edge.x == x && edge.y == y && edge.side == side) return;
    edges.push_back({x, y, side, mode});
}

// $BC90. Use the same grid crossings for wall discovery and dormant enemies.
// The simulation traces its own fan, independent of render FPS and resolution.
template<class Visit>
static void traceFan(const Camera& eye, int cameraType, int env, Visit visit, int halfAngle = 0) {
    const int cx = int(eye.px), cy = int(eye.py);
    const int yaw = eye.angI >= 0 ? eye.angI : (int(std::lround(camDirToAng512(eye))) + 128) & 511;
    const int fx = int(std::lround(eye.px * 256)) & 255;
    const int fy = int(std::lround(eye.py * 256)) & 255;
    const int rayStep = halfAngle || (cameraType >= 6 && env == 0) ? 1 : 2;
    for (int ray = 0; ray <= (halfAngle ? 2*halfAngle : 128); ray += rayStep) {
        const int angle = (yaw + (halfAngle ? ray-halfAngle : zFanLUT()[ray])) & 511;
        const int sx = (angle > 0 && angle < 256) - (angle > 256);
        const int sy = (angle > 128 && angle < 384) - (angle < 128 || angle > 384);
        const int xSide = sx > 0 ? 1 : 2, ySide = sy > 0 ? 0 : 3;
        if (!sx || !sy) {
            int x = cx, y = cy;
            do { x += sx; y += sy; } while (!visit(x, y, sx ? xSide : ySide, sx, sy, -1));
            continue;
        }
        // BC90 merges two independent streams of grid intersections. The two
        // slopes are rounded separately in the ROM. At a tie it visits Y first.
        const int rise = zRaySlopes()[2 * angle], run = zRaySlopes()[2 * angle + 1];
        const int fromX = sx > 0 ? fx : 255 - fx, fromY = sy > 0 ? fy : 255 - fy;
        int crossY = fromY + (((255 - fromX) * rise) >> 8);
        int crossX = fromX + (((255 - fromY) * run) >> 8);
        int col = 1, row = 1;
        const int openX = sx > 0 ? (sy > 0 ? 2 : 3) : (sy > 0 ? 5 : 4);
        const int openY = sx > 0 ? (sy > 0 ? 4 : 5) : (sy > 0 ? 3 : 2);
        for (;;) {
            int colAtRow = crossX >> 8, rowAtCol = crossY >> 8;
            if (col < colAtRow || (col == colAtRow && rowAtCol < row)) {
                int pass = (crossY & 255) + rise > 255 ? openX : -1;
                if (visit(cx + sx * col, cy + sy * rowAtCol, xSide, sx, sy, pass)) break;
                ++col;
                crossY += rise;
            } else {
                int pass = (crossX & 255) + run > 255 ? openY : -1;
                if (visit(cx + sx * colAtRow, cy + sy * row, ySide, sx, sy, pass)) break;
                ++row;
                crossX += run;
            }
        }
    }
}

void BillboardQueue::reset(const Level& level) {
    width = level.W;
    cells.assign(width * level.H, Entry{});
    heap.clear();
    order.clear();
}

void BillboardQueue::mapObject(int index, int x, int y, int scale) {
    if (x < 0 || x >= width || y < 0 || y >= int(cells.size()) / width) return;
    auto& cell = cells[y * width + x];
    if (cell.index < 0) cell = {index, scale};
}

// $133C0. Equal keys do not bubble up. On removal the left child wins
// ties and an equal replacement stays in place (A,B,C drain as A,C,B).
void BillboardQueue::actor(int index, int scale) {
    Entry entry{index, std::min(scale, 300)};
    size_t i = heap.size();
    heap.push_back(entry);
    while (i) {
        const size_t parent = (i - 1) / 2;
        if (heap[parent].scale <= entry.scale) break;
        heap[i] = heap[parent];
        i = parent;
    }
    heap[i] = entry;
}

void BillboardQueue::removeActor() {
    order.push_back(heap.front().index);
    const Entry last = heap.back();
    heap.pop_back();
    if (heap.empty()) return;
    size_t i = 0;
    while (2 * i + 1 < heap.size()) {
        size_t child = 2 * i + 1;
        if (child + 1 < heap.size() && heap[child + 1].scale < heap[child].scale) ++child;
        if (last.scale <= heap[child].scale) break;
        heap[i] = heap[child];
        i = child;
    }
    heap[i] = last;
}

const std::vector<int>& BillboardQueue::drawOrder(const Camera& eye, const Level& level, int distance, int halfAngle) {
    std::array<Entry, 20> discovered;
    size_t count = 0;
    const int cx = int(eye.px), cy = int(eye.py);
    const int cameraType = level.cellType(eye.floor, cx, cy);
    auto visit = [&](int x, int y, int, int, int, int passType) {
        if (count == discovered.size() || std::abs(x - cx) > distance || std::abs(y - cy) > distance ||
            level.cellIndex(eye.floor, x, y) < 0) return true;
        const int type = level.cellType(eye.floor, x, y);
        if (type == passType) return false;
        auto& cell = cells[y * width + x];
        if (cell.index >= 0) {
            discovered[count++] = cell;
            cell.index = -1;
        }
        // Doors have their own depth pass. Match the wall fan's termination.
        return !cellRendersDoor(type) && cellBlocks(type);
    };
    if (cameraType >= 6) visit(cx, cy, 0, 0, 0, -1);
    traceFan(eye, cameraType, level.env(eye.floor), visit, halfAngle);

    // $13324 compares only the last discovered cell and the heap root.
    while (count) {
        const auto& cell = discovered[--count];
        while (!heap.empty() && heap.front().scale < cell.scale) removeActor();
        order.push_back(cell.index);
    }
    while (!heap.empty()) removeActor();
    return order;
}

WakeCells traceWakeCells(const Camera& eye, const Level& level) {
    const int cx = int(eye.px), cy = int(eye.py);
    const int env = level.env(eye.floor);
    const int radius = std::min(8, drawDistForEnv(env));
    WakeCells cells;
    cells.set(8 * 17 + 8);
    traceFan(eye, level.cellType(eye.floor, cx, cy), env,
             [&](int x, int y, int, int, int, int passType) {
        const int dx = x - cx, dy = y - cy;
        if (std::abs(dx) > radius || std::abs(dy) > radius ||
            level.cellIndex(eye.floor, x, y) < 0) return true;
        const int type = level.cellType(eye.floor, x, y);
        if (passType == type) return false;
        // Keep the port's closed-door barrier even when the renderer queues
        // geometry behind the door for the later depth test.
        if (cellRendersDoor(type)) {
            if (doorOpen(eye.floor, x, y) <= 0) return true;
        } else if (cellBlocks(type)) return true;
        cells.set((dy + 8) * 17 + dx + 8);
        return false;
    });
    return cells;
}

void Geometry::traceWalls(const Camera& eye, const Level& level, int distance, int env, int halfAngle, bool doorFrames) {
    const int cx = int(eye.px), cy = int(eye.py);
    const int cameraType = level.cellType(eye.floor, cx, cy);
    int lastX = -1, lastY = -1;
    auto visit = [&](int x, int y, int side, int sx, int sy, int passType) {
        if (x < 0 || x >= level.W || y < 0 || y >= level.H ||
            std::abs(x - cx) > distance || std::abs(y - cy) > distance) return true;
        int type = level.cellType(eye.floor, x, y);
        if (passType == type) return false;
        if (cellRendersDoor(type)) {
            // A sliding panel at phase zero still has two texture halves.
            const auto& doors = doorMap();
            const auto it = doors.find(doorKey(eye.floor, x, y));
            if (doorFrames || it == doors.end() || it->second < 1)
                discoverDoor(eye, x, y, doorIsHoriz(type), !doorFrames && it != doors.end());
            return false;
        }
        if (cellBlocks(type)) {
            if (x != lastX || y != lastY) {
                discoverWall(eye, level, x, y, side, sx, sy, type, true);
                lastX = x;
                lastY = y;
            }
            return true;
        }
        int boundary;
        const int mode = segEdgeType(type, boundary);
        if (mode && ((boundary == 0 && y > cy) || (boundary == 1 && y < cy) ||
                     (boundary == 2 && x > cx) || (boundary == 3 && x < cx))) {
            static constexpr int sides[] = {0, 3, 1, 2};
            edge(x, y, sides[boundary], mode);
        }
        return false;
    };
    // Rays start at the next grid crossing. Include a door or diagonal
    // sharing the eye's cell before walking out to the other faces.
    if (cellRendersDoor(cameraType))
        visit(cx, cy, 0, 0, 0, -1);
    if (cameraType >= 2 && cameraType <= 5)
        wall(cx, cy, cameraType + 2, 0, 0, false);
    traceFan(eye, cameraType, env, visit, halfAngle);
}

namespace {

struct Span {
    int x1 = 0, x2 = 127, h1 = 0, h2 = 0, u1 = 0, u2 = 255;
    int count() const { return x2 - x1 + 1; }
    int height(int column) const {
        const int step = int16_t((h2 - h1) * 256 / count());
        return (h1 * 256 + step * column) >> 8;
    }
};

// CA4C..CCB4. MULS and DIVS consume word operands even for a clipped endpoint.
bool divideWord(int numerator, int denominator, int& result) {
    const int divisor = int16_t(denominator);
    if (!divisor) return false;
    result = numerator / divisor;
    return result >= -32768 && result <= 32767;
}

}

Segment cameraSegment(const Camera& eye, int x, int y, int side, bool door, int leaf, int opening) {
    static constexpr int corners[][4] = {
        {1, 0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1, 0}, {0, 1, 1, 1},
        {0, 0, 1, 1}, {1, 0, 0, 1}, {1, 1, 0, 0}, {0, 1, 1, 0}
    };
    const int dx = int(std::lround(eye.dirX * 256));
    const int dy = int(std::lround(eye.dirY * 256));
    const int* offsets = corners[side];
    auto point = [&](int i) -> Endpoint {
        int rx = (x + offsets[i]) * 256 - int(std::lround(eye.px * 256));
        int ry = (y + offsets[i + 1]) * 256 - int(std::lround(eye.py * 256));
        if (door) {
            if (side == 0) ry += 128;
            if (side == 3) ry -= 128;
            if (side == 1) rx += 128;
            if (side == 2) rx -= 128;
            if (leaf >= 0) {
                // AE2E/B000 translate each rigid half panel beyond the cell bounds.
                const int along = leaf * 128 + (leaf ? opening : -opening) - (i ? 128 : 0);
                rx += (offsets[2] - offsets[0]) * along;
                ry += (offsets[3] - offsets[1]) * along;
            }
        }
        return {rx * dx + ry * dy, ry * dx - rx * dy};
    };
    return {point(0), point(2)};
}

namespace {
bool project(const Camera& eye, int x, int y, int side, Span& span, bool door = false,
             int leaf = -1, int opening = 0) {
    const auto [a,b] = cameraSegment(eye,x,y,side,door,leaf,opening);
    auto endpoint = [&](const Endpoint& p, int sign, int& screen, int& height, int& u) {
        if (p.forward + sign * p.lateral > 0) {
            if (!divideWord(p.lateral, p.forward >> 6, screen)) return false;
            screen = int16_t(screen + 64);
            return divideWord(65536, p.forward >> 6, height);
        }
        const int start = a.forward + sign * a.lateral;
        const int end = b.forward + sign * b.lateral;
        if (!divideWord(start, (start - end) >> 8, u)) return false;
        int delta = int16_t((b.forward - a.forward) >> 3);
        return divideWord(65536, (a.forward + ((delta * u) >> 5)) >> 6, height);
    };
    if (!endpoint(a, 1, span.x1, span.h1, span.u1) ||
        !endpoint(b, -1, span.x2, span.h2, span.u2)) return false;
    span.x1 = std::max(span.x1, 0);
    span.x2 = std::min(span.x2, 127);
    return span.h1 >= 0 && span.h2 >= 0 && span.count() > 0;
}

// D0C4: the delta wraps as a byte, the product input as a signed word.
int endpointBias(int offset, int other, int u, int height) {
    return (int16_t(offset * 256 + int8_t(other - offset) * u) * height) >> 8;
}

int textureRow(int y, int center, int half, bool fixedKernel) {
    if (!half || y < center - half || y >= center + half) return -1;
    const bool lower = y >= center;
    int offset = y - (lower ? center : center - half);
    return (lower ? 32 : 0) + (32 * offset + (fixedKernel ? 16 : 0)) / half;
}

// BB90, indexed by the offset camera's cell type. Only these cells paint
// uncovered columns before the deferred edges.
bool backgroundFirst(int type) {
    switch (type) {
        case 0x12: case 0x14: case 0x15: case 0x16: case 0x17:
        case 0x3c: case 0x3e: case 0x3f: case 0x44: case 0x46: case 0x47:
        case 0x4c: case 0x4e: case 0x4f:
            return true;
        default:
            return rcElevCabin(type);
    }
}
}

// TracePlayerShot reads column 64 of this tick's inverse wall depths. Simulation
// may run several ticks between displayed frames, so project the spans at release.
int centerWallScale(const Camera& eye, const Level& level) {
    const int room = level.env(eye.floor);
    const int env = nvActive() && room != 3 ? 0 : room;
    Geometry geometry;
    geometry.traceWalls(eye, level, drawDistForEnv(env), env);
    int scale = 0;
    for (const Face& face : geometry.walls) {
        const bool door = cellRendersDoor(level.cellType(eye.floor, face.x, face.y));
        const int opening = face.leaf >= 0 ? int(std::lround(128 * doorOpen(eye.floor, face.x, face.y))) : 0;
        Span span;
        if (project(eye, face.x, face.y, face.side, span, door, face.leaf, opening) &&
            span.x1 <= 64 && 64 <= span.x2)
            scale = std::max(scale, span.height(64 - span.x1));
    }
    return scale;
}

void draw(const Geometry& geometry, const Camera& eye, const Level& level,
          MetaCache& meta, const Palette& palette, const ShadeRamps& ramps,
          int width, int rows, std::vector<double>& depth,
          std::vector<uint32_t>& high, std::vector<uint32_t>& low) {
    const int pitch = int(std::lround(eye.pitch));
    // Map the inclusive native span to the configured internal resolution.
    auto visit = [&](const Span& s, auto column) {
        for (int x = (s.x1 * width + 127) / 128; x < ((s.x2 + 1) * width + 127) / 128; ++x) {
            int i = x * 128 / width - s.x1;
            int h = s.height(i);
            if (h >= std::lround(depth[x] * 64)) column(x, i, h);
        }
    };
    for (const Face& face : geometry.walls) {
        Span s;
        const int type = level.cellType(eye.floor, face.x, face.y);
        const bool door = cellRendersDoor(type);
        const int opening = face.leaf >= 0 ? int(std::lround(128 * doorOpen(eye.floor, face.x, face.y))) : 0;
        if (!project(eye, face.x, face.y, face.side, s, door, face.leaf, opening)) continue;
        if (face.leaf >= 0) {
            s.u1 = (s.u1 >> 1) + 128 * face.leaf;
            s.u2 = (s.u2 >> 1) + 128 * face.leaf;
        }
        int first = endpointBias(face.first, face.last, s.u1, s.h1);
        int last = endpointBias(face.last, face.first, 255 - s.u2, s.h2);
        int biasStep = int16_t((last - first) / s.count());
        int uStep = int16_t((s.u2 - s.u1) * 64) / s.count();
        static constexpr int textureSide[] = {0, 1, 2, 3, 3, 0, 0, 3};
        const int metaId = door ? DOOR_METATEX : level.texorder(level.cellId(eye.floor, face.x, face.y), textureSide[face.side]);
        const bool profiled = face.shaft || face.first || face.last;
        visit(s, [&](int x, int i, int h) {
            int bias = int16_t(first + (i + 1) * biasStep);
            int shift = (h * pitch + bias) >> 6;
            int half = h / 2;
            bool pitched = pitch || profiled;
            bool fixed = h <= 80 && (!pitched || half + std::abs(shift) <= 40);
            int center = rows / 2 + ((fixed && 2 * half >= 76) ? 0 : shift);
            // CCB6 advances U before the first column and can cross into the
            // next descriptor at the inclusive right endpoint.
            unsigned pair = uint16_t(s.u1 * 64 + (i + 1) * uStep) >> 8;
            const uint8_t* texels = meta.get((metaId + pair / 64) & 255);
            int u = 2 * (pair % 64);
            bool shade = !(ztReleaseEffects() && nvActive()) && ramps.source && ramps.env != 0 && fixed && half <= 20 &&
                         !(flActive() && x >= width / 2-width / 16 && x < width / 2+width / 16);
            const uint8_t* colors = shade ? ramps.full[bandForHeight(2 * half)] : nullptr;
            for (int y = 0; y < rows; ++y) {
                size_t index = size_t(y) * width + x;
                int row = textureRow(y, center, half, fixed);
                if (!pitched && !fixed && row >= 0) {
                    int j = y < center ? center - 1 - y : y - center;
                    int advance = std::max(0,(64 * j - 1)/h);
                    row = y < center ? 31 - advance : 32 + advance;
                }
                if (row < 0) {
                    high[index] = low[index] = profiled ? palette.c[1] : 1u;
                    continue;
                }
                const uint8_t* p = texels + row * 128 + u;
                int color = p[0] * 16 + p[1];
                if (colors) color = colors[color];
                high[index] = color >> 4 ? palette.c[color >> 4] : windowPixel;
                low[index] = color & 15 ? palette.c[color & 15] : windowPixel;
            }
            depth[x] = h / 64.0;
        });
    }
    const bool keepUncovered = backgroundFirst(level.cellType(eye.floor, int(eye.px), int(eye.py)));
    for (const Edge& edge : geometry.edges) {
        Span s;
        if (!project(eye, edge.x, edge.y, edge.side, s)) continue;
        visit(s, [&](int x, int, int h) {
            if (!depth[x] && !keepUncovered) return;
            int shift = (h * pitch) >> 6;
            int base = (rows - h) >> 1;
            int top = std::clamp(base + shift, 0, rows);
            int bottom = rows - std::clamp(base - shift, 0, rows);
            uint32_t color = edge.mode == 1 ? palette.c[1] : 1u;
            for (int y = 0; y < top; ++y) high[y * width + x] = low[y * width + x] = color;
            for (int y = bottom; y < rows; ++y) high[y * width + x] = low[y * width + x] = color;
        });
    }
}
}
