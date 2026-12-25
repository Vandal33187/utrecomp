#include "patches.h"
#include "ui_sound.h"

#include "audio.h"
#include "sfx.h"

void Tml_PlayUiSounds(void) {
    s32 sfxId;
    s32 i;

    // a few at most, the queue is short
    for (i = 0; i < 8; i++) {
        sfxId = recomp_get_ui_sound();
        if (sfxId == 0) {
            break;
        }
        SFX_PLAY_CENTERED((u16)sfxId);
    }
}
