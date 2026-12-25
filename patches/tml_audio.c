#include "patches.h"
#include "sound.h"

#include "audio.h"
#include "save.h"
#include "sequence.h"
#include "sfx.h"
#include "z_lib.h"

// TML's own sound bank and cue fixes, hooked in tml.toml

// Soundfont 0's ocarina error instrument uses the original samples but points both at a shared, incompatible ADPCM
// book and length. The right book is still in the font at 0x2190.
void Tml_FixOcarinaError(u8* font) {
    static AdpcmLoop sNormalLoop = { .header.end = 0x3F00 };
    static AdpcmLoop sHighLoop = { .header.end = 0x2AC0 };
    Sample* normal = (Sample*)(font + 0x20A0);
    Sample* high = (Sample*)(font + 0x20B0);
    AdpcmBook* book = (AdpcmBook*)(font + 0x2190);

    normal->book = high->book = book;
    normal->loop = &sNormalLoop;
    high->loop = &sHighLoop;
}

static s32 sHoleOutCuePlaying = false;

// The Deep Woods grotto exit. TML leaves this cue out there so the music continues, but the cue's extra layers loop
// until the audio heap is reset, and the game only resets it on the next scene if the music was stopped.
void Tml_PlayHoleOutCue(void) {
    Sfx_PlaySfxCentered2(NA_SE_OC_SECRET_HOLE_OUT);
    sHoleOutCuePlaying = true;
}

void Audio_ResetSfxChannelState(void);

// On the next scene's sound settings, with the old game state's sfx already stopped. Restarting the sfx player clears
// the layers the stop left behind. A heap reset there clears them anyway. The restart sets every channel back to the
// sequence's defaults, so the volumes and filters the game last sent are forgotten too, the way the game restarts it
// after a heap reset. Without that, Link's voice stayed quiet until the next music change.
void Tml_EndHoleOutCue(void) {
    if (sHoleOutCuePlaying) {
        sHoleOutCuePlaying = false;
        if (gSaveContext.seqId != (u8)NA_BGM_DISABLED) {
            Audio_ResetSfxChannelState();
            Audio_StartSequence(SEQ_PLAYER_SFX, 0, 0x70, 1);
        }
    }
}
