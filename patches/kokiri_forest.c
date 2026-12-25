#include "patches.h"
#include "scenes.h"

#include "array_count.h"
#include "gfx.h"
#include "play_state.h"
#include "room.h"

// The fence by Kokiri Forest's pond reuses the UVs of the longer fence up the hill, so its posts are closer together
// than on any other fence. Its rail is mapped at 1.5 units per texel, about the others' average, with a post halfway
// along so both ends stop the same distance past their last post.
#define POND_FENCE 0x7E48

static const s16 sPondFenceS[] = { -4949, -1040, -4949, -1040, 1909, 1909 };

// after a room's header
void Tml_FixKokiriForestMesh(PlayState* play) {
    Room* room = &play->roomCtx.curRoom;
    Vtx* fence;
    s32 i;

    if (play->sceneId != SCENE_KOKIRI_FOREST || room->segment == NULL) {
        return;
    }
    fence = (Vtx*)((u8*)room->segment + POND_FENCE);
    if (fence[0].v.ob[0] != 922 || fence[0].v.ob[2] != -349 || fence[4].v.ob[0] != 1223 || fence[4].v.ob[2] != -357) {
        return;
    }
    for (i = 0; i < ARRAY_COUNT(sPondFenceS); i++) {
        fence[i].v.tc[0] = sPondFenceS[i];
    }
}
