#include "patches.h"
#include "tree_fade.h"

#include "actor.h"
#include "camera.h"
#include "play_state.h"
#include "segmented_address.h"
#include "sys_matrix.h"
#include "z_lib.h"
#include "z_math.h"
#include "overlays/actors/ovl_En_Wood02/z_en_wood02.h"

// En_Wood02's trees (TML's big leaf plants are the same trees retextured) have no collision, so the camera goes right
// through them. Their leaves are three big crossed triangles with nothing in between. One of those fills the view when
// the camera passes through it, so each fades out on its own up close and the rest of the tree stays. Keeping the
// camera out of the leaves made it jump toward Link wherever a ledge or a path ran along the edge of a tree.

// a sheet is gone this close to the camera, and all there this far away
#define FADE_GONE 12.0f
#define FADE_FULL 60.0f

#define TREE_DRAW_TYPES 3
#define SHEETS 3
#define LEAF_DL_MAX 40

static void cross(Vec3f* out, Vec3f* a, Vec3f* b) {
    out->x = a->y * b->z - a->z * b->y;
    out->y = a->z * b->x - a->x * b->z;
    out->z = a->x * b->y - a->y * b->x;
}

static f32 dot(Vec3f* a, Vec3f* b) {
    return a->x * b->x + a->y * b->y + a->z * b->z;
}

// distance from p to a triangle: how far it's off the plane, and past the edges
static f32 sheet_distance(Vec3f* p, Vec3f* v) {
    Vec3f edge[3];
    Vec3f normal;
    Vec3f toP;
    f32 off;
    f32 past = 0.0f;
    s32 i;

    for (i = 0; i < 3; i++) {
        Math_Vec3f_Diff(&v[(i + 1) % 3], &v[i], &edge[i]);
    }
    cross(&normal, &edge[0], &edge[1]);
    off = dot(&normal, &normal);
    if (off < 1.0f) {
        return FADE_FULL;
    }
    Math_Vec3f_Scale(&normal, 1.0f / sqrtf(off));

    for (i = 0; i < 3; i++) {
        Vec3f outward;

        cross(&outward, &edge[i], &normal);
        Math_Vec3f_Diff(p, &v[i], &toP);
        past = MAX(past, dot(&outward, &toP) / sqrtf(dot(&outward, &outward)));
    }
    off = dot(&normal, &toP);
    return sqrtf(SQ(off) + SQ(past));
}

static u8 sheet_alpha(Vec3f* eye, Vtx* vtx, u32 indices) {
    Vec3f v[3];
    s32 i;

    for (i = 0; i < 3; i++) {
        Vtx* from = &vtx[((indices >> (16 - i * 8)) & 0xFF) / 2];
        Vec3f local;

        local.x = from->v.ob[0];
        local.y = from->v.ob[1];
        local.z = from->v.ob[2];
        Matrix_MultVec3f(&local, &v[i]);
    }
    return CLAMP((sheet_distance(eye, v) - FADE_GONE) / (FADE_FULL - FADE_GONE), 0.0f, 1.0f) * 255.0f;
}

Gfx* Tree_FadedLeaves(PlayState* play, Actor* actor, Gfx* leaves, Color_RGBA8* env) {
    Gfx* src;
    Gfx* copy;
    Gfx* gfx;
    Vtx* vtx = NULL;
    s32 faded = false;
    s32 i;

    // cutscene and title cameras are placed by hand
    if (((((EnWood02*)actor)->drawType & 0xF) >= TREE_DRAW_TYPES) || (play->activeCamId != CAM_ID_MAIN) ||
        (play->csCtx.state != CS_STATE_IDLE)) {
        return leaves;
    }

    // each triangle command becomes up to two of a sync, a color and a triangle
    copy = gfx = Graph_Alloc(play->state.gfxCtx, (LEAF_DL_MAX + SHEETS * 3) * sizeof(Gfx));
    src = SEGMENTED_TO_VIRTUAL(leaves);
    for (i = 0; i < LEAF_DL_MAX; i++, src++) {
        u32 op = src->words.w0 >> 24;
        u32 tris[2];
        s32 count = 0;
        s32 k;

        if (op == G_TRI1 || op == G_TRI2) {
            tris[count++] = src->words.w0;
            if (op == G_TRI2) {
                tris[count++] = src->words.w1;
            }
            for (k = 0; k < count; k++) {
                u8 alpha = (vtx != NULL) ? sheet_alpha(&play->view.eye, vtx, tris[k]) : 255;

                faded |= alpha < 255;
                gDPPipeSync(gfx++);
                gDPSetEnvColor(gfx++, env->r, env->g, env->b, alpha);
                gfx->words.w0 = (G_TRI1 << 24) | (tris[k] & 0xFFFFFF);
                gfx->words.w1 = 0;
                gfx++;
            }
            continue;
        }

        *gfx = *src;
        if (op == G_VTX) {
            vtx = SEGMENTED_TO_VIRTUAL((void*)src->words.w1);
        } else if (op == G_SETCOMBINE) {
            // second cycle alpha, the first one's times the env alpha
            gfx->words.w1 = (src->words.w1 & ~0x00FC003F) | (G_ACMUX_COMBINED << 21) | (G_ACMUX_ENVIRONMENT << 18) |
                            (G_ACMUX_0 << 3) | G_ACMUX_0;
        } else if (op == G_ENDDL) {
            return faded ? copy : leaves;
        }
        gfx++;
    }
    return leaves;
}
