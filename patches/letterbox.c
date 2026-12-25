#include "patches.h"
#include "patch_helpers.h"

#include "gfx.h"
#include "letterbox.h"
#include "play_state.h"
#include "regs.h"
#include "view.h"

// The letterbox bars are normally a scissor. Leave the scissor at full size and let the UI draw the bars
// (src/ui/ui_letterbox.cpp) at the display framerate, sized for its aspect ratio.

DECLARE_FUNC(void, recomp_set_letterbox, s32 size);

extern s32 sLetterboxSize;

static u32 sLetterboxFrame = 0xFFFFFFFF;
static s32 sSetupFrameLetterbox = false;

RECOMP_PATCH void View_ApplyLetterbox(View* view) {
    GraphicsContext* gfxCtx = view->gfxCtx;

    // Gfx_SetupFrame doesn't always ask
    sSetupFrameLetterbox = false;

    // once per frame, the first view applied is the main one
    if ((sLetterboxFrame != gfxCtx->gfxPoolIdx) && (R_PAUSE_BG_PRERENDER_STATE != PAUSE_BG_PRERENDER_PROCESS)) {
        sLetterboxFrame = gfxCtx->gfxPoolIdx;
        recomp_set_letterbox(sLetterboxSize);
    }

    OPEN_DISPS(gfxCtx, "", 0);

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetScissor(POLY_OPA_DISP++, G_SC_NON_INTERLACE, view->viewport.leftX, view->viewport.topY, view->viewport.rightX,
                  view->viewport.bottomY);
    gDPPipeSync(POLY_XLU_DISP++);
    gDPSetScissor(POLY_XLU_DISP++, G_SC_NON_INTERLACE, view->viewport.leftX, view->viewport.topY, view->viewport.rightX,
                  view->viewport.bottomY);

    CLOSE_DISPS(gfxCtx, "", 0);
}

// Called at the start of Gfx_SetupFrame, which skips clearing the letterboxed rows and fills them black itself at
// the game's framerate. Its one Letterbox_GetSize call gets 0, so it clears the whole screen and leaves the bars to
// the UI.
void Tml_SetupFrameBegin(void) {
    sSetupFrameLetterbox = true;
}

RECOMP_PATCH u32 Letterbox_GetSize(void) {
    if (sSetupFrameLetterbox) {
        sSetupFrameLetterbox = false;
        return 0;
    }
    return sLetterboxSize;
}
