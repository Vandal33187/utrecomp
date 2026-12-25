#include "ui_launcher_view.h"

// The title scene's camera for effects the UI draws into it. The game sends its view and projection every frame
// (patches/frontend.c), and the UI eases between the last two so the effects move at the display rate instead of the
// game's.

namespace {
    using clock = std::chrono::steady_clock;

    struct {
        std::mutex mutex;
        launcher_view::TitleView prev;
        launcher_view::TitleView next;
        clock::time_point prev_time{};
        clock::time_point next_time{};
        int count = 0;
    } incoming;
} // namespace

void recompui::set_title_view(const float* matrix) {
    std::lock_guard lock{ incoming.mutex };
    incoming.prev = incoming.next;
    incoming.prev_time = incoming.next_time;
    std::copy(matrix, matrix + 16, incoming.next.m);
    incoming.next_time = clock::now();
    incoming.count++;
}

namespace launcher_view {
    // a frame behind so there's always a next one
    bool title_view(TitleView& out) {
        std::lock_guard lock{ incoming.mutex };
        if (incoming.count == 0 || clock::now() - incoming.next_time > std::chrono::milliseconds(250)) {
            return false;
        }
        if (incoming.count == 1) {
            out = incoming.next;
            return true;
        }
        float span = std::chrono::duration<float>(incoming.next_time - incoming.prev_time).count();
        float since = std::chrono::duration<float>(clock::now() - incoming.next_time).count();
        float t = span > 0.0f ? std::clamp(since / span, 0.0f, 1.0f) : 1.0f;
        for (int i = 0; i < 16; i++) {
            out.m[i] = incoming.prev.m[i] + (incoming.next.m[i] - incoming.prev.m[i]) * t;
        }
        return true;
    }
} // namespace launcher_view
