#include "patches.h"
#include "scenes.h"

#include "array_count.h"
#include "gfx.h"
#include "play_state.h"
#include "room.h"

// Curly vines on Kokiri Forest's walls, and the same vines redrawn for Fairy Keep. The original draws them
// translucent with a combiner that uses a second texel, TML has them as plain cutouts, in Fairy Keep among the
// opaque meshes. Each room gets the original material back on its vines as it loads.
//
// Kokiri Forest's vines also float 7 to 8 units off their walls since decals didn't draw right on the N64. Here
// they're moved onto the walls and drawn as translucent decals.
#define KOKIRI_FOREST_VINES 0x0200B080
#define FAIRY_KEEP_VINES 0x0201E9D0

static Gfx sVineMaterial[] = {
    gsDPSetCombineLERP(TEXEL0, 0, SHADE, 0, TEXEL0, 0, PRIMITIVE, 0, COMBINED, 0, PRIMITIVE, 0, TEXEL1, 0,
                       PRIM_LOD_FRAC, COMBINED),
    gsDPSetRenderMode(G_RM_FOG_SHADE_A, G_RM_ZB_CLD_SURF2),
    gsDPSetPrimColor(0, 0, 255, 255, 255, 169),
};

static Gfx sDecalMode = gsDPSetRenderMode(G_RM_FOG_SHADE_A, G_RM_ZB_XLU_DECAL2);

static void set(u32* gfx, Gfx* to) {
    gfx[0] = to->words.w0;
    gfx[1] = to->words.w1;
}

// from the texture load to the material's first vertices
static void give_material(u32* gfx, Gfx* mode) {
    for (; (gfx[0] >> 24) != G_VTX && (gfx[0] >> 24) != G_ENDDL; gfx += 2) {
        u32 op = gfx[0] >> 24;

        if (op == G_SETCOMBINE) {
            set(gfx, &sVineMaterial[0]);
        } else if (gfx[0] == sVineMaterial[1].words.w0) {
            set(gfx, mode);
        } else if (op == G_SETPRIMCOLOR) {
            set(gfx, &sVineMaterial[2]);
        }
    }
}

static bool fix_list(u8* segment, u32 addr, u32 texture, Gfx* mode, s32 depth) {
    bool found = false;
    u32* gfx;

    if ((addr >> 24) != 3 || depth > 8) {
        return false;
    }
    for (gfx = (u32*)(segment + (addr & 0xFFFFFF));; gfx += 2) {
        u32 op = gfx[0] >> 24;

        if (op == G_SETTIMG && gfx[1] == texture) {
            give_material(gfx, mode);
            found = true;
        } else if (op == G_DL) {
            found |= fix_list(segment, gfx[1], texture, mode, depth + 1);
            if (((gfx[0] >> 16) & 0xFF) == G_DL_NOPUSH) {
                return found;
            }
        } else if (op == G_ENDDL) {
            return found;
        }
    }
}

#define KOKIRI_FOREST_VINE_WALL 0x4240
#define KOKIRI_FOREST_VINE_QUADS 0x7FF0

// Target positions for the vines' eight vertices: the upper quad on the corners of the wall behind it, the lower one
// moved straight back onto its wall
static const Vec3s sFlushVines[] = {
    { 1666, 268, -1139 }, { 1602, 268, -972 }, { 1666, 148, -1139 }, { 1602, 148, -972 },
    { 1851, -33, -832 },  { 1851, 138, -832 }, { 1602, -33, -972 },  { 1602, 148, -972 },
};

__attribute__((noinline)) static void flush_vines(u8* segment) {
    Vtx* wall = (Vtx*)(segment + KOKIRI_FOREST_VINE_WALL);
    Vtx* vines = (Vtx*)(segment + KOKIRI_FOREST_VINE_QUADS);
    s32 i;

    if (wall[0].v.ob[0] != 1666 || wall[0].v.ob[2] != -1139 || wall[3].v.ob[0] != 1602 || wall[3].v.ob[2] != -972) {
        return;
    }
    // TML's vines, at TML's position or already moved
    if (vines[0].v.ob[0] != 1674 && vines[0].v.ob[0] != sFlushVines[0].x) {
        return;
    }
    // The dirt wall behind the upper vines has normals facing away from it, so it lit dark and the translucent vines over
    // it looked solid. Its four corners get the wall's real normal, the same as the vines.
    for (i = 0; i < 4; i++) {
        wall[i].n.n[0] = 118;
        wall[i].n.n[1] = 0;
        wall[i].n.n[2] = 45;
    }
    for (i = 0; i < ARRAY_COUNT(sFlushVines); i++) {
        vines[i].v.ob[0] = sFlushVines[i].x;
        vines[i].v.ob[1] = sFlushVines[i].y;
        vines[i].v.ob[2] = sFlushVines[i].z;
    }
}

// after a room's header
void Tml_RestoreVines(PlayState* play) {
    Room* room = &play->roomCtx.curRoom;
    RoomShapeNormal* shape = (RoomShapeNormal*)room->roomShape;
    RoomShapeDListsEntry* entry;
    u32 texture;
    Gfx* mode;
    s32 i;

    if (play->sceneId == SCENE_KOKIRI_FOREST) {
        texture = KOKIRI_FOREST_VINES;
        mode = &sDecalMode;
    } else if (play->sceneId == SCENE_HOLLOW_ROOT_KEEP) {
        texture = FAIRY_KEEP_VINES;
        mode = &sVineMaterial[1];
    } else {
        return;
    }
    if (shape == NULL || room->segment == NULL || shape->base.type != ROOM_SHAPE_TYPE_NORMAL) {
        return;
    }
    if (play->sceneId == SCENE_KOKIRI_FOREST) {
        flush_vines(room->segment);
    }
    entry = (RoomShapeDListsEntry*)((u8*)room->segment + ((u32)shape->entries & 0xFFFFFF));
    for (i = 0; i < shape->numEntries; i++, entry++) {
        fix_list(room->segment, (u32)entry->xlu, texture, mode, 0);
        // Fairy Keep's vines are each their own mesh, with nothing translucent
        if (fix_list(room->segment, (u32)entry->opa, texture, mode, 0) && entry->xlu == NULL) {
            entry->xlu = entry->opa;
            entry->opa = NULL;
        }
    }
}
