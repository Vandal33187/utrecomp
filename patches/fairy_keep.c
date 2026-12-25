#include "actor.h"
#include "final_boss.h"
#include "gfx.h"
#include "play_state.h"
#include "room.h"
#include "scenes.h"

#define FAIRY_KEEP_FOUR_WAY_ROOM 6
#define FAIRY_KEEP_HOURGLASS_HALL 7

// the four Skulltulas stay over their spawn points as they drop, sway and bounce
void Tml_AnchorFairyKeepSkulltula(Actor* actor, PlayState* play) {
    if (play->sceneId == SCENE_HOLLOW_ROOT_KEEP && actor->room == FAIRY_KEEP_FOUR_WAY_ROOM) {
        actor->world.pos.x = actor->home.pos.x;
        actor->world.pos.z = actor->home.pos.z;
    }
}

// After a sword hit's sway. Pinned in place, the swing's roll only tilts them, so they stay upright.
void Tml_SteadyFairyKeepSkulltula(Actor* actor, PlayState* play) {
    if (play->sceneId == SCENE_HOLLOW_ROOT_KEEP && actor->room == FAIRY_KEEP_FOUR_WAY_ROOM) {
        actor->world.pos.x = actor->home.pos.x;
        actor->world.pos.z = actor->home.pos.z;
        actor->shape.rot.z = 0;
    }
}

// The log hallway into the hourglass room was left mostly in plain gray vertex colors, while the dungeon's other log
// tunnels are painted warm brown. Its gray vertices get the warmth of its painted ones at the same brightness.
static void warm_vertex(Vtx_t* v) {
    static const f32 sWarmth[3] = { 1.22f, 0.97f, 0.80f };
    s32 c;

    if (v->cn[0] == 0 || v->cn[0] != v->cn[1] || v->cn[1] != v->cn[2]) {
        return;
    }
    for (c = 0; c < 3; c++) {
        f32 x = v->cn[c] * sWarmth[c];
        v->cn[c] = x > 255.0f ? 255 : (u8)x;
    }
}

static void warm_list(u8* segment, u32 addr, s32 depth) {
    u32* gfx;

    if ((addr >> 24) != 3 || depth > 8) {
        return;
    }
    for (gfx = (u32*)(segment + (addr & 0xFFFFFF));; gfx += 2) {
        u32 op = gfx[0] >> 24;

        if (op == G_VTX && (gfx[1] >> 24) == 3) {
            s32 count = (gfx[0] >> 12) & 0xFF;
            Vtx_t* v = (Vtx_t*)(segment + (gfx[1] & 0xFFFFFF));
            s32 i;

            for (i = 0; i < count; i++) {
                warm_vertex(&v[i]);
            }
        } else if (op == G_DL) {
            warm_list(segment, gfx[1], depth + 1);
            if (((gfx[0] >> 16) & 0xFF) == G_DL_NOPUSH) {
                return;
            }
        } else if (op == G_ENDDL) {
            return;
        }
    }
}

// after a room's header. A vertex loaded twice is only warmed once since it isn't gray anymore.
void Tml_WarmFairyKeepHallway(PlayState* play) {
    Room* room = &play->roomCtx.curRoom;
    RoomShapeNormal* shape = (RoomShapeNormal*)room->roomShape;
    RoomShapeDListsEntry* entry;
    s32 i;

    if (play->sceneId != SCENE_HOLLOW_ROOT_KEEP || room->num != FAIRY_KEEP_HOURGLASS_HALL || shape == NULL ||
        room->segment == NULL || shape->base.type != ROOM_SHAPE_TYPE_NORMAL) {
        return;
    }
    entry = (RoomShapeDListsEntry*)((u8*)room->segment + ((u32)shape->entries & 0xFFFFFF));
    for (i = 0; i < shape->numEntries; i++, entry++) {
        warm_list(room->segment, (u32)entry->opa, 0);
        warm_list(room->segment, (u32)entry->xlu, 0);
    }
}

// The two torches in basement room 20 are the golden kind, every other torch in the dungeon is wooden. Both are
// always lit, so only the model and the stand's hit sound change. After a room's header.
void Tml_PlainFairyKeepTorches(PlayState* play) {
    s32 i;

    if (play->sceneId != SCENE_HOLLOW_ROOT_KEEP) {
        return;
    }
    for (i = 0; i < play->numActorEntries; i++) {
        ActorEntry* entry = &play->actorEntryList[i];

        if (entry->id == ACTOR_OBJ_SYOKUDAI && (entry->params & 0xF000) == 0) {
            entry->params |= 0x2000;
        }
    }
}

// TML's giant elevator (actor 0x87) keeps going to its far end once Link steps on it, even when he steps right back
// off. Stepping on and off at the doorway sent it up empty, and with the shaft open below he could drop past the
// hourglass puzzle, which is meant to be the only way to be at the doorway once it's gone. Now when he leaves it
// mid trip by himself it heads back to where it started. Leaving by the hourglass keeps it going. Called at the start
// of its update.
#define ELEVATOR_STATE(actor) (*(s32*)((u8*)(actor) + 0x16C)) // 1 rising, -1 lowering, 2 arrived, 0 idle

static Actor* sElevatorRewound = NULL;
static Actor* sElevatorReturning = NULL;

void Tml_KeepElevatorHonest(Actor* actor, PlayState* play) {
    s32 state = ELEVATOR_STATE(actor);

    if (state != 1 && state != -1) {
        if (sElevatorRewound == actor) {
            sElevatorRewound = NULL;
        }
        if (sElevatorReturning == actor) {
            sElevatorReturning = NULL;
        }
        return;
    }
    if (Tml_HourglassCastState() != HOURGLASS_IDLE) {
        sElevatorRewound = actor;
        return;
    }
    if (sElevatorRewound == actor || sElevatorReturning == actor) {
        return;
    }
    if (!(((DynaPolyActor*)actor)->interactFlags & DYNA_INTERACT_PLAYER_ON_TOP)) {
        ELEVATOR_STATE(actor) = -state;
        sElevatorReturning = actor;
    }
}
