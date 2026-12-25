#include "patches.h"
#include "saria_ending.h"

#include "actor.h"
#include "array_count.h"
#include "effect.h"
#include "play_state.h"
#include "rand.h"
#include "skin_matrix.h"

// Saria at the end of the game (TML's actor 0x12, Deep Woods). TML fades her out linearly over two seconds from alpha
// 200 at frame 250. Here she fades slower with easing and breaks up into motes of forest light. The ending's fireflies
// gather around her and carry her off, drawn by src/ui/ui_ending.cpp from her screen position. She doesn't move.
//
// TML's timer controls both her fade and the title after it, and nothing else. It's held for a while before the fade so
// she plays a little longer. Not before the title though, the game stops updating actors shortly after the title
// starts and it would never show. src/ui/ui_ending.cpp delays the title instead.

#define SARIA_TIMER(actor) (*(u32*)((u8*)(actor) + 0x260))
#define SARIA_ALPHA(actor) (*(s16*)((u8*)(actor) + 0x258))

enum {
    FADE_START = 250,
    FADE_FRAMES = 72,
    // TML's own fade, one step a frame, runs right after this every frame
    TML_FADE_STEP = 5,
    // fireflies start coming to her this long before she fades and leave a while after
    SIGNAL_START = FADE_START - 50,
    SIGNAL_END = FADE_START + FADE_FRAMES + 60,
    MOTES_END = FADE_START + FADE_FRAMES + 10,
    // hold before the fireflies start toward her
    FADE_HOLD_AT = SIGNAL_START - 20,
    FADE_DELAY = 24,
};

#define SARIA_START_ALPHA 200.0f
#define SARIA_HEIGHT 46.0f
#define SARIA_WIDTH 16.0f
// motes over the whole fade, most where she fades fastest
#define MOTE_TOTAL 80.0f

static Actor* sSaria = NULL;
static f32 sMoteCarry;
static s32 sFadeHeld;
static u32 sWords[SARIA_WORD_COUNT];

static f32 ease(f32 t) {
    t = CLAMP(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// fade progress
static f32 fade_at(f32 frame) {
    return ease((frame - FADE_START) / FADE_FRAMES);
}

static f32 saria_scale(Actor* actor) {
    return actor->scale.y / 0.01f;
}

static void spawn_mote(PlayState* play, Actor* actor) {
    static Color_RGBA8 prim = { 255, 255, 240, 255 };
    static Color_RGBA8 greens[] = { { 120, 220, 120, 0 }, { 170, 240, 140, 0 }, { 255, 220, 130, 0 } };
    Color_RGBA8* env = &greens[(s32)(Rand_ZeroOne() * ARRAY_COUNT(greens)) % ARRAY_COUNT(greens)];
    f32 scale = saria_scale(actor);
    f32 height = (0.1f + 0.85f * Rand_ZeroOne()) * SARIA_HEIGHT * scale;
    Vec3f pos = {
        actor->world.pos.x + Rand_CenteredFloat(SARIA_WIDTH * scale),
        actor->world.pos.y + height,
        actor->world.pos.z + Rand_CenteredFloat(SARIA_WIDTH * scale),
    };
    Vec3f velocity = { Rand_CenteredFloat(0.5f), 0.35f + Rand_ZeroOne() * 0.5f, Rand_CenteredFloat(0.5f) };
    Vec3f accel = { 0.0f, 0.015f, 0.0f };
    EffectSsKiraKira_SpawnDispersed(play, &pos, &velocity, &accel, &prim, env, 900 + Rand_ZeroOne() * 400,
                                    36 + Rand_ZeroOne() * 18);
}

static f32 project(PlayState* play, Vec3f* point, f32* x) {
    Vec3f projected;
    f32 w;
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, point, &projected, &w);
    if (w <= 0.0f) {
        *x = 0.0f;
        return -2.0f;
    }
    *x = projected.x / w;
    return projected.y / w;
}

static void send_state(PlayState* play, Actor* actor, u32 timer) {
    union {
        f32 f;
        u32 u;
    } fade, length, x, feet, head;
    Vec3f top = actor->world.pos;
    f32 head_x;

    top.y += SARIA_HEIGHT * saria_scale(actor);
    feet.f = project(play, &actor->world.pos, &x.f);
    head.f = project(play, &top, &head_x);
    fade.f = (f32)timer - FADE_START;
    length.f = FADE_FRAMES;
    sWords[SARIA_WORD_SHOWN] = timer >= SIGNAL_START && timer < SIGNAL_END && feet.f > -1.5f && head.f > -1.5f;
    sWords[SARIA_WORD_FADE] = fade.u;
    sWords[SARIA_WORD_LENGTH] = length.u;
    sWords[SARIA_WORD_X] = x.u;
    sWords[SARIA_WORD_FEET_Y] = feet.u;
    sWords[SARIA_WORD_HEAD_Y] = head.u;
    recomp_update_saria_farewell(sWords);
}

// TML adds one to the timer after this, so stepping it back a frame holds it
static u32 hold(Actor* actor, u32 timer, u32 at, s32* held, s32 frames) {
    if (timer == at && *held < frames) {
        (*held)++;
        SARIA_TIMER(actor) = timer - 1;
        return timer - 1;
    }
    return timer;
}

// start of the actor's update, hooked in tml.toml
void Tml_SariaEndingUpdate(Actor* actor, PlayState* play) {
    u32 timer = SARIA_TIMER(actor);

    if (actor != sSaria) {
        sSaria = actor;
        sMoteCarry = 0.0f;
        sFadeHeld = 0;
    }
    timer = hold(actor, timer, FADE_HOLD_AT, &sFadeHeld, FADE_DELAY);
    if (timer >= SIGNAL_START && timer < SIGNAL_END) {
        send_state(play, actor, timer);
    }
    if (timer < FADE_START || timer >= MOTES_END) {
        return;
    }

    f32 fade = fade_at(timer);
    f32 alpha = SARIA_START_ALPHA * (1.0f - fade);
    SARIA_ALPHA(actor) = (alpha >= 1.0f) ? (s16)(alpha + TML_FADE_STEP) : 0;

    sMoteCarry += MOTE_TOTAL * (fade_at(timer + 1) - fade);
    while (sMoteCarry >= 1.0f) {
        spawn_mote(play, actor);
        sMoteCarry -= 1.0f;
    }
}

// her destroy function, hooked in tml.toml
void Tml_SariaEndingDestroy(Actor* actor, PlayState* play) {
    if (actor == sSaria) {
        sSaria = NULL;
    }
}
