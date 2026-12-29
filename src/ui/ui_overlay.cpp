#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "RmlUi/Core.h"
#include "RmlUi/Core/Elements/ElementFormControlSelect.h"
#include "RmlUi/Core/Elements/ElementTabSet.h"

#include "librecomp/mods.hpp"
#include "promptfont.h"
#include "recomp_input.h"
#include "recomp_settings.h"
#include "recomp_ui.h"
#include "tml_support.h"
#include "ui_assets.h"
#include "ui_config.h"
#include "ui_menu_input.h"
#include "ui_booklet.h"
#include "ui_launcher.h"
#include "ui_overlay.h"
#include "ui_rml.h"
#include "../ut/ap.h"
#include "../ut/debug.h"
#include "../ut/hitch.h"
#include "../ut/menu.h"
#include "../ut/mods.h"
#include "../ut/options.h"
#include "../ut/randomizer.h"
#include "../ut/settings.h"

// Each page is a function that makes its markup and one that keeps it up to date, called every frame it's on screen.
// Elements say what they do with an "act" attribute. What an event asks for is done on the next frame, so a page can be
// built again without pulling the elements out from under the event.

namespace {
    using recomp::GameInput;
    using recomp::InputDevice;
    using recompui::rml_escape;
    using clock = std::chrono::steady_clock;

    recompui::Layer* layer = nullptr;
    Rml::ElementDocument* doc = nullptr;
    Rml::ElementTabSet* tabs = nullptr;
    recompui::MenuRepeater repeater;
    int repeats = 0;
    std::vector<std::function<void()>> actions;
    // values are being put into the controls, their change events aren't the player's
    bool syncing = false;
    std::string shown_hints;

    Rml::Element* by_id(const std::string& id) {
        return doc->GetElementById(id);
    }

    std::string page_id(int tab) {
        return "page_" + std::to_string(tab);
    }

    void set_disabled(Rml::Element* element, bool disabled) {
        if (element != nullptr && element->HasAttribute("disabled") != disabled) {
            if (disabled) {
                element->SetAttribute("disabled", "");
            } else {
                element->RemoveAttribute("disabled");
            }
        }
    }

    std::string value_of(Rml::Element* element) {
        auto* control = rmlui_dynamic_cast<Rml::ElementFormControl*>(element);
        return control != nullptr ? control->GetValue() : "";
    }

    void set_value(Rml::Element* element, const std::string& value) {
        auto* control = rmlui_dynamic_cast<Rml::ElementFormControl*>(element);
        if (control != nullptr && control->GetValue() != value) {
            syncing = true;
            control->SetValue(value);
            syncing = false;
        }
    }

    Rml::Element* focused() {
        return doc->GetFocusLeafNode();
    }

    bool is_text_field(Rml::Element* element) {
        if (element == nullptr || element->GetTagName() != "input") {
            return false;
        }
        std::string type = element->GetAttribute<Rml::String>("type", "text");
        return type == "text" || type == "password";
    }

    std::string button(const char* style, const std::string& act, const std::string& label, bool disabled = false) {
        return std::string("<button class=\"button button--") + style + "\" id=\"" + act + "\" act=\"" + act + "\"" +
               (disabled ? " disabled" : "") + "><div class=\"button__label\">" + label + "</div></button>";
    }

    // ---- options ----

    struct Row {
        ut::Option option;
        Rml::Element* root = nullptr;
        Rml::Element* value = nullptr;           // the number of a slider
        std::vector<Rml::Element*> controls;     // the choices, or the slider or text field
        std::optional<int> shown;
        bool visible = true;
    };

    struct OptionPage {
        std::vector<Row> rows;
        Rml::Element* about = nullptr;
        int described = -1;
    };

    OptionPage option_pages[ut::num_tabs];

    std::string row_id(int tab, size_t row) {
        return "option_" + std::to_string(tab) + "_" + std::to_string(row);
    }

    std::string option_rml(int tab, size_t index, const ut::Option& option) {
        std::string id = row_id(tab, index);
        std::string where = " page=\"" + std::to_string(tab) + "\" row=\"" + std::to_string(index) + "\"";
        std::string out = "<div class=\"config-option\" id=\"" + id + "\"" + where +
                          "><label class=\"config-option__title\">" + rml_escape(option.label) + "</label>";
        if (option.kind == ut::Option::Choice) {
            out += "<div class=\"config-option__list\">";
            for (size_t i = 0; i < option.choices.size(); i++) {
                std::string choice = id + "_" + std::to_string(i);
                out += "<input type=\"radio\" act=\"option\" name=\"" + id + "\" value=\"" + std::to_string(i) + "\" id=\"" + choice +
                       "\"" + where + "/><label class=\"config-option__tab-label\" for=\"" + choice + "\">" +
                       rml_escape(option.choices[i]) + "</label>";
            }
        } else if (option.kind == ut::Option::Slider) {
            out += "<div class=\"config-option__range-wrapper config-option__list\"><label class=\"config-option__range-label\" "
                   "id=\"" + id + "_value\"></label><input type=\"range\" act=\"option\" class=\"nav-vert\" id=\"" + id + "_0\" min=\"" +
                   std::to_string(option.min) + "\" max=\"" + std::to_string(option.max) + "\" step=\"" + std::to_string(option.step) +
                   "\" value=\"" + std::to_string(option.get()) + "\"" + where +
                   " style=\"flex: 1; margin: 0dp; tab-index: auto; focus: auto;\"/>";
        } else {
            out += "<div class=\"config-option__list\"><input type=\"text\" act=\"option\" id=\"" + id + "_0\"" + where +
                   " style=\"width: 440dp; margin: 8dp 12dp 0dp;\"/>";
        }
        return out + "</div></div>";
    }

    std::string options_rml(int tab, const std::vector<ut::Option>& options) {
        std::string out = "<div class=\"config__hz-wrapper\"><div class=\"config__wrapper overlay-list\">";
        for (size_t i = 0; i < options.size(); i++) {
            out += option_rml(tab, i, options[i]);
        }
        return out + "</div><div class=\"config__wrapper\"><p id=\"about_" + std::to_string(tab) + "\"></p></div></div>";
    }

    // once the markup is in the document
    void bind_options(int tab, const std::vector<ut::Option>& options) {
        OptionPage& page = option_pages[tab];
        page = {};
        page.about = by_id("about_" + std::to_string(tab));
        for (size_t i = 0; i < options.size(); i++) {
            Row row{ options[i] };
            std::string id = row_id(tab, i);
            row.root = by_id(id);
            row.value = by_id(id + "_value");
            size_t count = options[i].kind == ut::Option::Choice ? options[i].choices.size() : 1;
            for (size_t c = 0; c < count; c++) {
                row.controls.push_back(by_id(id + "_" + std::to_string(c)));
            }
            page.rows.push_back(std::move(row));
        }
    }

    // RmlUi only does this for radio buttons inside a <form>
    void uncheck_others(Rml::Element* chosen) {
        Rml::Element* list = chosen->GetParentNode();
        if (list == nullptr || chosen->GetAttribute<Rml::String>("type", "") != "radio" || !chosen->HasAttribute("checked")) {
            return;
        }
        for (int i = 0; i < list->GetNumChildren(); i++) {
            Rml::Element* other = list->GetChild(i);
            if (other != chosen && other->GetAttribute<Rml::String>("name", "") == chosen->GetAttribute<Rml::String>("name", "")) {
                other->RemoveAttribute("checked");
            }
        }
    }

    void update_options(int tab) {
        for (Row& row : option_pages[tab].rows) {
            const ut::Option& option = row.option;
            bool visible = !option.visible || option.visible();
            if (visible != row.visible) {
                row.visible = visible;
                row.root->SetProperty("display", visible ? "flex" : "none");
            }
            if (option.kind == ut::Option::Text) {
                if (row.controls[0] != focused()) {
                    set_value(row.controls[0], option.get_text());
                }
                continue;
            }
            int now = option.get();
            if (row.shown == now) {
                continue;
            }
            row.shown = now;
            if (option.kind == ut::Option::Slider) {
                row.value->SetInnerRML(rml_escape(option.show ? option.show(now) : std::to_string(now) + option.unit));
                set_value(row.controls[0], std::to_string(now));
            } else if (now >= 0 && now < static_cast<int>(row.controls.size())) {
                syncing = true;
                row.controls[now]->SetAttribute("checked", "");
                syncing = false;
            }
        }
    }

    void option_changed(Rml::Element* element) {
        OptionPage& page = option_pages[element->GetAttribute<int>("page", 0)];
        size_t index = element->GetAttribute<int>("row", 0);
        if (index >= page.rows.size()) {
            return;
        }
        Row& row = page.rows[index];
        if (row.option.kind == ut::Option::Text) {
            row.option.set_text(value_of(element));
        } else if (row.option.kind == ut::Option::Slider) {
            int to = static_cast<int>(std::lround(std::atof(value_of(element).c_str())));
            if (row.shown != to) {
                row.option.set(to);
            }
        } else if (element->HasAttribute("checked")) {
            // the one that isn't chosen any more changes as well
            int to = std::atoi(value_of(element).c_str());
            if (row.shown != to) {
                row.shown = to;
                row.option.set(to);
            }
        }
    }

    // what the option under the pointer or the focus does
    void describe(Rml::Element* element) {
        while (element != nullptr && !element->HasAttribute("row")) {
            element = element->GetParentNode();
        }
        if (element == nullptr) {
            return;
        }
        OptionPage& page = option_pages[element->GetAttribute<int>("page", 0)];
        int row = element->GetAttribute<int>("row", 0);
        if (row != page.described && row < static_cast<int>(page.rows.size()) && page.about != nullptr) {
            page.described = row;
            page.about->SetInnerRML(page.rows[row].option.about);
        }
    }

    // ---- controls ----

    InputDevice device = InputDevice::Keyboard;
    std::string pad_markup;
    std::string shown_bindings;
    int input_row = -1; // under the pointer or the focus

    bool only_in_menus(GameInput input) {
        return input == GameInput::TOGGLE_MENU || input == GameInput::ACCEPT_MENU || input == GameInput::APPLY_MENU;
    }

    void build_controls() {
        bool keyboard = device == InputDevice::Keyboard;
        std::string out =
            "<div class=\"config__form\" id=\"controls\" cur-input=\"NONE\" cur-binding-slot=\"-1\"><div class=\"config__header\"><div "
            "class=\"config__header-left\"><button class=\"toggle";
        out += keyboard ? " toggle--checked" : "";
        out += "\" id=\"device\" act=\"device\"><div class=\"toggle__border\"/><div class=\"toggle__floater\"/><div "
               "class=\"toggle__icons\"><div class=\"toggle__icon toggle__icon--left\"><div>" PF_DEVICE_GAMEPAD
               "</div></div><div class=\"toggle__icon toggle__icon--right\"><div>" PF_DEVICE_KEYBOARD
               "</div></div></div></button></div><div>";
        out += button("warning", "reset_controls", "Reset to defaults");
        out += "</div></div><div class=\"config__wrapper input-config\"><div class=\"input-config__horizontal-split\"><div "
               "class=\"input-config__mappings\"><div class=\"input-config__mappings-scroll\"><div "
               "class=\"input-config__mappings-wrapper\">";
        for (size_t i = 0; i < recomp::get_num_inputs(); i++) {
            GameInput input = static_cast<GameInput>(i);
            if (keyboard && only_in_menus(input)) {
                continue;
            }
            std::string n = std::to_string(i);
            out += "<div class=\"control-option\" id=\"input_" + n + "\" input=\"" + n + "\"><label class=\"control-option__label\">" +
                   rml_escape(recomp::get_input_name(input)) + "</label><div class=\"control-option__bindings\">";
            for (size_t slot = 0; slot < recomp::bindings_per_input; slot++) {
                std::string s = std::to_string(slot);
                out += "<button class=\"prompt-font control-option__binding\" id=\"binding_" + n + "_" + s +
                       "\" act=\"bind\" bind-slot=\"" + s + "\" input=\"" + n +
                       "\"><div class=\"control-option__binding-recording\"><div class=\"control-option__binding-circle\"/><div "
                       "class=\"control-option__binding-edge\"><img class=\"control-option__binding-edge-svg\" "
                       "src=\"?/overlay/icons/RecordBorder.png\"/></div></div><div class=\"control-option__binding-icon\" id=\"glyph_" +
                       n + "_" + s + "\"></div></button>";
            }
            out += "</div><button class=\"icon-button icon-button--error\" id=\"clear_" + n + "\" act=\"clear\" input=\"" + n +
                   "\"><img src=\"?/overlay/icons/" + (only_in_menus(input) ? "Reset" : "Trash") + ".png\"/></button></div>";
        }
        out += "</div></div></div><div id=\"pad\" style=\"display: block; flex: 1 1 100%;\"></div></div></div></div>";
        by_id(page_id(ut::tab_controls))->SetInnerRML(out);
        shown_bindings.clear();
        input_row = -1;
    }

    void update_controls() {
        // everything that's bound, to tell when it changes
        std::string now;
        for (size_t i = 0; i < recomp::get_num_inputs(); i++) {
            for (size_t slot = 0; slot < recomp::bindings_per_input; slot++) {
                now += recomp::get_input_binding(static_cast<GameInput>(i), slot, device).to_string() + "\n";
            }
        }
        if (now != shown_bindings) {
            shown_bindings = now;
            std::string markup = pad_markup;
            for (size_t i = 0; i < recomp::get_num_inputs(); i++) {
                GameInput input = static_cast<GameInput>(i);
                std::string all;
                for (size_t slot = 0; slot < recomp::bindings_per_input; slot++) {
                    std::string glyph = rml_escape(recomp::get_input_binding(input, slot, device).to_string());
                    if (Rml::Element* el = by_id("glyph_" + std::to_string(i) + "_" + std::to_string(slot))) {
                        el->SetInnerRML(glyph);
                    }
                    if (!glyph.empty()) {
                        all += "<div class=\"input-config__visual-mapping\"><div>" + glyph + "</div></div>";
                    }
                }
                std::string name = "{{" + recomp::get_input_enum_name(input) + "}}";
                if (size_t at = markup.find(name); at != std::string::npos) {
                    markup.replace(at, name.size(), all);
                }
            }
            by_id("pad")->SetInnerRML(markup);
        }

        // the row in use lights up its button on the picture, and shows when it waits for a press
        bool binding = recompui::config::binding_active();
        int row = binding ? recomp::get_scanned_input_index() : input_row;
        std::string name = row >= 0 ? recomp::get_input_enum_name(static_cast<GameInput>(row)) : "NONE";
        std::string slot = std::to_string(binding ? recompui::config::binding_slot() : -1);
        Rml::Element* form = by_id("controls");
        if (form->GetAttribute<Rml::String>("cur-input", "") != name) {
            form->SetAttribute("cur-input", name);
            for (size_t i = 0; i < recomp::get_num_inputs(); i++) {
                if (Rml::Element* el = by_id("input_" + std::to_string(i))) {
                    el->SetClass("control-option--active", static_cast<int>(i) == row);
                }
            }
        }
        if (form->GetAttribute<Rml::String>("cur-binding-slot", "") != slot) {
            form->SetAttribute("cur-binding-slot", slot);
        }
    }

    void set_input_row(Rml::Element* element) {
        while (element != nullptr && !element->HasAttribute("input")) {
            element = element->GetParentNode();
        }
        input_row = element != nullptr ? element->GetAttribute<int>("input", -1) : -1;
    }

    // ---- mods ----

    std::shared_ptr<const std::vector<ut::Mod>> shown_mods;
    std::string chosen_mod;
    std::string built_list, built_details;
    bool configuring = false;

    int chosen_index() {
        for (size_t i = 0; shown_mods != nullptr && i < shown_mods->size(); i++) {
            if ((*shown_mods)[i].details.mod_id == chosen_mod) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    std::string mod_picture(const std::string& id) {
        static std::vector<std::string> loaded;
        const std::vector<char>& picture = recomp::mods::get_mod_thumbnail(id);
        if (picture.empty()) {
            return "<div class=\"mod__picture\"/>";
        }
        std::string src = "?/mods/" + id + "/thumb.png";
        if (std::find(loaded.begin(), loaded.end(), id) == loaded.end()) {
            loaded.push_back(id);
            recompui::queue_image_from_bytes_file(src, picture);
        }
        return "<img class=\"mod__picture\" src=\"" + rml_escape(src) + "\"/>";
    }

    void build_mods() {
        by_id(page_id(ut::tab_mods))
            ->SetInnerRML("<div class=\"config__form mods\"><div class=\"mods__body\" id=\"mods_body\"></div><div class=\"mods__footer\">" +
                          button("primary", "add_mod", "Install Mods") + "<div style=\"flex: 1 1 auto;\"/>" +
                          button("primary", "rescan", "Refresh") + button("primary", "mods_folder", "Open Mods Folder") + "</div></div>");
        shown_mods = nullptr;
        built_list.clear();
        built_details.clear();
    }

    std::string details_rml(const ut::Mod& mod, size_t index) {
        const auto& details = mod.details;
        bool fixed = ut::game_running() && !details.runtime_toggleable; // until the next start
        std::string out = "<div class=\"mod-details__header\">" + mod_picture(details.mod_id) +
                          "<div class=\"mod__text\"><div class=\"mod-details__name\">" + rml_escape(details.display_name) +
                          "</div><div class=\"mod-details__version\">" + rml_escape(details.version.to_string()) +
                          "</div></div></div><div class=\"mod-details__body\">";
        if (!details.authors.empty()) {
            out += "<p>Authors: ";
            for (size_t i = 0; i < details.authors.size(); i++) {
                out += (i == 0 ? "" : ", ") + rml_escape(details.authors[i]);
            }
            out += "</p>";
        }
        out += "<p>" + rml_escape(details.description.empty() ? details.short_description : details.description) + "</p></div>";
        out += std::string("<div class=\"mod-details__buttons\"><button class=\"switch") + (mod.enabled ? " on" : "") +
               "\" id=\"toggle_mod\" act=\"toggle_mod\"" + (mod.automatic ? " disabled" : "") +
               "><div class=\"switch__floater\"/></button><div class=\"mod-details__note\">";
        if (mod.automatic) {
            out += "A currently enabled mod requires this mod.";
        } else if (mod.waiting) {
            out += mod.enabled ? "On from the next time you start the game." : "Off from the next time you start the game.";
        } else if (fixed) {
            out += "Turning this one on or off takes a restart of the game.";
        }
        out += "</div>";
        // the first of the texture packs wins
        if (index > 0) {
            out += button("tertiary", "move_mod", "Move Up");
        }
        return out + button("secondary", "configure", "Configure", mod.options.options.empty()) + "</div>";
    }

    void update_mods() {
        auto list = ut::mods_list();
        bool running = ut::game_running();
        set_disabled(by_id("rescan"), running);
        Rml::Element* body = by_id("mods_body");
        if (list != shown_mods) {
            shown_mods = list;
            if (chosen_index() < 0) {
                chosen_mod = list->empty() ? "" : list->front().details.mod_id;
                configuring = false;
            }
        }
        int chosen = chosen_index();

        if (configuring) {
            std::string wanted = "configure " + chosen_mod;
            if (built_list != wanted) {
                built_list = wanted;
                std::vector<ut::Option> options = ut::mod_options(chosen);
                body->SetInnerRML("<div class=\"config__form\" style=\"border-top-width: 0dp;\"><div class=\"config__header\"><h3>" +
                                  rml_escape((*list)[chosen].details.display_name) + "</h3>" + button("tertiary", "configured", "Back") +
                                  "</div>" + options_rml(ut::tab_mods, options) + "</div>");
                bind_options(ut::tab_mods, options);
                if (Rml::Element* first = by_id(row_id(ut::tab_mods, 0) + "_0")) {
                    first->Focus();
                }
            }
            update_options(ut::tab_mods);
            return;
        }

        std::string ids = "mods";
        for (const ut::Mod& mod : *list) {
            ids += "\n" + mod.details.mod_id;
        }
        if (ids != built_list) {
            built_list = ids;
            built_details.clear();
            option_pages[ut::tab_mods] = {};
            std::string out;
            if (list->empty()) {
                out = "<div class=\"mods__empty\"><div>You have no mods. Go get some!</div></div>";
            } else {
                out = "<div class=\"mods__list\">";
                for (size_t i = 0; i < list->size(); i++) {
                    const auto& details = (*list)[i].details;
                    std::string n = std::to_string(i);
                    out += "<button class=\"mod\" id=\"mod_" + n + "\" act=\"mod\" mod=\"" + n + "\">" + mod_picture(details.mod_id) +
                           "<div class=\"mod__text\"><div class=\"mod__name\">" + rml_escape(details.display_name) +
                           "</div><div class=\"mod__short\">" + rml_escape(details.short_description) + "</div></div></button>";
                }
                out += "</div><div class=\"mod-details\" id=\"mod_details\"></div>";
            }
            body->SetInnerRML(out);
        }
        for (size_t i = 0; i < list->size(); i++) {
            Rml::Element* entry = by_id("mod_" + std::to_string(i));
            entry->SetClass("enabled", (*list)[i].enabled);
            entry->SetClass("chosen", static_cast<int>(i) == chosen);
        }
        if (chosen >= 0) {
            std::string details = details_rml((*list)[chosen], chosen);
            if (details != built_details) {
                built_details = details;
                // the button that was pressed keeps the focus
                Rml::Element* had = focused();
                std::string id = had != nullptr ? had->GetId() : "";
                by_id("mod_details")->SetInnerRML(details);
                if (Rml::Element* again = id.empty() ? nullptr : by_id(id); again != nullptr && again != focused()) {
                    again->Focus();
                }
            }
        }
    }

    // ---- randomizer ----

    int shown_history = -1;
    std::string shown_status;
    std::optional<rando::Mode> shown_mode;

    std::string field_rml(const char* id, const char* label, const char* type, const char* act) {
        return std::string("<div class=\"config-debug__select-wrapper\"><div class=\"config-debug__select-label\"><div>") + label +
               "</div></div><input type=\"" + type + "\" id=\"" + id + "\" act=\"" + act + "\"/></div>";
    }

    std::string choice_rml(const std::string& id, const char* label, const std::vector<const char*>& choices) {
        std::string out = std::string("<div class=\"config-option\"><label class=\"config-option__title\">") + label +
                          "</label><div class=\"config-option__list\">";
        for (size_t i = 0; i < choices.size(); i++) {
            std::string n = std::to_string(i);
            out += "<input type=\"radio\" act=\"" + id + "\" name=\"" + id + "\" id=\"" + id + "_" + n + "\" value=\"" + n +
                   "\"/><label class=\"config-option__tab-label\" for=\"" + id + "_" + n + "\">" + choices[i] + "</label>";
        }
        return out + "</div></div>";
    }

    void choose(const std::string& id, int choice) {
        syncing = true;
        by_id(id + "_" + std::to_string(choice))->SetAttribute("checked", "");
        syncing = false;
    }

    void build_randomizer() {
        by_id(page_id(ut::tab_randomizer))
            ->SetInnerRML(
                "<div class=\"config__form\"><div class=\"config__hz-wrapper\"><div class=\"config__wrapper overlay-list\">" +
                choice_rml("rando_mode", "Randomizer", { "Off", "Single player", "Archipelago" }) +
                "<div class=\"ap__status\" id=\"ap_status\"></div><div id=\"rando_single\">" +
                field_rml("rando_seed", "Seed", "text", "rando_seed") +
                choice_rml("rando_fights", "Fight logic", { "Normal", "Hard" }) +
                "<p class=\"ap__hint\">Normal expects extra hearts before the harder trials, Hard never does.</p>"
                "<div class=\"ap__buttons\">" + button("primary", "rando_new", "New seed") + "</div></div><div id=\"rando_ap\">" +
                field_rml("ap_server", "Server", "text", "ap_field") + field_rml("ap_slot", "Player", "text", "ap_field") +
                field_rml("ap_password", "Password", "password", "ap_field") +
                choice_rml("ap_start", "Connect when the game starts", { "Off", "On" }) + "<div class=\"ap__buttons\">" +
                button("primary", "ap_connect", "Connect") + button("error", "ap_disconnect", "Disconnect") +
                "</div></div></div><div class=\"config__wrapper ap__history\" id=\"ap_history\"></div></div></div>");
        ap::Settings now = ap::get_settings();
        set_value(by_id("ap_server"), now.server);
        set_value(by_id("ap_slot"), now.slot);
        set_value(by_id("ap_password"), now.password);
        choose("ap_start", now.connect_at_start ? 1 : 0);
        // by position the focus would skip the fields, they start further right
        auto link = [](const char* above, const char* below) {
            by_id(above)->SetProperty("nav-down", std::string("#") + below);
            by_id(below)->SetProperty("nav-up", std::string("#") + above);
        };
        link("rando_seed", "rando_fights_0");
        link("rando_fights_0", "rando_new");
        link("ap_server", "ap_slot");
        link("ap_slot", "ap_password");
        link("ap_password", "ap_start_0");
        link("ap_start_0", "ap_connect");
        by_id("ap_start_1")->SetProperty("nav-up", "#ap_password");
        by_id("ap_start_1")->SetProperty("nav-down", "#ap_connect");
        by_id("rando_fights_1")->SetProperty("nav-up", "#rando_seed");
        by_id("rando_fights_1")->SetProperty("nav-down", "#rando_new");
        shown_mode.reset();
    }

    void connect() {
        ap::Settings to;
        to.server = value_of(by_id("ap_server"));
        to.slot = value_of(by_id("ap_slot"));
        to.password = value_of(by_id("ap_password"));
        to.connect_at_start = by_id("ap_start_1")->HasAttribute("checked");
        ap::connect(to);
    }

    void set_mode(int choice) {
        rando::Settings to = rando::get_settings();
        to.mode = static_cast<rando::Mode>(choice);
        rando::set_settings(to);
        if (to.mode != rando::Mode::Archipelago) {
            ap::disconnect();
        }
    }

    // Digits only, and nothing changes until there are some
    void set_seed(const std::string& text) {
        std::string digits;
        for (char c : text) {
            if (c >= '0' && c <= '9' && digits.size() < 9) digits += c;
        }
        if (!digits.empty()) {
            rando::Settings to = rando::get_settings();
            to.seed = static_cast<uint32_t>(std::stoul(digits));
            rando::set_settings(to);
        }
    }

    void update_randomizer() {
        rando::Settings now = rando::get_settings();
        bool multiworld = now.mode == rando::Mode::Archipelago;
        if (shown_mode != now.mode) {
            shown_mode = now.mode;
            shown_status.clear();
            choose("rando_mode", static_cast<int>(now.mode));
            choose("rando_fights", now.hard_fights ? 1 : 0);
            by_id("rando_single")->SetProperty("display", now.mode == rando::Mode::Single ? "block" : "none");
            by_id("rando_ap")->SetProperty("display", multiworld ? "block" : "none");
            std::string chosen = "#rando_mode_" + std::to_string(static_cast<int>(now.mode));
            const char* below = multiworld ? "#ap_server" : now.mode == rando::Mode::Single ? "#rando_seed" : "none";
            for (const char* id : { "rando_mode_0", "rando_mode_1", "rando_mode_2" }) {
                by_id(id)->SetProperty("nav-down", below);
            }
            by_id("rando_seed")->SetProperty("nav-up", chosen);
            by_id("ap_server")->SetProperty("nav-up", chosen);
        }
        if (by_id("rando_seed") != focused()) {
            set_value(by_id("rando_seed"), std::to_string(now.seed));
        }

        std::string text;
        ap::Status status = ap::get_status(&text);
        bool on = status == ap::Status::Connected || status == ap::Status::Connecting;
        bool good = status == ap::Status::Connected, bad = status == ap::Status::Refused;
        // a single player file stays one whatever is chosen here
        if (!multiworld || rando::get_file().kind == rando::File::Single) {
            std::string file = rando::status(&good);
            text = multiworld ? file + " " + text : file;
            bad = false;
        }
        std::string key = std::to_string(static_cast<int>(status)) + text;
        if (key != shown_status) {
            shown_status = key;
            Rml::Element* line = by_id("ap_status");
            line->SetInnerRML(rml_escape(text));
            line->SetClass("good", good);
            line->SetClass("bad", bad);
            by_id("ap_connect")->GetFirstChild()->SetInnerRML(on ? "Reconnect" : "Connect");
            by_id("ap_disconnect")->SetProperty("display", on ? "block" : "none");
        }
        int number = 0;
        std::deque<std::string> history = ut::message_history(&number);
        if (number != shown_history) {
            shown_history = number;
            std::string out = history.empty() ? "<p>Items that are found show up here.</p>" : "";
            for (const std::string& line : history) {
                out += "<div class=\"ap__line\">" + rml_escape(line) + "</div>";
            }
            by_id("ap_history")->SetInnerRML(out);
        }
    }

    // ---- debug ----

    std::string debug_option(const char* label, const std::string& controls, const char* act) {
        std::string out = std::string("<div class=\"config-debug-option\"><label class=\"config-debug-option__label\"><div>") + label +
                          "</div></label><div class=\"config-debug__option-split\"><div class=\"config-debug__option-controls\">" + controls +
                          "</div>";
        if (act != nullptr) {
            out += std::string("<div class=\"config-debug__option-trigger\"><button class=\"icon-button icon-button--success\" id=\"") + act +
                   "\" act=\"" + act + "\"><img src=\"?/overlay/icons/Arrow.png\"/></button></div>";
        }
        return out + "</div></div>";
    }

    std::string select_rml(const char* id, const char* label) {
        return std::string("<div class=\"config-debug__select-wrapper\"><div class=\"config-debug__select-label\"><div>") + label +
               "</div></div><select id=\"" + id + "\" act=\"" + id + "\"></select></div>";
    }

    std::string on_off_rml(const char* id, const char* label) {
        std::string name = id;
        return "<div class=\"config-debug__select-wrapper config-option__list\"><div class=\"config-debug__select-label\"><div>" +
               std::string(label) + "</div></div><input type=\"radio\" act=\"" + name + "\" name=\"" + name + "\" id=\"" + name +
               "_on\" value=\"1\"/><label class=\"config-option__tab-label\" for=\"" + name + "_on\">On</label><input type=\"radio\" act=\"" +
               name + "\" name=\"" + name + "\" id=\"" + name + "_off\" value=\"0\" checked/><label class=\"config-option__tab-label\" for=\"" +
               name + "_off\">Off</label></div>";
    }

    void fill_select(const char* id, int count, const std::function<std::string(int)>& name) {
        auto* select = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(by_id(id));
        syncing = true;
        select->RemoveAll();
        for (int i = 0; i < count; i++) {
            select->Add(rml_escape(name(i)), std::to_string(i));
        }
        select->SetSelection(0);
        syncing = false;
    }

    void fill_entrances() {
        int area = std::atoi(value_of(by_id("debug_area")).c_str());
        fill_select("debug_entrance", ut::debug_entrance_count(area), [](int i) { return "Entrance " + std::to_string(i + 1); });
    }

    void build_debug() {
        std::string hour = "<div class=\"config-option__range-wrapper config-debug__select-wrapper config-option__list\"><div "
                           "class=\"config-debug__select-label\"><div id=\"debug_hour_value\">Hour: 12</div></div><input type=\"range\" "
                           "class=\"nav-vert\" id=\"debug_hour\" act=\"debug_hour\" min=\"0\" max=\"23\" step=\"1\" value=\"12\" "
                           "style=\"tab-index: auto; focus: auto;\"/></div>";
        by_id(page_id(ut::tab_debug))
            ->SetInnerRML(
                "<div class=\"config__form\"><div class=\"config__wrapper\"><div class=\"config-debug overlay-list\"><div class=\"debug-note\" "
                "id=\"debug_note\">Start the game first.</div>" +
                debug_option("Warp", select_rml("debug_area", "Area") + select_rml("debug_entrance", "Entrance"), "do_warp") +
                debug_option("Give item", select_rml("debug_item", "Item"), "do_give") + debug_option("Set time", hour, "do_time") +
                debug_option("Fill hearts and magic", "", "do_fill") +
                debug_option("Cheats", on_off_rml("endless_health", "Endless hearts") + on_off_rml("endless_magic", "Endless magic"), nullptr) +
                "</div></div></div>");
        fill_select("debug_area", ut::debug_area_count(), [](int i) { return std::string(ut::debug_area_name(i)); });
        fill_entrances();
        const std::vector<std::string>& items = ut::debug_items();
        fill_select("debug_item", static_cast<int>(items.size()), [&](int i) { return items[i]; });
    }

    void update_debug() {
        bool running = ut::game_running();
        by_id("debug_note")->SetProperty("display", running ? "none" : "block");
        for (const char* id : { "do_warp", "do_give", "do_time", "do_fill" }) {
            set_disabled(by_id(id), !running);
        }
    }

    int selected(const char* id) {
        return std::atoi(value_of(by_id(id)).c_str());
    }

    // ---- events ----

    void leave_configure() {
        configuring = false;
        actions.push_back([] {
            if (Rml::Element* back = by_id("configure")) {
                back->Focus();
            }
        });
    }

    void clicked(const std::string& act, Rml::Element* element) {
        auto chosen = [] { return chosen_mod; };
        if (act == "close") {
            recompui::close_overlay();
        } else if (act == "booklet") {
            recompui::open_booklet();
        } else if (act == "quit") {
            recompui::ask_to_quit();
        } else if (act == "device") {
            device = device == InputDevice::Keyboard ? InputDevice::Controller : InputDevice::Keyboard;
            build_controls();
            by_id("device")->Focus();
        } else if (act == "reset_controls") {
            recomp::reset_input_bindings(device);
        } else if (act == "bind") {
            recompui::config::binding_device() = device;
            recompui::config::begin_binding(static_cast<GameInput>(element->GetAttribute<int>("input", 0)),
                                            element->GetAttribute<int>("bind-slot", 0), true);
        } else if (act == "clear") {
            GameInput input = static_cast<GameInput>(element->GetAttribute<int>("input", 0));
            if (only_in_menus(input)) {
                recomp::reset_single_input_binding(device, input);
            } else {
                for (size_t slot = 0; slot < recomp::bindings_per_input; slot++) {
                    recomp::set_input_binding(input, slot, device, {});
                }
            }
        } else if (act == "mod") {
            size_t index = element->GetAttribute<int>("mod", 0);
            if (shown_mods != nullptr && index < shown_mods->size()) {
                chosen_mod = (*shown_mods)[index].details.mod_id;
            }
        } else if (act == "toggle_mod") {
            if (int index = chosen_index(); index >= 0) {
                ut::post([id = chosen(), on = !(*shown_mods)[index].enabled] { ut::mods_enable(id, on); });
            }
        } else if (act == "move_mod") {
            ut::post([id = chosen()] { ut::mods_move_up(id); });
        } else if (act == "configure") {
            configuring = chosen_index() >= 0;
        } else if (act == "configured") {
            leave_configure();
        } else if (act == "add_mod") {
            ut::post(ut::mods_add);
        } else if (act == "rescan") {
            ut::post(ut::mods_rescan);
        } else if (act == "mods_folder") {
            ut::post(ut::mods_open_folder);
        } else if (act == "ap_connect") {
            connect();
        } else if (act == "ap_disconnect") {
            ap::disconnect();
        } else if (act == "rando_new") {
            rando::Settings to = rando::get_settings();
            to.seed = rando::new_seed();
            rando::set_settings(to);
        } else if (act == "do_warp") {
            ut::debug_warp(selected("debug_area"), selected("debug_entrance"));
            recompui::close_overlay();
        } else if (act == "do_give") {
            ut::debug_give(selected("debug_item"));
        } else if (act == "do_time") {
            ut::debug_time(selected("debug_hour"));
        } else if (act == "do_fill") {
            ut::debug_refill();
        }
    }

    void changed(const std::string& act, Rml::Element* element) {
        if (act == "option") {
            option_changed(element);
        } else if (act == "rando_mode" && element->HasAttribute("checked")) {
            set_mode(std::atoi(value_of(element).c_str()));
        } else if (act == "rando_seed") {
            set_seed(value_of(element));
        } else if (act == "rando_fights" && element->HasAttribute("checked")) {
            rando::Settings to = rando::get_settings();
            to.hard_fights = value_of(element) == "1";
            rando::set_settings(to);
        } else if (act == "debug_area") {
            actions.push_back(fill_entrances);
        } else if (act == "debug_hour") {
            by_id("debug_hour_value")->SetInnerRML("Hour: " + std::to_string(selected("debug_hour")));
        } else if (act == "endless_health" && element->HasAttribute("checked")) {
            ut::endless_health = value_of(element) == "1";
        } else if (act == "endless_magic" && element->HasAttribute("checked")) {
            ut::endless_magic = value_of(element) == "1";
        }
    }

    class OverlayListener : public Rml::EventListener {
        void ProcessEvent(Rml::Event& event) override {
            Rml::Element* target = event.GetTargetElement();
            Rml::Element* actor = target;
            while (actor != nullptr && !actor->HasAttribute("act")) {
                actor = actor->GetParentNode();
            }
            std::string act = actor != nullptr ? actor->GetAttribute<Rml::String>("act", "") : "";
            switch (event.GetId()) {
                case Rml::EventId::Click:
                    if (target->GetId() == "backdrop") {
                        actions.push_back(recompui::close_overlay);
                    } else if (actor != nullptr && !actor->HasAttribute("disabled")) {
                        // the page may be built again before its turn
                        actions.push_back([act, id = actor->GetId(), actor = actor->GetObserverPtr()] {
                            if (actor) {
                                clicked(act, actor.get());
                            }
                        });
                    }
                    break;
                case Rml::EventId::Change:
                    uncheck_others(target);
                    if (syncing || actor != target) {
                        break;
                    }
                    if (act == "ap_field") {
                        // Enter connects
                        if (event.GetParameter<bool>("linebreak", false)) {
                            actions.push_back(connect);
                        }
                        break;
                    }
                    changed(act, target);
                    break;
                case Rml::EventId::Mouseover:
                    if (!ut::menu_pointer()) {
                        break;
                    }
                    [[fallthrough]];
                case Rml::EventId::Focus:
                    describe(target);
                    set_input_row(target);
                    // moving along the tabs with keys or a controller turns the pages
                    if (event.GetId() == Rml::EventId::Focus && target->GetId().rfind("tab_", 0) == 0 && !ut::menu_pointer()) {
                        tabs->SetActiveTab(std::atoi(target->GetId().c_str() + 4));
                    }
                    if (event.GetId() == Rml::EventId::Focus && act == "mod" && !ut::menu_pointer()) {
                        clicked(act, actor);
                    }
                    break;
                default: break;
            }
        }
    } listener;

    void turn_page(int by) {
        int next = (tabs->GetActiveTab() + by + ut::num_tabs) % ut::num_tabs;
        tabs->SetActiveTab(next);
        by_id("tab_" + std::to_string(next))->Focus();
    }

    bool on_tab() {
        Rml::Element* on = focused();
        return on != nullptr && on->GetId().rfind("tab_", 0) == 0;
    }

    bool in_mod_details(Rml::Element* element) {
        while (element != nullptr && element->GetId() != "mod_details") {
            element = element->GetParentNode();
        }
        return element != nullptr;
    }

    // Down from the tabs goes to the top of the page, wherever that is
    void enter_page() {
        Rml::ElementList found;
        by_id(page_id(tabs->GetActiveTab()))->QuerySelectorAll(found, "input, select, button");
        for (Rml::Element* element : found) {
            if (!element->HasAttribute("disabled") && element->IsVisible(true) && element->Focus()) {
                element->ScrollIntoView(false);
                return;
            }
        }
    }

    // By position the focus would skip the sliders, they start further right than the choices
    bool move_row(int by) {
        Rml::Element* on = focused();
        if (on == nullptr || on->GetAttribute<Rml::String>("act", "") != "option") {
            return false;
        }
        std::vector<Row>& rows = option_pages[on->GetAttribute<int>("page", 0)].rows;
        for (int i = on->GetAttribute<int>("row", 0) + by; i >= 0 && i < static_cast<int>(rows.size()); i += by) {
            Row& row = rows[i];
            int choice = std::clamp(row.shown.value_or(0), 0, static_cast<int>(row.controls.size()) - 1);
            if (row.visible && row.controls[choice]->Focus()) {
                row.root->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
                return true;
            }
        }
        if (by < 0) { // the top one
            if (Rml::Element* back = by_id("configured")) { // over the options of a mod
                back->Focus();
                return true;
            }
            by_id("tab_" + std::to_string(tabs->GetActiveTab()))->Focus();
        }
        return true;
    }

    // Up and down can end on another choice of the same row, that's no move
    void stay_if_same_row(Rml::Element* before) {
        Rml::String name = before != nullptr ? before->GetAttribute<Rml::String>("name", "") : "";
        if (!name.empty() && focused() != before && focused()->GetAttribute<Rml::String>("name", "") == name) {
            before->Focus();
        }
    }

    // the menu keys as the keys RmlUi moves the focus with
    void press(recompui::MenuKey key) {
        using recompui::MenuKey;
        Rml::Context* context = doc->GetContext();
        auto send = [&](Rml::Input::KeyIdentifier id) { context->ProcessKeyDown(id, 0); };
        switch (key) {
            case MenuKey::Up: {
                if (move_row(-1)) {
                    break;
                }
                Rml::Element* before = focused();
                int page = tabs->GetActiveTab();
                send(Rml::Input::KI_UP);
                stay_if_same_row(before);
                if (on_tab()) { // the page's own, not the one that's straight above
                    by_id("tab_" + std::to_string(page))->Focus();
                }
                if (focused() == before && before != nullptr && before->GetAttribute<int>("input", -1) == 0) {
                    by_id("device")->Focus();
                }
                if (focused() == before && !on_tab() && before != nullptr && before->GetTagName() != "select") {
                    by_id("tab_" + std::to_string(tabs->GetActiveTab()))->Focus();
                }
                break;
            }
            case MenuKey::Down:
                if (on_tab()) {
                    enter_page();
                } else if (!move_row(1)) {
                    Rml::Element* before = focused();
                    send(Rml::Input::KI_DOWN);
                    stay_if_same_row(before);
                    // the controls scroll by themselves, which RmlUi doesn't move the focus into
                    if (focused() == before && before != nullptr &&
                        (before->GetId() == "device" || before->GetId() == "reset_controls")) {
                        by_id("binding_0_0")->Focus();
                    }
                }
                break;
            case MenuKey::Left: {
                Rml::Element* before = focused();
                send(Rml::Input::KI_LEFT);
                if (focused() == before && in_mod_details(before)) {
                    by_id("mod_" + std::to_string(chosen_index()))->Focus();
                }
                break;
            }
            case MenuKey::Right:
                // the buttons of a mod are at the bottom, not next to it
                if (Rml::Element* on = focused(); on != nullptr && on->IsClassSet("mod")) {
                    for (const char* id : { "toggle_mod", "configure", "move_mod" }) {
                        Rml::Element* button = by_id(id);
                        if (button != nullptr && !button->HasAttribute("disabled")) {
                            button->Focus();
                            break;
                        }
                    }
                } else {
                    send(Rml::Input::KI_RIGHT);
                }
                break;
            case MenuKey::Accept: send(Rml::Input::KI_RETURN); break;
            case MenuKey::PrevTab: turn_page(-1); break;
            case MenuKey::NextTab: turn_page(1); break;
            case MenuKey::Back:
            case MenuKey::Start:
                if (configuring && tabs->GetActiveTab() == ut::tab_mods) {
                    leave_configure();
                } else {
                    recompui::close_overlay();
                }
                break;
            default: break;
        }
        static const bool trace = getenv("MENU_TRACE") != nullptr;
        if (Rml::Element* on = trace ? focused() : nullptr) {
            fprintf(stderr, "menu: page %d, focus %s\n", tabs->GetActiveTab(), on->GetId().c_str());
        }
    }

    // A single step at a time takes long over a wide slider
    int steps_held() {
        Rml::Element* on = focused();
        bool slider = on != nullptr && on->GetAttribute<Rml::String>("type", "") == "range";
        return slider && repeats > 10 ? 4 : 1;
    }

    bool is_menu_button(const SDL_Event& event) {
        if (event.type != SDL_CONTROLLERBUTTONDOWN) {
            return false;
        }
        recomp::InputField pressed{ static_cast<uint32_t>(recompui::MenuBindingType::ControllerDigital), event.cbutton.button };
        for (size_t slot = 0; slot < recomp::bindings_per_input; slot++) {
            if (recomp::get_input_binding(GameInput::TOGGLE_MENU, slot, InputDevice::Controller) == pressed) {
                return true;
            }
        }
        return false;
    }
} // namespace

void recompui::init_overlay() {
    for (const char* icon : { "Arrow", "Book", "ButtonLarge", "ButtonMedium", "ButtonSmall", "DPad", "DPadArrow", "Map", "Quit", "RecordBorder",
                              "Reset", "Shield", "Target", "Trash", "X" }) {
        image_src(std::string("overlay/icons/") + icon + ".png");
    }
    std::ifstream pad{ tml::get_asset_path("overlay/pad.rml") };
    pad_markup.assign(std::istreambuf_iterator<char>(pad), {});
}

// in the first update, as its pictures can only be loaded while a frame is drawn
static void load_overlay() {
    layer = recompui::load_layer(tml::get_asset_path("overlay/overlay.rml"), true, true, false);
    doc = layer->document;
    tabs = rmlui_dynamic_cast<Rml::ElementTabSet*>(by_id("tabs"));
    auto option_page = [](int tab, const std::vector<ut::Option>& options) {
        by_id(page_id(tab))->SetInnerRML("<div class=\"config__form\">" + options_rml(tab, options) + "</div>");
        bind_options(tab, options);
    };
    option_page(ut::tab_general, ut::general_options());
    option_page(ut::tab_graphics, ut::graphics_options());
    option_page(ut::tab_sound, ut::sound_options());
    build_controls();
    build_mods();
    build_randomizer();
    build_debug();
    for (Rml::EventId id : { Rml::EventId::Click, Rml::EventId::Change, Rml::EventId::Mouseover }) {
        doc->AddEventListener(id, &listener);
    }
    // this one doesn't bubble
    doc->AddEventListener(Rml::EventId::Focus, &listener, true);
}

bool recompui::overlay_open() {
    return layer != nullptr && is_layer_shown(layer);
}

void recompui::open_overlay(int tab) {
    if (tab >= 0) {
        tabs->SetActiveTab(tab);
    }
    if (!overlay_open()) {
        ut::hitch_note("menu opened");
        repeater = {};
        // the controls of what opened it
        if (device != recomp::get_last_input_device()) {
            device = recomp::get_last_input_device();
            build_controls();
        }
        show_layer(layer);
    }
    by_id("tab_" + std::to_string(tabs->GetActiveTab()))->Focus();
}

void recompui::close_overlay() {
    if (overlay_open()) {
        if (config::binding_active()) {
            recomp::cancel_scanning_input();
        }
        repeater = {};
        ut::set_menu_typing(false);
        hide_layer(layer);
    }
}

bool recompui::overlay_event(const SDL_Event& event) {
    if (layer == nullptr) {
        return false;
    }
    bool key_down = event.type == SDL_KEYDOWN;
    SDL_Scancode key = key_down ? event.key.keysym.scancode : SDL_SCANCODE_UNKNOWN;
    if (key == SDL_SCANCODE_F8 && !event.key.repeat && !dialog_open()) {
        if (overlay_open()) {
            close_overlay();
        } else {
            open_overlay(ut::tab_randomizer);
        }
        return true;
    }
    if (!overlay_open()) {
        if (dialog_open() || launcher_shown()) {
            return false;
        }
        if ((key == SDL_SCANCODE_ESCAPE && !event.key.repeat) || is_menu_button(event)) {
            open_overlay();
            return true;
        }
        return false;
    }
    if (dialog_open()) {
        return false;
    }

    if (std::optional<MenuRelease> release = menu_release(event)) {
        repeater.release(release->horizontal, release->vertical);
    }
    if (key_down) {
        if (key == SDL_SCANCODE_ESCAPE) {
            if (!event.key.repeat) { // still held from opening the menu
                press(MenuKey::Start);
            }
            return true;
        }
        if (is_text_field(focused()) && key != SDL_SCANCODE_UP && key != SDL_SCANCODE_DOWN) {
            return false;
        }
        if (key == SDL_SCANCODE_Q || key == SDL_SCANCODE_PAGEUP) {
            press(MenuKey::PrevTab);
            return true;
        }
        if (key == SDL_SCANCODE_E || key == SDL_SCANCODE_PAGEDOWN) {
            press(MenuKey::NextTab);
            return true;
        }
    }
    std::optional<MenuPress> pressed = menu_press(event, MenuStyle::Settings);
    if (!pressed) {
        return key_down;
    }
    if (pressed->held) {
        repeater.hold(pressed->key, clock::now());
        repeats = 0;
    }
    press(pressed->key);
    return true;
}

void recompui::update_overlay() {
    if (layer == nullptr) {
        load_overlay();
    }
    if (!overlay_open()) {
        actions.clear();
        return;
    }
    std::vector<std::function<void()>> now = std::move(actions);
    actions.clear();
    for (const auto& action : now) {
        action();
    }
    if (std::optional<MenuKey> held = repeater.poll(clock::now())) {
        repeats++;
        for (int i = 0; i < steps_held(); i++) {
            press(*held);
        }
    }
    if (!overlay_open()) {
        return;
    }

    switch (tabs->GetActiveTab()) {
        case ut::tab_controls: update_controls(); break;
        case ut::tab_mods: update_mods(); break;
        case ut::tab_randomizer: update_randomizer(); break;
        case ut::tab_debug: update_debug(); break;
        default: update_options(tabs->GetActiveTab()); break;
    }

    Rml::Element* window = by_id("window");
    if (ut::menu_pointer() != window->HasAttribute("mouse-active")) {
        if (ut::menu_pointer()) {
            window->SetAttribute("mouse-active", "");
        } else {
            window->RemoveAttribute("mouse-active");
        }
    }
    ut::set_menu_typing(is_text_field(focused()));

    bool pad = recomp::get_last_input_device() == InputDevice::Controller;
    std::string accept = pad ? recomp::get_input_binding(GameInput::ACCEPT_MENU, 0, InputDevice::Controller).to_string() : PF_KEYBOARD_ENTER;
    std::string exit = pad ? recomp::get_input_binding(GameInput::TOGGLE_MENU, 0, InputDevice::Controller).to_string() : PF_KEYBOARD_ESCAPE;
    std::string hints;
    for (auto [label, glyph] : { std::pair<const char*, std::string>{ "Navigate", pad ? PF_DPAD : PF_KEYBOARD_ARROWS },
                                 { "Page", pad ? PF_XBOX_LEFT_SHOULDER PF_XBOX_RIGHT_SHOULDER : PF_KEYBOARD_Q PF_KEYBOARD_E },
                                 { "Accept", accept },
                                 { "Exit", exit } }) {
        hints += std::string("<label><span>") + label + "</span><span class=\"prompt-font-sm\">" + glyph + "</span></label>";
    }
    if (hints != shown_hints) {
        shown_hints = hints;
        by_id("hints")->SetInnerRML(hints);
    }
}
