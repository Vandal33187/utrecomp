#include "tml_support.h"
#include "ui_launcher_view.h"
#include "../ut/menu.h"
#include "../ut/settings.h"

// Front end: the title screen before the game starts, with Play, Settings, Mods and Quit. Mods with code can only be
// changed while it's up.

using namespace launcher_view;

namespace launcher_view {
    FrontEnd fe;
    recompui::Layer* layer = nullptr;
    std::thread art_thread;

    Rml::Element* add_image(Rml::Element* parent, const std::string& src) {
        Rml::Element* raw = parent->AppendChild(parent->GetOwnerDocument()->CreateElement("img"));
        raw->SetAttribute("src", src);
        return raw;
    }
} // namespace launcher_view

bool recompui::frontend_shown() {
    return layer != nullptr && is_layer_shown(layer);
}

namespace {
    std::optional<Move> move_for(recompui::MenuKey key) {
        using recompui::MenuKey;
        switch (key) {
            case MenuKey::Up: return Move::Up;
            case MenuKey::Down: return Move::Down;
            case MenuKey::Left: return Move::Left;
            case MenuKey::Right: return Move::Right;
            default: return std::nullopt;
        }
    }

    // settings and dialogs in front take the controls
    bool covered() {
        return recompui::settings_open() || recompui::overlay_open() || recompui::dialog_open();
    }
} // namespace

// Keyboard and controller on the front end, same controls as the other menus (ui_menu_input.h). The mouse goes
// through the document, see the fe events.
bool recompui::frontend_event(const SDL_Event& event) {
    if (!frontend_shown() || covered()) {
        return false;
    }
    if (std::optional<MenuRelease> release = menu_release(event)) {
        fe.repeater.release(release->horizontal, release->vertical);
    }
    // Start is also on Apply, which plain menus check first, but here it confirms
    if (event.type == SDL_CONTROLLERBUTTONDOWN && event.cbutton.button == SDL_CONTROLLER_BUTTON_START) {
        fe.actions.push_back(":accept");
        return true;
    }

    std::optional<MenuPress> press = menu_press(event, MenuStyle::Plain);
    if (!press) {
        return false;
    }
    if (std::optional<Move> move = move_for(press->key)) {
        fe.moves.push_back(*move);
        if (press->held) {
            fe.repeater.hold(press->key, std::chrono::steady_clock::now());
        }
        return true;
    }
    if (press->key == MenuKey::Accept) {
        fe.actions.push_back(":accept");
        return true;
    }
    return true;
}

void recompui::update_frontend() {
    if (layer == nullptr) {
        return;
    }
    if (std::optional<MenuKey> held = fe.repeater.poll(std::chrono::steady_clock::now())) {
        if (std::optional<Move> move = move_for(*held)) {
            fe.moves.push_back(*move);
        }
    }

    bool want_shown = ut::launcher_open();
    bool shown = is_layer_shown(layer);
    if (want_shown && !shown) {
        show_layer(layer);
        // black again until it has faded in
        fe.shown_time = std::chrono::steady_clock::now();
        fe.cover_start = -1.0f;
        fe.cover_opacity = 1.0f;
        fe.cover->SetProperty("opacity", "1");
        fe.hints_markup.clear();
        fe.actions.clear();
        fe.moves.clear();
    } else if (!want_shown && shown) {
        hide_layer(layer);
    }
    if (!want_shown) {
        return;
    }

    if (covered() || fe.cover_opacity > 0.5f) {
        // input for what's in front, or while the screen is still black
        fe.actions.clear();
        fe.moves.clear();
    }
    // UI actions run next frame so the elements the event came from still exist
    std::deque<std::string> actions = std::move(fe.actions);
    fe.actions.clear();
    if (!actions.empty()) {
        do_action(actions.front());
    }

    float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - fe.shown_time).count();
    if (fe.cover_opacity > 0.0f) {
        if (fe.cover_start < 0.0f && (fe.fx_built || seconds > cover_wait_max)) {
            fe.cover_start = seconds;
        }
        float lift = fe.cover_start < 0.0f ? 0.0f : std::min(1.0f, (seconds - fe.cover_start) / cover_lift_time);
        fe.cover_opacity = 1.0f - easing::smoothstep(lift);
        fe.cover->SetProperty("opacity", std::to_string(fe.cover_opacity));
    }
    if (fe.fx_ready) {
        if (!fe.fx_built) {
            build_fx();
        }
        animate_fx(seconds);
    }

    // choosing a ROM goes from one to the other
    fe.screen = ut::rom_ready() ? Screen::Menu : Screen::Title;
    std::string markup = screen_rml();
    if (markup != fe.markup) {
        fe.markup = markup;
        fe.sels = build_sels;
        fe.sel = 0;
        fe.screen_el->SetInnerRML(markup);
        Rml::ElementList picks;
        fe.screen_el->GetElementsByClassName(picks, "sel");
        fe.sel_els.assign(picks.begin(), picks.end());
        fe.layout_dirty = true;
    }

    bool behind = settings_open() || overlay_open();
    fe.doc->SetClass("behind", behind);
    if (!behind) {
        update_selection();
        update_hints();
    }
}

namespace {
    // event element or nearest ancestor with that attribute
    Rml::Element* with_attribute(Rml::Element* element, const char* name) {
        while (element != nullptr && !element->HasAttribute(name)) {
            element = element->GetParentNode();
        }
        return element;
    }

    // Mouse on the front end: click picks, hover selects, wheel moves the selection
    class FrontendListener : public Rml::EventListener {
        void ProcessEvent(Rml::Event& event) override {
            using clock = std::chrono::steady_clock;
            auto now = clock::now();
            Rml::Element* target = event.GetTargetElement();
            switch (event.GetId()) {
                case Rml::EventId::Click:
                    if (Rml::Element* el = with_attribute(target, "fe-click")) {
                        // a double click shouldn't also pick what the first click brought up under the pointer
                        static clock::time_point last_pick{};
                        if (now - last_pick < std::chrono::milliseconds(200)) {
                            return;
                        }
                        last_pick = now;
                        fe.actions.push_back(":" + el->GetAttribute<Rml::String>("fe-click", ""));
                    }
                    break;
                case Rml::EventId::Mousemove:
                    if (Rml::Element* el = with_attribute(target, "fe-hover")) {
                        int index = el->GetAttribute<int>("fe-hover", 0);
                        if (index >= 0 && index < static_cast<int>(fe.sels.size())) {
                            fe.sel = index;
                        }
                    }
                    break;
                case Rml::EventId::Mousescroll: {
                    // one step per notch, trackpad scroll streams get thinned out
                    static clock::time_point last_scroll{};
                    float delta = event.GetParameter<float>("wheel_delta_y", 0.0f);
                    if (delta != 0.0f && now - last_scroll >= std::chrono::milliseconds(70)) {
                        last_scroll = now;
                        fe.moves.push_back(delta > 0.0f ? Move::Down : Move::Up);
                    }
                    break;
                }
                default: break;
            }
        }
    } frontend_listener;
} // namespace

void recompui::init_frontend() {
    layer = recompui::load_layer(tml::get_asset_path("launcher.rml"), true, true);
    load_logo_art();
    fe.doc = layer->document;
    fe.cover = fe.doc->GetElementById("cover");
    fe.screen_el = fe.doc->GetElementById("screen");
    fe.hints = fe.doc->GetElementById("hints");
    for (const char* type : { "click", "mousemove", "mousescroll" }) {
        fe.doc->AddEventListener(type, &frontend_listener);
    }
}

void recompui::shutdown_frontend() {
    if (art_thread.joinable()) {
        art_thread.join();
    }
}
