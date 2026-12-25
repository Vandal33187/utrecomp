#include "patches.h"
#include "title_light.h"
#include "title_light_data.h"

// The title scene is graded dark and lit where the sun comes into the clearing: a warm pool where each shaft lands,
// a little light on what they pass through, and some sun through the leaves nearby. It's baked into the room's vertex
// colors once when the room loads, since changing them while the game runs flickers (RT64 can be reading them as
// they're written). The shafts themselves are drawn by the UI over the scene.

static f32 clampf(f32 x, f32 lo, f32 hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

// how far a point is inside a shaft, 1 at the center and 0 outside
static f32 in_shaft(const TitleShaft* shaft, f32 x, f32 y, f32 z) {
    f32 ax = kTitleSunDir[0] * TITLE_SHAFT_LENGTH;
    f32 ay = kTitleSunDir[1] * TITLE_SHAFT_LENGTH;
    f32 az = kTitleSunDir[2] * TITLE_SHAFT_LENGTH;
    f32 px = x - shaft->groundX;
    f32 py = y - TITLE_CLEARING_Y;
    f32 pz = z - shaft->groundZ;
    f32 t = clampf((px * ax + py * ay + pz * az) / (ax * ax + ay * ay + az * az), 0.0f, 1.0f);
    f32 dx = px - ax * t;
    f32 dy = py - ay * t;
    f32 dz = pz - az * t;
    // narrower toward the top, matching how they're drawn
    f32 half = shaft->width * (1.0f - 0.62f * t) * 0.5f;

    return clampf(1.0f - sqrtf(dx * dx + dy * dy + dz * dz) / half, 0.0f, 1.0f);
}

f32 Tml_TitleLightAt(f32 x, f32 y, f32 z) {
    f32 light = 0.0f;
    f32 above = y - TITLE_CLEARING_Y;
    f32 dapple;
    s32 i;

    for (i = 0; i < TITLE_SHAFT_COUNT; i++) {
        const TitleShaft* s = &kTitleShafts[i];
        f32 dx = (x - s->groundX) / (s->width * 0.45f);
        f32 dz = (z - s->groundZ) / (s->width * 0.45f);
        f32 pool = 1.0f - (dx * dx + dz * dz);

        if (pool > 0.0f && above < 120.0f) {
            light += pool * s->strength * 1.6f;
        }
        light += in_shaft(s, x, y, z) * s->strength * 0.35f;
    }

    // patches of sun through the leaves
    dapple = sinf(x * 0.0105f) + sinf(z * 0.0127f + 1.3f) + sinf((x - z) * 0.0071f + 2.1f);
    dapple = clampf((dapple - 1.6f) / 0.8f, 0.0f, 1.0f);
    light += dapple * 0.15f;
    return light;
}
