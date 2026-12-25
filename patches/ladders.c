#include "patches.h"
#include "scenes.h"

#include "array_count.h"
#include "play_state.h"
#include "player.h"
#include "room.h"

// Link climbs 15 units a step, counted from the bottom of the ladder collision where grabbing it puts him. Vanilla
// ladders have a rung every 15 units from there, at the top of the texture, so his hands land on them. TML's were
// stretched to fit the mesh. Their UVs get set the vanilla way when their rooms load.
#define RUNG_SPACING 15
// texels per UV unit, the ladder textures are one rung each
#define COORD_PER_RUNG (32 * 32)

// per ladder: texture, collision bottom, top ledge, position and texture offset
typedef struct {
    s16 sceneId;
    u32 texture;
    s16 bottom;
    s16 ledge;
    s16 x;
    s16 z;
    s16 rungOffsetY;
} Ladder;

static const Ladder sLadders[] = {
    // the Sanctuary mesh ends at Y=697. Start at Y=262 so its top is exactly 29 full repeats from the origin.
    { SCENE_MONKTOWN_SANCTUARY, 0x02006A00, 263, 677, 557, 42, -1 },
    { SCENE_MONKTOWN_VALLEY, 0x0201ABB0, 13, 253, 202, 1207, 0 },
    { SCENE_DEEP_WOODS, 0x0200D0F0, -554, -335, 669, -30, 0 },
    { SCENE_DEEP_WOODS, 0x0200D0F0, -554, -335, -1588, -658, 0 },
    { SCENE_CLUCK_CLUCK_RANCH, 0x02007FD0, -486, -309, -214, 872, 0 },
};

#define VERTEX_SLOTS 32

static Vtx_t* sSlots[VERTEX_SLOTS];
static u32 sTexture;

static void align_vertex(u32 index, u32 texture, s16 rungOriginY) {
    Vtx_t* v = sSlots[(index / 2) % VERTEX_SLOTS];

    if (v != NULL && sTexture == texture) {
        v->tc[1] = (rungOriginY - v->ob[1]) * COORD_PER_RUNG / RUNG_SPACING;
    }
}

static void align_triangle(u32 indices, u32 texture, s16 rungOriginY) {
    align_vertex((indices >> 16) & 0xFF, texture, rungOriginY);
    align_vertex((indices >> 8) & 0xFF, texture, rungOriginY);
    align_vertex(indices & 0xFF, texture, rungOriginY);
}

static void align_list(u8* segment, u32 addr, u32 texture, s16 rungOriginY, s32 depth) {
    u32* gfx;

    if ((addr >> 24) != 3 || depth > 8) {
        return;
    }
    for (gfx = (u32*)(segment + (addr & 0xFFFFFF));; gfx += 2) {
        u32 op = gfx[0] >> 24;

        if (op == G_SETTIMG) {
            sTexture = gfx[1];
        } else if (op == G_VTX) {
            s32 count = (gfx[0] >> 12) & 0xFF;
            s32 first = ((gfx[0] >> 1) & 0x7F) - count;
            Vtx_t* v = (Vtx_t*)(segment + (gfx[1] & 0xFFFFFF));
            s32 i;

            for (i = 0; i < count && first + i < VERTEX_SLOTS; i++) {
                if (first + i >= 0) {
                    sSlots[first + i] = (gfx[1] >> 24) == 3 ? &v[i] : NULL;
                }
            }
        } else if (op == G_TRI1) {
            align_triangle(gfx[0], texture, rungOriginY);
        } else if (op == G_TRI2 || op == G_QUAD) {
            align_triangle(gfx[0], texture, rungOriginY);
            align_triangle(gfx[1], texture, rungOriginY);
        } else if (op == G_DL) {
            align_list(segment, gfx[1], texture, rungOriginY, depth + 1);
            if (((gfx[0] >> 16) & 0xFF) == G_DL_NOPUSH) {
                return;
            }
        } else if (op == G_ENDDL) {
            return;
        }
    }
}

// after a room's header
void Tml_AlignLadderRungs(PlayState* play) {
    Room* room = &play->roomCtx.curRoom;
    RoomShapeNormal* shape = (RoomShapeNormal*)room->roomShape;
    RoomShapeDListsEntry* entry;
    s32 i;
    s32 j;

    if (shape == NULL || room->segment == NULL || shape->base.type != ROOM_SHAPE_TYPE_NORMAL) {
        return;
    }
    for (i = 0; i < ARRAY_COUNT(sLadders); i++) {
        const Ladder* ladder = &sLadders[i];
        s16 rungOriginY;

        if (ladder->sceneId != play->sceneId) {
            continue;
        }
        rungOriginY = ladder->bottom + ladder->rungOffsetY;
        entry = (RoomShapeDListsEntry*)((u8*)room->segment + ((u32)shape->entries & 0xFFFFFF));
        for (j = 0; j < shape->numEntries; j++, entry++) {
            sTexture = 0;
            align_list(room->segment, (u32)entry->opa, ladder->texture, rungOriginY, 0);
            sTexture = 0;
            align_list(room->segment, (u32)entry->xlu, ladder->texture, rungOriginY, 0);
        }
        // a scene's ladders share a texture
        return;
    }
}

// Vanilla ledges are a whole number of steps above the bottom of their ladders, TML's mostly aren't. Mounting from
// the top doesn't snap to a step: Link climbs down from the ledge as far as he'd climb up from the bottom in two
// steps, so he'd hang between steps. Getting off at the top lifts him a fixed height from the step where the ledge
// comes in reach, so he'd land above the ledge and drop, or below it and hop up. He's moved the rest of the way over
// the animation.
#define MOUNT_FROM_TOP -4
#define LADDER_REACH 50
// child Link's climb_endBL and climb_endBR in gameplay_keep, and how far they lift him
#define CLIMB_OFF_LEFT 0x040023D0
#define CLIMB_OFF_RIGHT 0x040023D8
#define CLIMB_OFF_RISE 46.92f
// finish before the end, where getting off can be cut short
#define CLIMB_OFF_DONE 0.8f

static struct {
    bool active;
    u32 frame;
    f32 total;
    f32 moved;
} sNudge;

static const Ladder* ladder_at(Player* this, PlayState* play) {
    s32 i;

    for (i = 0; i < ARRAY_COUNT(sLadders); i++) {
        s32 dx = (s32)this->actor.world.pos.x - sLadders[i].x;
        s32 dz = (s32)this->actor.world.pos.z - sLadders[i].z;

        if (sLadders[i].sceneId == play->sceneId && dx * dx + dz * dz < LADDER_REACH * LADDER_REACH) {
            return &sLadders[i];
        }
    }
    return NULL;
}

static bool nudge_continues(PlayState* play) {
    bool continues = sNudge.active && sNudge.frame + 1 == play->state.frames;

    sNudge.active = false;
    return continues;
}

// moves Link to the given fraction of the offset, continuing from where last frame left off
static void nudge(Player* this, PlayState* play, f32 progress, bool more) {
    if (progress > 1.0f) {
        progress = 1.0f;
    }
    this->actor.world.pos.y += sNudge.total * progress - sNudge.moved;
    sNudge.moved = sNudge.total * progress;
    sNudge.active = more;
    sNudge.frame = play->state.frames;
}

// start of Player_Action_8084BF1C, climbing
void Tml_NudgeLadderMount(Player* this, PlayState* play) {
    bool mounting = this->av2.actionVar2 == MOUNT_FROM_TOP;
    bool continuing = nudge_continues(play);
    const Ladder* ladder;
    f32 above;

    if (!mounting && !continuing) {
        return;
    }
    ladder = ladder_at(this, play);
    if (ladder == NULL) {
        return;
    }
    if (!continuing) {
        above = ladder->ledge - ladder->bottom;
        above -= (s32)(above / RUNG_SPACING) * RUNG_SPACING;
        sNudge.total = above > RUNG_SPACING / 2.0f ? RUNG_SPACING - above : -above;
        sNudge.moved = 0.0f;
    }
    // the rest goes in once the mount finishes
    nudge(this, play, mounting ? this->skelAnime.curFrame / this->skelAnime.endFrame : 1.0f, mounting);
}

// start of Player_Action_8084C5F8, getting off a ladder
void Tml_NudgeLadderDismount(Player* this, PlayState* play) {
    bool continuing = nudge_continues(play);
    u32 anim = (u32)this->skelAnime.animation;
    const Ladder* ladder;

    if (anim != CLIMB_OFF_LEFT && anim != CLIMB_OFF_RIGHT) {
        return;
    }
    ladder = ladder_at(this, play);
    if (ladder == NULL) {
        return;
    }
    if (!continuing) {
        sNudge.total = ladder->ledge - (this->actor.world.pos.y + CLIMB_OFF_RISE);
        sNudge.moved = 0.0f;
    }
    nudge(this, play, this->skelAnime.curFrame / (this->skelAnime.endFrame * CLIMB_OFF_DONE), true);
}
