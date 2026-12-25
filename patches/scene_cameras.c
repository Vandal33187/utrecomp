#include "patches.h"
#include "final_boss.h"
#include "game_hooks.h"
#include "scenes.h"

#include "bgcheck.h"
#include "camera.h"
#include "play_state.h"

// TML's scene specific changes to the normal camera, see Camera_Normal1 in camera_patches.c

// Tall grass in these scenes is a block Link walks through, up to about 50 units above the floor, and its floor has
// holes, so the camera's floor check can let it sink into the grass. While walking it stays above the grass, measured
// from the floor under Link. The free camera checks for grass under itself instead, so it can still look up.
#define TALL_GRASS_CLEARANCE 60.0f

static bool has_tall_grass(s16 sceneId) {
    return sceneId == SCENE_DEKU_SHOP || sceneId == SCENE_DEKU_GROVE || sceneId == SCENE_CLUCK_CLUCK_RANCH;
}

static f32 above_tall_grass(Camera* camera) {
    if (!has_tall_grass(camera->play->sceneId) || camera->playerGroundY == BGCHECK_Y_MIN) {
        return BGCHECK_Y_MIN;
    }
    return camera->playerGroundY + TALL_GRASS_CLEARANCE;
}

static void keep_above_tall_grass(Camera* camera, Vec3f* eye) {
    eye->y = MAX(eye->y, above_tall_grass(camera));
}

// TML gives the clearing in front of Fairy Keep the Gohma fight camera, aimed at Link's waist. With the eye kept above
// the tall grass it could only look down at the floor, even with the stick. Here it aims over his head, sits farther
// back and tilts up a bit so the tree fits in view.
#define FAIRY_KEEP_CLEARING_AT_HEIGHT 85.0f
#define FAIRY_KEEP_CLEARING_DIST_MIN 180.0f
#define FAIRY_KEEP_CLEARING_DIST_MAX 300.0f
#define FAIRY_KEEP_CLEARING_PITCH -5.0f

static void fairy_keep_clearing_view(Camera* camera, Normal1ReadOnlyData* roData, f32 playerHeight) {
    if (camera->play->sceneId != SCENE_DEKU_GROVE || camera->setting != CAM_SET_BOSS_GOHMA) {
        return;
    }
    roData->yOffset = FAIRY_KEEP_CLEARING_AT_HEIGHT - playerHeight;
    roData->distMin = FAIRY_KEEP_CLEARING_DIST_MIN;
    roData->distMax = FAIRY_KEEP_CLEARING_DIST_MAX;
    roData->pitchTarget = CAM_DEG_TO_BINANG(FAIRY_KEEP_CLEARING_PITCH);
}

void Game_CameraNormal1Params(Camera* camera, Normal1ReadOnlyData* roData, f32 playerHeight) {
    fairy_keep_clearing_view(camera, roData, playerHeight);
}

void Game_CameraNormal1Eye(Camera* camera, Vec3f* eye) {
    keep_above_tall_grass(camera, eye);
}

// the final boss fight's camera takes the stick itself
s32 Game_FreeCameraBlocked(Camera* camera) {
    return Tml_BossCameraActive(camera->play);
}
