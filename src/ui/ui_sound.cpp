#include <deque>
#include <mutex>

#include "recomp_settings.h"
#include "ui_sound.h"

namespace {
    // the game's own pause menu sounds, from systembank
    constexpr uint32_t sfx_cursor = 0x4809;
    constexpr uint32_t sfx_decide = 0x4808;
    constexpr uint32_t sfx_close = 0x480A;
    constexpr uint32_t sfx_error = 0x4806;
    constexpr uint32_t sfx_decide_small = 0x483A;
    constexpr uint32_t sfx_scroll_left = 0x4825;
    constexpr uint32_t sfx_scroll_right = 0x4826;

    constexpr size_t max_queued = 8;

    struct {
        std::mutex mutex;
        std::deque<uint32_t> queue;
    } sounds;

    uint32_t game_sound(recompui::UiSound sound) {
        switch (sound) {
            case recompui::UiSound::Move: return sfx_cursor;
            case recompui::UiSound::Accept: return sfx_decide;
            case recompui::UiSound::Back: return sfx_close;
            case recompui::UiSound::Page: return sfx_decide_small;
            case recompui::UiSound::Error: return sfx_error;
            case recompui::UiSound::ScrollLeft: return sfx_scroll_left;
            case recompui::UiSound::ScrollRight: return sfx_scroll_right;
        }
        return 0;
    }
} // namespace

void recompui::play_ui_sound(UiSound sound) {
    uint32_t id = game_sound(sound);
    if (id == 0) {
        return;
    }
    std::lock_guard lock{ sounds.mutex };
    if (sounds.queue.size() < max_queued) {
        sounds.queue.push_back(id);
    }
}

uint32_t recompui::next_ui_sound() {
    std::lock_guard lock{ sounds.mutex };
    if (sounds.queue.empty()) {
        return 0;
    }
    uint32_t id = sounds.queue.front();
    sounds.queue.pop_front();
    return id;
}
