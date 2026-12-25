#include "patches.h"
#include "input.h"

#include "fault.h"
#include "padmgr.h"
#include "libu64/pad.h"

// Read the controller when the game asks for input instead of every retrace, so it always gets the newest state.
// The retrace still handles controller status and rumble.

void PadMgr_LockPadData(PadMgr* padMgr);
void PadMgr_UnlockPadData(PadMgr* padMgr);
void PadMgr_UpdateRumble(PadMgr* padMgr);
void PadMgr_UpdateInputs(PadMgr* padMgr);

RECOMP_PATCH void PadMgr_HandleRetrace(PadMgr* padMgr) {
    OSMesgQueue* serialEventQueue = PadMgr_AcquireSerialEventQueue(padMgr);
    u32 mask = 0;
    s32 i;

    if (padMgr->retraceCallback != NULL) {
        padMgr->retraceCallback(padMgr, padMgr->retraceCallbackArg);
    }

    osContStartQuery(serialEventQueue);
    osRecvMesg(serialEventQueue, NULL, OS_MESG_BLOCK);
    osContGetQuery(padMgr->padStatus);

    PadMgr_ReleaseSerialEventQueue(padMgr, serialEventQueue);

    for (i = 0; i < MAXCONTROLLERS; i++) {
        if ((padMgr->padStatus[i].errno == 0) && (padMgr->padStatus[i].type == CONT_TYPE_NORMAL)) {
            mask |= 1 << i;
        }
    }
    padMgr->validCtrlrsMask = mask;

    if (FAULT_MSG_ID != 0) {
        PadMgr_RumbleStop(padMgr);
    } else if (padMgr->rumbleOffTimer > 0) {
        --padMgr->rumbleOffTimer;
        PadMgr_RumbleStop(padMgr);
    } else if (padMgr->rumbleOnTimer == 0) {
        PadMgr_RumbleStop(padMgr);
    } else if (!padMgr->isResetting) {
        PadMgr_UpdateRumble(padMgr);
        --padMgr->rumbleOnTimer;
    }
}

static void poll_pads(PadMgr* padMgr) {
    OSMesgQueue* serialEventQueue = PadMgr_AcquireSerialEventQueue(padMgr);

    osContStartReadData(serialEventQueue);
    osRecvMesg(serialEventQueue, NULL, OS_MESG_BLOCK);
    osContGetReadData(padMgr->pads);

    if (padMgr->isResetting) {
        bzero(padMgr->pads, sizeof(padMgr->pads));
    }

    PadMgr_UpdateInputs(padMgr);

    PadMgr_ReleaseSerialEventQueue(padMgr, serialEventQueue);
}

// only controller 1 goes to the game
RECOMP_PATCH void PadMgr_RequestPadData(PadMgr* padMgr, Input* inputs, s32 gameRequest) {
    Input* inputIn = &padMgr->inputs[0];
    Input* inputOut = &inputs[0];
    s32 buttonDiff;

    if (gameRequest) {
        poll_pads(padMgr);
    }

    PadMgr_LockPadData(padMgr);

    if (gameRequest) {
        *inputOut = *inputIn;
        inputIn->press.button = 0;
        inputIn->press.stick_x = 0;
        inputIn->press.stick_y = 0;
        inputIn->rel.button = 0;
    } else {
        inputOut->prev = inputOut->cur;
        inputOut->cur = inputIn->cur;
        buttonDiff = inputOut->prev.button ^ inputOut->cur.button;
        inputOut->press.button = inputOut->cur.button & buttonDiff;
        inputOut->rel.button = inputOut->prev.button & buttonDiff;
        PadUtils_UpdateRelXY(inputOut);
        inputOut->press.stick_x += (s8)(inputOut->cur.stick_x - inputOut->prev.stick_x);
        inputOut->press.stick_y += (s8)(inputOut->cur.stick_y - inputOut->prev.stick_y);
    }

    PadMgr_UnlockPadData(padMgr);
}
