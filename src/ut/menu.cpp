#include "menu.h"

#include <atomic>
#include <mutex>

#include <SDL.h>

#include "recomp_ui.h"

#include "ap.h"

namespace {
std::atomic_bool open = false, launcher = false, pointer = true, typing = false;

std::mutex mutex;
std::deque<std::string> history;
int history_number = 0;
} // namespace

bool ut::menu_open() { return open || launcher; }
bool ut::menu_pointer() { return pointer; }
bool ut::launcher_open() { return launcher; }
void ut::set_launcher(bool on) { launcher = on; }

void ut::set_menu_state(bool now_open, bool now_pointer) {
    open = now_open;
    pointer = now_pointer;
}

void ut::set_menu_typing(bool now) { typing = now; }

bool ut::menu_event(const SDL_Event* event) {
    switch (event->type) {
        case SDL_KEYDOWN: case SDL_KEYUP: {
            SDL_Scancode key = event->key.keysym.scancode;
            // these are for the window, whatever is open
            if (key >= SDL_SCANCODE_F9 && key <= SDL_SCANCODE_F11) return false;
            if (key == SDL_SCANCODE_RETURN && (event->key.keysym.mod & KMOD_ALT)) return false;
            recompui::queue_event(*event);
            if (key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_F8) return true;
            if ((key == SDL_SCANCODE_MINUS || key == SDL_SCANCODE_EQUALS) && !typing) return false;
            return menu_open();
        }
        case SDL_TEXTINPUT: case SDL_MOUSEMOTION: case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: case SDL_MOUSEWHEEL:
            if (!menu_open()) return false;
            recompui::queue_event(*event);
            return true;
        case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP: case SDL_CONTROLLERAXISMOTION:
            recompui::queue_event(*event);
            return menu_open();
        default: return false;
    }
}

std::deque<std::string> ut::message_history(int* number) {
    std::lock_guard lock{ mutex };
    *number = history_number;
    return history;
}

void ap::notify(const std::string& text, bool keep) {
    recompui::show_toast(text);
    if (!keep) return;
    std::lock_guard lock{ mutex };
    history.push_front(text);
    if (history.size() > 100) history.pop_back();
    history_number++;
}
