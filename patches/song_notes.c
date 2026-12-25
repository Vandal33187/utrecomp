#include "patches.h"
#include "scenes.h"
#include "patch_helpers.h"

#include "play_state.h"
#include "room.h"

// The house in Kokiri Forest with Saria's Song painted on its wall shows the song as C buttons: three small 16x16
// textures, one per note, tinted yellow by the wall's vertex colors. They show the player's bound C buttons instead,
// using the UI's button images for whichever device was used last. They're drawn by src/game/song_notes.cpp, larger
// than TML's so a key is readable, and redrawn when the controls change. Each note's material gets the new texture
// and size, its tile scaled to match so the wall's UVs still cover it, and a combiner that shows it untinted.

#define SONG_NOTE_SIZE 64
#define SONG_NOTE_BYTES (SONG_NOTE_SIZE * SONG_NOTE_SIZE)

// note materials in the room file (C left, C down, C right), and what TML has at the start of each
static const u32 sNoteMaterials[3] = { 0x4798, 0x4848, 0x48F8 };
static const u32 sNoteTextures[3] = { 0x02002C00, 0x02002D00, 0x02002E00 };
#define SETTIMG_W0 0xFD700000
#define LOADBLOCK_W0 0xF3000000
#define TILE_W0 0xF5680400
#define TILESIZE_W0 0xF2000000
#define COMBINE_W0 0xFC127E03
#define COMBINE_W1 0xFFFFF3F8

// texture as is, its color and alpha
static Gfx sUntinted = gsDPSetCombineLERP(0, 0, 0, TEXEL0, 0, 0, 0, TEXEL0, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED);

DECLARE_FUNC(s32, recomp_update_song_notes, u8* buffers, u32* current);

// two sets, drawing into the one not shown so a half drawn image never shows
static u8 sNotes[2][3][SONG_NOTE_BYTES] __attribute__((aligned(8)));
static u32 sCurrent;

// start of Room_DrawNormal
void Tml_SongNotes(PlayState* play, Room* room) {
    s32 i;

    if (play->sceneId != SCENE_SARIAS_SONG_HINT) {
        return;
    }
    recomp_update_song_notes(&sNotes[0][0][0], &sCurrent);

    for (i = 0; i < 3; i++) {
        Gfx* material = (Gfx*)((u8*)room->segment + sNoteMaterials[i]);
        u32 texture = (u32)sNotes[sCurrent][i];

        // TML's material, the first time the room draws: the texture becomes 64x64 IA8, the tile scales the wall's UVs by 4
        // to cover it and it isn't tinted
        if (material[0].words.w0 == SETTIMG_W0 && material[0].words.w1 == sNoteTextures[i] &&
            material[3].words.w0 == LOADBLOCK_W0 && material[5].words.w0 == TILE_W0 &&
            material[6].words.w0 == TILESIZE_W0 && material[7].words.w0 == COMBINE_W0 &&
            material[7].words.w1 == COMBINE_W1) {
            material[3].words.w1 = (G_TX_LOADTILE << 24) | ((SONG_NOTE_BYTES / 2 - 1) << 12) |
                                   CALC_DXT(SONG_NOTE_SIZE / 2, G_IM_SIZ_16b_BYTES);
            material[5].words.w0 = 0xF5680000 | (((SONG_NOTE_SIZE + 7) / 8) << 9);
            material[5].words.w1 = (G_TX_CLAMP << 18) | (6 << 14) | (14 << 10) | (G_TX_CLAMP << 8) | (6 << 4) | 14;
            material[6].words.w1 =
                ((SONG_NOTE_SIZE - 1) << (12 + G_TEXTURE_IMAGE_FRAC)) | ((SONG_NOTE_SIZE - 1) << G_TEXTURE_IMAGE_FRAC);
            material[7].words.w0 = sUntinted.words.w0;
            material[7].words.w1 = sUntinted.words.w1;
        }
        // after that it's ours, pointed at whichever set is shown
        if (material[0].words.w0 == SETTIMG_W0 && material[0].words.w1 != texture &&
            material[3].words.w0 == LOADBLOCK_W0 && material[6].words.w0 == TILESIZE_W0 &&
            material[6].words.w1 != 0x0003C03C) {
            material[0].words.w1 = texture;
        }
    }
}
