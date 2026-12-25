#include <chrono>
#include <cmath>

#include "RmlUi/Core.h"
#include "RmlUi_Platform_SDL.h"
#include "ultramodern/ultramodern.hpp"

#include "recomp_input.h"
#include "recomp_settings.h"
#include "recomp_ui.h"
#include "ui_components.h"
#include "ui_input.h"
#include "ui_menu_input.h"

// UI input. The components that read keyboard and controller get each event front to back until one uses it (see
// ui_menu_input.h for what the controls mean in a menu), RmlUi gets the mouse and keys for the documents in front, and
// this tracks whether the mouse or a controller was used last.

// TODO make this not be global
extern SDL_Window* window;

namespace {
    // the UI is laid out in pixels but SDL reports mouse positions in points, which differ on hidpi screens
    static SDL_Event scale_mouse_event(const SDL_Event& event) {
        int points_w, points_h, pixels_w, pixels_h;
        SDL_GetWindowSize(window, &points_w, &points_h);
        SDL_GetWindowSizeInPixels(window, &pixels_w, &pixels_h);
        if (points_w <= 0 || points_h <= 0 || (points_w == pixels_w && points_h == pixels_h)) {
            return event;
        }

        float scale_x = (float)pixels_w / points_w;
        float scale_y = (float)pixels_h / points_h;
        SDL_Event scaled = event;
        switch (event.type) {
            case SDL_MOUSEMOTION:
                scaled.motion.x = (int)(event.motion.x * scale_x);
                scaled.motion.y = (int)(event.motion.y * scale_y);
                scaled.motion.xrel = (int)(event.motion.xrel * scale_x);
                scaled.motion.yrel = (int)(event.motion.yrel * scale_y);
                break;
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
                scaled.button.x = (int)(event.button.x * scale_x);
                scaled.button.y = (int)(event.button.y * scale_y);
                break;
        }
        return scaled;
    }
} // namespace

recompui::InputFrame recompui::process_ui_events(const InputTarget& target) {
    InputFrame frame;
    SDL_Event cur_event{};

    bool mouse_moved = false;
    bool mouse_clicked = false;
    bool non_mouse_interacted = false;
    bool cont_interacted = false;
    bool kb_interacted = false;

    bool config_was_open = recompui::settings_open();

    while (recompui::try_deque_event(cur_event)) {
        bool context_capturing_input = recompui::is_capturing_input();
        bool context_capturing_mouse = recompui::is_capturing_mouse();
        bool used = false;

        if (!recomp::all_input_disabled()) {
            // The press that closes a menu isn't also one for whatever is behind it
            for (const recompui::Component& component : recompui::components()) {
                if (component.event != nullptr && component.event(cur_event)) {
                    used = true;
                    break;
                }
            }
            recompui::observe_menu_input(cur_event);

            bool is_mouse_input = false;
            // Implement some additional behavior for specific events on top of what RmlUi normally does with them.
            switch (cur_event.type) {
                case SDL_EventType::SDL_MOUSEMOTION: {
                    int* last_mouse_pos = target.last_mouse_position;

                    if (!*target.mouse_is_active) {
                        float xD = cur_event.motion.x - last_mouse_pos[0];
                        float yD = cur_event.motion.y - last_mouse_pos[1];
                        if (sqrt(xD * xD + yD * yD) < 24) {
                            break;
                        }
                    }
                    last_mouse_pos[0] = cur_event.motion.x;
                    last_mouse_pos[1] = cur_event.motion.y;

                    // if controller is the primary input, don't use mouse movement to allow cursor to reactivate
                    if (recompui::get_cont_active()) {
                        break;
                    }
                }
                // fallthrough
                case SDL_EventType::SDL_MOUSEBUTTONDOWN:
                    mouse_moved = true;
                    mouse_clicked = true;
                    is_mouse_input = true;
                    break;

                case SDL_EventType::SDL_MOUSEBUTTONUP:
                case SDL_EventType::SDL_MOUSEWHEEL: is_mouse_input = true; break;

                case SDL_EventType::SDL_CONTROLLERBUTTONDOWN:
                    non_mouse_interacted = true;
                    cont_interacted = true;
                    break;
                case SDL_EventType::SDL_KEYDOWN:
                    non_mouse_interacted = true;
                    kb_interacted = true;
                    break;
                case SDL_EventType::SDL_CONTROLLERAXISMOTION:
                    // the left stick counts as controller use once it's pushed most of the way
                    if ((cur_event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX ||
                         cur_event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) &&
                        std::abs(cur_event.caxis.value) > 16384) {
                        non_mouse_interacted = true;
                        cont_interacted = true;
                    }
                    break;
            }

            // Send the event to RmlUi if this type of event is being captured.
            if (is_mouse_input) {
                if (context_capturing_mouse) {
                    SDL_Event scaled_event = scale_mouse_event(cur_event);
                    RmlSDL::InputEventHandler(target.context, scaled_event);
                }
            } else {
                if (context_capturing_input) {
                    RmlSDL::InputEventHandler(target.context, cur_event);
                }
            }
        }

        // Once the game has started, Escape leaves fullscreen or asks to quit, and the controller menu button opens settings.
        // The pause menu has its own settings page.
        if (!used && !config_was_open && ultramodern::is_game_started() && !recompui::frontend_shown()) {
            switch (cur_event.type) {
                case SDL_EventType::SDL_KEYDOWN:
                    if (cur_event.key.keysym.scancode == SDL_Scancode::SDL_SCANCODE_ESCAPE && !cur_event.key.repeat &&
                        !context_capturing_input) {
                        recompui::escape_pressed();
                    }
                    break;
                case SDL_EventType::SDL_CONTROLLERBUTTONDOWN: {
                    auto menuToggleBinding0 =
                        recomp::get_input_binding(recomp::GameInput::TOGGLE_MENU, 0, recomp::InputDevice::Controller);
                    auto menuToggleBinding1 =
                        recomp::get_input_binding(recomp::GameInput::TOGGLE_MENU, 1, recomp::InputDevice::Controller);
                    // note - magic number: 0 is InputType::None
                    if ((menuToggleBinding0.input_type != 0 &&
                         cur_event.cbutton.button == menuToggleBinding0.input_id) ||
                        (menuToggleBinding1.input_type != 0 &&
                         cur_event.cbutton.button == menuToggleBinding1.input_id)) {
                        if (!recompui::credits_playing()) {
                            recompui::open_settings();
                        }
                    }
                    break;
                }
                default: break;
            }
        }
    } // end dequeue event loop

    if (cont_interacted || kb_interacted || mouse_clicked) {
        recompui::set_cont_active(cont_interacted);
    }
    frame = { mouse_moved, mouse_clicked, non_mouse_interacted, cont_interacted, kb_interacted };
    return frame;
}
