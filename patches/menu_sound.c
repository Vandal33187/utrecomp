#include "patches.h"
#include "pause_menu.h"

#include "audio.h"

// The world goes quiet behind the pause menu and the UI's dialogs.

// The game is frozen behind a dialog, so its music has to be too, or a cutscene's song runs ahead of the cutscene.
// While muted, sequences and channels with these set stop running their scripts and their notes hold (frequency 0),
// then continue from there. Not the sfx player, the dialog's own sounds play on it.
#define FREEZE_PLAYERS 4
#define FREEZE_BEHAVIOR (MUTE_BEHAVIOR_STOP_SCRIPT | MUTE_BEHAVIOR_3)

static struct {
    u8 player[FREEZE_PLAYERS];
    SequenceChannel* channel[FREEZE_PLAYERS][SEQ_NUM_CHANNELS];
    u8 channelBehavior[FREEZE_PLAYERS][SEQ_NUM_CHANNELS];
} sFrozenMusic;

static void freeze_music(s32 freeze) {
    s32 count = MIN(gAudioCtx.audioBufferParameters.numSequencePlayers, FREEZE_PLAYERS);
    s32 i;
    s32 j;

    for (i = 0; i < count; i++) {
        SequencePlayer* player = &gAudioCtx.seqPlayers[i];

        if (i == SEQ_PLAYER_SFX) {
            continue;
        }
        if (freeze) {
            sFrozenMusic.player[i] = player->muteBehavior;
            player->muteBehavior |= FREEZE_BEHAVIOR;
        } else {
            player->muteBehavior = sFrozenMusic.player[i];
        }
        for (j = 0; j < SEQ_NUM_CHANNELS; j++) {
            SequenceChannel* channel = player->channels[j];

            if (!IS_SEQUENCE_CHANNEL_VALID(channel)) {
                continue;
            }
            if (freeze) {
                sFrozenMusic.channel[i][j] = channel;
                sFrozenMusic.channelBehavior[i][j] = channel->muteBehavior;
                channel->muteBehavior |= FREEZE_BEHAVIOR;
            } else if (sFrozenMusic.channel[i][j] == channel) {
                channel->muteBehavior = sFrozenMusic.channelBehavior[i][j];
            }
        }
    }
}

void Tml_DialogSound(void) {
    static s32 quiet = false;
    s32 want = recomp_dialog_open();

    if (want != quiet) {
        quiet = want;
        freeze_music(want);
        func_800F64E0(want);
    }
}
