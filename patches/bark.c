#include "patches.h"
#include "scenes.h"

#include "gfx.h"
#include "play_state.h"
#include "room.h"
#include "z_lib.h"

// The bark on the Deep Woods trees and stumps (in its grotto and behind the title screen) is two textures blended by
// the combiner. TML could only use one texture, so it baked the two together. No other scene uses it. Each room's bark
// gets the two texture material as it's drawn. The textures tile differently on trees, stumps and logs, so each mesh
// gets the material for its kind with its UVs scaled to match.

#include "mm_bark.h"

// TML's own bark texture, in each scene's file
#define TITLE_BARK 0x020049D0
#define DEEP_WOODS_BARK 0x02006CF0
#define GROTTO_BARK 0x0200BE70

// TML's material: texture load and tiles, then the combiner
#define MATERIAL_LENGTH 8
#define TML_COMBINE_W0 0xFC127E03
#define TML_COMBINE_W1 0xFFFFFDF8
#define TML_COMBINE_XLU_W0 0xFC167E04
#define TML_COMBINE_XLU_W1 0xDF0CFDFF

// the two texture material, with tile shifts as given
#define BARK_MATERIAL(streakS, streakT, grainS, grainT)                                                       \
    {                                                                                                         \
        gsDPPipeSync(),                                                                                       \
        gsDPSetCombineLERP(TEXEL1, TEXEL0, PRIM_LOD_FRAC, TEXEL0, 0, 0, 0, 1, COMBINED, 0, SHADE, 0, 0, 0, 0, \
                           COMBINED),                                                                         \
        gsDPSetTextureLUT(G_TT_NONE),                                                                         \
        gsDPLoadTextureBlock(sBarkStreaksTex, G_IM_FMT_I, G_IM_SIZ_8b, 32, 64, 0, G_TX_NOMIRROR | G_TX_WRAP,  \
                             G_TX_NOMIRROR | G_TX_WRAP, 5, 6, streakS, streakT),                              \
        gsDPLoadMultiBlock_4b(sBarkGrainTex, 0x0100, 1, G_IM_FMT_I, 64, 64, 15, G_TX_NOMIRROR | G_TX_WRAP,    \
                              G_TX_NOMIRROR | G_TX_WRAP, 6, 6, grainS, grainT),                               \
        gsSPEndDisplayList(),                                                                                 \
    }

typedef enum BarkKind { BARK_TREE, BARK_STUMP, BARK_LOG, BARK_KINDS } BarkKind;

static Gfx sTreeBark[] = BARK_MATERIAL(15, G_TX_NOLOD, 15, 15);
static Gfx sStumpBark[] = BARK_MATERIAL(15, 15, 14, 14);
static Gfx sLogBark[] = BARK_MATERIAL(15, 1, 14, 14);
static Gfx* sBarkMaterials[BARK_KINDS] = { sTreeBark, sStumpBark, sLogBark };

// blend per kind, and texels per unit around the trunk and along it
static struct {
    u8 lodFraction;
    f32 around;
    f32 along;
} sBarkKinds[BARK_KINDS] = {
    { 0x5F, 0.098f, 0.245f },
    { 0x87, 0.172f, 0.199f },
    { 0x5F, 0.198f, 0.318f },
};

// max stump width and height, logs lie down
#define STUMP_WIDTH 400.0f
#define STUMP_HEIGHT 200.0f

// Recently drawn rooms and where their first bark went. A room reloaded into the same buffer has TML's material back
// there.
#define CHECKED_ROOMS 2

static struct {
    void* segment;
    s8 num;
    u32* first;
} sChecked[CHECKED_ROOMS];
static s32 sNextChecked;

// one bark mesh, from its material to the next
#define MESH_MAX_VERTICES 1024
#define MESH_MAX_TRIANGLES 1024
#define VERTEX_SLOTS 64

// A mesh can contain more than one piece, like the log in the first Deep Woods room and the posts drawn with it.
// Pieces are split by shared corners and each gets its own kind.
#define MAX_PARTS 32

static struct {
    bool active;
    u32 tint;
    u32* call;
    u32* prim;
    Vtx_t* slots[VERTEX_SLOTS];
    s16 slotIndex[VERTEX_SLOTS];
    Vtx_t* vtx[MESH_MAX_VERTICES];
    s16 root[MESH_MAX_VERTICES];
    s16 part[MESH_MAX_VERTICES];
    s32 vtxCount;
    Vtx_t* tri[MESH_MAX_TRIANGLES][3];
    s16 triVertex[MESH_MAX_TRIANGLES];
    s16 triPart[MESH_MAX_TRIANGLES];
    u32* triCommand[MESH_MAX_TRIANGLES];
    s32 triCount;
} sMesh;

// UV change per unit along the mesh, a triangle at a time, and how vertical T runs on the walls (negative on flat
// faces)
static struct {
    f32 s[MESH_MAX_TRIANGLES];
    f32 t[MESH_MAX_TRIANGLES];
    f32 up[MESH_MAX_TRIANGLES];
    s16 part[MESH_MAX_TRIANGLES];
    s32 count;
    f32 values[MESH_MAX_TRIANGLES];
    f32 sorted[MESH_MAX_TRIANGLES];
} sRates;

// where a mesh changes kind partway, the triangle command there moves into a list that switches material first
#define SWITCHES 64
static Gfx sSwitches[SWITCHES][5];
static u32* sSwitchAt[SWITCHES];
static s32 sNextSwitch;

// room vertices already done, a vertex can be loaded more than once
#define SEEN_SIZE 4096
static Vtx_t* sSeen[SEEN_SIZE];

static bool seen_before(Vtx_t* v) {
    u32 i = ((u32)v >> 4) & (SEEN_SIZE - 1);

    while (sSeen[i] != NULL) {
        if (sSeen[i] == v) {
            return true;
        }
        i = (i + 1) & (SEEN_SIZE - 1);
    }
    sSeen[i] = v;
    return false;
}

// median of a part's rates, or the whole mesh's for part -1
__attribute__((noinline)) static f32 median(f32* rates, s32 part) {
    s32 count = 0;
    s32 i;
    s32 j;

    for (i = 0; i < sRates.count; i++) {
        if (part < 0 || sRates.part[i] == part) {
            sRates.values[count++] = rates[i];
        }
    }
    for (i = 0; i < count; i++) {
        f32 x = sRates.values[i];

        for (j = i; j > 0 && sRates.sorted[j - 1] > x; j--) {
            sRates.sorted[j] = sRates.sorted[j - 1];
        }
        sRates.sorted[j] = x;
    }
    return sRates.sorted[count / 2];
}

static s16 to_coordinate(f32 texels) {
    f32 x = texels * 32.0f;

    return x > 32767.0f ? 32767 : (x < -32768.0f ? -32768 : (s16)x);
}

// Some rooms darken their bark with the primitive color, which the new material uses for the blend. The bark vertices
// aren't shared, so the darkening goes into their colors instead.
static void tint_mesh(void) {
    s32 i;
    s32 c;

    if (sMesh.tint == 0xFFFFFFFF) {
        return;
    }
    for (i = 0; i < sMesh.vtxCount; i++) {
        for (c = 0; c < 3; c++) {
            sMesh.vtx[i]->cn[c] = sMesh.vtx[i]->cn[c] * ((sMesh.tint >> (24 - c * 8)) & 0xFF) / 255;
        }
    }
}

// logs have T lying down, stumps are small, everything else is a tree. For one part, or the whole mesh for -1.
__attribute__((noinline)) static BarkKind mesh_kind(s32 part) {
    f32 lo[3];
    f32 hi[3];
    f32 up = 0.0f;
    s32 upCount = 0;
    bool any = false;
    s32 i;
    s32 k;

    for (i = 0; i < sRates.count; i++) {
        if ((part < 0 || sRates.part[i] == part) && sRates.up[i] >= 0.0f) {
            up += sRates.up[i];
            upCount++;
        }
    }
    if (upCount > 0 && up < 0.5f * upCount) {
        return BARK_LOG;
    }
    for (i = 0; i < sMesh.vtxCount; i++) {
        if (part >= 0 && sMesh.part[i] != part) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            f32 x = sMesh.vtx[i]->ob[k];

            lo[k] = (!any || x < lo[k]) ? x : lo[k];
            hi[k] = (!any || x > hi[k]) ? x : hi[k];
        }
        any = true;
    }
    if (any && hi[0] - lo[0] < STUMP_WIDTH && hi[2] - lo[2] < STUMP_WIDTH && hi[1] - lo[1] < STUMP_HEIGHT) {
        return BARK_STUMP;
    }
    return BARK_TREE;
}

__attribute__((noinline)) static s32 find_root(s32 i) {
    while (sMesh.root[i] != i) {
        sMesh.root[i] = sMesh.root[sMesh.root[i]];
        i = sMesh.root[i];
    }
    return i;
}

// numbers the mesh's parts, 0 when there are too many
__attribute__((noinline)) static s32 number_parts(void) {
    s32 parts = 0;
    s32 i;

    for (i = 0; i < sMesh.vtxCount; i++) {
        sMesh.part[i] = -1;
    }
    for (i = 0; i < sMesh.vtxCount; i++) {
        s32 r = find_root(i);

        if (sMesh.part[r] < 0) {
            if (parts == MAX_PARTS) {
                return 0;
            }
            sMesh.part[r] = parts++;
        }
        sMesh.part[i] = sMesh.part[r];
    }
    for (i = 0; i < sMesh.triCount; i++) {
        sMesh.triPart[i] = sMesh.triVertex[i] < 0 ? -1 : sMesh.part[sMesh.triVertex[i]];
    }
    return parts;
}

__attribute__((noinline)) static void set_kind(BarkKind kind) {
    sMesh.call[1] = (u32)sBarkMaterials[kind];
    if (sMesh.prim != NULL) {
        sMesh.prim[0] = (G_SETPRIMCOLOR << 24) | sBarkKinds[kind].lodFraction;
    }
}

// Moves the triangle command at gfx into a list that switches to the kind's material first, or between its two
// triangles when second is set. A reloaded room has the command back in the same place and reuses the list.
__attribute__((noinline)) static void switch_kind(u32* gfx, BarkKind kind, bool second) {
    Gfx* dl;
    s32 i;

    for (i = 0; i < SWITCHES && sSwitchAt[i] != gfx; i++) {}
    if (i == SWITCHES) {
        i = sNextSwitch;
        sNextSwitch = (sNextSwitch + 1) % SWITCHES;
        sSwitchAt[i] = gfx;
    }
    dl = sSwitches[i];
    if (second) {
        dl->words.w0 = (G_TRI1 << 24) | (gfx[0] & 0xFFFFFF);
        dl->words.w1 = 0;
        dl++;
    }
    gSPDisplayList(dl++, sBarkMaterials[kind]);
    if (sMesh.prim != NULL) {
        dl->words.w0 = (G_SETPRIMCOLOR << 24) | sBarkKinds[kind].lodFraction;
        dl->words.w1 = sMesh.prim[1];
        dl++;
    }
    if (second) {
        dl->words.w0 = (G_TRI1 << 24) | (gfx[1] & 0xFFFFFF);
        dl->words.w1 = 0;
    } else {
        dl->words.w0 = gfx[0];
        dl->words.w1 = gfx[1];
    }
    dl++;
    gSPEndDisplayList(dl);
    gfx[0] = (G_DL << 24) | (G_DL_PUSH << 16);
    gfx[1] = (u32)sSwitches[i];
}

// scales a part's UVs to the density for its kind, or the whole mesh's for part -1
__attribute__((noinline)) static void fit_part(s32 part, BarkKind kind) {
    f32 kS = sBarkKinds[kind].around / median(sRates.s, part);
    f32 kT = sBarkKinds[kind].along / median(sRates.t, part);
    f32 meanS = 0.0f;
    f32 meanT = 0.0f;
    s32 count = 0;
    s32 i;

    for (i = 0; i < sMesh.vtxCount; i++) {
        if (part < 0 || sMesh.part[i] == part) {
            meanS += sMesh.vtx[i]->tc[0];
            meanT += sMesh.vtx[i]->tc[1];
            count++;
        }
    }
    meanS /= count * 32.0f;
    meanT /= count * 32.0f;
    for (i = 0; i < sMesh.vtxCount; i++) {
        if (part < 0 || sMesh.part[i] == part) {
            sMesh.vtx[i]->tc[0] = to_coordinate((sMesh.vtx[i]->tc[0] / 32.0f - meanS) * kS);
            sMesh.vtx[i]->tc[1] = to_coordinate((sMesh.vtx[i]->tc[1] / 32.0f - meanT) * kT);
        }
    }
}

// TML's UVs go around the trunk in S and along it in T, but the density changes per mesh. Each is scaled
// to the one for its kind. A mesh with mixed kinds is fitted per part and switches material where the kind changes.
static void fit_coordinates(void) {
    BarkKind kinds[MAX_PARTS];
    s32 rateCounts[MAX_PARTS];
    s32 parts = number_parts();
    s32 kindOf = -1;
    bool mixed = false;
    BarkKind current;
    u32* switched = NULL;
    s32 i;

    sRates.count = 0;

    for (i = 0; i < sMesh.triCount; i++) {
        Vtx_t** v = sMesh.tri[i];
        f32 e1[3];
        f32 e2[3];
        f32 n[3];
        f32 a, b, c, det, ds1, ds2, dt1, dt2, ks1, ks2, kt1, kt2, gsLen, gtLen, tUp;
        s32 k;

        for (k = 0; k < 3; k++) {
            e1[k] = v[1]->ob[k] - v[0]->ob[k];
            e2[k] = v[2]->ob[k] - v[0]->ob[k];
        }
        a = e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2];
        b = e1[0] * e2[0] + e1[1] * e2[1] + e1[2] * e2[2];
        c = e2[0] * e2[0] + e2[1] * e2[1] + e2[2] * e2[2];
        det = a * c - b * b;
        if (det < 16.0f) {
            continue;
        }
        ds1 = (v[1]->tc[0] - v[0]->tc[0]) / 32.0f;
        ds2 = (v[2]->tc[0] - v[0]->tc[0]) / 32.0f;
        dt1 = (v[1]->tc[1] - v[0]->tc[1]) / 32.0f;
        dt2 = (v[2]->tc[1] - v[0]->tc[1]) / 32.0f;
        ks1 = (ds1 * c - ds2 * b) / det;
        ks2 = (ds2 * a - ds1 * b) / det;
        kt1 = (dt1 * c - dt2 * b) / det;
        kt2 = (dt2 * a - dt1 * b) / det;
        // rate of each along the triangle, |k1 e1 + k2 e2|
        gsLen = sqrtf(ks1 * ks1 * a + 2.0f * ks1 * ks2 * b + ks2 * ks2 * c);
        gtLen = sqrtf(kt1 * kt1 * a + 2.0f * kt1 * kt2 * b + kt2 * kt2 * c);
        // log ends keep one coordinate constant, so they say nothing about density
        if (gsLen < 0.0001f || gtLen < 0.0001f) {
            continue;
        }
        sRates.s[sRates.count] = gsLen;
        sRates.t[sRates.count] = gtLen;
        sRates.part[sRates.count] = parts > 0 ? sMesh.triPart[i] : -1;
        sRates.up[sRates.count] = -1.0f;
        // which way T runs on the walls, the flat tops of a log don't count
        n[0] = e1[1] * e2[2] - e1[2] * e2[1];
        n[1] = e1[2] * e2[0] - e1[0] * e2[2];
        n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        if (n[1] * n[1] < 0.5f * (n[0] * n[0] + n[1] * n[1] + n[2] * n[2])) {
            tUp = (kt1 * e1[1] + kt2 * e2[1]) / gtLen;
            sRates.up[sRates.count] = tUp < 0.0f ? -tUp : tUp;
        }
        sRates.count++;
    }
    if (sRates.count < 4) {
        return;
    }

    for (i = 0; i < parts; i++) {
        rateCounts[i] = 0;
    }
    for (i = 0; i < sRates.count; i++) {
        if (sRates.part[i] >= 0) {
            rateCounts[sRates.part[i]]++;
        }
    }
    for (i = 0; i < parts; i++) {
        if (rateCounts[i] > 0) {
            kinds[i] = mesh_kind(i);
            if (kindOf >= 0 && kinds[i] != kinds[kindOf]) {
                mixed = true;
            }
            kindOf = i;
        }
    }

    if (!mixed) {
        current = mesh_kind(-1);
        set_kind(current);
        fit_part(-1, current);
        return;
    }

    for (i = 0; i < parts; i++) {
        if (rateCounts[i] > 0) {
            fit_part(i, kinds[i]);
        }
    }
    current = BARK_KINDS;
    for (i = 0; i < sMesh.triCount; i++) {
        s32 part = sMesh.triPart[i];

        if (part < 0 || rateCounts[part] == 0 || kinds[part] == current) {
            continue;
        }
        if (current == BARK_KINDS) {
            set_kind(kinds[part]);
        } else if (sMesh.triCommand[i] != switched) {
            switched = sMesh.triCommand[i];
            switch_kind(switched, kinds[part], sMesh.triCommand[i] == sMesh.triCommand[i - 1]);
        } else {
            continue;
        }
        current = kinds[part];
    }
}

static void finish_mesh(void) {
    if (sMesh.active) {
        sMesh.active = false;
        tint_mesh();
        fit_coordinates();
    }
}

// A vertex's part, joined with any vertex at the same position (a texture seam has two)
__attribute__((noinline)) static s32 vertex_index(Vtx_t* v) {
    s32 i;

    if (!seen_before(v)) {
        if (sMesh.vtxCount == MESH_MAX_VERTICES) {
            return -1;
        }
        sMesh.vtx[sMesh.vtxCount] = v;
        sMesh.root[sMesh.vtxCount] = sMesh.vtxCount;
        for (i = 0; i < sMesh.vtxCount; i++) {
            if (sMesh.vtx[i]->ob[0] == v->ob[0] && sMesh.vtx[i]->ob[1] == v->ob[1] && sMesh.vtx[i]->ob[2] == v->ob[2]) {
                sMesh.root[sMesh.vtxCount] = find_root(i);
                break;
            }
        }
        return sMesh.vtxCount++;
    }
    for (i = 0; i < sMesh.vtxCount; i++) {
        if (sMesh.vtx[i] == v) {
            return i;
        }
    }
    return -1;
}

static void add_vertices(u8* segment, u32 w0, u32 addr) {
    Vtx_t* v = (Vtx_t*)(segment + (addr & 0xFFFFFF));
    s32 count = (w0 >> 12) & 0xFF;
    s32 first = ((w0 >> 1) & 0x7F) - count;
    s32 i;

    if ((addr >> 24) != 3 || first < 0 || first + count > VERTEX_SLOTS) {
        return;
    }
    for (i = 0; i < count; i++, v++) {
        sMesh.slots[first + i] = v;
        sMesh.slotIndex[first + i] = vertex_index(v);
    }
}

static void add_triangle(u32 indices, u32* command) {
    s32 slot[3];
    s32 root = -1;
    s32 k;

    slot[0] = ((indices >> 16) & 0xFF) / 2 % VERTEX_SLOTS;
    slot[1] = ((indices >> 8) & 0xFF) / 2 % VERTEX_SLOTS;
    slot[2] = (indices & 0xFF) / 2 % VERTEX_SLOTS;
    if (sMesh.slots[slot[0]] == NULL || sMesh.slots[slot[1]] == NULL || sMesh.slots[slot[2]] == NULL ||
        sMesh.triCount == MESH_MAX_TRIANGLES) {
        return;
    }
    sMesh.triVertex[sMesh.triCount] = -1;
    for (k = 0; k < 3; k++) {
        s32 index = sMesh.slotIndex[slot[k]];

        sMesh.tri[sMesh.triCount][k] = sMesh.slots[slot[k]];
        if (index < 0) {
            continue;
        }
        if (root < 0) {
            root = find_root(index);
            sMesh.triVertex[sMesh.triCount] = index;
        } else {
            sMesh.root[find_root(index)] = root;
        }
    }
    sMesh.triCommand[sMesh.triCount] = command;
    sMesh.triCount++;
}

// Uses the tree material until the mesh's kind is known, puts the blend fraction in the primitive color and starts
// the mesh
static void swap_material(u32* gfx) {
    s32 i;

    gfx[0] = (G_DL << 24) | (G_DL_PUSH << 16);
    gfx[1] = (u32)sTreeBark;
    for (i = 1; i < MATERIAL_LENGTH; i++) {
        gfx[i * 2] = G_NOOP << 24;
        gfx[i * 2 + 1] = 0;
    }
    sMesh.active = true;
    sMesh.tint = 0xFFFFFFFF;
    sMesh.call = gfx;
    sMesh.prim = NULL;
    sMesh.vtxCount = 0;
    sMesh.triCount = 0;
    Lib_MemSet((u8*)sMesh.slots, sizeof(sMesh.slots), 0);
    Lib_MemSet((u8*)sMesh.slotIndex, sizeof(sMesh.slotIndex), 0xFF);
    for (gfx += MATERIAL_LENGTH * 2; (gfx[0] >> 24) != G_VTX && (gfx[0] >> 24) != G_ENDDL; gfx += 2) {
        if ((gfx[0] >> 24) == G_SETPRIMCOLOR) {
            gfx[0] = (G_SETPRIMCOLOR << 24) | sBarkKinds[BARK_TREE].lodFraction;
            sMesh.prim = gfx;
            sMesh.tint = gfx[1] | 0xFF;
            gfx[1] |= 0xFFFFFF00;
            return;
        }
    }
}

static u32* swap_bark(u8* segment, u32 addr, u32 bark, s32 depth) {
    u32* first = NULL;
    u32* gfx;

    if ((addr >> 24) != 3 || depth > 8) {
        return NULL;
    }
    for (gfx = (u32*)(segment + (addr & 0xFFFFFF));; gfx += 2) {
        u32 op = gfx[0] >> 24;

        if (op == G_SETTIMG) {
            finish_mesh();
            if (gfx[1] == bark &&
                ((gfx[14] == TML_COMBINE_W0 && gfx[15] == TML_COMBINE_W1) ||
                 (bark == DEEP_WOODS_BARK && gfx[14] == TML_COMBINE_XLU_W0 && gfx[15] == TML_COMBINE_XLU_W1))) {
                swap_material(gfx);
                if (first == NULL) {
                    first = gfx;
                }
            }
        } else if (!sMesh.active) {
            if (op == G_DL) {
                u32* inner = swap_bark(segment, gfx[1], bark, depth + 1);

                if (first == NULL) {
                    first = inner;
                }
                if (((gfx[0] >> 16) & 0xFF) == G_DL_NOPUSH) {
                    return first;
                }
            } else if (op == G_ENDDL) {
                return first;
            }
        } else if (op == G_VTX) {
            add_vertices(segment, gfx[0], gfx[1]);
        } else if (op == G_TRI1) {
            add_triangle(gfx[0], gfx);
        } else if (op == G_TRI2 || op == G_QUAD) {
            add_triangle(gfx[0], gfx);
            add_triangle(gfx[1], gfx);
        } else if (op == G_DL || op == G_ENDDL) {
            finish_mesh();
            gfx -= 2;
        }
    }
}

static s32 checked_slot(Room* room) {
    s32 i;

    for (i = 0; i < CHECKED_ROOMS; i++) {
        if (sChecked[i].segment == room->segment && sChecked[i].num == room->num) {
            return i;
        }
    }
    i = sNextChecked;
    sNextChecked = (sNextChecked + 1) % CHECKED_ROOMS;
    sChecked[i].segment = room->segment;
    sChecked[i].num = room->num;
    sChecked[i].first = NULL;
    return -1 - i;
}

// Start of Room_DrawNormal
void Tml_RoomDraw(PlayState* play, Room* room) {
    RoomShapeNormal* shape = (RoomShapeNormal*)room->roomShape;
    u8* segment = room->segment;
    RoomShapeDListsEntry* entry;
    u32* first = NULL;
    u32 bark;
    s32 slot;
    s32 i;

    if (play->sceneId == SCENE_TITLE) {
        bark = TITLE_BARK;
    } else if (play->sceneId == SCENE_DEEP_WOODS) {
        bark = DEEP_WOODS_BARK;
    } else if (play->sceneId == SCENE_DEEP_WOODS_GROTTO) {
        bark = GROTTO_BARK;
    } else {
        return;
    }
    if (shape == NULL || segment == NULL || shape->base.type != ROOM_SHAPE_TYPE_NORMAL) {
        return;
    }
    slot = checked_slot(room);
    if (slot >= 0) {
        if (sChecked[slot].first == NULL || (sChecked[slot].first[0] >> 24) == G_DL) {
            return;
        }
    } else {
        slot = -1 - slot;
    }
    bzero(sSeen, sizeof(sSeen));
    entry = (RoomShapeDListsEntry*)(segment + ((u32)shape->entries & 0xFFFFFF));
    for (i = 0; i < shape->numEntries; i++, entry++) {
        u32* opa = swap_bark(segment, (u32)entry->opa, bark, 0);
        u32* xlu = swap_bark(segment, (u32)entry->xlu, bark, 0);

        if (first == NULL) {
            first = opa != NULL ? opa : xlu;
        }
    }
    sChecked[slot].first = first;
}

// Room 5's second translucent list starts with culling, then bark, then leaves. The bark commands form a
// standalone opaque list. The leaf pass keeps its cull check and jumps over the bark to its own material.
#define WOODS_BRANCH_ROOM 5
#define WOODS_BRANCH_XLU 0x03007DB0
#define WOODS_BRANCH_BARK 0x03007DD8
#define WOODS_BRANCH_LEAVES 0x03007E80

void Tml_DrawWoodsBranch(PlayState* play, Room* room, u32 flags) {
    RoomShapeNormal* shape = &room->roomShape->normal;
    RoomShapeDListsEntry* entries;
    u8* segment = room->segment;
    Gfx* skip;
    Gfx* mode;
    Gfx* prim;
    Gfx* end;

    if (play->sceneId != SCENE_DEEP_WOODS || room->num != WOODS_BRANCH_ROOM || shape->numEntries < 2) {
        return;
    }
    entries = (RoomShapeDListsEntry*)(segment + ((u32)shape->entries & 0xFFFFFF));
    if ((u32)entries[1].xlu != WOODS_BRANCH_XLU) {
        return;
    }

    skip = (Gfx*)(segment + (WOODS_BRANCH_BARK & 0xFFFFFF)) - 1;
    mode = (Gfx*)(segment + 0x7E38);
    prim = (Gfx*)(segment + 0x7E50);
    end = (Gfx*)(segment + (WOODS_BRANCH_LEAVES & 0xFFFFFF)) - 1;
    if ((mode->words.w0 >> 24) == G_SETOTHERMODE_L &&
        mode->words.w1 == (u32)(G_RM_FOG_SHADE_A | G_RM_AA_ZB_XLU_SURF2)) {
        gSPBranchList(skip, WOODS_BRANCH_LEAVES);
        gDPSetRenderMode(mode, G_RM_FOG_SHADE_A, G_RM_AA_ZB_OPA_SURF2);
        prim->words.w1 |= 0xFF;
        gSPEndDisplayList(end);
    }

    if ((flags & ROOM_DRAW_OPA) && (skip->words.w0 >> 24) == G_DL && skip->words.w1 == WOODS_BRANCH_LEAVES) {
        OPEN_DISPS(play->state.gfxCtx, "", 0);

        gDPPipeSync(POLY_OPA_DISP++);
        gSPDisplayList(POLY_OPA_DISP++, WOODS_BRANCH_BARK);

        CLOSE_DISPS(play->state.gfxCtx, "", 0);
    }
}
