#include "ui_booklet.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <optional>
#include <string>

#include "RmlUi/Core.h"
#include "promptfont.h"
#include "recomp_input.h"
#include "recomp_settings.h"
#include "recomp_ui.h"
#include "tml_support.h"
#include "ui_assets.h"
#include "ui_menu_input.h"
#include "../ut/menu.h"
#include "../../lib/rt64/src/contrib/stb/stb_image.h"

// The pages are pictures of the booklet in the release of Ultimate Trial, included with the permission of its lead developer.
// The first and the last one are a single page, the others have two.
namespace {
    constexpr int num_pages = 28;
    constexpr float zoomed_in = 2.0f, pan_step = 0.12f;

    recompui::Layer* layer = nullptr;
    Rml::Element *paper = nullptr, *number = nullptr, *hints = nullptr;
    int page = 0, shown_page = -1; // the one before stays loaded until the next is there
    int width = 1, height = 1; // of the picture
    bool wanted = false, zoom = false;
    float pan_x = 0, pan_y = 0; // 0 to 1, over what doesn't fit on the screen
    std::string shown_hints, shown_place;
    recompui::MenuRepeater repeater;

    std::string source(int of) { return "?/booklet/" + std::to_string(of); }

    void turn(int by) {
        int to = std::clamp(page + by, 0, num_pages - 1);
        if (to == page) return;
        page = to;
        pan_x = by > 0 ? 0.0f : 1.0f; // on to where the reading goes on
        pan_y = 0;
        recompui::play_ui_sound(recompui::UiSound::Move);
    }

    void set_zoom(bool on, float x, float y) {
        zoom = on;
        pan_x = x;
        pan_y = y;
        recompui::play_ui_sound(recompui::UiSound::Accept);
    }

    void close() {
        wanted = false;
        recompui::play_ui_sound(recompui::UiSound::Back);
    }

    void pan(float x, float y) {
        pan_x = std::clamp(pan_x + x, 0.0f, 1.0f);
        pan_y = std::clamp(pan_y + y, 0.0f, 1.0f);
    }

    void press(recompui::MenuKey key) {
        using recompui::MenuKey;
        switch (key) {
            case MenuKey::PrevTab: turn(-1); break;
            case MenuKey::NextTab: turn(1); break;
            case MenuKey::Left: zoom ? pan(-pan_step, 0) : turn(-1); break;
            case MenuKey::Right: zoom ? pan(pan_step, 0) : turn(1); break;
            case MenuKey::Up: if (zoom) pan(0, -pan_step); break;
            case MenuKey::Down: if (zoom) pan(0, pan_step); break;
            case MenuKey::Accept: set_zoom(!zoom, 0, 0); break;
            case MenuKey::Back:
            case MenuKey::Start: close(); break;
            default: break;
        }
    }

    float share(float at, float size) { return std::clamp((at / size - 0.1f) / 0.8f, 0.0f, 1.0f); }

    class BookletListener : public Rml::EventListener {
        void ProcessEvent(Rml::Event& event) override {
            Rml::Vector2i size = layer->document->GetContext()->GetDimensions();
            float x = share(event.GetParameter<float>("mouse_x", 0), size.x), y = share(event.GetParameter<float>("mouse_y", 0), size.y);
            if (event.GetId() == Rml::EventId::Mousemove) {
                if (zoom) pan_x = x, pan_y = y;
                return;
            }
            Rml::String id = event.GetTargetElement()->GetId();
            if (id == "previous") turn(-1);
            else if (id == "next") turn(1);
            else if (id == "close") close();
            else if (id == "paper") set_zoom(!zoom, x, y);
        }
    } listener;

    void load_page() {
        char name[32];
        snprintf(name, sizeof(name), "booklet/page-%02d.jpg", page + 1);
        std::vector<char> bytes = recompui::read_asset(name);
        int channels = 0;
        stbi_uc* data = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()),
                                              &width, &height, &channels, 4);
        if (data == nullptr) {
            width = height = 1;
        } else {
            recompui::queue_image_from_bytes_rgba32(source(page), std::vector<char>(data, data + static_cast<size_t>(width) * height * 4),
                                                    width, height);
            stbi_image_free(data);
        }
        paper->SetAttribute("src", source(page));
        if (shown_page >= 0) recompui::release_image(source(shown_page));
        shown_page = page;
        number->SetInnerRML(std::to_string(page + 1) + " / " + std::to_string(num_pages));
        layer->document->GetElementById("previous")->SetClass("end", page == 0);
        layer->document->GetElementById("next")->SetClass("end", page == num_pages - 1);
    }

    void place_page() {
        Rml::Vector2i size = layer->document->GetContext()->GetDimensions();
        float bar = hints->GetParentNode()->GetClientHeight(); // at the bottom
        float room = size.y - bar, scale = std::min(size.x / static_cast<float>(width), room / height) * (zoom ? zoomed_in : 1.0f);
        float w = width * scale, h = height * scale;
        float x = w > size.x ? (size.x - w) * pan_x : (size.x - w) / 2, y = h > room ? (room - h) * pan_y : (room - h) / 2;
        char place[96];
        snprintf(place, sizeof(place), "%.0f %.0f %.0f %.0f", x, y, w, h);
        if (shown_place == place) return;
        shown_place = place;
        for (auto [property, value] : { std::pair{ "left", x }, { "top", y }, { "width", w }, { "height", h } }) {
            paper->SetProperty(property, std::to_string(static_cast<int>(value)) + "px");
        }
    }

    void update_hints() {
        using recomp::GameInput;
        using recomp::InputDevice;
        bool pad = recomp::get_last_input_device() == InputDevice::Controller;
        std::string accept = pad ? recomp::get_input_binding(GameInput::ACCEPT_MENU, 0, InputDevice::Controller).to_string() : PF_KEYBOARD_ENTER;
        std::string exit = pad ? recomp::get_input_binding(GameInput::TOGGLE_MENU, 0, InputDevice::Controller).to_string() : PF_KEYBOARD_ESCAPE;
        std::string rml;
        for (auto [label, glyph] : { std::pair<const char*, std::string>{ "Turn Page", pad ? PF_XBOX_LEFT_SHOULDER PF_XBOX_RIGHT_SHOULDER : PF_KEYBOARD_Q PF_KEYBOARD_E },
                                     { zoom ? "Zoom Out" : "Zoom In", accept }, { "Close", exit } }) {
            rml += std::string("<span class=\"hint\">") + label + " <span class=\"glyph\">" + glyph + "</span></span>";
        }
        if (rml == shown_hints) return;
        shown_hints = rml;
        hints->SetInnerRML(rml);
    }
} // namespace

bool recompui::booklet_open() { return wanted; }

void recompui::open_booklet() {
    wanted = true;
    zoom = false;
    repeater = {};
}

void recompui::init_booklet() {
    layer = load_layer(tml::get_asset_path("booklet.rml"), true, true, false);
    paper = layer->document->GetElementById("paper");
    number = layer->document->GetElementById("number");
    hints = layer->document->GetElementById("hints");
    layer->document->AddEventListener(Rml::EventId::Click, &listener);
    layer->document->AddEventListener(Rml::EventId::Mousemove, &listener);
}

bool recompui::booklet_event(const SDL_Event& event) {
    if (!wanted) return false;
    if (event.type == SDL_MOUSEWHEEL) {
        if (event.wheel.y != 0) turn(event.wheel.y > 0 ? -1 : 1);
        return true;
    }
    if (std::optional<MenuRelease> release = menu_release(event)) repeater.release(release->horizontal, release->vertical);
    if (event.type == SDL_KEYDOWN) {
        SDL_Scancode key = event.key.keysym.scancode;
        if (key == SDL_SCANCODE_ESCAPE) {
            if (!event.key.repeat) close();
            return true;
        }
        if (key == SDL_SCANCODE_Q || key == SDL_SCANCODE_PAGEUP || key == SDL_SCANCODE_E || key == SDL_SCANCODE_PAGEDOWN) {
            press(key == SDL_SCANCODE_Q || key == SDL_SCANCODE_PAGEUP ? MenuKey::PrevTab : MenuKey::NextTab);
            return true;
        }
    }
    std::optional<MenuPress> pressed = menu_press(event, MenuStyle::Settings);
    if (!pressed) return event.type == SDL_KEYDOWN;
    bool moves = pressed->key == MenuKey::Up || pressed->key == MenuKey::Down || pressed->key == MenuKey::Left || pressed->key == MenuKey::Right;
    if (pressed->repeat && !moves) return true;
    if (pressed->held && moves) repeater.hold(pressed->key, std::chrono::steady_clock::now());
    press(pressed->key);
    return true;
}

void recompui::update_booklet() {
    if (layer == nullptr) return;
    set_layer_shown(layer, wanted);
    if (!wanted) return;
    if (std::optional<MenuKey> held = repeater.poll(std::chrono::steady_clock::now())) press(*held);
    if (page != shown_page) load_page();
    layer->document->SetClass("plain", zoom || !ut::menu_pointer()); // the arrows are for the mouse, and would be over the text
    update_hints();
    place_page();
}
