// How bright the area is at a place, for the visor's light (visor.cpp).
//
// The game doesn't know: its light settings, which people are lit with, are the same in a snowfield and in a dark cellar. What makes
// a room dark is the color painted on its corners and its textures. So the room's display lists are read once when it's loaded,
// and the brightness of its surfaces is kept in boxes of space.

#include <unordered_map>
#include <vector>

#include "game.h"

using namespace game;

namespace {
constexpr float box = 80;
constexpr uint32_t play_scene_data = 0xB0, play_rooms = 0x11CE8, room_size = 0x14, room_shape = 8, room_data = 0xC;

struct Amount {
    float sum = 0, weight = 0;
};
struct Hash {
    size_t operator()(uint64_t v) const { return (size_t)((v ^ v >> 31) * 0x9E3779B97F4A7C15ull >> 20); }
};
using Boxes = std::unordered_map<uint64_t, Amount, Hash>;
Boxes boxes;

uint64_t key(int x, int y, int z) { return (uint64_t)(x & 0x1FFFFF) << 42 | (uint64_t)(y & 0x1FFFFF) << 21 | (uint64_t)(z & 0x1FFFFF); }
int box_of(float v) { return (int)std::floor(v / box); }
float gray(float r, float g, float b) { return r * 0.3f + g * 0.59f + b * 0.11f; }

struct Reader {
    uint8_t* rdram;
    uint32_t scene, room;

    struct Corner {
        Vec at;
        float light;
    } corners[64];
    uint32_t image = 0, loaded = 0, palette = 0, tile = 0;
    uint32_t width = 32, height = 32;
    uint32_t mix0 = 0, mix1 = 0;
    float paint = 1, texture = 1;
    bool texture_known = false, normals = false;
    int commands = 0;
    std::unordered_map<uint64_t, float> textures;

    uint32_t address(uint32_t a) const {
        uint32_t offset = a & 0xFFFFFF, segment = a >> 24;
        uint32_t out = segment == 2 ? scene + offset : segment == 3 ? room + offset : segment == 0x80 ? a : 0;
        return out >= 0x80000000u && out < 0x807FFF00u ? out : 0;
    }
    int byte(uint32_t a) const { return a < 0x80800000u ? (int)MEM_BU(0, at(a)) : 0; }
    int half(uint32_t a) const { return a < 0x807FFFFFu ? (int)MEM_HU(0, at(a & ~1u)) : 0; }

    // Average over the texture, less where it's see-through
    float average() {
        uint32_t from = address(loaded), format = tile >> 21 & 7, size = tile >> 19 & 3, colors = address(palette);
        if (from == 0 || (format == 2 && colors == 0)) return 0.5f;
        uint64_t name = (uint64_t)from << 32 | (colors & 0xFFFFFF) << 5 | format << 2 | size;
        if (auto found = textures.find(name); found != textures.end()) return found->second;
        uint32_t count = std::clamp(width * height, 1u, 4096u), step = std::max(count / 300, 1u) | 1;
        float sum = 0, weight = 0;
        auto rgba16 = [&](int c) {
            if (c & 1) sum += gray(c >> 11 & 31, c >> 6 & 31, c >> 1 & 31) / 31, weight += 1;
        };
        for (uint32_t i = 0; i < count; i += step) {
            int v = size == 0 ? byte(from + i / 2) >> (i & 1 ? 0 : 4) & 15 : size == 1 ? byte(from + i) : half(from + i * (size == 3 ? 4 : 2));
            if (format == 2) {
                rgba16(half(colors + v * 2));
            } else if (format == 0 && size == 2) {
                rgba16(v);
            } else if (format == 0) {
                sum += gray((float)(v >> 8), (float)(v & 255), (float)byte(from + i * 4 + 2)) / 255, weight += 1;
            } else {
                float light = format == 3 ? (size == 0 ? (v >> 1) / 7.0f : size == 1 ? (v >> 4) / 15.0f : (v >> 8) / 255.0f) : size == 0 ? v / 15.0f : v / 255.0f;
                sum += light, weight += 1;
            }
        }
        return textures[name] = weight > 0 ? sum / weight : 0.5f;
    }

    void triangle(int a, int b, int c) {
        if (a > 63 || b > 63 || c > 63) return;
        const Corner &p = corners[a], &q = corners[b], &r = corners[c];
        uint32_t uses = 0; // what the color is made of: 1 and 2 textures, 3 one color, 4 the corners
        for (uint32_t i : { mix0 >> 20 & 15, mix0 >> 15 & 31, mix0 >> 5 & 15, mix0 & 31, mix1 >> 28 & 15, mix1 >> 15 & 7, mix1 >> 24 & 15, mix1 >> 6 & 7 }) uses |= 1u << i;
        if (!texture_known) texture = average(), texture_known = true;
        float times = ((uses & 6) != 0 ? texture : 1) * ((uses & 8) != 0 ? paint : 1);
        bool painted = (uses & 16) != 0;
        Vec u = q.at - p.at, v = r.at - p.at, w = r.at - q.at, over = cross(u, v);
        float area = std::sqrt(dot(over, over)), longest = std::sqrt(std::max({ dot(u, u), dot(v, v), dot(w, w) }));
        int n = std::clamp((int)std::ceil(longest / (box * 0.7f)), 1, 40);
        float weight = area / (float)(n * n);
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < n - i; k++) {
                float s = ((float)i + 0.33f) / (float)n, t = ((float)k + 0.33f) / (float)n;
                Vec at = p.at + u * s + v * t;
                float light = (painted ? p.light * (1 - s - t) + q.light * s + r.light * t : 1) * times;
                Amount& to = boxes[key(box_of(at.x), box_of(at.y), box_of(at.z))];
                to.sum += light * weight;
                to.weight += weight;
            }
        }
    }

    void read(uint32_t list, int depth) {
        for (uint32_t now = address(list); now != 0 && now < 0x807FFFF0u && commands < 60000; now += 8, commands++) {
            uint32_t w0 = word(rdram, now), w1 = word(rdram, now + 4);
            switch (w0 >> 24) {
                case 0x01: {
                    int count = w0 >> 12 & 0xFF, first = (int)(w0 >> 1 & 0x7F) - count;
                    uint32_t from = address(w1);
                    if (from == 0 || first < 0 || first + count > 64) break;
                    for (int i = 0; i < count; i++, from += 16) {
                        corners[first + i].at = { (float)(int16_t)half(from), (float)(int16_t)half(from + 2), (float)(int16_t)half(from + 4) };
                        corners[first + i].light = normals ? 0.6f : gray((float)byte(from + 12), (float)byte(from + 13), (float)byte(from + 14)) / 255;
                    }
                    break;
                }
                case 0x06: triangle(w1 >> 17 & 127, w1 >> 9 & 127, w1 >> 1 & 127); [[fallthrough]];
                case 0x05: triangle(w0 >> 17 & 127, w0 >> 9 & 127, w0 >> 1 & 127); break;
                case 0xD9: normals = ((normals ? 0x20000u : 0u) & w0 | w1) & 0x20000u; break;
                case 0xDE:
                    if (depth < 8) read(w1, depth + 1);
                    if ((w0 >> 16 & 0xFF) != 0) return;
                    break;
                case 0xDF: return;
                case 0xF0: palette = image; break;
                case 0xF2:
                    if ((w1 >> 24 & 7) == 0) width = ((w1 >> 12 & 0xFFF) >> 2) + 1, height = ((w1 & 0xFFF) >> 2) + 1, texture_known = false;
                    break;
                case 0xF3: case 0xF4: loaded_last = image; break;
                case 0xF5:
                    if ((w1 >> 24 & 7) == 0) tile = w0, loaded = loaded_last, texture_known = false;
                    break;
                case 0xFA: paint = gray((float)(w1 >> 24), (float)(w1 >> 16 & 0xFF), (float)(w1 >> 8 & 0xFF)) / 255; break;
                case 0xFC: mix0 = w0, mix1 = w1; break;
                case 0xFD: image = w1; break;
            }
        }
    }
    uint32_t loaded_last = 0;

    void read_room() {
        // Some rooms have no shape of their own, the game keeps the last one's then
        uint32_t shape = 0;
        for (int i = 0; i < 32 && shape == 0; i++) {
            int command = byte(room + i * 8);
            if (command == 0x14) return;
            if (command == 0x0A) shape = address(word(rdram, room + i * 8 + 4));
        }
        if (shape == 0) return;
        int type = byte(shape), count = byte(shape + 1);
        uint32_t entry = address(word(rdram, shape + 4));
        if (entry == 0 || (type != 0 && type != 2)) return; // the third kind is a picture
        for (int i = 0; i < count; i++, entry += type == 0 ? 8 : 16) {
            uint32_t solid = word(rdram, entry + (type == 0 ? 0 : 8));
            if (solid != 0) read(solid, 0);
        }
    }
};
} // namespace

// 0 is black, 1 is white. Less than 0 if nothing is there.
float game::brightness(uint8_t* rdram, uint32_t play, Vec place) {
    static uint64_t last[4];
    uint64_t now[4] = { (uint64_t)word(rdram, play + play_scene_data) << 16 | (uint16_t)MEM_H(play_scene, at(play)), play };
    for (int i = 0; i < 2; i++) {
        uint32_t room = play + play_rooms + i * room_size;
        now[2 + i] = (int8_t)MEM_B(0, at(room)) < 0 ? 0 : (uint64_t)word(rdram, room + room_data) << 32 | word(rdram, room + room_shape) ^ (uint32_t)MEM_BU(0, at(room)) << 24;
    }
    if (memcmp(last, now, sizeof(now)) != 0) {
        memcpy(last, now, sizeof(now));
        boxes.clear();
        for (int i = 0; i < 2; i++) {
            uint32_t room = play + play_rooms + i * room_size, data = word(rdram, room + room_data);
            if (now[2 + i] == 0 || data < 0x80000000u || data >= 0x80800000u) continue;
            Reader reader{ rdram, word(rdram, play + play_scene_data), data };
            reader.read_room();
        }
        // A bit of what's around, so it changes slowly from place to place
        Boxes smooth;
        for (const auto& [name, amount] : boxes) {
            int x = (int)(name >> 42 & 0x1FFFFF), y = (int)(name >> 21 & 0x1FFFFF), z = (int)(name & 0x1FFFFF);
            for (int i = 0; i < 27; i++) {
                int a = i % 3 - 1, b = i / 3 % 3 - 1, c = i / 9 - 1;
                float part = 1.0f / (float)(1 << (std::abs(a) + std::abs(b) + std::abs(c)));
                Amount& to = smooth[key(x + a, y + b, z + c)];
                to.sum += amount.sum * part;
                to.weight += amount.weight * part;
            }
        }
        boxes = std::move(smooth);
    }
    Vec p = place * (1 / box) - Vec{ 0.5f, 0.5f, 0.5f };
    int x = (int)std::floor(p.x), y = (int)std::floor(p.y), z = (int)std::floor(p.z);
    float sum = 0, weight = 0;
    for (int i = 0; i < 8; i++) {
        int a = i & 1, b = i >> 1 & 1, c = i >> 2;
        auto found = boxes.find(key(x + a, y + b, z + c));
        if (found == boxes.end() || found->second.weight <= 0) continue;
        float part = std::abs(1 - a - (p.x - x)) * std::abs(1 - b - (p.y - y)) * std::abs(1 - c - (p.z - z)) + 0.001f;
        sum += found->second.sum / found->second.weight * part;
        weight += part;
    }
    if (weight <= 0) return -1;
    float light = sum / weight;
    // Fog lies over it, seen from the camera
    constexpr uint32_t fog_color = 0x7AF, fog_near = 0x7B2, fog_far = 0x7B4;
    uint32_t camera = word(rdram, play + play_camera);
    float near = (float)MEM_H(fog_near, at(play)), last_seen = std::max((float)MEM_H(fog_far, at(play)), 100.0f);
    if (camera < 0x80000000u || near >= 999) return light;
    Vec way = place - vec(rdram, camera + 0x5C);
    float depth = std::max(std::sqrt(dot(way, way)), 10.0f), shown = last_seen / (last_seen - 10) * (1 - 10 / depth) * 1000;
    float fog = std::clamp((shown - near) / (1000 - near), 0.0f, 1.0f);
    float color = gray((float)MEM_BU(fog_color, at(play)), (float)MEM_BU(fog_color + 1, at(play)), (float)MEM_BU(fog_color + 2, at(play))) / 255;
    return light * (1 - fog) + color * fog;
}
