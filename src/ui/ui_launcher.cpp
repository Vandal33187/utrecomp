#include "ui_launcher.h"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "../ut/menu.h"
#include "../ut/settings.h"
#include "../ut/setup.h"
#include "../ut/steam.h"
#include "../ut/update.h"
#include "recomp_ui.h"
#include "ui_assets.h"
#include "ui_booklet.h"
#include "tml_support.h"
#include "ui_menu_input.h"
#include "ui_overlay.h"
#include "ui_rml.h"
#include "recomp_settings.h"

namespace {
    struct Item {
        std::string label;
        std::string note; // under it
        bool done = false;
        void (*action)() = nullptr;
    };

    recompui::Layer* layer = nullptr;
    Rml::Element* list = nullptr;
    Rml::Element* message = nullptr;
    std::vector<Item> items;
    std::string shown_items, shown_message;
    int chosen = 0;
    int pressed = -1; // run after the event is over
    recompui::MenuRepeater repeater;

    void choose_file() { ut::post(ut::setup_choose_file); }

    void start() {
        ut::post([] {
            if (ut::setup_state().ready) ut::set_launcher(false);
        });
    }

    std::vector<Item> wanted_items(const ut::Setup& setup) {
        std::vector<Item> out;
        if (setup.ready) {
            out.push_back({ "Start Game", "", false, start });
        } else {
            out.push_back({ "Select ROM", setup.rom ? "Ocarina of Time 1.0 found" : "Ocarina of Time, American version 1.0", setup.rom, choose_file });
            out.push_back({ "Select Patch", setup.patch ? "Ultimate Trial 1.2.3 found" : "Ultimate Trial 1.2.3 for the N64, .bps", setup.patch, choose_file });
        }
        out.push_back({ "Controls", "", false, [] { recompui::open_overlay(ut::tab_controls); } });
        out.push_back({ "Settings", "", false, [] { recompui::open_overlay(ut::tab_general); } });
        out.push_back({ "Mods", "", false, [] { recompui::open_overlay(ut::tab_mods); } });
        out.push_back({ "Instruction Booklet", "", false, recompui::open_booklet });
        if (ut::steam_can_add()) out.push_back({ "Add to Steam", "", false, ut::steam_add });
        if (int changes = ut::settings.update_check ? ut::newer_changes() : 0; changes > 0) {
            out.push_back({ "Update Available", std::to_string(changes) + (changes == 1 ? " change" : " changes") + " on GitHub, opens the page", false,
                            [] { ut::post(ut::open_project_page); } });
        }
        out.push_back({ "Exit", "", false, [] { ut::post(ut::quit); } });
        return out;
    }

    bool covered() { return recompui::overlay_open() || recompui::dialog_open() || recompui::booklet_open(); }

    void choose(int to) {
        int count = static_cast<int>(items.size());
        if (count == 0) return;
        to = (to + count) % count;
        if (to != chosen) recompui::play_ui_sound(recompui::UiSound::Move);
        chosen = to;
    }

    class LauncherListener : public Rml::EventListener {
        void ProcessEvent(Rml::Event& event) override {
            Rml::Element* on = event.GetTargetElement();
            while (on != nullptr && !on->HasAttribute("item")) on = on->GetParentNode();
            if (on == nullptr) return;
            int index = on->GetAttribute<int>("item", 0);
            if (event.GetType() == "click") {
                chosen = pressed = index;
            } else if (index != chosen) {
                choose(index);
            }
        }
    } listener;

    void move(recompui::MenuKey key) {
        if (key == recompui::MenuKey::Up) choose(chosen - 1);
        if (key == recompui::MenuKey::Down) choose(chosen + 1);
    }
} // namespace

bool recompui::launcher_shown() { return layer != nullptr && is_layer_shown(layer); }

void recompui::init_launcher() {
    layer = load_layer(tml::get_asset_path("launcher.rml"), true, true, false);
    layer->document->GetElementById("logo")->SetAttribute("src", image_src("ut_logo.png"));
    list = layer->document->GetElementById("list");
    message = layer->document->GetElementById("message");
    list->AddEventListener("click", &listener);
    list->AddEventListener("mousemove", &listener);
}

bool recompui::launcher_event(const SDL_Event& event) {
    if (!launcher_shown() || covered()) return false;
    if (std::optional<MenuRelease> release = menu_release(event)) repeater.release(release->horizontal, release->vertical);
    std::optional<MenuPress> press = menu_press(event, MenuStyle::Plain);
    if (!press) return false;
    if (press->key == MenuKey::Up || press->key == MenuKey::Down) {
        move(press->key);
        if (press->held) repeater.hold(press->key, std::chrono::steady_clock::now());
    } else if (!press->repeat && (press->key == MenuKey::Accept ||
               (press->key == MenuKey::Start && !(event.type == SDL_KEYDOWN && event.key.keysym.scancode == SDL_SCANCODE_ESCAPE)))) {
        pressed = chosen;
    }
    return true;
}

void recompui::update_launcher() {
    if (layer == nullptr) return;
    bool open = ut::launcher_open();
    set_layer_shown(layer, open);
    if (!open) {
        shown_items.clear();
        return;
    }
    layer->document->SetClass("behind", overlay_open());
    if (covered()) {
        repeater = {};
        pressed = -1;
    } else if (std::optional<MenuKey> held = repeater.poll(std::chrono::steady_clock::now())) {
        move(*held);
    }

    if (pressed >= 0 && pressed < static_cast<int>(items.size())) {
        play_ui_sound(UiSound::Accept);
        void (*action)() = items[pressed].action;
        pressed = -1;
        action();
    }
    pressed = -1;

    if (ut::settings.update_check) ut::look_for_update();
    ut::Setup setup = ut::setup_state();
    std::string was = chosen < static_cast<int>(items.size()) ? items[chosen].label : "";
    items = wanted_items(setup);
    std::string rml;
    for (size_t i = 0; i < items.size(); i++) {
        rml += "<div class=\"item" + std::string(items[i].done ? " done" : "") + "\" item=\"" + std::to_string(i) + "\"><div class=\"label\">" +
               rml_escape(items[i].label) + "</div>";
        if (!items[i].note.empty()) rml += "<div class=\"note\">" + rml_escape(items[i].note) + "</div>";
        rml += "</div>";
    }
    if (rml != shown_items) {
        // on to the file that's still missing, or to the start
        static int last_files = -1;
        int files = setup.ready * 4 + setup.rom * 2 + setup.patch;
        if (files != last_files || shown_items.empty()) {
            chosen = !setup.ready && setup.rom && !setup.patch ? 1 : 0;
        } else { // something else is new in the list
            bool there = false;
            for (size_t i = 0; i < items.size(); i++) {
                if (items[i].label == was) chosen = static_cast<int>(i), there = true;
            }
            if (!there && chosen > 0) chosen--; // not on to Exit, which is what follows
        }
        last_files = files;
        shown_items = rml;
        list->SetInnerRML(rml);
    }
    for (int i = 0; i < list->GetNumChildren(); i++) list->GetChild(i)->SetClass("chosen", i == chosen);

    std::string text = setup.message;
    if (text.empty() && !setup.ready) text = "Choose your ROM and the patch, or drop both files on this window. The game is put together from them once.";
    std::string line = (setup.problem ? "!" : "") + text;
    if (line != shown_message) {
        shown_message = line;
        message->SetInnerRML(rml_escape(text));
        message->SetClass("problem", setup.problem);
    }
}
