#include "patches.h"
#include "transform_ids.h"

#include "overlays/actors/ovl_Bg_Hidan_Rock/z_bg_hidan_rock.h"
#include "bgcheck.h"
#include "gfx.h"
#include "play_state.h"
#include "sfx.h"
#include "skin_matrix.h"
#include "sys_matrix.h"
#include "z_lib.h"

// Fairy Keep's lifting platforms are the Fire Temple's stone blocks on a pillar of fire. Here they're a slice of a
// giant log lifted by a gust of wind: same rise and fall and collision, drawn with Fairy Keep's own textures and
// vertex shaded like its rooms. The gust knocks Link back instead of burning him.

// Fairy Keep scene textures, segment 2
#define TEX_RINGS 0x020174B0
#define PAL_RINGS 0x02017CB0
#define TEX_MOSSY_BARK 0x0201F9D0
#define PAL_MOSSY_BARK 0x020201D0
#define TEX_VINE 0x0201B550
#define TEX_LEAF 0x0202FA70
// gameplay_keep spin attack streaks
#define TEX_WIND 0x04011A30

// The log in object space (the actor draws at a tenth of this). Collision is a box 1600 across and 1000 tall in a
// shaft that fits it, so the log and vines have to stay inside the box or they'd clip into the walls.
#define LOG_SIDES 12
#define LOG_TOP 1000.0f
#define LOG_LIP 860.0f
#define LOG_TOP_RADIUS 715.0f
#define LOG_LIP_RADIUS 740.0f
#define LOG_BOTTOM_RADIUS 690.0f
// lit side
#define LOG_LIGHT 0x2000

#define VINES 6
#define LEAVES 8

// gust, in world units from the floor under the log
#define GUST_RINGS 6
#define GUST_SIDES 12
#define GUST_FLOOR 40.0f

#define TOP_QUADS (LOG_SIDES / 2)
#define SIDE_QUADS (2 * LOG_SIDES)
#define BOTTOM_QUADS (LOG_SIDES / 2)
#define LOG_QUADS (TOP_QUADS + SIDE_QUADS + BOTTOM_QUADS)

static Vtx sLog[LOG_QUADS * 4];
static s32 sLogBuilt = false;

typedef struct Corner {
    f32 pos[3];
    f32 uv[2];
    u8 color[3];
} Corner;

static void put_corner(Vtx* v, const Corner* c) {
    v->v.ob[0] = c->pos[0];
    v->v.ob[1] = c->pos[1];
    v->v.ob[2] = c->pos[2];
    v->v.flag = 0;
    v->v.tc[0] = c->uv[0] * 32.0f;
    v->v.tc[1] = c->uv[1] * 32.0f;
    v->v.cn[0] = c->color[0];
    v->v.cn[1] = c->color[1];
    v->v.cn[2] = c->color[2];
    v->v.cn[3] = 255;
}

// four corners around a face, wound to face along `out`
static Vtx* quad(Vtx* v, const Corner c[4], f32 outX, f32 outY, f32 outZ) {
    f32 a[3], b[3];
    f32 dot;
    s32 i;

    for (i = 0; i < 3; i++) {
        a[i] = c[1].pos[i] - c[0].pos[i];
        b[i] = c[2].pos[i] - c[0].pos[i];
    }
    dot = (a[1] * b[2] - a[2] * b[1]) * outX + (a[2] * b[0] - a[0] * b[2]) * outY + (a[0] * b[1] - a[1] * b[0]) * outZ;
    if (dot >= 0.0f) {
        for (i = 0; i < 4; i++) {
            put_corner(v++, &c[i]);
        }
    } else {
        put_corner(v++, &c[0]);
        put_corner(v++, &c[3]);
        put_corner(v++, &c[2]);
        put_corner(v++, &c[1]);
    }
    return v;
}

static void set_corner(Corner* c, f32 x, f32 y, f32 z, f32 s, f32 t, const u8 color[3], f32 light) {
    s32 i;

    c->pos[0] = x;
    c->pos[1] = y;
    c->pos[2] = z;
    c->uv[0] = s;
    c->uv[1] = t;
    for (i = 0; i < 3; i++) {
        f32 lit = color[i] * light;
        c->color[i] = (lit > 255.0f) ? 255 : lit;
    }
}

// cut face at the top or bottom with centered tree rings, as two triangle fans per quad
static Vtx* build_face(Vtx* v, f32 y, f32 radius, const u8 center[3], const u8 rim[3], f32 up) {
    s32 j;
    s32 k;

    for (j = 0; j < LOG_SIDES; j += 2) {
        Corner c[4];

        set_corner(&c[0], 0.0f, y, 0.0f, 32.0f, 32.0f, center, 1.0f);
        for (k = 0; k < 3; k++) {
            s16 a = (j + k) * 0x10000 / LOG_SIDES;

            set_corner(&c[k + 1], radius * Math_CosS(a), y, radius * Math_SinS(a), 32.0f + 31.0f * Math_CosS(a),
                       32.0f + 31.0f * Math_SinS(a), rim, 1.0f);
        }
        v = quad(v, c, 0.0f, up, 0.0f);
    }
    return v;
}

static void build_log(void) {
    static const u8 sTopCenter[3] = { 205, 170, 125 };
    static const u8 sTopRim[3] = { 140, 108, 74 };
    static const u8 sBottomCenter[3] = { 48, 36, 26 };
    static const u8 sBottomRim[3] = { 70, 53, 37 };
    // down the side: top edge, the lip under it, the bottom
    static const u8 sSide[3][3] = { { 178, 140, 98 }, { 160, 124, 86 }, { 70, 52, 36 } };
    static const f32 sSideY[3] = { LOG_TOP, LOG_LIP, 0.0f };
    static const f32 sSideRadius[3] = { LOG_TOP_RADIUS, LOG_LIP_RADIUS, LOG_BOTTOM_RADIUS };
    static const f32 sSideT[3] = { 0.0f, 9.0f, 64.0f };
    Vtx* v = sLog;
    s32 j;
    s32 k;

    v = build_face(v, LOG_TOP, LOG_TOP_RADIUS, sTopCenter, sTopRim, 1.0f);

    // mossy bark all around, moss along the top edge, lighter on one side and darker toward the bottom
    for (k = 0; k < 2; k++) {
        for (j = 0; j < LOG_SIDES; j++) {
            s16 a0 = j * 0x10000 / LOG_SIDES;
            s16 a1 = (j + 1) * 0x10000 / LOG_SIDES;
            f32 light0 = 0.72f + 0.28f * Math_CosS(a0 - LOG_LIGHT);
            f32 light1 = 0.72f + 0.28f * Math_CosS(a1 - LOG_LIGHT);
            s16 mid = a0 + 0x10000 / LOG_SIDES / 2;
            Corner c[4];

            set_corner(&c[0], sSideRadius[k] * Math_CosS(a0), sSideY[k], sSideRadius[k] * Math_SinS(a0),
                       j * 128.0f / LOG_SIDES, sSideT[k], sSide[k], light0);
            set_corner(&c[1], sSideRadius[k] * Math_CosS(a1), sSideY[k], sSideRadius[k] * Math_SinS(a1),
                       (j + 1) * 128.0f / LOG_SIDES, sSideT[k], sSide[k], light1);
            set_corner(&c[2], sSideRadius[k + 1] * Math_CosS(a1), sSideY[k + 1], sSideRadius[k + 1] * Math_SinS(a1),
                       (j + 1) * 128.0f / LOG_SIDES, sSideT[k + 1], sSide[k + 1], light1);
            set_corner(&c[3], sSideRadius[k + 1] * Math_CosS(a0), sSideY[k + 1], sSideRadius[k + 1] * Math_SinS(a0),
                       j * 128.0f / LOG_SIDES, sSideT[k + 1], sSide[k + 1], light0);
            v = quad(v, c, Math_CosS(mid), 0.0f, Math_SinS(mid));
        }
    }

    v = build_face(v, 0.0f, LOG_BOTTOM_RADIUS, sBottomCenter, sBottomRim, -1.0f);

    sLogBuilt = true;
}

static Gfx* draw_quads(Gfx* gfx, Vtx* v, s32 count) {
    s32 first;
    s32 q;

    for (first = 0; first < count; first += 8) {
        s32 n = MIN(8, count - first);

        gSPVertex(gfx++, &v[first * 4], n * 4, 0);
        for (q = 0; q < n; q++) {
            gSP2Triangles(gfx++, q * 4, q * 4 + 1, q * 4 + 2, 0, q * 4, q * 4 + 2, q * 4 + 3, 0);
        }
    }
    return gfx;
}

static Gfx* load_ci4(Gfx* gfx, u32 tex, u32 pal) {
    gDPSetTextureLUT(gfx++, G_TT_RGBA16);
    gDPLoadTLUT_pal16(gfx++, 0, pal);
    gDPLoadTextureBlock_4b(gfx++, tex, G_IM_FMT_CI, 64, 64, 0, G_TX_WRAP, G_TX_WRAP, 6, 6, G_TX_NOLOD, G_TX_NOLOD);
    return gfx;
}

static Gfx* load_ci8(Gfx* gfx, u32 tex, u32 pal) {
    gDPSetTextureLUT(gfx++, G_TT_RGBA16);
    gDPLoadTLUT_pal256(gfx++, pal);
    gDPLoadTextureBlock(gfx++, tex, G_IM_FMT_CI, G_IM_SIZ_8b, 32, 64, 0, G_TX_WRAP, G_TX_WRAP, 5, 6, G_TX_NOLOD,
                        G_TX_NOLOD);
    return gfx;
}

// unlit, vertex colors, fogged like the rooms
static Gfx* shaded_material(Gfx* gfx, s32 cutout) {
    gDPPipeSync(gfx++);
    gDPSetCycleType(gfx++, G_CYC_2CYCLE);
    gSPTexture(gfx++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gSPClearGeometryMode(gfx++, G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR | G_CULL_BOTH | G_LIGHTING);
    gSPSetGeometryMode(gfx++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH | G_FOG | (cutout ? 0 : G_CULL_BACK));
    gDPSetCombineLERP(gfx++, TEXEL0, 0, SHADE, 0, 0, 0, 0, TEXEL0, COMBINED, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED);
    if (cutout) {
        gDPSetRenderMode(gfx++, G_RM_FOG_SHADE_A, G_RM_AA_ZB_TEX_EDGE2);
    } else {
        gDPSetRenderMode(gfx++, G_RM_FOG_SHADE_A, G_RM_AA_ZB_OPA_SURF2);
    }
    gDPSetPrimColor(gfx++, 0, 0, 255, 255, 255, 255);
    return gfx;
}

static Gfx* draw_log(Gfx* gfx, PlayState* play, f32 gust) {
    u32 frames = play->gameplayFrames;
    Vtx* vines = Graph_Alloc(play->state.gfxCtx, VINES * 2 * 4 * sizeof(Vtx));
    Vtx* v = vines;
    s32 i;
    s32 k;

    gfx = shaded_material(gfx, false);

    gfx = load_ci4(gfx, TEX_RINGS, PAL_RINGS);
    gfx = draw_quads(gfx, sLog, TOP_QUADS);
    gfx = draw_quads(gfx, sLog + (TOP_QUADS + SIDE_QUADS) * 4, BOTTOM_QUADS);

    gDPPipeSync(gfx++);
    gfx = load_ci8(gfx, TEX_MOSSY_BARK, PAL_MOSSY_BARK);
    gfx = draw_quads(gfx, sLog + TOP_QUADS * 4, SIDE_QUADS);

    // leafy vines hanging off the rim, lifted and blown out by the gust
    for (i = 0; i < VINES; i++) {
        static const s16 sAngle[VINES] = { 0x0E00, 0x3500, 0x6400, 0x8E00, 0xB900, 0xE300 };
        static const f32 sRow[3] = { 0.0f, 0.4f, 1.0f };
        static const u8 sColor[3][3] = { { 150, 150, 100 }, { 125, 130, 85 }, { 90, 100, 62 } };
        f32 nx = Math_CosS(sAngle[i]);
        f32 nz = Math_SinS(sAngle[i]);
        f32 out = 10.0f + gust * (20.0f + 10.0f * Math_SinS(frames * 0x900 + i * 0x2E00));
        f32 lateral = Math_SinS(frames * 0x2A0 + i * 0x3A00) * (14.0f + gust * 30.0f);
        f32 lift = gust * (90.0f + 30.0f * Math_SinS(frames * 0x700 + i * 0x1900));
        Corner row[3][2];

        for (k = 0; k < 3; k++) {
            f32 radius = LOG_LIP_RADIUS + out * sRow[k];
            f32 side = lateral * sRow[k];
            f32 y = LOG_TOP - 20.0f - 280.0f * k + lift * sRow[k];
            f32 cx = nx * radius - nz * side;
            f32 cz = nz * radius + nx * side;

            set_corner(&row[k][0], cx + nz * 95.0f, y, cz - nx * 95.0f, 0.0f, k * 32.0f, sColor[k], 1.0f);
            set_corner(&row[k][1], cx - nz * 95.0f, y, cz + nx * 95.0f, 32.0f, k * 32.0f, sColor[k], 1.0f);
        }
        for (k = 0; k < 2; k++) {
            Corner c[4] = { row[k][0], row[k][1], row[k + 1][1], row[k + 1][0] };

            v = quad(v, c, nx, 0.0f, nz);
        }
    }

    gfx = shaded_material(gfx, true);
    gDPSetTextureLUT(gfx++, G_TT_NONE);
    gDPLoadTextureBlock(gfx++, TEX_VINE, G_IM_FMT_RGBA, G_IM_SIZ_16b, 32, 64, 0, G_TX_CLAMP, G_TX_CLAMP, 5, 6,
                        G_TX_NOLOD, G_TX_NOLOD);
    gfx = draw_quads(gfx, vines, VINES * 2);

    return gfx;
}

static void put_color(Vtx* v, f32 x, f32 y, f32 z, f32 s, f32 t, u8 r, u8 g, u8 b, u8 a) {
    v->v.ob[0] = x;
    v->v.ob[1] = y;
    v->v.ob[2] = z;
    v->v.flag = 0;
    v->v.tc[0] = s * 32.0f;
    v->v.tc[1] = t * 32.0f;
    v->v.cn[0] = r;
    v->v.cn[1] = g;
    v->v.cn[2] = b;
    v->v.cn[3] = a;
}

static f32 gust_radius(f32 along) {
    return 26.0f + 50.0f * along - 8.0f * along * along;
}

// leaves spiraling up the gust and tumbling, relative to the floor under the log
static Gfx* draw_leaves(Gfx* gfx, PlayState* play, f32 gust, f32 height) {
    static const u8 sTint[3][3] = { { 255, 255, 255 }, { 230, 240, 170 }, { 255, 225, 150 } };
    u32 frames = play->gameplayFrames;
    Vtx* v = Graph_Alloc(play->state.gfxCtx, LEAVES * 4 * sizeof(Vtx));
    f32 grown = CLAMP((gust - 0.2f) / 0.5f, 0.0f, 1.0f);
    s32 i;

    for (i = 0; i < LEAVES; i++) {
        f32 along = (i / (f32)LEAVES) + frames * 0.012f;
        f32 radius;
        f32 size;
        s16 around;
        s16 yaw;
        s16 pitch;
        f32 cx, cy, cz, rx, rz, ux, uy, uz;
        const u8* tint = sTint[i % 3];

        along -= (s32)along;
        radius = gust_radius(along) * (0.45f + 0.04f * ((i * 37) % 10));
        size = 6.5f * grown * CLAMP(MIN(along, 1.0f - along) * 6.0f, 0.0f, 1.0f);
        around = i * 0x2000 + frames * 0x700 + (s16)(along * 0x6000);
        cx = radius * Math_CosS(around);
        cy = along * (height - 10.0f);
        cz = radius * Math_SinS(around);
        yaw = around + frames * (0x900 + i * 0x180);
        pitch = Math_SinS(frames * 0x500 + i * 0x2400) * 0x3000;
        rx = Math_CosS(yaw) * size;
        rz = -Math_SinS(yaw) * size;
        ux = Math_SinS(yaw) * Math_SinS(pitch) * size;
        uy = Math_CosS(pitch) * size;
        uz = Math_CosS(yaw) * Math_SinS(pitch) * size;

        put_color(v++, cx - rx - ux, cy - uy, cz - rz - uz, 0, 32, tint[0], tint[1], tint[2], 255);
        put_color(v++, cx + rx - ux, cy - uy, cz + rz - uz, 32, 32, tint[0], tint[1], tint[2], 255);
        put_color(v++, cx + rx + ux, cy + uy, cz + rz + uz, 32, 0, tint[0], tint[1], tint[2], 255);
        put_color(v++, cx - rx + ux, cy + uy, cz - rz + uz, 0, 0, tint[0], tint[1], tint[2], 255);
    }
    v -= LEAVES * 4;

    gDPPipeSync(gfx++);
    gDPSetCycleType(gfx++, G_CYC_2CYCLE);
    gSPTexture(gfx++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gSPClearGeometryMode(gfx++, G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR | G_CULL_BOTH | G_LIGHTING);
    gSPSetGeometryMode(gfx++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH | G_FOG);
    gDPSetCombineLERP(gfx++, TEXEL0, 0, SHADE, 0, 0, 0, 0, TEXEL0, COMBINED, 0, PRIMITIVE, 0, 0, 0, 0, COMBINED);
    gDPSetRenderMode(gfx++, G_RM_FOG_SHADE_A, G_RM_AA_ZB_TEX_EDGE2);
    gDPSetPrimColor(gfx++, 0, 0, 255, 255, 255, 255);
    gDPSetTextureLUT(gfx++, G_TT_NONE);
    gDPLoadTextureBlock(gfx++, TEX_LEAF, G_IM_FMT_RGBA, G_IM_SIZ_16b, 32, 32, 0, G_TX_CLAMP, G_TX_CLAMP, 5, 5,
                        G_TX_NOLOD, G_TX_NOLOD);
    return draw_quads(gfx, v, LEAVES);
}

// The gust: two swirling translucent funnels, the inner one turning the other way. Modeled one unit tall and
// stretched by the matrix from the floor to the log.
static Gfx* draw_gust(Gfx* gfx, PlayState* play, f32 gust) {
    static const u8 sRingAlpha[GUST_RINGS] = { 0, 150, 235, 255, 215, 120 };
    u32 frames = play->gameplayFrames;
    Vtx* v = Graph_Alloc(play->state.gfxCtx, 2 * GUST_RINGS * (GUST_SIDES + 1) * sizeof(Vtx));
    s32 layer;
    s32 k;
    s32 j;

    gDPPipeSync(gfx++);
    gDPSetCycleType(gfx++, G_CYC_2CYCLE);
    gSPTexture(gfx++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gSPClearGeometryMode(gfx++, G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR | G_CULL_BOTH | G_LIGHTING);
    gSPSetGeometryMode(gfx++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH | G_FOG);
    gDPSetCombineLERP(gfx++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, TEXEL1, 0, COMBINED, 0, SHADE, 0,
                      COMBINED, 0, SHADE, 0);
    gDPSetRenderMode(gfx++, G_RM_FOG_SHADE_A, G_RM_AA_ZB_XLU_SURF2);
    gDPSetPrimColor(gfx++, 0, 0, 255, 255, 255, 255);
    gDPSetEnvColor(gfx++, 150, 210, 185, 255);
    gDPSetTextureLUT(gfx++, G_TT_NONE);
    gDPLoadTextureBlock(gfx++, TEX_WIND, G_IM_FMT_I, G_IM_SIZ_8b, 64, 32, 0, G_TX_WRAP, G_TX_WRAP, 6, 5, G_TX_NOLOD,
                        G_TX_NOLOD);
    gDPSetTile(gfx++, G_IM_FMT_I, G_IM_SIZ_8b, 8, 0, 1, 0, G_TX_WRAP, 5, G_TX_NOLOD, G_TX_WRAP, 6, G_TX_NOLOD);

    for (layer = 0; layer < 2; layer++) {
        Vtx* ring = v;
        f32 width = layer ? 0.55f : 1.0f;
        f32 fade = layer ? 0.8f : 1.0f;
        f32 spin = layer ? -128.0f : 128.0f;
        u32 s0 = ((frames * (layer ? 61 : 3)) & 63) << 2;
        u32 t0 = ((32 - ((frames * (layer ? 9 : 7)) & 31)) & 31) << 2;
        u32 s1 = ((64 - ((frames * 2) & 63)) & 63) << 2;
        u32 t1 = ((32 - ((frames * (layer ? 13 : 11)) & 31)) & 31) << 2;

        for (k = 0; k < GUST_RINGS; k++) {
            f32 along = k / (f32)(GUST_RINGS - 1);
            f32 radius = gust_radius(along) * width;
            f32 cx = Math_SinS(frames * 0x5C0 + k * 0x2800) * 7.0f * along;
            f32 cz = Math_CosS(frames * 0x4A0 + k * 0x2200) * 7.0f * along;
            u8 alpha = sRingAlpha[k] * gust * fade;
            u8 g = 255;
            u8 r = 215 + 40 * along;
            u8 b = 235 + 20 * along;

            for (j = 0; j <= GUST_SIDES; j++) {
                s16 a = j * 0x10000 / GUST_SIDES;

                put_color(v++, cx + radius * Math_CosS(a), along * 1000.0f, cz + radius * Math_SinS(a),
                          j * spin / GUST_SIDES, along * 48.0f, r, g, b, alpha);
            }
        }

        gDPSetTileSize(gfx++, 0, s0, t0, s0 + (63 << 2), t0 + (31 << 2));
        gDPSetTileSize(gfx++, 1, s1, t1, s1 + (63 << 2), t1 + (31 << 2));
        for (k = 0; k < GUST_RINGS - 1; k++) {
            gSPVertex(gfx++, &ring[k * (GUST_SIDES + 1)], 2 * (GUST_SIDES + 1), 0);
            for (j = 0; j < GUST_SIDES; j++) {
                gSP2Triangles(gfx++, j, j + 1, GUST_SIDES + 2 + j, 0, j, GUST_SIDES + 2 + j, GUST_SIDES + 1 + j, 0);
            }
        }
    }
    return gfx;
}

// Wind strength 0 to 1 from the platform state: picks up while the log shakes, blows while it rises and holds, and
// dies as it drops.
static f32 gust_target(BgHidanRock* this) {
    Actor* actor = &this->dyna.actor;

    if (this->unk_16C > 0.0f) {
        if (actor->world.pos.y < actor->prevPos.y) {
            return CLAMP(this->unk_16C / 7.0f, 0.0f, 1.0f);
        }
        return 1.0f;
    }
    if (this->timer > 0 && actor->world.pos.y == actor->home.pos.y) {
        return 0.25f + 0.6f * (20 - this->timer) / 20.0f;
    }
    return 0.0f;
}

// wood sound underfoot instead of stone. Surface types live in the object, so this survives a reload.
static void make_log_wood(BgHidanRock* this, PlayState* play) {
    CollisionHeader* colHeader;
    s32 i;

    if (DynaPoly_GetActor(&play->colCtx, this->dyna.bgId) == NULL) {
        return;
    }
    colHeader = play->colCtx.dyna.bgActors[this->dyna.bgId].colHeader;
    for (i = 0; i < colHeader->numPolygons; i++) {
        u32* data = &colHeader->surfaceTypeList[colHeader->polyList[i].type].data[1];

        *data = (*data & ~0xF) | SURFACE_MATERIAL_WOOD;
    }
}

RECOMP_PATCH void BgHidanRock_Draw(Actor* thisx, PlayState* play) {
    BgHidanRock* this = (BgHidanRock*)thisx;
    f32 target = gust_target(this);
    f32 gust = this->unk_169 / 255.0f;
    f32 floor = this->dyna.actor.home.pos.y - GUST_FLOOR;
    f32 height = this->dyna.actor.world.pos.y + 20.0f - floor;

    // the wind knocks Link back instead of burning
    this->collider.elem.atDmgInfo.hitSpecialEffect = HIT_SPECIAL_EFFECT_KNOCKBACK;
    this->collider.elem.atDmgInfo.damage = 0;
    make_log_wood(this, play);

    gust += (target - gust) * ((target > gust) ? 0.2f : 0.12f);
    if (gust < 0.01f) {
        gust = 0.0f;
    }
    if (this->type != 0) {
        this->unk_169 = gust * 255.0f;
    } else {
        gust = target;
    }

    if (!sLogBuilt) {
        build_log();
    }

    OPEN_DISPS(play->state.gfxCtx, "", 0);

    POLY_OPA_DISP = actor_push_self_group(POLY_OPA_DISP, thisx, 0, true);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx, "", 0);
    POLY_OPA_DISP = draw_log(POLY_OPA_DISP, play, gust);
    gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);

    if (gust > 0.0f) {
        Matrix_Push();

        POLY_OPA_DISP = actor_push_self_group(POLY_OPA_DISP, thisx, 1, true);
        Matrix_Translate(this->dyna.actor.home.pos.x, floor, this->dyna.actor.home.pos.z, MTXMODE_NEW);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx, "", 0);
        POLY_OPA_DISP = draw_leaves(POLY_OPA_DISP, play, gust, height);
        gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);

        POLY_XLU_DISP = actor_push_self_group(POLY_XLU_DISP, thisx, 2, true);
        Matrix_Scale(1.0f, height / 1000.0f, 1.0f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx, "", 0);
        POLY_XLU_DISP = draw_gust(POLY_XLU_DISP, play, gust);
        gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);

        Matrix_Pop();

        SkinMatrix_Vec3fMtxFMultXYZ(&play->viewProjectionMtxF, &this->dyna.actor.home.pos, &this->unk_170);
        Sfx_PlaySfxAtPos(&this->unk_170, NA_SE_EV_WIND_TRAP - SFX_FLAG);
    }

    CLOSE_DISPS(play->state.gfxCtx, "", 0);
}
