#include "patches.h"
#include "saria_ghost.h"

#include "gfx.h"
#include "z_lib.h"

enum {
    RIBBON_SECTIONS = 21,
    RIBBON_ROW_SIZE = 4,
    RELEASE_SPARKS = 20,
    IDLE_SPARKS = 7,
    BURST_END_FRAME = 72,
};

typedef struct SpiralBasis {
    Vec3f side;
    Vec3f up;
} SpiralBasis;

static Vec3f lerp_point(Vec3f a, Vec3f b, f32 t) {
    return (Vec3f){ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
}

static SpiralBasis blade_basis(const SariaEntrance* entrance) {
    Vec3f a = entrance->bladeBase;
    Vec3f b = entrance->bladeTip;
    Vec3f axis = { b.x - a.x, b.y - a.y, b.z - a.z };
    f32 length = sqrtf(SQ(axis.x) + SQ(axis.y) + SQ(axis.z));
    f32 sideLength = sqrtf(SQ(axis.x) + SQ(axis.y));
    if (sideLength < 1.0f) {
        return (SpiralBasis){ { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } };
    }
    Vec3f side = { axis.y / sideLength, -axis.x / sideLength, 0.0f };
    Vec3f up = { -axis.z * side.y / length, axis.z * side.x / length, -sideLength / length };
    return (SpiralBasis){ side, up };
}

static Vec3f spiral_point(const SariaEntrance* entrance, const SpiralBasis* blade, f32 along, s16 phase) {
    const f32 bladeEnd = 0.30f;
    f32 offBlade = CLAMP((along - bladeEnd) / (1.0f - bladeEnd), 0.0f, 1.0f);
    f32 rise = saria_ease(offBlade);
    Vec3f tip = entrance->bladeTip;

    Vec3f position;
    if (along < bladeEnd) {
        position = lerp_point(entrance->bladeBase, tip, along / bladeEnd);
    } else {
        position = lerp_point(tip, entrance->trailJoin, offBlade);
        // the ribbon clears Link's hat before it dips into the ghost
        f32 arc = 4.0f * offBlade * (1.0f - offBlade);
        position.x += ((tip.x - entrance->bladeBase.x) * 0.16f - 270.0f) * arc;
        position.y += ((tip.y - entrance->bladeBase.y) * 0.16f + 300.0f + 540.0f * entrance->unfurl) * arc;
        position.z += (tip.z - entrance->bladeBase.z) * 0.16f * arc;
    }

    f32 radius = 72.0f + 110.0f * along + (260.0f + 620.0f * entrance->unfurl) * rise;
    radius *= 1.0f - saria_ease((offBlade - 0.67f) / 0.33f);
    Vec3f side = lerp_point(blade->side, (Vec3f){ 1.0f, 0.0f, 0.0f }, rise);
    Vec3f up = lerp_point(blade->up, (Vec3f){ 0.0f, 0.0f, -1.0f }, rise);
    f32 c = Math_CosS(phase) * radius;
    f32 s = Math_SinS(phase) * radius;
    position.x += side.x * c + up.x * s;
    position.y += side.y * c + up.y * s;
    position.z += side.z * c + up.z * s;
    return position;
}

static void magic_vertex(Vtx* vertex, Vec3f position, u8 red, u8 green, u8 blue, f32 alpha) {
    *vertex = (Vtx){ .v = { { (s16)position.x, (s16)position.y, (s16)position.z },
                            0,
                            { 0, 0 },
                            { red, green, blue, (u8)CLAMP(alpha, 0.0f, 255.0f) } } };
}

static Gfx* draw_ribbon(Gfx* gfx, GraphicsContext* gfxCtx, const SariaEntrance* entrance, const SpiralBasis* blade,
                        Vec3f camera, u32 age, s32 second) {
    static const f32 offsets[RIBBON_ROW_SIZE] = { -1.0f, -0.27f, 0.27f, 1.0f };
    Vtx* vertices = GRAPH_ALLOC(gfxCtx, sizeof(Vtx[RIBBON_SECTIONS][RIBBON_ROW_SIZE]));
    Vec3f points[RIBBON_SECTIONS];
    f32 time = (f32)age;
    f32 travel = 0.34f + 0.66f * saria_ease((time - 2.0f) / 19.0f);
    f32 release = 0.44f * saria_ease((time - 23.0f) / 25.0f);
    f32 strength = saria_ease(time / 6.0f) * (1.0f - saria_ease((time - 27.0f) / 24.0f));

    for (s32 i = 0; i < RIBBON_SECTIONS; i++) {
        f32 along = release + (travel - release) * i / (RIBBON_SECTIONS - 1);
        s16 phase = (s16)(s32)(118000.0f * along - 2230.0f * time + 32768.0f * second);
        points[i] = spiral_point(entrance, blade, along, phase);
    }

    for (s32 i = 0; i < RIBBON_SECTIONS; i++) {
        Vec3f a = points[MAX(0, i - 1)];
        Vec3f b = points[MIN(RIBBON_SECTIONS - 1, i + 1)];
        Vec3f tangent = { b.x - a.x, b.y - a.y, b.z - a.z };
        Vec3f edge = { tangent.y * camera.z - tangent.z * camera.y, tangent.z * camera.x - tangent.x * camera.z,
                       tangent.x * camera.y - tangent.y * camera.x };
        f32 envelope = Math_SinS((s16)(i * 32767 / (RIBBON_SECTIONS - 1)));
        f32 width = (second ? 110.0f : 167.0f) * (0.35f + 0.65f * envelope);
        f32 scale = width / MAX(1.0f, sqrtf(SQ(edge.x) + SQ(edge.y) + SQ(edge.z)));
        f32 alpha = (second ? 98.0f : 170.0f) * strength * envelope;

        for (s32 j = 0; j < RIBBON_ROW_SIZE; j++) {
            f32 shift = offsets[j] * scale;
            Vec3f position = { points[i].x + edge.x * shift, points[i].y + edge.y * shift,
                               points[i].z + edge.z * shift };
            s32 core = j == 1 || j == 2;
            magic_vertex(&vertices[i * RIBBON_ROW_SIZE + j], position, core ? 170 : 69, 255, second ? 190 : 225,
                         core ? alpha : 0.0f);
        }
    }

    // each batch starts with the last row of the one before, so the strips join up
    for (s32 first = 0; first < RIBBON_SECTIONS - 1; first += 7) {
        s32 rows = MIN(8, RIBBON_SECTIONS - first);
        gSPVertex(gfx++, &vertices[first * RIBBON_ROW_SIZE], rows * RIBBON_ROW_SIZE, 0);
        for (s32 row = 0; row < rows - 1; row++) {
            for (s32 col = 0; col < RIBBON_ROW_SIZE - 1; col++) {
                s32 v = row * RIBBON_ROW_SIZE + col;
                gSP2Triangles(gfx++, v, v + 1, v + 4, 0, v + 1, v + 5, v + 4, 0);
            }
        }
    }
    return gfx;
}

static Gfx* draw_spark(Gfx* gfx, GraphicsContext* gfxCtx, const SpiralBasis* billboard, Vec3f center, f32 size,
                       f32 alpha, s32 warm) {
    static const f32 outline[8][2] = {
        { 1.0f, 0.0f },  { 0.16f, 0.16f },   { 0.0f, 1.63f },  { -0.16f, 0.16f },
        { -1.0f, 0.0f }, { -0.16f, -0.16f }, { 0.0f, -1.63f }, { 0.16f, -0.16f },
    };
    Vtx* vertices = GRAPH_ALLOC(gfxCtx, sizeof(Vtx[9]));
    magic_vertex(&vertices[0], center, warm ? 255 : 215, 255, warm ? 189 : 243, alpha);
    for (s32 i = 0; i < 8; i++) {
        f32 x = size * outline[i][0];
        f32 y = size * outline[i][1];
        Vec3f point = { center.x + billboard->side.x * x + billboard->up.x * y,
                        center.y + billboard->side.y * x + billboard->up.y * y,
                        center.z + billboard->side.z * x + billboard->up.z * y };
        magic_vertex(&vertices[i + 1], point, warm ? 255 : 83, 247, warm ? 125 : 205, 0.0f);
    }
    gSPVertex(gfx++, vertices, 9, 0);
    for (s32 i = 0; i < 8; i += 2) {
        gSP2Triangles(gfx++, 0, i + 1, i + 2, 0, 0, i + 2, (i + 2) % 8 + 1, 0);
    }
    return gfx;
}

Gfx* Saria_DrawMagic(Gfx* gfx, PlayState* play, const SariaEntrance* entrance, s16 yaw, u32 age) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    const MtxF* view = &play->billboardMtxF;
    SpiralBasis billboard = {
        Saria_WorldDirectionToLocal((Vec3f){ view->xx, view->xy, view->xz }, yaw),
        Saria_WorldDirectionToLocal((Vec3f){ view->yx, view->yy, view->yz }, yaw),
    };
    f32 time = (f32)age;

    gDPPipeSync(gfx++);
    gSPClearGeometryMode(gfx++, G_LIGHTING | G_FOG | G_CULL_BOTH | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
    gSPSetGeometryMode(gfx++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH);
    gSPTexture(gfx++, 0, 0, 0, G_TX_RENDERTILE, G_OFF);
    gDPSetCycleType(gfx++, G_CYC_1CYCLE);
    gDPSetAlphaCompare(gfx++, G_AC_NONE);
    gDPSetCombineMode(gfx++, G_CC_SHADE, G_CC_SHADE);
    gDPSetRenderMode(gfx++,
                     Z_CMP | IM_RD | CVG_DST_SAVE | FORCE_BL | ZMODE_XLU |
                         GBL_c1(G_BL_CLR_IN, G_BL_A_IN, G_BL_CLR_MEM, G_BL_1),
                     GBL_c2(G_BL_CLR_IN, G_BL_A_IN, G_BL_CLR_MEM, G_BL_1));

    // same vertex order to the end of the fade, so RT64 interpolates the whole burst
    if (age < BURST_END_FRAME) {
        Vec3f camera = Saria_WorldDirectionToLocal((Vec3f){ view->zx, view->zy, view->zz }, yaw);
        SpiralBasis blade = blade_basis(entrance);
        gfx = draw_ribbon(gfx, gfxCtx, entrance, &blade, camera, age, false);
        gfx = draw_ribbon(gfx, gfxCtx, entrance, &blade, camera, age, true);

        f32 glint = saria_ease(time / 5.0f) * (1.0f - saria_ease((time - 9.0f) / 16.0f));
        Vec3f bladeGlint = lerp_point(entrance->bladeBase, entrance->bladeTip, saria_ease(time / 10.0f));
        gfx = draw_spark(gfx, gfxCtx, &billboard, bladeGlint, 105.0f + 115.0f * glint, 230.0f * glint, true);

        for (s32 i = 0; i < RELEASE_SPARKS; i++) {
            f32 birth = 4.0f + (i * 11) % 33;
            f32 life = 25.0f + (i * 7) % 11;
            f32 progress = CLAMP((time - birth) / life, 0.0f, 1.0f);
            f32 light = saria_ease(progress * 10.0f) * (1.0f - saria_ease((progress - 0.24f) / 0.76f));
            f32 along = 0.21f + 0.62f * (birth - 4.0f) / 33.0f;
            s16 angle = (s16)(s32)(i * 25033 - 5800.0f * progress);
            Vec3f spark = spiral_point(entrance, &blade, along, (s16)(i * 25033));
            f32 spread = (460.0f + (i * 19) % 573) * progress;
            spark.x += Math_CosS(angle) * spread;
            spark.y += (540.0f + (i * 83) % 650) * progress;
            spark.z += Math_SinS(angle) * spread;
            f32 twinkle = 0.58f + 0.42f * SQ(Math_SinS((s16)(age * 2140 + i * 7451)));
            gfx = draw_spark(gfx, gfxCtx, &billboard, spark, (52.0f + (i * 29) % 100) * twinkle,
                             236.0f * light * twinkle, i % 3 == 0);
        }
    }

    f32 linger = saria_ease((time - 34.0f) / 27.0f);
    for (s32 i = 0; i < IDLE_SPARKS; i++) {
        s16 orbit = (s16)(age * (295 + i * 23) + i * 9362);
        f32 radius = 800.0f + 95.0f * i;
        Vec3f spark = entrance->center;
        spark.x += radius * Math_CosS(orbit);
        spark.z += radius * Math_SinS(orbit);
        spark.y += 160.0f + 180.0f * i + 250.0f * Math_SinS((s16)(orbit * 2 + i * 4100));
        f32 twinkle = SQ(Math_SinS((s16)(age * 1200 + i * 5100)));
        gfx = draw_spark(gfx, gfxCtx, &billboard, spark, 34.0f + 30.0f * twinkle, 110.0f * linger * twinkle, i == 3);
    }
    return gfx;
}
