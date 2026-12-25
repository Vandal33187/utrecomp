#include <atomic>
#include <chrono>
#include <thread>

#include "gfx.h"
#include "ultramodern/ultra64.h"

// Keeps the game in step with the renderer at the two points where running ahead of it breaks things.
//
// After each frame is submitted, the game waits until the renderer has taken that frame's display list (the
// scheduler's task done message) before starting the next update. Graph_TaskSet00 waits on the same message at the
// start of the next frame anyway, but by then the game has already read its input. Waiting here reads input as late as
// possible. It doesn't wait for the frame to be drawn or presented, RT64 draws on its own threads.
//
// When the game switches states (title to file select, say) it frees the old state right after submitting its last
// frame. On hardware the RDP is long done by then, but here the renderer can still be reading that frame's textures
// while the next state loads over them, which shows as a frame or two of garbage. So the last frame of a state is
// waited on before the state is freed.

namespace {
    // GraphicsContext.queue, where the scheduler reports a finished frame
    constexpr uint32_t gfx_queue = 0x5C;
    constexpr uint32_t gfx_done_count = gfx_queue + 0x8;

    uint32_t gfx_ctx = 0;
    std::atomic_bool frame_pending = false;

    void wait_until_frame_taken(uint8_t* rdram) {
        if (gfx_ctx == 0) {
            return;
        }

        // put the done message back, Graph_TaskSet00 waits on it at the start of the next frame
        osRecvMesg(rdram, gfx_ctx + gfx_queue, NULLPTR, OS_MESG_BLOCK);
        osSendMesg(rdram, gfx_ctx + gfx_queue, NULLPTR, OS_MESG_NOBLOCK);
    }
} // namespace

// start of Graph_TaskSet00
extern "C" void tml_gfx_task_begin(uint8_t* rdram, uint32_t gfx_ctx_addr) {
    (void)rdram;
    gfx_ctx = gfx_ctx_addr;
}

// end of Graph_TaskSet00, a frame was just sent to the scheduler
extern "C" void tml_gfx_task_sent(uint8_t* rdram) {
    frame_pending = true;
    wait_until_frame_taken(rdram);
}

// right before GameState_Destroy
extern "C" void tml_wait_for_last_frame(uint8_t* rdram) {
    if (!frame_pending.exchange(false) || gfx_ctx == 0) {
        return;
    }

    // don't consume the message, Graph_TaskSet00 still waits on it next frame
    auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (static_cast<int32_t>(tml::word(rdram, gfx_ctx + gfx_done_count)) <= 0 &&
           std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
