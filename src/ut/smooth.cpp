// Names the game's matrices so RT64 can draw frames in between the 20 the game makes. The hooks are in
// tools/recomp/ut.toml.
//
// To move something smoothly the renderer has to know which matrix of the last frame was the same thing. Every matrix
// the game computes gets an id here made of the actor (or particle) being drawn, the limb, and how many matrices came
// before it. The ids are kept beside the game's memory by the address of the matrix, where the renderer looks them up.
// Matrices without one are matched by the renderer's own guess.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <unordered_map>
#include <vector>

#include "recomp.h"

#include "hle/rt64_transform_group.h"

#include <ultramodern/ultramodern.hpp>

#include "link_turns.h"
#include "ut.h"

namespace {
constexpr uint32_t snap = RT64::HostTransformSnapBit;
constexpr uint32_t ids_size = 0x800000 >> 3;
constexpr uint32_t effect_info = 0x800F9FF0; // the particle table's address

// Farther than this in one frame is a jump to somewhere else
constexpr float actor_jump = 200.0f, particle_jump = 60.0f;

struct Vec {
    float x, y, z;
};

// what's being drawn
struct Context {
    uint32_t owner = 0;
    uint32_t skeleton = 0, limb = 0, phase = 0;
    float jump = actor_jump;
};
enum { phase_own = 0, phase_post_limb = 1, phase_shadow = 2 };

struct Group {
    uint32_t frame = 0;
    uint32_t count = 0, last_count = 0;
};
struct Seen {
    uint32_t frame;
    Vec position;
};
struct Named {
    uint32_t slot;
    uint32_t group;
};
struct Particle {
    uint32_t serial = 0;
    int type = -1, life = 0;
};
struct Camera {
    uint32_t frame = 0;
    Vec eye{}, forward{};
    float moved = 0.0f;
};

std::unique_ptr<uint32_t[]> ids;
link_turns::Body body;
bool body_on = false; // Link is being drawn
uint32_t frame = 1;
uint32_t serial = 0;
Context context;
std::vector<Context> outer;
std::unordered_map<uint32_t, uint32_t> actors; // address to serial
std::unordered_map<uint32_t, Particle> particles;
std::unordered_map<uint32_t, Group> groups;
std::unordered_map<uint32_t, Seen> seen;
std::unordered_map<uint32_t, Camera> cameras;
std::vector<Named> named;

uint32_t mix(uint32_t hash, uint32_t value) {
    hash ^= value + 0x9E3779B9u + (hash << 6) + (hash >> 2);
    hash *= 0x85EBCA6Bu;
    return hash ^ (hash >> 15);
}

float load_float(uint8_t* rdram, gpr address) {
    union {
        int32_t i;
        float f;
    } value;
    value.i = MEM_W(0, address);
    return value.f;
}

Vec load_vec(uint8_t* rdram, gpr address) {
    return { load_float(rdram, address), load_float(rdram, ADD32(address, 4)), load_float(rdram, ADD32(address, 8)) };
}

float distance(const Vec& a, const Vec& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

uint32_t slot_of(gpr address) {
    return ((uint32_t)address & 0x1FFFFFFF) >> 3;
}
} // namespace

extern "C" void ut_smooth_actor_new(gpr actor) {
    actors[(uint32_t)actor] = ++serial;
}

extern "C" void ut_smooth_actor_begin(uint8_t* rdram, gpr actor) {
    outer.push_back(context);
    uint32_t& number = actors[(uint32_t)actor];
    if (number == 0) {
        number = ++serial;
    }
    context = {};
    context.owner = mix(0x41, number);
}

extern "C" void ut_smooth_actor_shadow(void) {
    context.skeleton = context.limb = 0;
    context.phase = phase_shadow;
}

extern "C" void ut_smooth_actor_end(void) {
    context = {};
    if (!outer.empty()) {
        context = outer.back();
        outer.pop_back();
    }
}

// The sky, the sun, its flare and the glow of lights go along with the camera. Zero for what is somewhere else every frame, like rain
extern "C" void ut_smooth_scenery(int kind) {
    context = {};
    context.owner = kind != 0 ? mix(0x53, (uint32_t)kind) : 0;
}

extern "C" void ut_smooth_skeleton(void) {
    context.skeleton++;
    context.limb = 0;
    context.phase = phase_own;
}

extern "C" void ut_smooth_limb(gpr limb) {
    context.limb = (uint32_t)limb + 1;
    context.phase = phase_own;
}

extern "C" void ut_smooth_post_limb(void) {
    context.phase = phase_post_limb;
}

extern "C" void ut_smooth_particle(uint8_t* rdram, gpr index) {
    gpr table = MEM_W(0, (gpr)(int32_t)effect_info);
    gpr effect = ADD32(table, (int32_t)index * 0x60);
    int life = MEM_H(0x5C, effect), type = MEM_BU(0x5F, effect);
    // The slots are reused. A particle's life only counts down, so it's a new one if that went up.
    Particle& particle = particles[(uint32_t)index];
    if (particle.serial == 0 || type != particle.type || life > particle.life) {
        particle.serial = ++serial;
    }
    particle.type = type;
    particle.life = life;
    context = {};
    context.owner = mix(0x50, particle.serial);
    context.jump = particle_jump;
}

// src is the matrix in floats, dst where the renderer reads it
extern "C" void ut_smooth_matrix(uint8_t* rdram, gpr src, gpr dst) {
    uint32_t slot = slot_of(dst);
    if (ids == nullptr || slot >= ids_size) {
        return;
    }
    ids[slot] = 0;
    link_turns::map[slot] = body_on ? body.number : 0;
    if (context.owner == 0) {
        return;
    }
    uint32_t key = mix(mix(mix(context.owner, context.skeleton), context.limb), context.phase);
    Group& group = groups[key];
    if (group.frame != frame) {
        group.last_count = group.frame == frame - 1 ? group.count : 0;
        group.count = 0;
        group.frame = frame;
    }
    uint32_t id = mix(key, group.count++) & ~snap;
    if (id == 0) {
        id = 1;
    }

    Vec position = load_vec(rdram, ADD32(src, 0x30));
    uint32_t flag = 0;
    auto [it, added] = seen.try_emplace(id, Seen{ frame, position });
    if (!added) {
        if (it->second.frame == frame - 1 && !(distance(it->second.position, position) < context.jump)) {
            flag = snap;
        }
        it->second = { frame, position };
    }
    ids[slot] = id | flag;
    named.push_back({ slot, key });
}

// A matrix of something the port draws itself. The id has to be the same every frame.
void ut::name_matrix(uint32_t address, uint32_t id, bool jumped, int limb) {
    uint32_t slot = slot_of((gpr)(int32_t)address);
    if (ids == nullptr || slot >= ids_size) return;
    if (limb != 0) body.limb(limb, nullptr);
    link_turns::map[slot] = limb != 0 ? body.number : 0;
    ids[slot] = (mix(0x4E, id) & ~snap) | (jumped ? snap : 0);
}

// The parts of the body are moved around their joints, see link_turns.h
void ut::link_drawn(bool on) {
    body_on = on;
    body.number = 0;
}
void ut::link_drawn_limb(int limb, const float* matrix) {
    if (!body_on) return;
    if (limb == 1) body.root(matrix, frame);
    else body.limb(limb, matrix);
}

// Memory for this frame's display lists, whatever was there is gone
extern "C" void ut_smooth_alloc(uint8_t* rdram, gpr gfx_ctx, gpr size) {
    uint32_t end = (uint32_t)MEM_W(0x2C4, gfx_ctx) & 0x1FFFFFFF;
    uint32_t start = end - (((uint32_t)size + 15) & ~15u);
    if (ids != nullptr && start < end && end <= 0x800000) {
        std::fill(&ids[start >> 3], &ids[end >> 3], 0);
        std::fill(&link_turns::map[start >> 3], &link_turns::map[end >> 3], 0);
    }
}

extern "C" void ut_smooth_camera(uint8_t* rdram, gpr view, gpr matrix) {
    uint32_t slot = slot_of(matrix);
    if (ids == nullptr || slot >= ids_size) {
        return;
    }
    Vec eye = load_vec(rdram, ADD32(view, 0x28)), at = load_vec(rdram, ADD32(view, 0x34));
    float length = std::max(distance(eye, at), 0.001f);
    Vec forward = { (at.x - eye.x) / length, (at.y - eye.y) / length, (at.z - eye.z) / length };
    Camera& camera = cameras[(uint32_t)view];
    bool cut = false;
    if (camera.frame == frame) {
        return;
    }
    if (camera.frame == frame - 1) {
        float moved = distance(eye, camera.eye);
        float turned =
            forward.x * camera.forward.x + forward.y * camera.forward.y + forward.z * camera.forward.z;
        // A camera that was slow and is suddenly far away, or one that turned a lot. Targeting swings it by about 100 units
        // and 30 degrees in the first frame, that isn't one.
        cut = moved > 300.0f || (moved > 150.0f && moved > camera.moved * 4.0f) || turned < 0.34f ||
              (turned < 0.71f && moved > 40.0f && camera.moved < 10.0f);
        static const bool log = getenv("UT_CUTS") != nullptr;
        if (log && (cut || moved > 40.0f || turned < 0.94f)) {
            static const auto start = std::chrono::steady_clock::now();
            fprintf(stderr, "camera %.2f: %s, moved %.0f after %.0f, turned %.0f\n",
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(),
                    cut ? "cut" : "kept", moved, camera.moved,
                    std::acos(std::clamp(turned, -1.0f, 1.0f)) * 57.3f);
        }
        camera.moved = cut ? 0.0f : moved;
    } else {
        cut = true;
        camera.moved = 0.0f;
    }
    ut::camera_cuts += cut;
    camera.frame = frame;
    camera.eye = eye;
    camera.forward = forward;
    ids[slot] = cut ? snap : 0;
}

extern "C" void ut_smooth_frame(void) {
    if (ids == nullptr) {
        ids = std::make_unique<uint32_t[]>(ids_size);
        link_turns::start();
        RT64::hostTransformIds = ids.get();
    }
    // With one matrix more or less than last frame the others would be mistaken for their neighbors
    for (const Named& name : named) {
        const Group& group = groups[name.group];
        if (group.last_count != 0 && group.last_count != group.count) {
            ids[name.slot] |= snap;
        }
        ut::snapped_matrices += (ids[name.slot] & snap) != 0;
    }
    ut::named_matrices += (int)named.size();
    named.clear();
    outer.clear();
    context = {};
    if (seen.size() > 20000) {
        std::erase_if(seen, [](const auto& entry) { return frame - entry.second.frame > 2; });
        std::erase_if(groups, [](const auto& entry) { return frame - entry.second.frame > 2; });
    }
    if (actors.size() > 20000) {
        actors.clear();
    }
    frame++;
}

// The blur of the title screen draws the last picture over the new one. With frames in between that happens more often and the
// trail would be gone sooner, so each time it's stronger. alpha: 0 to 255, for the frames the game makes itself.
extern "C" uint32_t ut_blur(uint8_t* rdram, uint32_t alpha) {
    constexpr uint32_t registers = 0x8014A8C0;
    alpha &= 0xFF;
    if (alpha == 0 || alpha == 255) return alpha;
    int refreshes = std::clamp((int)MEM_H(0x110, (gpr)MEM_W(0, (gpr)(int32_t)registers)), 1, 6); // of 60 a second for each frame
    float frames = std::max((float)ultramodern::get_target_framerate(60 / refreshes) * refreshes / 60.0f, 1.0f);
    return (uint32_t)std::clamp((int)std::lround(std::pow(alpha / 255.0f, 1.0f / frames) * 255.0f), (int)alpha, 252);
}
