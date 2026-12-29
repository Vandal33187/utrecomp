// Light from the visor of a character that's drawn in place of Link (option "visor" of the mod, see link_model.cpp).
//
// The game's rooms aren't lit while it runs, their brightness is painted on. So the light on floors and walls is drawn over
// them: the part of the area's collision that's in the shape of the visor is cut into small triangles, each corner gets as bright as the
// light there is, and that's added to the picture. Whatever is behind something else stays dark. People and things are lit
// by a light of the game's own that is kept in front of the visor.

#include <algorithm>
#include <cmath>
#include <vector>

#include "librecomp/addresses.hpp"

#include "game.h"
#include "link_model.h"
#include "ut.h"
#include "visor.h"

using namespace game;

namespace {
constexpr uint32_t play_lights = 0x7A8, play_collision = 0x7C0;
constexpr float reach = 460, bright = 0.26f, on_people = 0.35f;

// The light has the shape of the visor: three slits that go up at the sides. In front of the visor, for a distance of one.
struct Slit {
    float middle, side; // how high
};
constexpr Slit slits[] = { { 0.21f, 0.28f }, { -0.02f, 0.05f }, { -0.25f, -0.19f } };
constexpr float thick = 0.03f, thin = 0.017f, bend = 0.29f, bent = 0.35f, wide = 0.5f; // half of the height, and where it bends
// Up close the edges are sharp, farther away the light spreads out. Beyond the edge of a slit it gets darker over this distance:
constexpr float sharp = 0.014f, soft = 0.16f;
constexpr float steps[] = { 0, 0.014f, 0.045f, 0.09f, sharp + soft }; // and that's cut here, corners in between are blended
constexpr int most_triangles = 3000, buffers = 4;
constexpr uint32_t buffer_size = most_triangles * 48 + most_triangles / 10 * 88 + 0x100;

struct {
    uint32_t play = 0;
    Vec at, ahead;
    uint32_t color = 0;
    bool on = false;
} visor;
uint32_t memory = 0;
int shown = 0;

bool blocked(const std::vector<Triangle>& walls, const Triangle* own, Vec from, Vec to) {
    Vec way = (to - from) * 0.96f;
    for (const Triangle& t : walls) {
        if (&t == own) continue;
        float along = dot(way, t.up);
        if (along > -0.001f) continue;
        float s = dot(t.a - from, t.up) / along;
        if (s <= 0.02f || s >= 1) continue;
        Vec p = from + way * s;
        if (dot(cross(t.b - t.a, p - t.a), t.up) >= 0 && dot(cross(t.c - t.b, p - t.b), t.up) >= 0 && dot(cross(t.a - t.c, p - t.c), t.up) >= 0) return true;
    }
    return false;
}

// It can only be seen in the dark: 1 there, 0 where it's bright
float darkness(uint8_t* rdram, uint32_t play, Vec place) {
    constexpr float dark = 0.13f, light = 0.21f;
    float here = brightness(rdram, play, place);
    if (here < 0) return 0;
    float t = std::clamp((light - here) / (light - dark), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

struct Corner {
    Vec at;
    float light;
};

struct Drawing {
    uint8_t* rdram = nullptr;
    std::vector<Triangle> walls;
    std::vector<Corner> corners;

    Vec right, up; // of the visor
    const Slit* slit = nullptr;

    // Middle and half of the height of the slit, this far to a side
    static float bent_at(float x) { return std::clamp((std::abs(x) - bend) / (bent - bend), 0.0f, 1.0f); }
    float high(float x) const { return slit->middle + (slit->side - slit->middle) * bent_at(x); }
    static float half(float x) { return thick + (thin - thick) * bent_at(x); }

    Corner lit(const Triangle& wall, Vec p) const {
        Vec way = p - visor.at;
        float far = std::sqrt(dot(way, way)), depth = dot(way, visor.ahead);
        if (far >= reach || far < 1 || depth < 0.1f) return { p, 0 };
        float x = dot(way, right) / depth, y = dot(way, up) / depth;
        float over = std::max(std::abs(y - high(x)) - half(x), 0.0f), past = std::max(std::abs(x) - wide, 0.0f);
        float spread = sharp + soft * std::pow(far / reach, 1.2f), out = std::sqrt(over * over + past * past) / spread;
        if (out >= 1) return { p, 0 };
        float inside = (1 - out) * (1 - out) * (1 + 2 * out) * std::sqrt(thick / (thick + (spread - sharp) * 0.5f));
        way = way * (1 / far);
        float left = 1 - far / reach;
        float light = inside * left * (0.35f + 0.65f * std::max(-dot(way, wall.up), 0.0f));
        if (light > 0.004f) light *= darkness(rdram, visor.play, p);
        if (light > 0.004f && blocked(walls, &wall, visor.at, p)) light = 0;
        return { p, light };
    }
    // Longer sides are cut in the middle, finer near the light
    void add(const Triangle& wall, const Corner& a, const Corner& b, const Corner& c, int depth) {
        if ((int)corners.size() >= most_triangles * 3) return;
        const Corner* p[3] = { &a, &b, &c };
        float longest = 0;
        int side = 0;
        for (int i = 0; i < 3; i++) {
            Vec d = p[(i + 1) % 3]->at - p[i]->at;
            float length = dot(d, d);
            if (length > longest) longest = length, side = i;
        }
        longest = std::sqrt(longest);
        Vec middle = (a.at + b.at + c.at) * (1 / 3.0f), way = middle - visor.at;
        float far = std::sqrt(dot(way, way));
        if (far - longest > reach) return;
        if (longest > 24 + far * 0.12f && depth < 14) {
            const Corner &from = *p[side], &to = *p[(side + 1) % 3], &other = *p[(side + 2) % 3];
            Corner half = lit(wall, (from.at + to.at) * 0.5f);
            add(wall, from, half, other, depth + 1);
            add(wall, half, to, other, depth + 1);
            return;
        }
        if (a.light + b.light + c.light < 0.006f) return;
        for (const Corner* corner : p) corners.push_back(*corner);
    }
    // What of the shape is between four directions from the visor
    static void cut(std::vector<Vec>& shape, const Vec (&edge)[4]) {
        static std::vector<Vec> left;
        Vec inside = edge[0] + edge[1] + edge[2] + edge[3];
        for (int i = 0; i < 4 && !shape.empty(); i++) {
            Vec side = cross(edge[i], edge[(i + 1) % 4]);
            if (dot(side, inside) < 0) side = side * -1.0f;
            left.clear();
            for (size_t k = 0; k < shape.size(); k++) {
                Vec from = shape[k], to = shape[(k + 1) % shape.size()];
                float a = dot(from - visor.at, side), b = dot(to - visor.at, side);
                if (a >= 0) left.push_back(from);
                if ((a >= 0) != (b >= 0)) left.push_back(from + (to - from) * (a / (a - b)));
            }
            shape.swap(left);
        }
    }
    // The part of a wall that's in one piece of a slit, which has four corners
    void add_piece(const Triangle& wall, const std::vector<Vec>& all, const Vec (&edge)[4]) {
        static std::vector<Vec> shape;
        static std::vector<Corner> bright;
        shape = all;
        cut(shape, edge);
        if (shape.size() < 3) return;
        bright.clear();
        for (Vec p : shape) bright.push_back(lit(wall, p));
        for (size_t k = 1; k + 1 < shape.size(); k++) add(wall, bright[0], bright[k], bright[k + 1], 0);
    }
    void add_wall(const Triangle& wall) {
        // no part of it can be lit farther out than the light spreads at its farthest corner
        float far = 0;
        for (Vec p : { wall.a, wall.b, wall.c }) far = std::max(far, dot(p - visor.at, p - visor.at));
        float spread = sharp + soft * std::pow(std::min(std::sqrt(far) / reach, 1.0f), 1.2f);
        // Only what's in reach of the whole light, and where that is
        float most_x = wide + spread, top = slits[0].side + thick + spread, bottom = slits[2].middle - thick - spread;
        auto corner_way = [&](float x, float y) { return visor.ahead + right * x + up * y; };
        static std::vector<Vec> all;
        all.assign({ wall.a, wall.b, wall.c });
        cut(all, { corner_way(-most_x, bottom), corner_way(most_x, bottom), corner_way(most_x, top), corner_way(-most_x, top) });
        if (all.size() < 3) return;
        float low[2] = { 1e9f, 1e9f }, upper[2] = { -1e9f, -1e9f };
        for (Vec p : all) {
            Vec way = p - visor.at;
            float depth = std::max(dot(way, visor.ahead), 0.01f), place[2] = { dot(way, right) / depth, dot(way, up) / depth };
            for (int i = 0; i < 2; i++) low[i] = std::min(low[i], place[i]), upper[i] = std::max(upper[i], place[i]);
        }
        std::vector<float> x{ -bent, -bend, bend, bent };
        int out = 0;
        for (float step : steps) {
            x.insert(x.begin(), -wide - step);
            x.push_back(wide + step);
            out++;
            if (step >= spread) break;
        }
        for (const Slit& one : slits) {
            slit = &one;
            for (int sign : { -1, 1 }) {
                for (int k = 0; k < out; k++) {
                    auto y = [&](float x, int row) { return high(x) + (float)sign * (row == 0 ? 0 : half(x) + steps[row - 1]); };
                    auto way = [&](float x, int row) { return corner_way(x, y(x, row)); };
                    for (size_t i = 0; i + 1 < x.size(); i++) {
                        auto [least, most] = std::minmax({ y(x[i], k), y(x[i + 1], k), y(x[i], k + 1), y(x[i + 1], k + 1) });
                        if (x[i + 1] < low[0] || x[i] > upper[0] || most < low[1] || least > upper[1]) continue;
                        add_piece(wall, all, { way(x[i], k), way(x[i + 1], k), way(x[i + 1], k + 1), way(x[i], k + 1) });
                    }
                }
            }
        }
    }
};

// The game's list of lights. Ours is only taken out by the game when the area is left, with all others.
void light_people(uint8_t* rdram, uint32_t play, float strength) {
    uint32_t node = memory + buffer_size * buffers, info = node + 0x10, head = play + play_lights;
    bool in = false;
    uint32_t n = word(rdram, head);
    for (int i = 0; i < 64 && n >= 0x80000000u && !in; i++, n = word(rdram, n + 8)) in = n == node;
    MEM_B(0, at(info)) = 0; // a point without a glow
    Vec p = visor.at + visor.ahead * 80;
    const float place[3] = { p.x, p.y, p.z };
    for (int i = 0; i < 3; i++) {
        MEM_H(2 + i * 2, at(info)) = (int16_t)std::lround(std::clamp(place[i], -32000.0f, 32000.0f));
        MEM_B(8 + i, at(info)) = (int8_t)(int)((float)(visor.color >> (16 - i * 8) & 0xFF) * strength * on_people);
    }
    MEM_B(11, at(info)) = 0;
    MEM_H(12, at(info)) = visor.on ? 210 : 0;
    if (in || !visor.on) return;
    uint32_t first = word(rdram, head);
    MEM_W(0, at(node)) = (int32_t)info;
    MEM_W(4, at(node)) = 0;
    MEM_W(8, at(node)) = (int32_t)first;
    if (first >= 0x80000000u) MEM_W(4, at(first)) = (int32_t)node;
    MEM_W(0, at(head)) = (int32_t)node;
}
} // namespace

void ut::visor_light(uint32_t play, const float place[3], const float ahead[3], uint32_t color) {
    Vec to = normal({ ahead[0], ahead[1], ahead[2] });
    visor.ahead = visor.play == play && dot(visor.ahead, to) > 0 ? normal(visor.ahead + to * 1.5f) : to;
    visor.at = { place[0], place[1], place[2] };
    visor.play = play;
    visor.color = color;
    visor.on = true;
}

// After Link was drawn
void game::visor_draw(uint8_t* rdram, uint32_t play) {
    watch_objects(play, visor.at, visor.on && visor.play == play ? reach : 0);
    if (memory == 0) {
        if (!visor.on) return;
        void* block = recomp::alloc(rdram, buffer_size * buffers + 0x40);
        if (block == nullptr) return;
        memory = 0x80000000u + (((uint32_t)((uint8_t*)block - rdram) + 15) & ~15u);
        for (uint32_t i = 0; i < 0x30; i += 4) MEM_W(0, at(memory + buffer_size * buffers + i)) = 0;
    }
    light_people(rdram, play, visor.on ? std::max(darkness(rdram, play, visor.at), darkness(rdram, play, visor.at + visor.ahead * 80)) : 0);
    if (!visor.on || visor.play != play) return;
    visor.on = false; // until it's drawn again

    uint32_t area = word(rdram, play + play_collision), camera = word(rdram, play + play_camera);
    if (area < 0x80000000u || camera < 0x80000000u) return;
    uint32_t points = word(rdram, area + 0x10), polygons = word(rdram, area + 0x18);
    int count = MEM_HU(0x14, at(area));
    if (points < 0x80000000u || polygons < 0x80000000u) return;
    static Drawing drawing;
    drawing.rdram = rdram;
    drawing.walls.clear();
    drawing.corners.clear();
    auto point = [&](int i) { return Vec{ (float)MEM_H(0, at(points + i * 6)), (float)MEM_H(2, at(points + i * 6)), (float)MEM_H(4, at(points + i * 6)) }; };
    for (int i = 0; i < count; i++) {
        uint32_t polygon = polygons + i * 16;
        Vec up{ MEM_H(8, at(polygon)) / 32767.0f, MEM_H(10, at(polygon)) / 32767.0f, MEM_H(12, at(polygon)) / 32767.0f };
        float height = dot(visor.at, up) + MEM_H(14, at(polygon));
        if (height < 0 || height > reach) continue;
        Vec a = point(MEM_HU(2, at(polygon)) & 0x1FFF), b = point(MEM_HU(4, at(polygon)) & 0x1FFF), c = point(MEM_HU(6, at(polygon)) & 0x1FFF);
        Vec d = visor.at;
        if (std::max({ a.x, b.x, c.x }) < d.x - reach || std::min({ a.x, b.x, c.x }) > d.x + reach || std::max({ a.y, b.y, c.y }) < d.y - reach ||
            std::min({ a.y, b.y, c.y }) > d.y + reach || std::max({ a.z, b.z, c.z }) < d.z - reach || std::min({ a.z, b.z, c.z }) > d.z + reach) continue;
        drawing.walls.push_back({ a, b, c, up });
    }
    // Doors often have a wall nobody sees in front of them, so that Link stops there. The light goes through that one.
    static std::vector<Triangle> objects;
    objects.clear();
    objects_near(objects, visor.at, reach);
    std::erase_if(drawing.walls, [&](const Triangle& t) {
        // They often reach below the floor or beyond the door, so not all of it has to have the door behind it
        int points = 0, covered = 0;
        for (int i = 0; i < 5; i++) {
            for (int k = 0; k < 5 - i; k++) {
                Vec p = t.a + (t.b - t.a) * (((float)i + 0.33f) / 5) + (t.c - t.a) * (((float)k + 0.33f) / 5);
                points++;
                for (const Triangle& o : objects) {
                    if (dot(o.up, t.up) < 0.9f) continue;
                    float height = dot(p - o.a, o.up);
                    if (height < 0.0f || height > 30.0f || dot(cross(o.b - o.a, p - o.a), o.up) < 0 || dot(cross(o.c - o.b, p - o.b), o.up) < 0 || dot(cross(o.a - o.c, p - o.c), o.up) < 0) continue;
                    covered++;
                    break;
                }
            }
        }
        return covered * 2 >= points;
    });
    drawing.walls.insert(drawing.walls.end(), objects.begin(), objects.end());
    // A picture on a wall has a surface of its own a bit in front. It's lit with the wall, or it would be twice.
    auto over_another = [&](const Triangle& t) {
        Vec middle = (t.a + t.b + t.c) * (1 / 3.0f);
        for (Vec corner : { t.a, t.b, t.c }) {
            Vec p = corner + (middle - corner) * 0.05f;
            bool over = false;
            for (const Triangle& o : drawing.walls) {
                float height = dot(p - o.a, o.up);
                if (&o == &t || dot(o.up, t.up) < 0.98f || height < 0.05f || height > 3.0f) continue;
                over |= dot(cross(o.b - o.a, p - o.a), o.up) >= 0 && dot(cross(o.c - o.b, p - o.b), o.up) >= 0 && dot(cross(o.a - o.c, p - o.c), o.up) >= 0;
            }
            if (!over) return false;
        }
        return true;
    };
    std::vector<Triangle> lit;
    for (const Triangle& t : drawing.walls) {
        if (!over_another(t)) lit.push_back(t);
    }
    drawing.walls = std::move(lit);
    drawing.right = normal(cross({ 0, 1, 0 }, visor.ahead));
    drawing.up = cross(visor.ahead, drawing.right);
    for (const Triangle& wall : drawing.walls) drawing.add_wall(wall);
    int triangles = (int)drawing.corners.size() / 3;
    if (triangles == 0) return;

    List list(rdram, play, 0x2D0);
    if (!list.room(0x200)) return;
    shown = (shown + 1) % buffers;
    uint32_t corners = memory + shown * buffer_size, commands = corners + triangles * 48, now = commands, matrix = list.take(64);
    Vec middle{ std::round(visor.at.x / 256) * 256, std::round(visor.at.y / 256) * 256, std::round(visor.at.z / 256) * 256 }, eye = vec(rdram, camera + 0x5C);
    write_matrix(rdram, matrix, { { 0.125f, 0, 0 }, { 0, 0.125f, 0 }, { 0, 0, 0.125f }, middle });
    ut::name_matrix(matrix, 0x182, true);
    for (size_t i = 0; i < drawing.corners.size(); i++) {
        const Corner& corner = drawing.corners[i];
        Vec toward = eye - corner.at;
        float far = std::sqrt(dot(toward, toward));
        Vec p = (corner.at + toward * (std::min(0.3f + far * 0.001f, far * 0.5f) / std::max(far, 1.0f)) - middle) * 8;
        const float place[3] = { p.x, p.y, p.z };
        uint32_t to = corners + (uint32_t)i * 16;
        for (int k = 0; k < 3; k++) MEM_H(k * 2, at(to)) = (int16_t)std::lround(std::clamp(place[k], -32000.0f, 32000.0f));
        MEM_H(6, at(to)) = 0;
        MEM_W(8, at(to)) = 0;
        MEM_W(12, at(to)) = (int32_t)(visor.color << 8 | (uint32_t)std::lround(std::min(corner.light * bright, 1.0f) * 255));
    }
    auto command = [&](uint32_t w0, uint32_t w1) {
        MEM_W(0, at(now)) = (int32_t)w0;
        MEM_W(4, at(now)) = (int32_t)w1;
        now += 8;
    };
    for (int from = 0; from < triangles; from += 10) {
        int some = std::min(triangles - from, 10);
        command(0x01000000 | (some * 3) << 12 | (some * 3) << 1, corners + from * 48);
        for (int i = 0; i < some; i++) command(0x05000000 | (i * 6) << 16 | (i * 6 + 2) << 8 | (i * 6 + 4), 0);
    }
    command(0xDF000000, 0);

    list.high_memory(true);
    list.add(0xE7000000, 0);
    list.add(0xE3000A01, 0);
    list.add(0xE200001C, 0x005A4E50); // added to what's there, only where a surface is really drawn
    list.add(0xEE000000, 0x5A5A0000 | 10 * 16); // where the picture is up to this far from the collision, see RasterPS.hlsl
    list.add(0xFCFFFFFF, 0xFFFE793C); // only the corners' colors
    list.add(0xD9000000, 0x00200005);
    list.add(0xDA380003, matrix);
    list.add(0xDE000000, commands);
    list.add(0xE7000000, 0);
    list.add(0xEE000000, 0);
    list.high_memory(false);
    list.done();
}
