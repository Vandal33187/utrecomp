#include "patches.h"
#include "input.h"

#include "save.h"

// Settings that replace the game's own options. The N64 file select set these, and the launcher replaced it. Called
// at the start of every Play_Update.
void Tml_ApplyOptions(void) {
    // Switch is 0 and Hold is 1, same as the game
    gSaveContext.zTargetSetting = recomp_get_targeting_mode();
}
