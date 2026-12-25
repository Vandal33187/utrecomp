#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <SDL_video.h>
#else
#include <SDL2/SDL_video.h>
#endif
#include <fstream>
#include <iterator>

#include "rt64_render_hooks.h"

#include "concurrentqueue.h"

#include "RmlUi/Core.h"
#include "RmlUi/Core/RenderInterfaceCompatibility.h"
#include "RmlUi/../../Source/Core/Elements/ElementLabel.h"
#include "RmlUi_Platform_SDL.h"

#include "recomp_ui.h"
#include "recomp_input.h"
#include "game_info.h"
#include "librecomp/game.hpp"
#include "ultramodern/error_handling.hpp"
#include "tml_config.h"
#include "tml_support.h"
#include "ui_rml_hacks.h"
#include "ui_components.h"
#include "ui_input.h"
#include "ui_menu_input.h"
#include "recomp_settings.h"
#include "ui_renderer.h"
#include "ui_assets.h"

bool can_focus(Rml::Element* element) {
    return element->GetOwnerDocument() != nullptr &&
           element->GetProperty(Rml::PropertyId::TabIndex)->Get<Rml::Style::TabIndex>() != Rml::Style::TabIndex::None;
}

// Find the first matching descendant, following RmlUi's label targeting logic in ElementLabel.cpp.
static std::vector<Rml::byte> read_asset(const char* name) {
    std::ifstream file(tml::get_asset_path(name), std::ios::binary);
    return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}

static Rml::Element* find_matching_tag(const Rml::StringList& tags, Rml::Element* element) {
    const int num_children = element->GetNumChildren();
    for (int i = 0; i < num_children; i++) {
        Rml::Element* child = element->GetChild(i);
        for (const Rml::String& tag : tags) {
            if (child->GetTagName() == tag) {
                return child;
            }
        }

        if (Rml::Element* match = find_matching_tag(tags, child)) {
            return match;
        }
    }

    return nullptr;
}

Rml::Element* get_target(Rml::Element* element) {
    // Labels can have targets, so check if this element is a label.
    if (element->GetTagName() == "label") {
        Rml::ElementLabel* labelElement = (Rml::ElementLabel*)element;
        const Rml::String target_id = labelElement->GetAttribute<Rml::String>("for", "");

        if (target_id.empty()) {
            const Rml::StringList matching_tags = {
                "button", "input", "textarea", "progress", "progressbar", "select"
            };

            return find_matching_tag(matching_tags, element);
        } else {
            Rml::Element* target = labelElement->GetElementById(target_id);
            if (target != element)
                return target;
        }

        return nullptr;
    }
    // Return the element directly if no target exists.
    return element;
}

Rml::Element* find_autofocus_element(Rml::Element* start) {
    Rml::Element* cur_element = start;
    Rml::Element* first_found = nullptr;

    while (cur_element) {
        if (cur_element->HasAttribute("autofocus")) {
            break;
        }
        cur_element = RecompRml::FindNextTabElement(cur_element, true);
        // Track the first element that was found to know when we've wrapped around.
        if (!first_found) {
            first_found = cur_element;
        }
        // Stop searching if we found the first element again.
        else {
            if (cur_element == first_found) {
                // Return the first tab element as there was nothing marked with autofocus.
                return first_found;
            }
        }
    }

    return cur_element;
}

class UIState {
    Rml::Element* prev_focused = nullptr;
    bool mouse_is_active_changed = false;
    std::vector<recompui::Layer*> shown_layers{};

public:
    bool mouse_is_active_initialized = false;
    bool mouse_is_active = false;
    bool cont_is_active = false;
    int last_active_mouse_position[2] = { 0, 0 };
    std::unique_ptr<SystemInterface_SDL> system_interface;
    recompui::RmlRenderInterface_RT64 render_interface;
    Rml::Context* context;
    std::vector<std::unique_ptr<recompui::Layer>> layers;

    UIState(const UIState& rhs) = delete;
    UIState& operator=(const UIState& rhs) = delete;
    UIState(UIState&& rhs) = delete;
    UIState& operator=(UIState&& rhs) = delete;

    UIState(SDL_Window* window, RT64::RenderInterface* interface, RT64::RenderDevice* device) {
        system_interface = std::make_unique<SystemInterface_SDL>();
        system_interface->SetWindow(window);
        render_interface.init(interface, device);

        Rml::SetSystemInterface(system_interface.get());
        Rml::SetRenderInterface(render_interface.get_rml_interface());

        Rml::Initialise();

        int width, height;
        SDL_GetWindowSizeInPixels(window, &width, &height);

        context = Rml::CreateContext("main", Rml::Vector2i(width, height));

        {
            struct FontFace {
                const char* filename;
                bool fallback_face;
            };
            FontFace font_faces[] = {
                { "LatoLatin-Regular.ttf", false },
                { "ChiaroNormal.otf", false },
                // for glyphs the others don't have, like the arrows for unbound ocarina notes
                { "ChiaroBold.otf", true },
                { "LatoLatin-Bold.ttf", false },
                { "promptfont/promptfont.ttf", false },
                { "Hylian64.ttf", false },
            };

            for (const FontFace& face : font_faces) {
                auto font = tml::get_asset_path(face.filename);
                Rml::LoadFontFace(font.string(), face.fallback_face);
            }

            // boss, map scroll and control prompt fonts, registered under plain family names since their own names have
            // spaces
            static std::vector<Rml::byte> rodin = read_asset("RodinUB.otf");
            Rml::LoadFontFace({ rodin.data(), rodin.size() }, "Rodin", Rml::Style::FontStyle::Normal);
            static std::vector<Rml::byte> matisse = read_asset("MatisseEB.otf");
            Rml::LoadFontFace({ matisse.data(), matisse.size() }, "Matisse", Rml::Style::FontStyle::Normal);
            static std::vector<Rml::byte> rounded = read_asset("mplus/MPLUSRounded1c-Bold.ttf");
            Rml::LoadFontFace({ rounded.data(), rounded.size() }, "Rounded", Rml::Style::FontStyle::Normal,
                              Rml::Style::FontWeight::Bold);
        }
    }

    void create_menus() {
        recompui::install_menu_bindings();
        recompui::load_hd_items();
        for (const recompui::Component& component : recompui::components()) {
            if (component.init != nullptr) {
                component.init();
            }
        }
    }

    void unload() { render_interface.reset(); }

    void update_primary_input(bool mouse_moved, bool non_mouse_interacted) {
        mouse_is_active_changed = false;
        if (non_mouse_interacted) {
            // controller newly interacted with
            if (mouse_is_active) {
                mouse_is_active = false;
                mouse_is_active_changed = true;
            }
        } else if (mouse_moved) {
            // mouse newly interacted with
            if (!mouse_is_active) {
                mouse_is_active = true;
                mouse_is_active_changed = true;
            }
        }

        if (mouse_moved || non_mouse_interacted) {
            mouse_is_active_initialized = true;
        }

        if (mouse_is_active_initialized) {
            recompui::set_cursor_visible(mouse_is_active);
        }
    }

    void update_focus(bool mouse_moved, bool non_mouse_interacted) {
        Rml::ElementDocument* current_document = top_mouse_document();

        if (current_document == nullptr) {
            return;
        }

        if (cont_is_active || non_mouse_interacted) {
            if (non_mouse_interacted) {
                auto focusedEl = current_document->GetFocusLeafNode();
                if (focusedEl == nullptr || RecompRml::CanFocusElement(focusedEl) != RecompRml::CanFocus::Yes) {
                    Rml::Element* element = find_autofocus_element(current_document);
                    if (element != nullptr) {
                        element->Focus();
                    }
                }
            }
            return;
        }

        // If there was mouse motion, get the current hovered element (or its target if it points to one) and focus that if applicable.
        if (mouse_is_active) {
            if (mouse_is_active_changed) {
                Rml::Element* focused = current_document->GetFocusLeafNode();
                if (focused)
                    focused->Blur();
            } else if (mouse_moved) {
                Rml::Element* hovered = context->GetHoverElement();
                if (hovered) {
                    Rml::Element* hover_target = get_target(hovered);
                    if (hover_target && can_focus(hover_target)) {
                        prev_focused = hover_target;
                    }
                }
            }
        }

        if (!mouse_is_active) {
            if (!prev_focused || !can_focus(prev_focused)) {
                // Find the autofocus element in the tab chain
                Rml::Element* element = find_autofocus_element(current_document);
                if (element && can_focus(element)) {
                    prev_focused = element;
                }
            }

            if (mouse_is_active_changed && prev_focused && can_focus(prev_focused)) {
                prev_focused->Focus();
            }
        }
    }

    void show_layer(recompui::Layer* layer) {
        if (is_layer_shown(layer)) {
            recompui::message_box("Attemped to show the same layer twice");
            assert(false);
        }
        shown_layers.push_back(layer);

        // in front of the layers at its own z-index, the menus are higher so the game layers stay behind them
        Rml::ElementDocument* document = layer->document;
        document->PullToFront();
        if (layer->captures_input) {
            document->Show();
        } else {
            // overlays like the toast must not take focus from an open menu
            document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        }
    }

    void hide_layer(recompui::Layer* layer) {
        auto it = std::find(shown_layers.begin(), shown_layers.end(), layer);
        if (it == shown_layers.end()) {
            recompui::message_box("Attemped to hide a layer that isn't shown");
            assert(false);
            return;
        }
        shown_layers.erase(it);
        layer->document->Hide();
    }

    void hide_all_layers() {
        for (recompui::Layer* layer : shown_layers) {
            layer->document->Hide();
        }
        shown_layers.clear();
    }

    bool is_layer_shown(const recompui::Layer* layer) {
        return std::find(shown_layers.begin(), shown_layers.end(), layer) != shown_layers.end();
    }

    bool is_capturing_input() {
        return std::any_of(shown_layers.begin(), shown_layers.end(),
                           [](recompui::Layer* l) { return l->captures_input; });
    }

    bool is_capturing_mouse() {
        return std::any_of(shown_layers.begin(), shown_layers.end(),
                           [](recompui::Layer* l) { return l->captures_mouse; });
    }

    bool is_any_layer_shown() { return !shown_layers.empty(); }

    // topmost visible layer that takes the mouse
    Rml::ElementDocument* top_mouse_document() {
        for (auto it = shown_layers.rbegin(); it != shown_layers.rend(); it++) {
            if ((*it)->captures_mouse) {
                return (*it)->document;
            }
        }
        return nullptr;
    }
};

std::unique_ptr<UIState> ui_state;
std::recursive_mutex ui_state_mutex{};

// TODO make this not be global
extern SDL_Window* window;

void recompui::get_window_size(int& width, int& height) {
    SDL_GetWindowSizeInPixels(window, &width, &height);
}

void init_hook(RT64::RenderInterface* interface, RT64::RenderDevice* device) {
#if defined(__linux__)
    std::locale::global(std::locale::classic());
#endif
    ui_state = std::make_unique<UIState>(window, interface, device);
    ui_state->create_menus();
}

moodycamel::ConcurrentQueue<SDL_Event> ui_event_queue{};

void recompui::queue_event(const SDL_Event& event) {
    ui_event_queue.enqueue(event);
}

bool recompui::try_deque_event(SDL_Event& out) {
    return ui_event_queue.try_dequeue(out);
}

void apply_background_input_mode() {
    static recomp::BackgroundInputMode last_input_mode = recomp::BackgroundInputMode::OptionCount;

    recomp::BackgroundInputMode cur_input_mode = recomp::get_background_input_mode();

    if (last_input_mode != cur_input_mode) {
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,
                    cur_input_mode == recomp::BackgroundInputMode::On ? "1" : "0");
    }
    last_input_mode = cur_input_mode;
}

bool recompui::get_cont_active() {
    return ui_state->cont_is_active;
}

void recompui::set_cont_active(bool active) {
    ui_state->cont_is_active = active;
}

void recompui::activate_mouse() {
    ui_state->update_primary_input(true, false);
    ui_state->update_focus(true, false);
}

void draw_hook(RT64::RenderCommandList* command_list, RT64::RenderFramebuffer* swap_chain_framebuffer) {
    apply_background_input_mode();

    // Return early if the ui context has been destroyed already.
    if (!ui_state) {
        return;
    }

    ui_state->render_interface.begin_frame(command_list);

    for (const recompui::Component& component : recompui::components()) {
        component.update();
    }

    std::lock_guard lock{ ui_state_mutex };

    recompui::InputTarget input_target{
        ui_state->context,
        &ui_state->mouse_is_active,
        ui_state->last_active_mouse_position,
    };
    recompui::InputFrame input = recompui::process_ui_events(input_target);

    recomp::InputField scanned_field = recomp::get_scanned_input();
    if (scanned_field != recomp::InputField{}) {
        recomp::finish_scanning_input(scanned_field);
    }

    ui_state->update_primary_input(input.mouse_moved, input.non_mouse_interacted);
    ui_state->update_focus(input.mouse_moved, input.non_mouse_interacted);

    if (ui_state->is_any_layer_shown()) {

        int width = swap_chain_framebuffer->getWidth();
        int height = swap_chain_framebuffer->getHeight();

        // Scale the UI based on the window size with 1080 vertical resolution as the reference point.
        ui_state->context->SetDensityIndependentPixelRatio((height) / 1080.0f);

        // Every frame. A resize event also goes through RmlUi's SDL handler, which sets the size in points (half of this on
        // a retina screen). Nothing happens when the size is unchanged.
        ui_state->context->SetDimensions({ width, height });
        ui_state->context->Update();

        ui_state->render_interface.begin_draw(width, height);
        ui_state->context->Render();
        ui_state->render_interface.end_draw(swap_chain_framebuffer);
    }

    ui_state->render_interface.end_frame();
}

void deinit_hook() {
    recompui::hide_all_layers();
    recompui::shutdown_frontend();

    std::lock_guard lock{ ui_state_mutex };
    Rml::Shutdown();
    ui_state->unload();
    ui_state.reset();
}

void recompui::set_render_hooks() {
    RT64::SetRenderHooks(init_hook, draw_hook, deinit_hook);
}

void recompui::message_box(const char* msg) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, tml::program_name.data(), msg, nullptr);
    printf("[ERROR] %s\n", msg);
}

recompui::Layer* recompui::load_layer(const std::filesystem::path& rml, bool captures_input, bool captures_mouse) {
    std::lock_guard lock{ ui_state_mutex };
    Rml::ElementDocument* document = ui_state->context->LoadDocument(rml.string());
    if (document == nullptr) {
        message_box(("Couldn't load " + rml.filename().string()).c_str());
        ultramodern::error_handling::quick_exit(__FILE__, __LINE__, __FUNCTION__);
    }
    static Rml::SharedPtr<Rml::StyleSheetContainer> theme =
        Rml::Factory::InstanceStyleSheetFile(tml::get_asset_path(game::ui_theme).string());
    if (theme) {
        document->SetStyleSheetContainer(document->GetStyleSheetContainer()->CombineStyleSheetContainer(*theme));
    }
    auto layer = std::make_unique<Layer>(Layer{ document, captures_input, captures_mouse });
    return ui_state->layers.emplace_back(std::move(layer)).get();
}

void recompui::show_layer(Layer* layer) {
    std::lock_guard lock{ ui_state_mutex };
    ui_state->show_layer(layer);
}

void recompui::hide_layer(Layer* layer) {
    std::lock_guard lock{ ui_state_mutex };
    ui_state->hide_layer(layer);
}

void recompui::set_layer_shown(Layer* layer, bool shown) {
    std::lock_guard lock{ ui_state_mutex };
    if (ui_state->is_layer_shown(layer) != shown) {
        if (shown) {
            ui_state->show_layer(layer);
        } else {
            ui_state->hide_layer(layer);
        }
    }
}

void recompui::hide_all_layers() {
    std::lock_guard lock{ ui_state_mutex };

    if (ui_state) {
        ui_state->hide_all_layers();
    }
}

bool recompui::is_layer_shown(const Layer* layer) {
    std::lock_guard lock{ ui_state_mutex };

    if (!ui_state) {
        return false;
    }

    return ui_state->is_layer_shown(layer);
}

bool recompui::is_game_covered() {
    return is_capturing_input() && !pause_menu_visible() && !dialog_open();
}

bool recompui::is_capturing_input() {
    std::lock_guard lock{ ui_state_mutex };

    if (!ui_state) {
        return false;
    }

    return ui_state->is_capturing_input();
}

bool recompui::is_capturing_mouse() {
    std::lock_guard lock{ ui_state_mutex };

    if (!ui_state) {
        return false;
    }

    return ui_state->is_capturing_mouse();
}

void recompui::queue_image_from_bytes_file(const std::string& src, const std::vector<char>& bytes) {
    ui_state->render_interface.queue_image_from_bytes_file(src, bytes);
}

void recompui::queue_image_from_bytes_rgba32(const std::string& src, const std::vector<char>& bytes, uint32_t width,
                                             uint32_t height) {
    ui_state->render_interface.queue_image_from_bytes_rgba32(src, bytes, width, height);
}

void recompui::release_image(const std::string& src) {
    Rml::ReleaseTexture(src);
    ui_state->render_interface.queue_image_release(src);
}
