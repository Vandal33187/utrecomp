#pragma once

#include "ultra64.h"
#include "camera.h"

struct Actor;
struct PlayState;

// TML's own content as the general patches (camera, HUD, textboxes, title scene) ask for it. Each of these is in the
// file for the content it's about.

// an actor whose vertices move on their own, so its matrix group interpolates them too
s32 Game_ActorHasAnimatedVertices(struct Actor* actor, struct PlayState* play);

// Camera_Normal1 has loaded this frame's parameters for the normal camera
void Game_CameraNormal1Params(Camera* camera, Normal1ReadOnlyData* roData, f32 playerHeight);
// and has placed its eye
void Game_CameraNormal1Eye(Camera* camera, Vec3f* eye);
// a camera of the game's own has the stick this frame, so the free camera stays out of it
s32 Game_FreeCameraBlocked(Camera* camera);
// the free camera has the stick, patches/camera_patches.c
s32 Tml_FreeCameraActive(Camera* camera);

// Message_Draw is about to draw this frame's textbox
void Game_MessageDraw(struct PlayState* play);

// the HUD's small key count in this scene, -1 where it shows none
s32 Game_HudKeys(struct PlayState* play);
// which of the HUD's own minimaps this scene gets (TmlMinimapKind in hud.h)
s32 Game_MinimapKind(struct PlayState* play);

// The front end's title scene (patches/frontend.c). The scene it runs in:
s32 Game_TitleScene(void);
// the title's save is the debug save with Link a child, set up the rest for TML's title scene
void Game_TitleSetup(void);
// once when the title scene is up, before its first frame
void Game_TitleStart(struct PlayState* play);
// each title frame before anything else updates: the camera (frame counts from 0 at the start), Link, the light
void Game_TitleUpdate(struct PlayState* play, s16 camId, u32 frame);
// the scene a file saved in this one loads into, which file select names
s32 Game_FileScene(s32 savedScene);
