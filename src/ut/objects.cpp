// The shapes of doors, gates, blocks, chests and the like, for the visor's light (visor.cpp).
//
// Most doors have no collision of their own, so where they are is taken from the commands the game has just made to draw them.

#include <unordered_map>
#include <vector>

#include "game.h"
#include "visor.h"

using namespace game;

namespace {
constexpr uint32_t solid_list = 0x2C0, segment_table = 0x80151F08;
constexpr size_t most = 500; // triangles of one object

struct Shape {
    uint32_t frame = 0;
    std::vector<Triangle> triangles;
};
std::unordered_map<uint32_t, Shape> shapes;
uint32_t started = 0, now = 0, seen_play = 0;
Vec middle;
float range = 0;

struct Reader {
    uint8_t* rdram;
    std::vector<Triangle>& out;
    uint32_t segments[16];
    Vec corners[64];
    bool known[64] = {};
    Matrix matrix;
    std::vector<Matrix> stack;
    bool placed = false;
    uint32_t mode = 0x400;
    int commands = 0;

    uint32_t address(uint32_t a) const {
        if (a >= 0x81000000u) return a < 0xA0000000u ? a : 0;
        uint32_t base = segments[a >> 24 & 15];
        if (base == 0 && (a >> 24 & 15) != 0) return 0;
        uint32_t to = (base & 0x1FFFFFFF) + (a & 0xFFFFFF);
        return to > 0x400 && to < 0x7FFF00 ? to | 0x80000000u : 0;
    }
    Matrix matrix_at(uint32_t from) const {
        float v[16];
        for (int i = 0; i < 16; i++) v[i] = (float)(int32_t)((uint32_t)MEM_HU(0, at(from + i * 2)) << 16 | (uint32_t)MEM_HU(32, at(from + i * 2))) / 65536.0f;
        return { { v[0], v[1], v[2] }, { v[4], v[5], v[6] }, { v[8], v[9], v[10] }, { v[12], v[13], v[14] } };
    }
    void triangle(uint32_t corner) {
        int i = corner >> 17 & 127, k = corner >> 9 & 127, l = corner >> 1 & 127;
        if (i > 63 || k > 63 || l > 63 || !known[i] || !known[k] || !known[l] || out.size() >= most) return;
        Vec a = corners[i], b = corners[k], c = corners[l], up = cross(b - a, c - a);
        if (dot(up, up) < 0.01f) return;
        if ((mode & 0x400) == 0 && dot(middle - a, up) < 0) std::swap(b, c), up = up * -1.0f; // seen from both sides
        out.push_back({ a, b, c, normal(up) });
    }
    void read(uint32_t from, uint32_t end, int depth) {
        for (; from != 0 && from < 0x9FFFFFF0u && from != end && commands < 6000; from += 8, commands++) {
            uint32_t w0 = word(rdram, from), w1 = word(rdram, from + 4);
            switch (w0 >> 24) {
                case 0x01: {
                    int count = w0 >> 12 & 0xFF, first = (int)(w0 >> 1 & 0x7F) - count;
                    uint32_t vertices = address(w1);
                    if (first < 0 || first + count > 64) break;
                    for (int i = first; i < first + count; i++, vertices += 16) {
                        known[i] = placed && vertices >= 0x80000000u;
                        if (known[i]) corners[i] = matrix.turn({ (float)MEM_H(0, at(vertices)), (float)MEM_H(2, at(vertices)), (float)MEM_H(4, at(vertices)) }) + matrix.move;
                    }
                    break;
                }
                case 0x05: triangle(w0); break;
                case 0x06: triangle(w0), triangle(w1); break;
                case 0xD8:
                    if (!stack.empty()) matrix = stack.back(), stack.pop_back();
                    break;
                case 0xD9: mode = (mode & w0) | w1; break;
                case 0xDA: {
                    uint32_t how = (w0 & 0xFF) ^ 1, source = address(w1);
                    if ((how & 4) != 0) break; // the camera's
                    if ((how & 1) != 0) stack.push_back(matrix);
                    if (source == 0) placed = false;
                    else matrix = (how & 2) != 0 ? matrix_at(source) : matrix * matrix_at(source), placed = placed || (how & 2) != 0;
                    break;
                }
                case 0xDB:
                    if ((w0 >> 16 & 0xFF) == 6) segments[w0 >> 2 & 15] = w1;
                    break;
                case 0xDE:
                    if (depth < 8) read(address(w1), 0, depth + 1);
                    if ((w0 >> 16 & 0xFF) != 0) return;
                    break;
                case 0xDF: return;
            }
        }
    }
};
} // namespace

// Once a frame. Only what's this near is looked at, nothing if it's 0.
void game::watch_objects(uint32_t play, Vec place, float reach) {
    now++;
    if (play != seen_play) shapes.clear();
    seen_play = play;
    middle = place;
    range = reach;
    if (now % 200 == 0) std::erase_if(shapes, [](const auto& one) { return one.second.frame + 1 < now; });
}

// Those drawn after Link are from the last frame
void game::objects_near(std::vector<Triangle>& out, Vec place, float reach) {
    for (const auto& [actor, shape] : shapes) {
        if (shape.frame + 1 < now) continue;
        for (const Triangle& t : shape.triangles) {
            float height = dot(place - t.a, t.up);
            if (height <= 0 || height > reach) continue;
            if (std::max({ t.a.x, t.b.x, t.c.x }) < place.x - reach || std::min({ t.a.x, t.b.x, t.c.x }) > place.x + reach ||
                std::max({ t.a.z, t.b.z, t.c.z }) < place.z - reach || std::min({ t.a.z, t.b.z, t.c.z }) > place.z + reach) continue;
            out.push_back(t);
        }
    }
}

extern "C" void ut_object_begin(uint8_t* rdram, uint32_t play, uint32_t actor) {
    started = 0;
    int category = MEM_BU(actor_category, at(actor));
    if (range <= 0 || play != seen_play || (category != 0 && category != 1 && category != 6 && category != 10 && category != 11)) return;
    Vec way = vec(rdram, actor + actor_pos) - middle;
    if (dot(way, way) > (range + 200) * (range + 200)) return;
    started = word(rdram, word(rdram, play) + solid_list);
}

extern "C" void ut_object_end(uint8_t* rdram, uint32_t play, uint32_t actor) {
    if (started == 0) return;
    uint32_t end = word(rdram, word(rdram, play) + solid_list);
    if (end > started && end - started < 0x8000) {
        Shape& shape = shapes[actor];
        shape.frame = now;
        shape.triangles.clear();
        Reader reader{ rdram, shape.triangles };
        for (int i = 0; i < 16; i++) reader.segments[i] = word(rdram, segment_table + i * 4);
        reader.read(started, end, 0);
    }
    started = 0;
}
