// Draws another character in place of Link (link.bin in an .rtz). The game goes on moving Link's skeleton, and every bone of
// the new model hangs on one of Link's limbs.
//
// The game's drawing of Link is followed limb by limb: where each is, and what would be drawn. Body parts are left out, a
// sword, shield or bow in a hand is kept, although the game has those in one display list with the hand: whatever has a
// texture of Link's own body is taken out of the list. A part of the new model is drawn if the game would have drawn that
// limb, so in first person it's only the arms.
//
// link.bin, little endian: "LNK1", Header, for both ages (grown up first) every bone as int32 limb + 3x4 floats that take the
// model to the limb, then the data for the N64's memory with vertices, textures and display lists, which find the data in
// segment 0xA and the matrices of this frame in segment 0xB. The memory is above the N64's 8 MB.
//
// "LNK3" has Tools after the Header: hands that are closed around something, and what's drawn in place of the game's swords.
//
// "LNK2" is a whole model for both ages, made by tools/player_model.py. After the Header comes Whole with the parts of each age,
// with other hands for open, closed and holding a bottle, and the pictures for eyes and mouth, which are chosen as Link's are.
//
// "LNK4" is the same for somebody from the game itself, made by tools/game_character.py. After Whole comes Own. Model and
// textures are loaded from the player's ROM, the file only says where on Link they go: the data is just short display lists
// that call the ones of the object in segment 6, which find the matrices in segment 0xD. The eyes are in the object too.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "recomp.h"
#include "librecomp/addresses.hpp"
#include "librecomp/mods.hpp"

#include "game.h"
#include "link_model.h"
#include "ut.h"

namespace {
constexpr uint32_t save_age = 0x80149D94, segments = 0x80151F08, matrix_top = 0x80155D54;
constexpr uint32_t disp_p = 0x2C0, disp_d = 0x2C4;
constexpr int limb_count = 22, limb_head = 11, limb_hat = 12, limb_sheath = 20, limb_left = 16, limb_right = 19;
constexpr int max_looks = 2, bar_count = 10, ring_count = 8;
constexpr uint32_t save_health_capacity = 0x80149DBE, save_health = 0x80149DC0, save_magic_level = 0x80149DC2, save_magic = 0x80149DC3;
constexpr uint32_t hand_lists = 0x8010B8A4; // by model type, each a list for grown up, child and the same from afar
constexpr int left_open = 0, left_bottle = 9, right_open = 10; // model types
constexpr int first_sword = 2;
constexpr uint32_t games_weapon = 0x80000000, usual_arm = 0x40000000;
constexpr uint32_t first_bow = 0x8010B89C, first_hookshot = 0x06071FD0;
constexpr uint32_t link_pos = 0x24, link_floor = 0x80;
constexpr uint32_t link_was_hit = 0x4AD, link_hit_by = 0x4D8; // of the cylinder around Link: flags, and what hit it
constexpr uint32_t kind_explosion = 8; // the only kind of damage bombs do, enemies' attacks have many
constexpr uint32_t play_game_over = 0x10A48; // 1 to 19 from Link's death until the area starts again, from 20 on a fairy helps
constexpr int big_hit = 6 * 16; // six hearts
constexpr float longer_forearm = 176; // the same as in the model

struct Header {
    uint32_t bones, data_size;
    uint32_t setup, finish; // display lists before and after the parts
    uint32_t parts[max_looks][limb_count]; // for each look (helmet, bare head) what hangs on a limb, 0 for nothing
    uint32_t lights, bars[bar_count], ring[ring_count]; // on the back: setup, health from the bottom, magic
};
struct Whole {
    uint32_t parts[2][3][limb_count];
    struct {
        uint32_t eyes[8], mouths[4];
        uint32_t aiming[2]; // the right arm in first person with the bow or slingshot, and with the hookshot, 0 for the usual one.
                            // The highest bit is for the game's own weapon with it, the next one for the usual arm too.
    } ages[2];
};
struct Tools {
    uint32_t fists[3]; // left and right, and the right one in first person
    uint32_t swords[2][3]; // for each age by model type, from first_sword on
};
struct Own {
    uint32_t object, color; // color is the environment color the game draws it with, for when the tunic's isn't known
    uint32_t hide[2][8]; // for the options "swords" and "mask": the commands in the object that draw them, 0 for none
    struct { uint32_t colors, count, command; } reds[2]; // palettes with red that gets the tunic's color, and what loads them
    // With empty hands: how far the shoulders come in for each age, the angle the arms stay out, and how much of the bend in
    // the elbows goes
    float shoulders[2], down, elbows;
    uint32_t plain; // the color command under the swords, it gets the tunic's color
};
struct Bone {
    int32_t limb;
    float to_limb[12];
};
struct Model {
    Header header;
    bool is_whole = false;
    Whole whole{};
    Tools tools{};
    Own own{}; // object 0 for none
    bool has(int age) const { return !is_whole || whole.parts[age][0][limb_head] != 0; }
    std::vector<Bone> bones[2];
    std::vector<uint8_t> data;
    std::string mod;
};

std::mutex mutex;
std::shared_ptr<const Model> current;

struct Vec {
    float x, y, z;
    Vec operator+(Vec o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vec operator-(Vec o) const { return { x - o.x, y - o.y, z - o.z }; }
    Vec operator*(float f) const { return { x * f, y * f, z * f }; }
};
Vec cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec normal(Vec a) { return a * (1.0f / std::max(std::sqrt(dot(a, a)), 1e-6f)); }
Vec turned(Vec v, Vec axis, float angle) {
    float c = std::cos(angle), s = std::sin(angle);
    return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1 - c));
}

// What comes off when there's no health left, from which limb on, and how thick it is there
struct Cut {
    uint32_t limbs;
    int first;
    float radius;
};
constexpr uint32_t bit(int limb) { return 1u << limb; }
constexpr Cut cuts[] = {
    { bit(15) | bit(16), 15, 2.0f }, { bit(18) | bit(19), 18, 2.0f }, { bit(14) | bit(15) | bit(16), 14, 2.7f },
    { bit(17) | bit(18) | bit(19), 17, 2.7f }, { bit(8) | bit(9), 8, 3.0f }, { bit(5) | bit(6), 5, 3.0f }, { bit(11), 11, 2.6f },
};
constexpr Cut torn[] = { // all at once
    { bit(14) | bit(15) | bit(16), 14, 2.7f }, { bit(17) | bit(18) | bit(19), 17, 2.7f },
    { bit(7) | bit(8) | bit(9), 7, 3.8f }, { bit(4) | bit(5) | bit(6), 4, 3.8f }, { bit(11), 11, 2.6f },
};
constexpr int torn_by_hit = 4; // the head only comes off when nothing is left to carry it
struct Drop {
    Vec at, speed;
    float size;
    bool lies;
};
struct Piece {
    const Cut* cut;
    Vec from, at, speed, axis;
    float angle, turning;
    float limbs[limb_count][16]; // where they are now
};
enum class Death { Usual, BigHit, Explosion };
struct {
    std::vector<Piece> pieces; // what came off, empty if Link is well
    uint32_t gone = 0; // the limbs that aren't on the body
    bool burst = false; // no body either
    int frames = 0;
    float limbs[limb_count][16]; // as they were then
    float floor = 0, pool = 0;
    Vec pool_at{};
    std::vector<Drop> drops;
} wound;
Death death = Death::Usual; // what took the last of the health
uint32_t last_play = 0;

float chance(float from, float to) { return from + (to - from) * (float)rand() / (float)RAND_MAX; }
Vec place_of(const float* limb) { return { limb[12], limb[13], limb[14] }; }
Vec along(const float* limb) { return normal({ limb[0], limb[1], limb[2] }); } // to the next joint

// this drawing of Link
struct {
    std::shared_ptr<const Model> model;
    uint32_t play = 0;
    bool link = false; // whoever it is drawn as
    bool bare_back = false; // no sword and shield there, they would cover the lights
    bool child = false;
    bool head_only = false; // the child's body stays Link's
    int hands[2]{}; // left and right: open, closed, with a bottle
    uint32_t aiming = 0; // the part for first person
    uint32_t sword = 0; // the part in place of the game's sword
    int eyes = 0, mouth = 0;
    uint32_t tunic = 0; // its color
    bool holds = false; // something is in one of the hands
    bool have[limb_count]{}, shown[limb_count]{};
    float limbs[limb_count][16];
} drawing;
std::unordered_set<uint64_t> skin; // textures of Link's body, see content()

gpr at(uint32_t address) { return (gpr)(int32_t)address; }
uint32_t word(uint8_t* rdram, uint32_t address) { return (uint32_t)MEM_W(0, at(address)); }

void set_real(uint8_t* rdram, uint32_t address, float value) {
    int32_t bits;
    memcpy(&bits, &value, 4);
    MEM_W(0, at(address)) = bits;
}

float real(uint8_t* rdram, uint32_t address) {
    uint32_t bits = word(rdram, address);
    float value;
    memcpy(&value, &bits, 4);
    return value;
}

uint32_t address_of(uint8_t* rdram, uint32_t segmented) {
    if (segmented >> 24 >= 0x80) return segmented;
    return word(rdram, segments + (segmented >> 24 & 15) * 4) + (segmented & 0xFFFFFF) + 0x80000000u;
}

bool in_memory(uint32_t address) { return address >= 0x80000000u && address < 0x80800000u && address % 8 == 0; }

// Goes through a display list and the ones it calls. see(w0, w1, image) gets every command, with the texture in use.
template<class F> void follow(uint8_t* rdram, uint32_t list, F&& see) {
    uint32_t back[10], image = 0, loaded = 0;
    int depth = 0;
    for (int steps = 0; steps < 4000 && in_memory(list); steps++) {
        uint32_t w0 = word(rdram, list), w1 = word(rdram, list + 4);
        list += 8;
        switch (w0 >> 24) {
        case 0xDF:
            if (depth == 0) return;
            list = back[--depth];
            continue;
        case 0xDE:
            if (w1 >> 24 >= 8 && w1 >> 24 < 0x10) break; // short lists in segments that are only set in the display list
            if ((w0 >> 16 & 1) == 0) {
                if (depth == 10) return;
                back[depth++] = list;
            }
            list = address_of(rdram, w1);
            continue;
        case 0xFD: image = w1; break;
        case 0xF3: case 0xF4: loaded = image; break; // palettes come with F0
        }
        see(w0, w1, loaded);
    }
}

bool is_triangle(uint32_t w0) { uint32_t c = w0 >> 24; return c >= 5 && c <= 7; }

// A texture by what's in it, many lists bring their own copy of the same glove
uint64_t content(uint8_t* rdram, uint32_t image) {
    uint32_t from = address_of(rdram, image) & ~7u;
    if (!in_memory(from) || from > 0x807FFF00u) return image;
    uint64_t hash = 0xCBF29CE484222325u;
    for (int i = 0; i < 32; i++) hash = (hash ^ word(rdram, from + i * 4)) * 0x100000001B3u;
    return hash;
}

// What the game set up for Link's face and tunic, right before the skeleton
void face(uint8_t* rdram, uint32_t play) {
    uint32_t list = word(rdram, word(rdram, play) + disp_p), object = word(rdram, segments + 6 * 4) + 0x80000000u;
    bool eyes = false, mouth = false, tunic = false;
    drawing.eyes = drawing.mouth = 0;
    drawing.tunic = 0xFFFFFFFF;
    for (int i = 1; i <= 60 && in_memory(list - i * 8) && !(eyes && mouth && tunic); i++) {
        uint32_t w0 = word(rdram, list - i * 8), w1 = word(rdram, list - i * 8 + 4);
        uint32_t offset = w1 >> 24 == 6 ? w1 & 0xFFFFFF : (w1 | 0x80000000u) - object;
        if (w0 == 0xDB060020 && !eyes) {
            eyes = true;
            if (offset < 0x4000) drawing.eyes = (int)(offset / 0x800);
        } else if (w0 == 0xDB060024 && !mouth) {
            mouth = true;
            if (offset >= 0x4000 && offset < 0x5000) drawing.mouth = (int)((offset - 0x4000) / 0x400);
        } else if (w0 >> 24 == 0xFB && !tunic) {
            tunic = true;
            drawing.tunic = w1;
        }
    }
}

bool is_hand(uint8_t* rdram, int type, uint32_t list) {
    uint32_t lists = word(rdram, hand_lists + type * 4);
    if (list == 0 || !in_memory(lists & ~7u)) return false;
    for (int lod = 0; lod < 2; lod++) {
        if (word(rdram, lists + (drawing.child ? 4 : 0) + lod * 8) == list) return true;
    }
    return false;
}

// Which hand the game wants: 0 open, 1 closed, 2 with a bottle
int hand(uint8_t* rdram, uint32_t limb, uint32_t list) {
    auto is = [&](int type) { return is_hand(rdram, type, list); };
    if (limb == limb_left) return is(left_open) ? 0 : is(left_bottle) ? 2 : 1;
    return is(right_open) ? 0 : 1;
}

// Something in a hand, or an arm that has to stay where it is: climbing, carrying, swimming, riding, with the shield up
bool arms_busy(uint8_t* rdram, uint32_t play) {
    constexpr uint32_t flags = 0x680, more_flags = 0x684;
    constexpr uint32_t busy = 0x00000800 | 0x00000400 | 0x00002000 | 0x00004000 | 0x00200000 | 0x00400000 | 0x00800000 | 0x08000000 | 0x00000080;
    uint32_t link = word(rdram, play + 0x1C40);
    return drawing.holds || drawing.aiming != 0 || !drawing.shown[limb_head] || (word(rdram, link + flags) & busy) != 0 || (word(rdram, link + more_flags) & 0x10) != 0;
}

// Moves the arms closer to the body, their joints and the angle between them and the chest
void arms_in(const Own& own, int age, float how_much) {
    const float* chest = drawing.limbs[21];
    if (how_much <= 0 || !drawing.have[21]) return;
    Vec up = along(chest), front = normal({ chest[4], chest[5], chest[6] }), left = normal({ chest[8], chest[9], chest[10] });
    for (int side : { 1, -1 }) {
        int first = side > 0 ? 14 : 17;
        if (!drawing.have[first] || !drawing.have[first + 1] || !drawing.have[first + 2]) continue;
        // The elbow is nearly straight when she stands, and as bent as Link's when she runs
        Vec elbow = place_of(drawing.limbs[first + 1]), upper = normal(elbow - place_of(drawing.limbs[first]));
        Vec lower = normal(place_of(drawing.limbs[first + 2]) - elbow), hinge = cross(upper, lower);
        float sine = std::sqrt(dot(hinge, hinge)), bend = std::atan2(sine, dot(upper, lower));
        if (sine > 0.05f) {
            float back = -bend * own.elbows * how_much * std::clamp((1.9f - bend) / 0.6f, 0.0f, 1.0f);
            hinge = hinge * (1 / sine);
            for (int limb = first + 1; limb < first + 3; limb++) {
                for (int column = 0; column < 4; column++) {
                    float* to = drawing.limbs[limb] + column * 4;
                    Vec v{ to[0], to[1], to[2] };
                    v = column == 3 ? turned(v - elbow, hinge, back) + elbow : turned(v, hinge, back);
                    to[0] = v.x, to[1] = v.y, to[2] = v.z;
                }
            }
        }
        Vec joint = place_of(drawing.limbs[first]), arm = place_of(drawing.limbs[first + 1]) - joint;
        float out = std::atan2(dot(arm, left) * side, -dot(arm, up));
        float turn = out > own.down && out < 1.5f ? (own.down - out) * how_much : 0;
        Vec by = left * (-side * own.shoulders[age] * how_much);
        for (int limb = first; limb < first + 3; limb++) {
            for (int column = 0; column < 4; column++) {
                float* to = drawing.limbs[limb] + column * 4;
                Vec v{ to[0], to[1], to[2] };
                v = column == 3 ? turned(v - joint, front, turn * side) + joint + by : turned(v, front, turn * side);
                to[0] = v.x, to[1] = v.y, to[2] = v.z;
            }
        }
    }
}

uint32_t aims_with(uint8_t* rdram, uint32_t list) {
    if (drawing.shown[limb_head] || list == 0) return 0;
    const auto& own = drawing.model->whole.ages[drawing.child].aiming;
    if (list == word(rdram, first_bow + (drawing.child ? 4 : 0))) return own[0];
    return list == first_hookshot ? own[1] : 0;
}

// The same list without Link's body, 0 if nothing is left
uint32_t without_body(uint8_t* rdram, uint32_t gfx, uint32_t list, bool only_body = false) {
    std::vector<std::pair<uint32_t, uint32_t>> kept;
    bool any = false, body = false;
    uint32_t last = 0;
    follow(rdram, list, [&](uint32_t w0, uint32_t w1, uint32_t image) {
        if (is_triangle(w0)) {
            if (image != last) body = image != 0 && skin.contains(content(rdram, image));
            last = image;
            if (body != only_body) return;
            any = true;
        }
        kept.emplace_back(w0, w1);
    });
    if (!any) return 0;
    kept.emplace_back(0xDF000000, 0);
    uint32_t size = (uint32_t)kept.size() * 8, end = word(rdram, gfx + disp_d);
    if (end - word(rdram, gfx + disp_p) < size + 0x1000) return 0;
    uint32_t to = (end - size) & ~15u;
    MEM_W(0, at(gfx + disp_d)) = (int32_t)to;
    for (size_t i = 0; i < kept.size(); i++) {
        MEM_W(0, at(to + (uint32_t)i * 8)) = (int32_t)kept[i].first;
        MEM_W(4, at(to + (uint32_t)i * 8)) = (int32_t)kept[i].second;
    }
    return to;
}
} // namespace

// Every loss and gain of health, after what Link wears has halved it
extern "C" void ut_link_health(uint8_t* rdram, int change, int health) {
    if (change >= 0 || health + change > 0 || last_play == 0) return;
    uint32_t link = word(rdram, last_play + 0x1C40), by = word(rdram, link + link_hit_by);
    bool hit = (MEM_BU(0, at(link + link_was_hit)) & 2) != 0 && by >= 0x80000000u && by < 0x80800000u;
    death = hit && word(rdram, by) == kind_explosion ? Death::Explosion : -change >= big_hit ? Death::BigHit : Death::Usual;
}

// Takes one limb off, or all of them
static void wounds(Vec stands, float floor) {
    if (const char* test = getenv("UT_DEATH")) death = (Death)atoi(test);
    memcpy(wound.limbs, drawing.limbs, sizeof(wound.limbs));
    wound.frames = 0;
    wound.pool = 0;
    wound.drops.clear();
    wound.floor = std::abs(floor - stands.y) > 300.0f ? stands.y : floor;
    wound.burst = death == Death::Explosion;
    wound.gone = 0;
    auto take = [&](const Cut& cut) {
        Piece piece{ &cut };
        const float* limb = drawing.limbs[cut.first];
        piece.at = piece.from = place_of(limb) + along(limb) * 5.0f;
        float wide = death == Death::Usual ? 2 : 1;
        Vec away = normal({ piece.from.x - stands.x + chance(-wide, wide), 0, piece.from.z - stands.z + chance(-wide, wide) });
        if (wound.burst) piece.speed = away * chance(2.5f, 5.0f) + Vec{ 0, chance(7.0f, 12.0f), 0 };
        else if (death == Death::BigHit) piece.speed = away * chance(2.5f, 5.0f) + Vec{ 0, chance(5.0f, 9.0f), 0 };
        else piece.speed = away * chance(2.0f, 3.5f) + Vec{ 0, chance(5.0f, 7.0f), 0 };
        piece.axis = normal({ chance(-1, 1), chance(-0.3f, 0.3f), chance(-1, 1) });
        piece.turning = chance(0.25f, 0.45f);
        wound.gone |= cut.limbs;
        wound.pieces.push_back(piece);
    };
    if (death == Death::Usual) {
        const char* test = getenv("UT_CUT");
        take(cuts[(test != nullptr ? atoi(test) : rand()) % std::size(cuts)]);
    } else {
        for (int i = 0; i < (wound.burst ? (int)std::size(torn) : torn_by_hit); i++) take(torn[i]);
    }
    if (wound.burst) wound.gone = ~0u;
}

// Blood, the wounds and the limbs on their way. Goes on once for every frame of the area.
static void bleed(int frames) {
    if (wound.pieces.empty()) return;
    const bool many = wound.pieces.size() > 1;
    const Vec middle = place_of(wound.limbs[21]);
    for (; frames > 0; frames--) {
        wound.frames++;
        for (Piece& piece : wound.pieces) {
            piece.at = piece.at + piece.speed;
            piece.speed.y -= 1.0f;
            piece.angle += piece.turning;
            if (piece.at.y < wound.floor + 3.0f) {
                piece.at.y = wound.floor + 3.0f;
                piece.speed = { piece.speed.x * 0.5f, piece.speed.y < -2.5f ? -piece.speed.y * 0.3f : 0.0f, piece.speed.z * 0.5f };
                piece.turning *= 0.4f;
            }
            if (wound.burst && wound.frames > 14) continue; // only a trail in the air
            const float* stump = drawing.limbs[piece.cut->first];
            Vec at = wound.burst ? piece.at : place_of(stump), out = along(stump);
            int fresh = wound.burst ? 1 : wound.frames <= 6 ? (many ? 4 : 9) : wound.frames < 50 ? (wound.frames % 10 < 4 ? (many ? 1 : 3) : !many) : wound.frames < 160 ? wound.frames % (many ? 9 : 3) == 0 : 0;
            float force = wound.burst ? 1.5f : wound.frames <= 6 ? 5.0f : std::max(3.5f - wound.frames * 0.06f, 0.3f);
            for (int i = 0; i < fresh; i++) {
                Vec spread{ chance(-1, 1), chance(-0.6f, 1.2f), chance(-1, 1) };
                wound.drops.push_back({ at, out * (force * chance(0.4f, 1.0f)) + spread * (force * 0.35f), chance(0.35f, 0.9f), false });
            }
        }
        for (int i = 0; i < 30 && wound.burst && wound.frames <= 3; i++) { // what was the body
            Vec way = normal({ chance(-1, 1), chance(-0.4f, 1.3f), chance(-1, 1) });
            wound.drops.push_back({ middle + way * chance(0, 6), way * chance(2, 8), chance(0.5f, 1.3f), false });
        }
        for (Drop& drop : wound.drops) {
            if (drop.lies) continue;
            drop.at = drop.at + drop.speed;
            drop.speed.y -= 0.9f;
            if (drop.at.y <= wound.floor) {
                drop.at.y = wound.floor + chance(0.3f, 0.6f);
                drop.lies = true;
                drop.size *= chance(1.5f, 3.0f);
            }
        }
        if (wound.drops.size() > 170) wound.drops.erase(wound.drops.begin(), wound.drops.end() - 170);
        const int spreads = wound.burst ? 4 : 25; // from then on
        if (wound.frames == spreads) {
            Vec at = wound.burst ? middle : place_of(drawing.limbs[many ? 21 : wound.pieces[0].cut->first]);
            wound.pool_at = { at.x, wound.floor + 0.7f, at.z };
        }
        if (wound.frames > spreads) wound.pool = std::min(wound.pool + (wound.burst ? 1.2f : many ? 0.3f : 0.14f), many ? 24.0f : 17.0f);
    }
}

int ut::mod_choice(const std::string& mod, const char* option) {
    recomp::mods::ConfigValueVariant value = recomp::mods::get_mod_config_value(mod, option);
    const uint32_t* choice = std::get_if<uint32_t>(&value);
    return choice != nullptr ? (int)*choice : 0;
}

void ut::link_model_set(const std::string& mod, std::vector<char> file) {
    auto model = std::make_shared<Model>();
    Header& h = model->header;
    bool good = file.size() >= 4 + sizeof(Header) + std::max(sizeof(Whole), sizeof(Tools)) && memcmp(file.data(), "LNK", 3) == 0 && file[3] >= '1' && file[3] <= '4';
    size_t extra = 0;
    if (good && (file[3] == '2' || file[3] == '4')) {
        model->is_whole = true;
        memcpy(&model->whole, file.data() + 4 + sizeof(Header), sizeof(Whole));
        extra = sizeof(Whole);
        if (file[3] == '4') {
            good = file.size() >= 4 + sizeof(Header) + sizeof(Whole) + sizeof(Own);
            if (good) memcpy(&model->own, file.data() + 4 + sizeof(Header) + sizeof(Whole), sizeof(Own));
            good = good && model->own.object > 0 && model->own.object < 0x19E;
            extra += sizeof(Own);
        }
    } else if (good && file[3] == '3') {
        memcpy(&model->tools, file.data() + 4 + sizeof(Header), sizeof(Tools));
        extra = sizeof(Tools);
    }
    if (good) {
        memcpy(&h, file.data() + 4, sizeof(Header));
        good = h.bones > 0 && h.bones <= 64 && h.data_size <= 0x1000000 &&
               file.size() == 4 + sizeof(Header) + extra + (size_t)h.bones * 2 * sizeof(Bone) + h.data_size;
    }
    if (good) {
        const char* from = file.data() + 4 + sizeof(Header) + extra;
        for (auto& bones : model->bones) {
            bones.resize(h.bones);
            memcpy(bones.data(), from, h.bones * sizeof(Bone));
            from += h.bones * sizeof(Bone);
            for (const Bone& bone : bones) good &= bone.limb >= 0 && bone.limb < limb_count;
        }
        model->data.assign(from, from + h.data_size);
        model->mod = mod;
    }
    std::lock_guard lock{ mutex };
    current = good ? model : nullptr;
}

std::string ut::link_model_mod() {
    std::lock_guard lock{ mutex };
    return current ? current->mod : std::string();
}

bool ut::link_limb(int limb, float axes_and_place[16]) {
    if (!drawing.have[limb] || (wound.gone & bit(limb)) != 0) return false;
    memcpy(axes_and_place, drawing.limbs[limb], sizeof(drawing.limbs[limb]));
    return true;
}

// What a segment was set to so far in this frame's display list, which ends at `end`. 0 if it wasn't.
// The model borrows two segments, and some rooms still use them after Link (the Zonai arena).
static uint32_t segment_so_far(uint8_t* rdram, uint32_t graphics, uint32_t end, int segment) {
    constexpr uint32_t buffer = 0x2BC; // where the opaque display list starts
    uint32_t start = (uint32_t)MEM_W(0, at(graphics + buffer)), found = 0;
    if (start < 0x80000000u || start > end || end - start > 0x40000 || start % 8 != 0) return 0;
    for (uint32_t i = start; i < end; i += 8) {
        if ((uint32_t)MEM_W(0, at(i)) == (0xDB060000u | (uint32_t)segment * 4)) found = (uint32_t)MEM_W(4, at(i));
    }
    return found;
}

extern "C" void ut_link_begin(uint8_t* rdram, uint32_t play, uint32_t skeleton) {
    drawing.link = true;
    last_play = play;
    ut::link_drawn(true);
    {
        std::lock_guard lock{ mutex };
        drawing.model = current;
    }
    if (drawing.model && !drawing.model->has(word(rdram, save_age) != 0)) drawing.model = nullptr;
    static const bool dump = getenv("UT_LIMBS") != nullptr;
    std::fill(std::begin(drawing.have), std::end(drawing.have), false);
    std::fill(std::begin(drawing.shown), std::end(drawing.shown), false);
    if (!drawing.model && !dump && !ut::pinwheel_on) return; // that one is put on the head
    drawing.play = play;
    drawing.child = word(rdram, save_age) != 0;
    bool whole = drawing.model && drawing.model->is_whole;
    drawing.head_only = drawing.child && !whole;
    drawing.bare_back = drawing.model && !whole && !drawing.child && ut::mod_choice(drawing.model->mod, "back") == 0;
    if (!drawing.model) return;
    drawing.aiming = drawing.sword = 0;
    drawing.holds = false;
    if (whole) face(rdram, play);
    skin.clear();
    for (int limb = 1; limb < limb_count; limb++) {
        if (limb == limb_sheath) continue;
        uint32_t entry = address_of(rdram, word(rdram, skeleton + (limb - 1) * 4));
        for (int lod = 0; lod < 2; lod++) {
            uint32_t list = word(rdram, entry + 8 + lod * 4);
            if (list == 0) continue;
            follow(rdram, address_of(rdram, list), [&](uint32_t w0, uint32_t, uint32_t image) {
                if (is_triangle(w0) && image != 0) skin.insert(content(rdram, image));
            });
        }
    }
    auto textures = [&](uint32_t list) {
        std::unordered_set<uint64_t> found;
        if (list != 0) {
            follow(rdram, address_of(rdram, list), [&](uint32_t w0, uint32_t, uint32_t image) {
                if (is_triangle(w0) && image != 0) found.insert(content(rdram, image));
            });
        }
        return found;
    };
    for (int type : { 0, 1, 10, 11 }) { // open and closed hands have textures of their own
        uint32_t lists = word(rdram, hand_lists + type * 4);
        if (!in_memory(lists & ~7u)) continue;
        for (int lod = 0; lod < 2; lod++) skin.merge(textures(word(rdram, lists + (drawing.child ? 4 : 0) + lod * 8)));
    }
    if (!drawing.head_only) {
        // The arms in first person. The right hand is one list with the bow or the hookshot, both have the arm.
        for (uint32_t table : { 0x8010B87Cu, 0x8010B884u, 0x8010B88Cu, 0x8010B894u }) skin.merge(textures(word(rdram, table + (drawing.child ? 4 : 0))));
        std::unordered_set<uint64_t> bow = drawing.child ? std::unordered_set<uint64_t>() : textures(word(rdram, 0x8010B89C));
        for (uint32_t list : { 0x06050B98u, 0x06071FD0u }) {
            if (drawing.child) break;
            for (uint64_t image : textures(list)) {
                if (bow.contains(image)) skin.insert(image);
            }
        }
    }
}

// The matrix is the limb's. list is where the display list is that's drawn next.
extern "C" void ut_link_limb(uint8_t* rdram, uint32_t limb, uint32_t list) {
    uint32_t matrix = word(rdram, matrix_top);
    if (drawing.model && !drawing.model->is_whole && !drawing.child && (limb == limb_left || limb == limb_right) && drawing.have[limb - 1]) {
        // The forearms are longer than Link's, and the hands go along with all they hold
        for (int i = 0; i < 3; i++) set_real(rdram, matrix + (12 + i) * 4, real(rdram, matrix + (12 + i) * 4) + drawing.limbs[limb - 1][i] * longer_forearm);
    }
    if (drawing.link) {
        float place[16];
        for (int i = 0; i < 16; i++) place[i] = real(rdram, matrix + i * 4);
        ut::link_drawn_limb((int)limb, place);
    }
    if (drawing.play == 0 || limb >= limb_count) return;
    for (int i = 0; i < 16; i++) drawing.limbs[limb][i] = real(rdram, matrix + i * 4);
    drawing.have[limb] = true;
    uint32_t wanted = word(rdram, list);
    drawing.shown[limb] = wanted != 0;
    if (drawing.model && (limb == limb_left || limb == limb_right)) drawing.hands[limb == limb_right] = hand(rdram, limb, wanted);
    if (drawing.model && limb == limb_left && ut::mod_choice(drawing.model->mod, "sword") == 0) {
        for (int i = 0; i < 3 && drawing.sword == 0; i++) {
            if (is_hand(rdram, first_sword + i, wanted)) drawing.sword = drawing.model->tools.swords[drawing.child][i];
        }
    }
    if (drawing.model && limb == limb_left && drawing.sword != 0) {
        uint32_t left = drawing.head_only ? without_body(rdram, word(rdram, drawing.play), address_of(rdram, wanted), true) : 0;
        MEM_W(0, at(list)) = (int32_t)left;
    } else if (drawing.model && drawing.head_only) {
        if (limb == limb_head || limb == limb_hat) MEM_W(0, at(list)) = 0;
    } else if (drawing.bare_back && limb == limb_sheath) {
        MEM_W(0, at(list)) = 0;
    } else if (drawing.model && (wound.gone & bit(limb)) != 0) {
        MEM_W(0, at(list)) = 0; // with what the hand held
    } else if (drawing.model && drawing.model->is_whole && limb == limb_right && aims_with(rdram, wanted) != 0) {
        drawing.aiming = aims_with(rdram, wanted); // maybe with its own bow
        MEM_W(0, at(list)) = (drawing.aiming & games_weapon) ? (int32_t)without_body(rdram, word(rdram, drawing.play), address_of(rdram, wanted)) : 0;
    } else if (drawing.model && wanted != 0 && limb != limb_sheath) {
        uint32_t left = without_body(rdram, word(rdram, drawing.play), address_of(rdram, wanted));
        MEM_W(0, at(list)) = (int32_t)left;
        if (left != 0 && (limb == limb_left || limb == limb_right)) drawing.holds = true;
    }
}

// Returns true if someone else was drawn, then the gauntlets and boots Link wears over the body aren't
extern "C" int ut_link_end(uint8_t* rdram, recomp_context* ctx) {
    struct Done {
        ~Done() { ut::link_drawn(false); }
    } done;
    drawing.link = false;
    static std::shared_ptr<const Model> loaded;
    static uint32_t memory = 0, object = 0;
    static uint32_t last_frame = 0;
    if (drawing.play == 0) return 0;
    uint32_t play = drawing.play;
    drawing.play = 0;
    int age = word(rdram, save_age) != 0;
    if (static const bool dump = getenv("UT_LIMBS") != nullptr; dump) {
        static int count = 0;
        if (count++ % 100 == 50) {
            uint32_t link = word(rdram, play + 0x1C40);
            fprintf(stderr, "LIMBS age %d at %f %f %f yaw %d\n", age, real(rdram, link + 0x24), real(rdram, link + 0x28),
                    real(rdram, link + 0x2C), (int)MEM_H(0, at(link + 0xB6)));
            for (int limb = 1; limb < limb_count; limb++) {
                fprintf(stderr, "LIMB %d %d", limb, drawing.shown[limb]);
                for (float v : drawing.limbs[limb]) fprintf(stderr, " %f", v);
                fprintf(stderr, "\n");
            }
        }
    }
    if (static const bool dump = getenv("UT_SPIN") != nullptr; dump) {
        uint32_t link = word(rdram, play + 0x1C40);
        fprintf(stderr, "SPIN %u state %d yaw %d", word(rdram, play + 0x9C), (int)MEM_B(0, at(link + 0x843)), (int)MEM_H(0, at(link + 0xB6)));
        for (int limb : { 1, 11, 14, 15, 16 }) for (int i = 0; i < 15; i++) if (i % 4 != 3) fprintf(stderr, " %.4f", drawing.limbs[limb][i]);
        fprintf(stderr, "\n");
    }
    std::shared_ptr<const Model> model = std::move(drawing.model);
    drawing.model = nullptr;
    if (!model) return 0;
    const Header& h = model->header;
    if (loaded != model) {
        // The old one stays where it is, the renderer may still be reading it
        void* block = recomp::alloc(rdram, h.data_size + 16);
        if (block == nullptr) return 1;
        memory = 0x80000000u + (((uint32_t)((uint8_t*)block - rdram) + 15) & ~15u);
        for (uint32_t i = 0; i < h.data_size; i++) MEM_B(0, at(memory + i)) = (int8_t)model->data[i];
        object = model->own.object != 0 ? game::load_object(rdram, ctx, (int)model->own.object) : 0;
        loaded = model;
    }

    if (model->own.object != 0 && object == 0) return 0;
    if (model->own.object != 0) {
        for (int option = 0; option < 2; option++) {
            bool hidden = ut::mod_choice(model->mod, option == 0 ? "swords" : "mask") != 0;
            for (uint32_t command : model->own.hide[option]) {
                if (command != 0) MEM_W(0, at(object + command)) = hidden ? 0 : (int32_t)0xDE000000;
            }
        }
    }

    uint32_t frame = word(rdram, play + 0x9C); // counts the area's frames
    int health = MEM_H(0, at(save_health)), capacity = std::max<int>(MEM_H(0, at(save_health_capacity)), 1);
    uint32_t link = word(rdram, play + 0x1C40);
    // not in the pause menu, where Link is somewhere else
    Vec body = place_of(drawing.limbs[1]), stands{ real(rdram, link + link_pos), real(rdram, link + link_pos + 4), real(rdram, link + link_pos + 8) };
    bool in_area = std::sqrt(dot(body - stands, body - stands)) < 150.0f;
    // The game fills the health up again while Link still lies there, before the area starts anew
    int game_over = MEM_HU(0, at(play + play_game_over));
    bool alive = health > 0 && (game_over == 0 || game_over >= 20);
    if (alive || age != 0 || model->is_whole || ut::mod_choice(model->mod, "gore") != 0 || frame < last_frame) {
        wound.pieces.clear();
        wound.gone = 0;
        wound.burst = false;
        if (alive) death = Death::Usual;
    } else if (wound.pieces.empty() && health <= 0 && in_area && drawing.have[limb_head]) {
        wounds(stands, real(rdram, link + link_floor));
    }
    if (in_area && !model->is_whole && drawing.have[limb_head] && (wound.gone & bit(limb_head)) == 0 && ut::mod_choice(model->mod, "head") == 0 && ut::mod_choice(model->mod, "visor") == 0) {
        const float* head = drawing.limbs[limb_head];
        Vec front = along(head), up = normal(Vec{ -head[4], -head[5], -head[6] });
        Vec visor = place_of(head) + up * (drawing.child ? 7.0f : 9.0f) + front * 9.0f;
        const float place[3] = { visor.x, visor.y, visor.z }, ahead[3] = { front.x, front.y - 0.3f, front.z }; // a bit down
        ut::visor_light(play, place, ahead, 0x6CE8F0);
    }
    if (in_area) bleed(std::clamp((int)(frame - last_frame), 0, 3));
    uint32_t gone = in_area ? wound.gone : 0;
    const uint32_t sets = gone != 0 ? 1 + (uint32_t)wound.pieces.size() : 1; // of matrices
    for (Piece& piece : wound.pieces) {
        for (int limb = 1; limb < limb_count; limb++) {
            for (int column = 0; column < 4; column++) {
                const float* from = wound.limbs[limb] + column * 4;
                Vec v{ from[0], from[1], from[2] };
                v = column == 3 ? turned(v - piece.from, piece.axis, piece.angle) + piece.at : turned(v, piece.axis, piece.angle);
                piece.limbs[limb][column * 4] = v.x;
                piece.limbs[limb][column * 4 + 1] = v.y;
                piece.limbs[limb][column * 4 + 2] = v.z;
            }
        }
    }

    const bool own = model->own.object != 0;
    if (own) {
        static float in = 0;
        bool busy = arms_busy(rdram, play);
        if (!in_area) in = busy ? 0.0f : 1.0f;
        else in = std::clamp(in + (busy ? -0.34f : 0.2f) * std::clamp((int)(frame - last_frame), 0, 3), 0.0f, 1.0f);
        arms_in(model->own, age, in * in * (3 - 2 * in));
    }
    const uint32_t palettes = own ? 0x100 : 0; // after the matrices
    uint32_t gfx = word(rdram, play), size = h.bones * 64 * sets + palettes + (gone != 0 ? 0x4800 : 0);
    uint32_t list = word(rdram, gfx + disp_p), end = word(rdram, gfx + disp_d);
    if (end - list < size + (gone != 0 ? 0x3800 : 0x1000)) return 1;
    uint32_t matrices = (end - size) & ~15u;
    MEM_W(0, at(gfx + disp_d)) = (int32_t)matrices;
    // Whatever came off has a set of its own, the skin at the cut hangs on joints of both sides
    for (uint32_t n = 0; n < h.bones * sets; n++) {
        uint32_t i = n % h.bones, set = n / h.bones;
        const Bone& bone = model->bones[age][i];
        const float* limb = set > 0 ? wound.pieces[set - 1].limbs[bone.limb] : drawing.limbs[bone.limb];
        for (int column = 0; column < 4; column++) {
            float x = bone.to_limb[column], y = bone.to_limb[4 + column], z = bone.to_limb[8 + column], w = column == 3;
            for (int row = 0; row < 4; row++) {
                float value = row == 3 ? w : limb[row] * x + limb[4 + row] * y + limb[8 + row] * z + limb[12 + row] * w;
                int32_t fixed = (int32_t)std::lround(std::clamp(value, -32000.0f, 32000.0f) * 65536.0f);
                uint32_t place = matrices + n * 64 + (column * 4 + row) * 2;
                MEM_H(0, at(place)) = (int16_t)(fixed >> 16);
                MEM_H(32, at(place)) = (int16_t)fixed;
            }
        }
        ut::name_matrix(matrices + n * 64, 0x100 + (set > 0 ? 0x20 + set * 0x20 : 0) + i, frame - last_frame > 2 || (set > 0 && wound.frames <= 1),
                        n < h.bones ? bone.limb : 0);
    }
    last_frame = frame;
    if (own && model->own.plain != 0) MEM_W(0, at(object + model->own.plain + 4)) = (int32_t)(drawing.tunic == 0xFFFFFFFF ? model->own.color : drawing.tunic);
    // Red gets the tunic's color, light and dark as it is
    for (uint32_t n = 0; n < 2 && own; n++) {
        const auto& red = model->own.reds[n];
        if (red.count == 0) continue;
        const uint32_t to = h.bones * 64 + n * 0x80, tunic = drawing.tunic == 0xFFFFFFFF ? 0xA02030FF : drawing.tunic;
        for (uint32_t i = 0; i < std::min<uint32_t>(red.count, 64); i++) {
            int color = MEM_HU(0, at(object + red.colors + i * 2));
            float parts[3] = { (float)(color >> 11 & 31), (float)(color >> 6 & 31), (float)(color >> 1 & 31) };
            float high = parts[0], low = std::min(parts[1], parts[2]), other = std::max(parts[1], parts[2]);
            if (high > 0 && other < high * 0.85f && parts[1] <= parts[2] + 0.5f) {
                float light = std::min(high / 17.0f, 1.3f), pale = low / high;
                color &= 1;
                for (int k = 0; k < 3; k++) {
                    float wanted = (tunic >> (24 - k * 8) & 255) / 255.0f;
                    color |= (int)std::lround(std::clamp(light * (wanted * (1 - pale) + pale) * 31.0f, 0.0f, 31.0f)) << (11 - k * 5);
                }
            }
            MEM_H(0, at(matrices + to + i * 2)) = (int16_t)color;
        }
        MEM_W(0, at(object + red.command + 4)) = (int32_t)(0x0D000000 + to);
    }

    auto command = [&](uint32_t w0, uint32_t w1) {
        MEM_W(0, at(list)) = (int32_t)w0;
        MEM_W(4, at(list)) = (int32_t)w1;
        list += 8;
    };
    const uint32_t before[2] = { segment_so_far(rdram, gfx, list, 0xA), segment_so_far(rdram, gfx, list, 0xB) };
    const uint32_t games[2] = { model->own.object != 0 ? segment_so_far(rdram, gfx, list, 6) : 0, model->own.object != 0 ? segment_so_far(rdram, gfx, list, 0xD) : 0 };
    int look = std::clamp(ut::mod_choice(model->mod, "head"), 0, max_looks - 1);
    command(0xE0525464, 0x10000064); // the renderer's extension on
    command(0x6400002C, 1); // addresses above 8 MB
    command(0xDB060028, memory);
    command(0xDB06002C, matrices);
    if (model->is_whole) {
        command(0xDB060020, (own ? object : memory) + model->whole.ages[age].eyes[drawing.eyes]);
        command(0xDB060024, memory + model->whole.ages[age].mouths[drawing.mouth]);
        if (own) {
            command(0xDB060018, object);
            command(0xDB060034, matrices);
        }
        command(0xFB000000, drawing.tunic);
    }
    command(0xDE000000, memory + h.setup);
    // The iron and hover boots have feet of their own in them, only grown Link's can be seen
    const bool boots = own && age == 0 && MEM_B(0x153, at(word(rdram, play + 0x1C40))) > 0;
    for (int limb = 0; limb < limb_count && model->is_whole; limb++) {
        int pose = limb == limb_left ? drawing.hands[0] : limb == limb_right ? drawing.hands[1] : 0;
        uint32_t part = model->whole.parts[age][pose][limb];
        if (drawing.aiming != 0 && limb > limb_left && limb <= limb_right && (drawing.aiming & usual_arm) == 0) part = 0;
        if (drawing.aiming != 0 && limb == limb_right) command(0xDE000000, memory + (drawing.aiming & 0xFFFFFF));
        if (boots && (limb == 6 || limb == 9)) part = 0;
        if (!drawing.shown[limb] || part == 0) continue;
        if (model->own.object != 0) { // some of the game's lists leave another color behind
            command(0xE7000000, 0);
            command(0xFB000000, drawing.tunic == 0xFFFFFFFF ? model->own.color : drawing.tunic);
        }
        command(0xDE000000, memory + part);
    }
    for (int limb = 0; limb < limb_count && !model->is_whole; limb++) {
        if (drawing.head_only && limb != limb_head) continue;
        uint32_t part = h.parts[look][limb];
        for (int side = 0; side < 2; side++) {
            uint32_t fist = model->tools.fists[side];
            if (side == 1 && !drawing.shown[limb_head] && !drawing.head_only) fist = model->tools.fists[2];
            if (limb == (side ? limb_right : limb_left) && drawing.hands[side] != 0 && fist != 0) part = fist;
        }
        if (drawing.shown[limb] && (gone & bit(limb)) == 0 && part != 0) command(0xDE000000, memory + part);
    }
    if (drawing.sword != 0 && (gone & bit(limb_left)) == 0) command(0xDE000000, memory + drawing.sword);
    if (gone != 0) {
        for (uint32_t set = 1; set < sets; set++) {
            command(0xE7000000, 0);
            command(0xDB06002C, matrices + h.bones * 64 * set);
            for (int limb = 0; limb < limb_count; limb++) {
                if ((wound.pieces[set - 1].cut->limbs & bit(limb)) != 0 && h.parts[look][limb] != 0) command(0xDE000000, memory + h.parts[look][limb]);
            }
        }
        command(0xE7000000, 0);
        command(0xDB06002C, matrices);
    }
    if (!drawing.child && drawing.shown[21] && (gone & bit(21)) == 0 && h.lights != 0) { // health and magic on the back
        float full = std::clamp((float)health / (float)capacity, 0.0f, 1.0f);
        int level = std::min<int>(MEM_BU(0, at(save_magic_level)), 2);
        float magic = level > 0 ? std::clamp((float)MEM_B(0, at(save_magic)) / (level * 48.0f), 0.0f, 1.0f) : 0.0f;
        uint32_t color = full > 0.5f ? 0x6CF0F0 : full > 0.25f ? 0xFF9428 : 0xFF2018;
        command(0xDE000000, memory + h.lights);
        auto light = [&](uint32_t part, uint32_t rgb, float amount) {
            uint32_t mixed = 0;
            for (int shift = 0; shift < 24; shift += 8) {
                mixed |= (uint32_t)std::lround((rgb >> shift & 255) * (0.1f + 0.9f * std::clamp(amount, 0.0f, 1.0f))) << shift;
            }
            command(0xE7000000, 0);
            command(0xFA000000, mixed << 8 | 255);
            command(0xDE000000, memory + part);
        };
        for (int i = 0; i < bar_count; i++) light(h.bars[i], color, full * bar_count - i);
        for (int i = 0; i < ring_count; i++) light(h.ring[i], 0x50D8F0, magic * ring_count - i);
    }
    if (gone != 0) {
        // Blood in 1/16 units around where Link was
        uint32_t to = matrices + h.bones * 64 * sets, matrix = to;
        Vec middle{ std::round(stands.x), std::round(stands.y), std::round(stands.z) };
        const float around[16] = { 1 / 16.0f, 0, 0, 0, 0, 1 / 16.0f, 0, 0, 0, 0, 1 / 16.0f, 0, middle.x, middle.y, middle.z, 1 };
        for (int i = 0; i < 16; i++) {
            int32_t fixed = (int32_t)std::lround(around[i] * 65536.0f);
            MEM_H(0, at(matrix + i * 2)) = (int16_t)(fixed >> 16);
            MEM_H(32, at(matrix + i * 2)) = (int16_t)fixed;
        }
        ut::name_matrix(matrix, 0x1F0, true);
        to += 64;
        const uint32_t limit = matrices + size - 0x200;
        command(0xDE000000, memory + h.lights);
        command(0xFC327FFF, 0xFFFFFC38); // a color, lit
        command(0xD9000000, 0x00230005); // both sides
        command(0xDA380003, matrix);
        auto corners = [&](const Vec* points, int count) {
            for (int i = 0; i < count; i++) {
                Vec p = (points[i] - middle) * 16.0f;
                const float parts[3] = { p.x, p.y, p.z };
                for (int k = 0; k < 3; k++) MEM_H(k * 2, at(to + i * 16)) = (int16_t)std::clamp(parts[k], -32000.0f, 32000.0f);
                MEM_H(6, at(to + i * 16)) = 0;
                MEM_W(8, at(to + i * 16)) = 0;
                MEM_W(12, at(to + i * 16)) = 0x007F00FF; // lit from above
            }
            command(0x01000000 | count << 12 | count << 1, to);
            to += count * 16;
        };
        auto round = [&](Vec centre, Vec a, Vec b, float radius, int sides, bool uneven) {
            if (to > limit) return;
            Vec points[13] = { centre };
            for (int i = 0; i < sides; i++) {
                float angle = i * 6.2831853f / sides, r = radius * (uneven ? 1.0f + 0.22f * std::sin(i * 2.4f + centre.x) : 1.0f);
                points[i + 1] = centre + a * (std::cos(angle) * r) + b * (std::sin(angle) * r);
            }
            corners(points, sides + 1);
            for (int i = 0; i < sides; i++) command(0x05000000 | (i + 1) << 9 | ((i + 1) % sides + 1) << 1, 0);
        };
        auto paint = [&](uint32_t rgb) {
            command(0xE7000000, 0);
            command(0xFA000000, rgb << 8 | 255);
        };
        paint(0x7A0608);
        if (wound.pool > 0) round(wound.pool_at, { 1, 0, 0 }, { 0, 0, 1 }, wound.pool, 12, true);
        for (const Piece& piece : wound.pieces) {
            for (int side = wound.burst ? 1 : 0; side < 2; side++) { // where it was cut, on both parts
                const float* limb = side == 0 ? drawing.limbs[piece.cut->first] : piece.limbs[piece.cut->first];
                Vec out = along(limb), a = normal(cross(out, std::abs(out.y) < 0.9f ? Vec{ 0, 1, 0 } : Vec{ 1, 0, 0 })), b = cross(out, a);
                if (side == 1) out = out * -1.0f;
                paint(0xA81212);
                round(place_of(limb) + out * 0.5f, a, b, piece.cut->radius, 10, false);
                paint(0xE8D8BC); // bone
                round(place_of(limb) + out * 0.8f, a, b, piece.cut->radius * 0.3f, 6, false);
            }
        }
        paint(0xA0080A);
        for (const Drop& drop : wound.drops) {
            if (to > limit) break;
            if (drop.lies) {
                round(drop.at, { 1, 0, 0 }, { 0, 0, 1 }, drop.size, 5, true);
                continue;
            }
            float s = drop.size;
            Vec back = drop.at - drop.speed * 0.35f; // drawn out behind
            const Vec points[4] = { back, drop.at + Vec{ s, 0, 0 }, drop.at + Vec{ -s * 0.5f, 0, s }, drop.at + Vec{ -s * 0.5f, s * 0.5f, -s } };
            corners(points, 4);
            command(0x06000204, 0x00000406);
            command(0x06000602, 0x00020406);
        }
    }
    command(0xDE000000, memory + h.finish);
    if (before[0] != 0) command(0xDB060028, before[0]);
    if (before[1] != 0) command(0xDB06002C, before[1]);
    if (model->own.object != 0) command(0xDB060018, games[0] != 0 ? games[0] : word(rdram, segments + 6 * 4) + 0x80000000u); // Link's again
    if (games[1] != 0) command(0xDB060034, games[1]); // the boots hang on his matrices
    command(0x6400002C, 0);
    command(0xE0525464, 0x20000000); // and off
    MEM_W(0, at(gfx + disp_p)) = (int32_t)list;
    return !drawing.head_only && !model->is_whole; // a whole model has Link's size, the boots fit
}
