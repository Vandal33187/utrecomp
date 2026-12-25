#include "patches.h"

#include "play_state.h"
#include "scenes.h"

void Tml_MoveSanctuaryFlame(PlayState* play) {
    if (play->sceneId != SCENE_MONKTOWN_SANCTUARY) {
        return;
    }

    // The candle meshes are part of the rooms. Move only the flame to the upstairs table.
    if (play->roomCtx.curRoom.num == 2) {
        Actor_Spawn(&play->actorCtx, play, ACTOR_EN_LIGHT, 742.0f, 735.0f, 43.0f, 0, 0, 0, 0x83F0);
    } else if (play->roomCtx.curRoom.num == 0 && play->numActorEntries != 0) {
        ActorEntry* last = &play->actorEntryList[play->numActorEntries - 1];
        if (last->id == ACTOR_EN_LIGHT && last->pos.x == 587 && last->pos.y == 309 && last->pos.z == -160) {
            play->numActorEntries--;
        }
    }
}

// At the exit the ray texture is fully opaque white, tinted by the same vertex color as the backdrop.
// Draw the three backdrop triangles with that color directly, after the neighboring relief's last triangle.
static Gfx sExitLightBackdrop[] = {
    gsDPPipeSync(),
    gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE),
    gsDPSetRenderMode(G_RM_PASS, G_RM_AA_ZB_OPA_SURF2),
    gsSP1Triangle(8, 9, 10, 0),
    gsSP2Triangles(8, 10, 11, 0, 10, 9, 12, 0),
    gsSPEndDisplayList(),
};

void Tml_MonktownExitLight(PlayState* play, Room* room) {
    Gfx* faces;

    if (play->sceneId != SCENE_MONKTOWN_SANCTUARY || room->num != 2 || room->segment == NULL) {
        return;
    }
    // Room 2's opaque list at 0x1D18 loads the relief and the exit backdrop in the same vertex batch.
    faces = (Gfx*)((u8*)room->segment + 0x1F38);
    if (faces[0].words.w0 == 0x060E0004 && faces[0].words.w1 == 0x00101214 && faces[1].words.w0 == 0x06101416 &&
        faces[1].words.w1 == 0x00141218) {
        gSP1Triangle(&faces[0], 7, 0, 2, 0);
        gSPDisplayList(&faces[1], OS_K0_TO_PHYSICAL(sExitLightBackdrop));
    }
}
