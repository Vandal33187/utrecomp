#include "patches.h"
#include "patch_helpers.h"
#include "scenes.h"
#include "transform_ids.h"
#include "tree_fade.h"

#include "actor.h"
#include "array_count.h"
#include "gfx.h"
#include "gfx_setupdl.h"
#include "light.h"
#include "play_state.h"
#include "room.h"
#include "segmented_address.h"
#include "sys_matrix.h"
#include "overlays/actors/ovl_En_Wood02/z_en_wood02.h"

// Monktown Valley's sandfalls are translucent room geometry and the tree leaves are translucent actor geometry.
// Neither writes depth and actors draw after rooms, so a tree behind a sandfall shows through it. Each frame, a tree
// with a sandfall in front of it gets its leaves drawn right before that sandfall instead.
//
// Every translucent room mesh is a candidate. When the room is drawn each one gets a call to an empty slot in front
// of it. The slot is a separate allocation, not space in the display list, so nothing in the list gets overwritten.
// A tree tests lines from the camera to points around its leaves against the meshes, and if one crosses, its leaves
// go into the slot of the first mesh hit.

void Room_DrawNormal(PlayState* play, Room* room, u32 flags);
void Room_DrawImage(PlayState* play, Room* room, u32 flags);
void Room_DrawCullable(PlayState* play, Room* room, u32 flags);
void Tml_DrawWoodsBranch(PlayState* play, Room* room, u32 flags);

#define SHEET_TRIS 64
#define SHEETS 8
#define SLOTS 8
// max leaf commands per slot: setup, lights, segment, color, matrix group, matrix, the leaves, the pop and the end
#define BLOCK_GFX 24

// triangles of a translucent mesh, read from its display list once
typedef struct {
    s8 loaded;
    s8 room;
    s16 entry;
    s16 numTris;
    Vec3s min;
    Vec3s max;
    Vec3s tris[SHEET_TRIS][3];
} Sheet;

// a mesh drawn this frame and its slot, which branches to whatever got put there
typedef struct {
    Sheet* sheet;
    Gfx* slot;
    Gfx* head;
} SheetSlot;

static Sheet sSheets[SHEETS];
static s32 sNextSheet;
static SheetSlot sSlots[SLOTS];
static s32 sNumSlots;
// graphics frame the slots were made in
static u32 sSlotFrame = 0xFFFFFFFF;
static Vec3f sZero = { 0.0f, 0.0f, 0.0f };

// Vertices of a display list, following calls in the same segment, with each triangle passed to add. Only handles
// the commands room meshes and objects use for geometry.
typedef void (*TriFunc)(void* arg, Vtx* a, Vtx* b, Vtx* c);

// N64Recomp crashes on the patches when this gets inlined into its callers
__attribute__((noinline)) static void walk_display_list(Gfx* dl, TriFunc add, void* arg) {
    Gfx* stack[4];
    s32 depth = 0;
    Vtx* cache[32];
    s32 count;

    for (count = 0; count < 32; count++) {
        cache[count] = NULL;
    }
    for (count = 0; count < 2048; count++) {
        u32 w0 = dl->words.w0;
        u32 w1 = dl->words.w1;
        u32 op = w0 >> 24;

        dl++;
        if (op == G_VTX) {
            s32 n = (w0 >> 12) & 0xFF;
            s32 end = (w0 & 0xFF) >> 1;
            Vtx* v = SEGMENTED_TO_VIRTUAL(w1);
            s32 i;

            for (i = 0; i < n && end - n + i >= 0 && end - n + i < 32; i++) {
                cache[end - n + i] = &v[i];
            }
        } else if (op == G_TRI1 || op == G_TRI2 || op == G_QUAD) {
            u32 a = ((w0 >> 16) & 0xFF) >> 1;
            u32 b = ((w0 >> 8) & 0xFF) >> 1;
            u32 c = (w0 & 0xFF) >> 1;

            if (a < 32 && b < 32 && c < 32 && cache[a] && cache[b] && cache[c]) {
                add(arg, cache[a], cache[b], cache[c]);
            }
            if (op != G_TRI1) {
                a = ((w1 >> 16) & 0xFF) >> 1;
                b = ((w1 >> 8) & 0xFF) >> 1;
                c = (w1 & 0xFF) >> 1;
                if (a < 32 && b < 32 && c < 32 && cache[a] && cache[b] && cache[c]) {
                    add(arg, cache[a], cache[b], cache[c]);
                }
            }
        } else if (op == G_DL) {
            // only the room's and object's own segments, the rest are materials like the sandfall's scrolling texture
            if ((w1 >> 24) != 3 && (w1 >> 24) != 6) {
                continue;
            }
            if (((w0 >> 16) & 0xFF) == G_DL_PUSH) {
                if (depth == ARRAY_COUNT(stack)) {
                    return;
                }
                stack[depth++] = dl;
            }
            dl = SEGMENTED_TO_VIRTUAL(w1);
        } else if (op == G_ENDDL) {
            if (depth == 0) {
                return;
            }
            dl = stack[--depth];
        }
    }
}

static void add_sheet_tri(void* arg, Vtx* a, Vtx* b, Vtx* c) {
    Sheet* sheet = arg;
    Vtx* v[3];
    s32 i;
    s32 k;

    v[0] = a;
    v[1] = b;
    v[2] = c;
    if (sheet->numTris == SHEET_TRIS) {
        return;
    }
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            s16 p = v[i]->v.ob[k];

            (&sheet->tris[sheet->numTris][i].x)[k] = p;
            if (p < (&sheet->min.x)[k]) {
                (&sheet->min.x)[k] = p;
            }
            if (p > (&sheet->max.x)[k]) {
                (&sheet->max.x)[k] = p;
            }
        }
    }
    sheet->numTris++;
}

static Sheet* get_sheet(Room* room, s32 entry, Gfx* xlu) {
    Sheet* sheet;
    s32 i;

    for (i = 0; i < SHEETS; i++) {
        if (sSheets[i].loaded && sSheets[i].room == room->num && sSheets[i].entry == entry) {
            return &sSheets[i];
        }
    }
    sheet = &sSheets[sNextSheet];
    sNextSheet = (sNextSheet + 1) % SHEETS;
    sheet->loaded = true;
    sheet->room = room->num;
    sheet->entry = entry;
    sheet->numTris = 0;
    sheet->min.x = sheet->min.y = sheet->min.z = 0x7FFF;
    sheet->max.x = sheet->max.y = sheet->max.z = -0x8000;
    walk_display_list(SEGMENTED_TO_VIRTUAL(xlu), add_sheet_tri, sheet);
    return sheet;
}

// translucent half of Room_DrawNormal, with a slot in front of each mesh
static void draw_room_xlu(PlayState* play, Room* room) {
    RoomShapeNormal* shape = &room->roomShape->normal;
    RoomShapeDListsEntry* entry = SEGMENTED_TO_VIRTUAL(shape->entries);
    s32 i;

    OPEN_DISPS(play->state.gfxCtx, "", 0);

    func_8003435C(&sZero, play);
    gSPSegment(POLY_XLU_DISP++, 0x03, room->segment);
    Gfx_SetupDL_25Xlu(play->state.gfxCtx);
    gSPMatrix(POLY_XLU_DISP++, &gIdentityMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

    for (i = 0; i < shape->numEntries; i++, entry++) {
        if (entry->xlu == NULL) {
            continue;
        }
        if (sNumSlots < SLOTS) {
            Gfx* slot = GRAPH_ALLOC(play->state.gfxCtx, sizeof(Gfx));

            if (slot != NULL) {
                gSPEndDisplayList(slot);
                sSlots[sNumSlots].sheet = get_sheet(room, i, entry->xlu);
                sSlots[sNumSlots].slot = slot;
                sSlots[sNumSlots].head = NULL;
                sNumSlots++;
                gSPDisplayList(POLY_XLU_DISP++, slot);
            }
        }
        gSPDisplayList(POLY_XLU_DISP++, entry->xlu);
    }

    CLOSE_DISPS(play->state.gfxCtx, "", 0);
}

RECOMP_PATCH void Room_Draw(PlayState* play, Room* room, u32 flags) {
    u32 type;

    // The current room is drawn first in every pass over the world, so slots reset there. The graphics frame alone isn't
    // enough: when the game runs out of display list space it drops the frame without advancing, and the next frame's
    // allocations land where the last one's were. A tree chaining onto a slot from then could branch to itself, and
    // RT64 looped on it forever.
    if (room == &play->roomCtx.curRoom) {
        sSlotFrame = play->state.gfxCtx->gfxPoolIdx;
        sNumSlots = 0;
    }
    if (room->segment == NULL) {
        return;
    }
    gSegments[3] = OS_K0_TO_PHYSICAL(room->segment);
    type = room->roomShape->base.type;

    if (play->sceneId == SCENE_MONKTOWN_VALLEY && type == ROOM_SHAPE_TYPE_NORMAL && (flags & ROOM_DRAW_XLU)) {
        if (flags & ROOM_DRAW_OPA) {
            Room_DrawNormal(play, room, ROOM_DRAW_OPA);
        }
        draw_room_xlu(play, room);
        return;
    }

    if (type == ROOM_SHAPE_TYPE_NORMAL) {
        Room_DrawNormal(play, room, flags);
        Tml_DrawWoodsBranch(play, room, flags);
    } else if (type == ROOM_SHAPE_TYPE_IMAGE) {
        Room_DrawImage(play, room, flags);
    } else if (type == ROOM_SHAPE_TYPE_CULLABLE) {
        Room_DrawCullable(play, room, flags);
    }
}

// whether the segment from a to b crosses the triangle
static s32 line_crosses(Vec3f* a, Vec3f* b, Vec3s* tri) {
    f32 e1x = tri[1].x - tri[0].x, e1y = tri[1].y - tri[0].y, e1z = tri[1].z - tri[0].z;
    f32 e2x = tri[2].x - tri[0].x, e2y = tri[2].y - tri[0].y, e2z = tri[2].z - tri[0].z;
    f32 dx = b->x - a->x, dy = b->y - a->y, dz = b->z - a->z;
    f32 px = dy * e2z - dz * e2y, py = dz * e2x - dx * e2z, pz = dx * e2y - dy * e2x;
    f32 det = e1x * px + e1y * py + e1z * pz;
    f32 tx, ty, tz, u, v, t, qx, qy, qz;

    if (det > -1e-6f && det < 1e-6f) {
        return false;
    }
    tx = a->x - tri[0].x;
    ty = a->y - tri[0].y;
    tz = a->z - tri[0].z;
    u = (tx * px + ty * py + tz * pz) / det;
    if (u < 0.0f || u > 1.0f) {
        return false;
    }
    qx = ty * e1z - tz * e1y;
    qy = tz * e1x - tx * e1z;
    qz = tx * e1y - ty * e1x;
    v = (dx * qx + dy * qy + dz * qz) / det;
    if (v < 0.0f || u + v > 1.0f) {
        return false;
    }
    t = (e2x * qx + e2y * qy + e2z * qz) / det;
    return t > 0.0f && t < 1.0f;
}

static s32 sheet_covers(Sheet* sheet, Vec3f* eye, Vec3f* point) {
    s32 i;

    // nothing to cross if the segment's bounds miss the mesh's
    if (MAX(eye->x, point->x) < sheet->min.x || MIN(eye->x, point->x) > sheet->max.x ||
        MAX(eye->y, point->y) < sheet->min.y || MIN(eye->y, point->y) > sheet->max.y ||
        MAX(eye->z, point->z) < sheet->min.z || MIN(eye->z, point->z) > sheet->max.z) {
        return false;
    }
    for (i = 0; i < sheet->numTris; i++) {
        if (line_crosses(eye, point, sheet->tris[i])) {
            return true;
        }
    }
    return false;
}

// bounds of a display list's vertices in model space
typedef struct {
    Gfx* dl;
    Vec3f min;
    Vec3f max;
} Bounds;

static Bounds sBounds[4];
static s32 sNextBounds;

static void add_bounds_tri(void* arg, Vtx* a, Vtx* b, Vtx* c) {
    Bounds* bounds = arg;
    Vtx* v[3];
    s32 i;

    v[0] = a;
    v[1] = b;
    v[2] = c;
    for (i = 0; i < 3; i++) {
        bounds->min.x = MIN(bounds->min.x, v[i]->v.ob[0]);
        bounds->min.y = MIN(bounds->min.y, v[i]->v.ob[1]);
        bounds->min.z = MIN(bounds->min.z, v[i]->v.ob[2]);
        bounds->max.x = MAX(bounds->max.x, v[i]->v.ob[0]);
        bounds->max.y = MAX(bounds->max.y, v[i]->v.ob[1]);
        bounds->max.z = MAX(bounds->max.z, v[i]->v.ob[2]);
    }
}

static Bounds* get_bounds(Gfx* dl) {
    Bounds* bounds;
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sBounds); i++) {
        if (sBounds[i].dl == dl) {
            return &sBounds[i];
        }
    }
    bounds = &sBounds[sNextBounds];
    sNextBounds = (sNextBounds + 1) % ARRAY_COUNT(sBounds);
    bounds->dl = dl;
    bounds->min.x = bounds->min.y = bounds->min.z = 32767.0f;
    bounds->max.x = bounds->max.y = bounds->max.z = -32768.0f;
    walk_display_list(SEGMENTED_TO_VIRTUAL(dl), add_bounds_tri, bounds);
    return bounds;
}

// Slot of the first mesh drawn this frame that's in front of part of the display list, using the current matrix.
// Checks the corners, edge midpoints and center.
static SheetSlot* slot_in_front(PlayState* play, Gfx* dl) {
    Bounds* bounds;
    Vec3f points[15];
    s32 numPoints = 0;
    s32 x, y, z;
    s32 i, k;

    if (play->sceneId != SCENE_MONKTOWN_VALLEY || sSlotFrame != play->state.gfxCtx->gfxPoolIdx || sNumSlots == 0) {
        return NULL;
    }
    bounds = get_bounds(dl);
    if (bounds->min.x > bounds->max.x) {
        return NULL;
    }
    for (x = 0; x < 3; x++) {
        for (y = 0; y < 3; y++) {
            for (z = 0; z < 3; z++) {
                Vec3f local;

                // skip the edge midpoints
                if ((x != 1) + (y != 1) + (z != 1) == 2) {
                    continue;
                }
                local.x = bounds->min.x + (bounds->max.x - bounds->min.x) * x * 0.5f;
                local.y = bounds->min.y + (bounds->max.y - bounds->min.y) * y * 0.5f;
                local.z = bounds->min.z + (bounds->max.z - bounds->min.z) * z * 0.5f;
                Matrix_MultVec3f(&local, &points[numPoints++]);
            }
        }
    }

    for (i = 0; i < sNumSlots; i++) {
        for (k = 0; k < numPoints; k++) {
            if (sheet_covers(sSlots[i].sheet, &play->view.eye, &points[k])) {
                return &sSlots[i];
            }
        }
    }
    return NULL;
}

// Draws a translucent display list with the current matrix into the slot, set up like Actor_Draw and the actor's
// own draw would. Restores the room's state for the mesh after. False if the slot is full.
static s32 draw_in_slot(PlayState* play, Actor* actor, SheetSlot* slot, Gfx* dl, Color_RGBA8* env) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Gfx* block = GRAPH_ALLOC(gfxCtx, BLOCK_GFX * sizeof(Gfx));
    Gfx* gfx = block;
    Lights* lights = LightContext_NewLights(&play->lightCtx, gfxCtx);
    Light* light;
    s32 i;

    if (block == NULL || lights == NULL) {
        return false;
    }
    Lights_BindAll(lights, play->lightCtx.listHead,
                   (actor->flags & ACTOR_FLAG_IGNORE_POINT_LIGHTS) ? NULL : &actor->world.pos);

    gfx = Gfx_SetupDL(gfx, SETUPDL_25);
    gSPNumLights(gfx++, (u32)lights->numLights);
    light = &lights->l.l[0];
    for (i = 0; i < lights->numLights;) {
        gSPLight(gfx++, light++, ++i);
    }
    gSPLight(gfx++, &lights->l.a, ++i);
    gSPSegment(gfx++, 0x06, play->objectCtx.slots[actor->objectSlot].segment);
    if (env != NULL) {
        gDPSetEnvColor(gfx++, env->r, env->g, env->b, env->a);
    }
    if (ACTOR_TAG(actor) != 0) {
        gEXMatrixGroupDecomposedNormal(gfx++, actor_transform_id(actor) + ACTOR_XLU_ID_OFFSET, G_EX_PUSH,
                                       G_MTX_MODELVIEW, G_EX_EDIT_ALLOW);
    }
    MATRIX_FINALIZE_AND_LOAD(gfx++, gfxCtx, "", 0);
    gSPDisplayList(gfx++, dl);
    if (ACTOR_TAG(actor) != 0) {
        gEXPopMatrixGroup(gfx++, G_MTX_MODELVIEW);
    }

    // the first one continues to the mesh, later ones go in front of it
    if (slot->head != NULL && slot->head != block) {
        gSPBranchList(gfx++, slot->head);
    } else {
        gfx = Gfx_SetupDL(gfx, SETUPDL_25);
        gSPMatrix(gfx++, &gIdentityMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gSPEndDisplayList(gfx++);
    }
    slot->head = block;
    gSPBranchList(slot->slot, block);
    return true;
}

// EnWood02_Draw display lists by draw type
static Gfx* sWoodDLists[] = {
    (Gfx*)0x060078D0, (Gfx*)0x06007CA0, (Gfx*)0x060080D0, (Gfx*)0x06000090,
    (Gfx*)0x06000340, (Gfx*)0x06000340, (Gfx*)0x06000700,
};
static Gfx* sWoodLeafDLists[] = {
    (Gfx*)0x06007968,
    (Gfx*)0x06007D38,
    (Gfx*)0x060081A8,
    NULL,
    NULL,
    NULL,
    (Gfx*)0x06007AD0,
    (Gfx*)0x06007E20,
    (Gfx*)0x06008350,
    (Gfx*)0x06000160,
    (Gfx*)0x06000440,
    (Gfx*)0x06000700,
};

RECOMP_PATCH void EnWood02_Draw(Actor* thisx, PlayState* play) {
    EnWood02* this = (EnWood02*)thisx;
    s16 type;
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Color_RGBA8 env;
    SheetSlot* slot;

    OPEN_DISPS(gfxCtx, "../z_en_wood02.c", 775);
    type = this->actor.params;

    if ((type == WOOD_TREE_OVAL_GREEN_SPAWNER) || (type == WOOD_TREE_OVAL_GREEN_SPAWNED) ||
        (type == WOOD_TREE_OVAL_GREEN) || (type == WOOD_LEAF_GREEN)) {
        env.r = 50;
        env.g = 170;
        env.b = 70;
    } else if ((type == WOOD_TREE_OVAL_YELLOW_SPAWNER) || (type == WOOD_TREE_OVAL_YELLOW_SPAWNED) ||
               (type == WOOD_LEAF_YELLOW)) {
        env.r = 180;
        env.g = 155;
        env.b = 0;
    } else {
        env.r = env.g = env.b = 255;
    }
    env.a = 0;

    Gfx_SetupDL_25Xlu(gfxCtx);

    if ((this->actor.params == WOOD_LEAF_GREEN) || (this->actor.params == WOOD_LEAF_YELLOW)) {
        Gfx_SetupDL_25Opa(gfxCtx);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, env.r, env.g, env.b, 127);
        Gfx_DrawDListOpa(play, sWoodDLists[6]);
    } else if (sWoodLeafDLists[this->drawType & 0xF] != NULL) {
        Gfx* leaves = sWoodLeafDLists[this->drawType & 0xF];

        Gfx_DrawDListOpa(play, sWoodDLists[this->drawType & 0xF]);
        slot = slot_in_front(play, leaves);
        leaves = Tree_FadedLeaves(play, thisx, leaves, &env);
        if (slot == NULL || !draw_in_slot(play, thisx, slot, leaves, &env)) {
            gDPSetEnvColor(POLY_XLU_DISP++, env.r, env.g, env.b, 0);
            MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx, "../z_en_wood02.c", 808);
            gSPDisplayList(POLY_XLU_DISP++, leaves);
        }
    } else {
        Gfx* bush = sWoodDLists[this->drawType & 0xF];

        slot = slot_in_front(play, bush);
        if (slot == NULL || !draw_in_slot(play, thisx, slot, bush, NULL)) {
            Gfx_SetupDL_25Xlu(gfxCtx);
            MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, gfxCtx, "../z_en_wood02.c", 814);
            gSPDisplayList(POLY_XLU_DISP++, bush);
        }
    }

    CLOSE_DISPS(gfxCtx, "../z_en_wood02.c", 840);
}
