#include "patches.h"

#include "actor.h"
#include "play_state.h"
#include "save.h"
#include "scenes.h"
#include "skybox.h"

// Deku Road through these entrances is TML's Epona race
#define RACE_ENTRANCE_FIRST 0x138
#define RACE_ENTRANCE_LAST 0x13B

static bool left_out(PlayState* play, s16 id) {
    if (id == ACTOR_OBJ_SYOKUDAI) {
        return true;
    }
    // Skull Kid, his ocarina game and the Deku Scrubs stay out of the race's way
    return play->sceneId == SCENE_DEKU_ROAD && gSaveContext.save.entranceIndex >= RACE_ENTRANCE_FIRST &&
           gSaveContext.save.entranceIndex <= RACE_ENTRANCE_LAST && (id == ACTOR_EN_SKJ || id == ACTOR_EN_HINTNUTS);
}

// Decorative torches in Deku Road and Kokiri Forest, and some Deku Road actors during the race, are removed from the
// room's actor list right after the room header sets it up.
void Tml_FilterRoomActors(PlayState* play) {
    s32 kept = 0;
    s32 i;

    if (play->sceneId != SCENE_DEKU_ROAD && play->sceneId != SCENE_KOKIRI_FOREST) {
        return;
    }
    for (i = 0; i < play->numActorEntries; i++) {
        if (!left_out(play, play->actorEntryList[i].id)) {
            play->actorEntryList[kept++] = play->actorEntryList[i];
        }
    }
    play->numActorEntries = kept;
}

// Deku Road uses the overcast sky, which Environment_Update leaves stationary.
void Tml_RotateDekuRoadSky(PlayState* play) {
    if (play->sceneId == SCENE_DEKU_ROAD && play->skyboxId == SKYBOX_OVERCAST_SUNSET && !IS_PAUSED(&play->pauseCtx)) {
        play->skyboxCtx.rot.y -= 0.001f;
    }
}
