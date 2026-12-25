#include "patches.h"
#include "patch_helpers.h"

#include "gfx.h"
#include "irqmgr.h"
#include "regs.h"

// Widescreen draws more actors and interpolation adds commands to their display lists, so in a busy view the
// commands could run into the matrices and vertices filling the arena from the other end. The two pools are moved to
// the patch's extra RDRAM. The work lists, framebuffers and the pool magic Graph_Update checks stay where they were.
#define OPA_BYTES sizeof(((GfxPool*)0)->polyOpaBuffer)
#define XLU_BYTES sizeof(((GfxPool*)0)->polyXluBuffer)
#define OVERLAY_BYTES sizeof(((GfxPool*)0)->overlayBuffer)

typedef struct {
    Gfx opa[4 * OPA_BYTES / sizeof(Gfx)];
    Gfx xlu[4 * XLU_BYTES / sizeof(Gfx)];
    Gfx overlay[4 * OVERLAY_BYTES / sizeof(Gfx)];
} FrameBuffers;

static ALIGNED(16) FrameBuffers sBuffers[2];
extern volatile u32 sIrqMgrRetraceCount;
static u32 sFrameStartRetrace;

void Tml_InitGfxBuffers(GraphicsContext* gfxCtx) {
    FrameBuffers* buffers = &sBuffers[gfxCtx->gfxPoolIdx & 1];

    sFrameStartRetrace = sIrqMgrRetraceCount;
    THGA_Init(&gfxCtx->polyOpa, buffers->opa, sizeof(buffers->opa));
    THGA_Init(&gfxCtx->polyXlu, buffers->xlu, sizeof(buffers->xlu));
    THGA_Init(&gfxCtx->overlay, buffers->overlay, sizeof(buffers->overlay));
    gfxCtx->polyOpaBuffer = buffers->opa;
    gfxCtx->polyXluBuffer = buffers->xlu;
    gfxCtx->overlayBuffer = buffers->overlay;
    gEXEnable(gfxCtx->polyOpa.p++);
}

// A rejected task never reaches the scheduler that normally paces the game. Link, the camera and
// audio have already advanced once. Let that update take its usual number of video retraces before
// the next one, even if several consecutive display lists are rejected in the same view.
void Tml_WaitForDroppedFrame(void) {
    IrqMgrClient client;
    OSMesgQueue queue;
    OSMesg slot;
    OSScMsg* msg;
    u32 retraces = MAX(1, R_UPDATE_RATE);

    if (sIrqMgrRetraceCount - sFrameStartRetrace < retraces) {
        osCreateMesgQueue(&queue, &slot, 1);
        IrqMgr_AddClient(&gIrqMgr, &client, &queue);
        while (sIrqMgrRetraceCount - sFrameStartRetrace < retraces) {
            osRecvMesg(&queue, (OSMesg*)&msg, OS_MESG_BLOCK);
            if (msg->type != OS_SC_RETRACE_MSG) {
                break;
            }
        }
        IrqMgr_RemoveClient(&gIrqMgr, &client);
    }
}
