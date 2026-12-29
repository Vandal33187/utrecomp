#include "options.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

#include "../ui/ui_rml.h"
#include "mods.h"
#include "settings.h"

using namespace ultramodern::renderer;
using ut::Option;
using ut::settings;

namespace {
// ---- settings ----

template <typename T> void set(T ut::Settings::*member, T value) {
    settings.*member = value;
    ut::post(ut::settings_changed);
}

Option choice(const char* label, const char* about, std::vector<std::string> choices, std::function<int()> get,
              std::function<void(int)> change) {
    Option option;
    option.label = label;
    option.about = about;
    option.choices = std::move(choices);
    option.get = std::move(get);
    option.set = std::move(change);
    return option;
}

Option toggle(const char* label, const char* about, bool ut::Settings::*member) {
    return choice(label, about, { "On", "Off" }, [=] { return settings.*member ? 0 : 1; }, [=](int to) { set(member, to == 0); });
}

Option slider(const char* label, const char* about, int min, int max, int step, std::function<int()> get,
              std::function<void(int)> change) {
    Option option;
    option.kind = Option::Slider;
    option.label = label;
    option.about = about;
    option.min = min;
    option.max = max;
    option.step = step;
    option.unit = "%";
    option.get = std::move(get);
    option.set = std::move(change);
    return option;
}

Option slider(const char* label, const char* about, int min, int max, int step, int ut::Settings::*member) {
    return slider(label, about, min, max, step, [=] { return settings.*member; }, [=](int to) { set(member, to); });
}

Option slider(const char* label, const char* about, int min, int max, int step, float ut::Settings::*member) {
    return slider(label, about, min, max, step, [=] { return (int)std::lround(settings.*member * 100); },
                  [=](int to) { set(member, to / 100.0f); });
}

Option invert(const char* label, const char* about, int ut::Settings::*member) {
    return choice(label, about, { "None", "Invert X", "Invert Y", "Both" }, [=] { return settings.*member & 3; },
                  [=](int to) { set(member, to); });
}

Option for_controls(Option option) {
    option.controls = true;
    return option;
}

// ---- graphics ----

// Changes happen on the main thread, this is how it will be once they have
GraphicsConfig staged;
std::atomic_int pending = 0;

const GraphicsConfig& graphics() {
    if (pending == 0) staged = get_graphics_config();
    return staged;
}

void change(std::function<void(GraphicsConfig&)> f) {
    graphics();
    f(staged);
    pending++;
    ut::post([f] {
        ut::change_graphics(f);
        pending--;
    });
}

template <typename E> Option graphics_choice(const char* label, const char* about, std::vector<std::string> choices, E GraphicsConfig::*member) {
    return choice(label, about, std::move(choices), [=] { return (int)(graphics().*member); },
                  [=](int to) { change([=](GraphicsConfig& g) { g.*member = (E)to; }); });
}
} // namespace

const std::vector<Option>& ut::general_options() {
    static const std::vector<Option> options = [] {
        std::vector<Option> out;
        out.push_back(choice("Targeting Mode",
                             "<b>Switch</b> keeps the target until you press the target button again, <b>Hold</b> only while you hold it."
                             "<br/><br/>This is the same option as the one in the game's file select.",
                             { "Switch", "Hold" }, [] { return ut::get_hold_targeting() ? 1 : 0; },
                             [](int to) { ut::post([=] { ut::set_hold_targeting(to == 1); }); }));
        out.back().visible = ut::game_running;
        out.push_back(toggle("Autosaving",
                             "Saves the way the pause menu does, every two minutes and soon after you enter another area. It waits while "
                             "a cutscene or a conversation is going on.<br/><br/><b>It writes to the file you're playing</b>, so leave "
                             "this off if you want to choose what gets kept.",
                             &Settings::autosave));
        out.push_back(toggle("Launcher at Start",
                             "Shows the launcher every time. Without it, the game starts right away once its ROM is there.",
                             &Settings::launcher));
        out.push_back(toggle("Check for Updates",
                             "The launcher asks GitHub if there's a newer version of the port and shows it in its list. Nothing about you is sent.",
                             &Settings::update_check));
        out.push_back(toggle("Instant Put Away",
                             "The A button offers <b>Put Away</b> as soon as it has nothing else to do. Otherwise that takes a second.",
                             &Settings::put_away_now));
        out.push_back(toggle("Advance Text with B",
                             "B goes to the next text box like A does, and holding it goes through them by itself. It stops at questions. Without it, B only finishes the text.",
                             &Settings::hold_b_for_text));
        out.push_back(choice("Hide HUD", "Auto fades out in 1 second when you put away what you hold and fades in over 0.5 seconds when you take out any item or weapon, target something, open a D-pad submenu, pause the game or an enemy is within 5 m. The hearts and the magic bar stay while they aren't full, the rupees show while you buy something, and all of it without a sword.",
                             { "No", "Yes", "Auto" }, [] { return settings.hide_hud; },
                             [](int i) { set(&Settings::hide_hud, i); }));
        out.push_back(toggle("Extra Bindings on the HUD",
                             "Shows what you put on Extra 1 to 0 at the bottom of the screen. Off hides them there, "
                             "they work without it as well. The D-pad stays.",
                             &Settings::show_extra_items));
        out.push_back(choice("D-pad",
                             "<b>Original</b> opens the game's own menus for swords, shields, tunics and boots.<br/><b>Items</b> lets you put items "
                             "and equipment on the D-pad: press a direction on it in the pause menu, like a C button.<br/><b>Items + Hold</b> does "
                             "both. A short press uses the item when you let go, holding the direction opens the game's menu.",
                             { "Original", "Items", "Items + Hold" }, [] { return settings.dpad; }, [](int i) { set(&Settings::dpad, i); }));
        out.push_back(toggle("Hide Version Number", "Leaves out the version of Ultimate Trial in the pause menu.", &Settings::hide_version));
        out.push_back(toggle("Hide Rainbow Text", "Text keeps its normal color while you wear the Rainbow Tunic.", &Settings::plain_text));
        out.push_back(toggle("Analog Camera",
                             "The right stick turns the camera around Link, and aims in first person. Targeting brings back the "
                             "game's own camera.<br/><br/><b>The right stick doesn't press the C buttons while this is on.</b> C left, down and "
                             "right are also on Y, B and the right bumper.",
                             &Settings::free_camera));
        out.push_back(slider("Analog Camera Speed", "How fast the right stick turns the camera.", 20, 300, 10, &Settings::camera_speed));
        out.push_back(invert("Analog Camera Inversion", "Reverses the right stick camera.", &Settings::camera_invert));
        out.push_back(for_controls(slider("Gyro Sensitivity",
                                          "Tilt the controller to aim in first person. At 100% the view turns as far as the controller "
                                          "does, <b>0% turns it off</b>.<br/><br/>The controller needs a motion sensor. On a Steam Deck, "
                                          "set the gyro to act as a mouse in Steam's controller settings instead.",
                                          0, 500, 10, &Settings::gyro_sensitivity)));
        out.push_back(for_controls(slider("Mouse Sensitivity", "How fast the mouse aims in first person.", 10, 500, 10,
                                          &Settings::mouse_sensitivity)));
        out.push_back(for_controls(choice("Mouse Inversion", "With <b>Invert Y</b>, moving the mouse up looks down.", { "None", "Invert Y" },
                                          [] { return settings.mouse_invert_y ? 1 : 0; },
                                          [](int to) { set(&Settings::mouse_invert_y, to == 1); })));
        out.push_back(for_controls(invert("Aiming Inversion", "What the stick does while aiming or looking around in first person. With <b>None</b>, up looks up. The original game looks down instead, that's <b>Invert Y</b>.",
                                          &Settings::aim_invert)));
        out.push_back(for_controls(slider("Rumble Strength", "How strongly the controller rumbles. <b>0% turns it off.</b>", 0, 100, 5,
                                          &Settings::rumble)));
        out.push_back(for_controls(slider("Joystick Deadzone",
                                          "How far a stick has to move before it does anything. Raise it if Link walks by himself.", 0, 90, 1,
                                          &Settings::deadzone)));
        out.push_back(for_controls(toggle("Background Input",
                                          "Controllers keep working while another window is in front.<br/><br/><b>This doesn't change the "
                                          "keyboard.</b>",
                                          &Settings::background_input)));
        return out;
    }();
    return options;
}

const std::vector<Option>& ut::graphics_options() {
    static const std::vector<Option> options = [] {
        std::vector<Option> out;
        out.push_back(graphics_choice("Resolution",
                                      "What the game is drawn at. <b>Original</b> is the N64's 240 lines, <b>Auto</b> matches your window.",
                                      { "Original", "Original 2x", "Auto" }, &GraphicsConfig::res_option));
        out.push_back(choice("Downsampling Quality",
                             "Draws at a higher resolution and scales it down, for smoother edges.", { "Off", "2x", "4x" },
                             [] { int level = graphics().ds_option; return level >= 4 ? 2 : level >= 2 ? 1 : 0; },
                             [](int to) { change([=](GraphicsConfig& g) { g.ds_option = 1 << to; }); }));
        out.back().visible = [] { return graphics().res_option != Resolution::Auto; };
        out.push_back(graphics_choice("Aspect Ratio",
                                      "<b>Expand</b> shows more on the sides of a wide screen.<br/><br/>The game's own options and F10 "
                                      "change this too.",
                                      { "Original", "Expand" }, &GraphicsConfig::ar_option));
        out.push_back(graphics_choice("HUD Placement",
                                      "Where hearts, buttons and the map are when the aspect ratio is <b>Expand</b>.<br/><br/><b>Original</b> "
                                      "keeps them in the middle like on a 4:3 screen, <b>16:9</b> as far apart as on a widescreen, "
                                      "<b>Edges</b> puts them at the sides of the window.",
                                      { "Original", "16:9", "Edges" }, &GraphicsConfig::hr_option));
        out.push_back(graphics_choice("Window Mode", "F11 and Alt+Enter change this too.", { "Windowed", "Fullscreen" },
                                      &GraphicsConfig::wm_option));
        out.push_back(graphics_choice("Framerate",
                                      "The game runs at 20 frames per second and the frames in between are added. <b>Display</b> fills every "
                                      "refresh of your screen, <b>Original</b> adds none and reacts slightly sooner.<br/><br/>F9 changes "
                                      "this too.",
                                      { "Original", "Display", "Manual" }, &GraphicsConfig::rr_option));
        out.push_back(slider("Target Framerate", "Frames per second to show.", 20, 240, 5, [] { return graphics().rr_manual_value; },
                             [](int to) { change([=](GraphicsConfig& g) { g.rr_manual_value = to; }); }));
        out.back().unit = "";
        out.back().visible = [] { return graphics().rr_option == RefreshRate::Manual; };
        out.push_back(graphics_choice("MS Anti-Aliasing", "Smooths the edges of models. Higher costs more.", { "None", "2x", "4x", "8x" },
                                      &GraphicsConfig::msaa_option));
        return out;
    }();
    return options;
}

const std::vector<Option>& ut::sound_options() {
    static const std::vector<Option> options = {
        slider("Main Volume", "Everything. The - and = keys change this too.", 0, 100, 1, &Settings::volume),
        slider("Background Music Volume", "Background music and fanfares.", 0, 100, 1, &Settings::music),
        slider("Effects Volume", "Everything that isn't music.", 0, 100, 1, &Settings::effects),
    };
    return options;
}

std::vector<Option> ut::mod_options(size_t index) {
    namespace mods = recomp::mods;
    std::vector<Option> out;
    auto list = mods_list();
    if (index >= list->size()) return out;
    const std::string id = (*list)[index].details.mod_id;
    // the value it has now, the list is made anew after every change
    auto value = [index](size_t i) -> mods::ConfigValueVariant {
        auto now = mods_list();
        return index < now->size() && i < (*now)[index].values.size() ? (*now)[index].values[i] : mods::ConfigValueVariant{};
    };
    const auto& items = (*list)[index].options.options;
    for (size_t i = 0; i < items.size(); i++) {
        const mods::ConfigOption& item = items[i];
        Option option;
        option.label = item.name;
        option.about = recompui::rml_escape(item.description);
        auto store = [id, name = item.id](mods::ConfigValueVariant to) { ut::post([=] { ut::mods_set_option(id, name, to); }); };
        if (auto* choices = std::get_if<mods::ConfigOptionEnum>(&item.variant); choices != nullptr && !choices->options.empty()) {
            option.choices = choices->options;
            option.get = [value, i, first = choices->default_value, last = (uint32_t)choices->options.size() - 1] {
                auto now = value(i);
                const uint32_t* set = std::get_if<uint32_t>(&now);
                return (int)std::min(set != nullptr ? *set : first, last);
            };
            option.set = [store](int to) { store((uint32_t)to); };
        } else if (auto* number = std::get_if<mods::ConfigOptionNumber>(&item.variant); number != nullptr && number->max > number->min) {
            // counted in steps when a whole number can't hold the value
            bool whole = number->precision <= 0 && number->step >= 1;
            double step = number->step > 0 ? number->step : (number->max - number->min) / 100;
            double low = number->min, scale = whole ? 1 : step;
            option.kind = Option::Slider;
            option.min = whole ? (int)number->min : 0;
            option.max = whole ? (int)number->max : (int)std::lround((number->max - number->min) / step);
            option.step = whole ? (int)step : 1;
            option.unit = number->percent ? "%" : "";
            if (!whole) {
                option.show = [=, places = std::max(number->precision, 0), unit = option.unit](int v) {
                    char text[48];
                    snprintf(text, sizeof(text), "%.*f", places, low + v * scale);
                    return text + unit;
                };
            }
            option.get = [=, first = number->default_value] {
                auto now = value(i);
                const double* set = std::get_if<double>(&now);
                double v = set != nullptr ? *set : first;
                return (int)std::lround(whole ? v : (v - low) / scale);
            };
            option.set = [=](int to) { store(whole ? (double)to : low + to * scale); };
        } else if (auto* text = std::get_if<mods::ConfigOptionString>(&item.variant)) {
            option.kind = Option::Text;
            option.get_text = [value, i, first = text->default_value] {
                auto now = value(i);
                const std::string* set = std::get_if<std::string>(&now);
                return set != nullptr ? *set : first;
            };
            option.set_text = [store](const std::string& to) { store(to); };
        } else {
            continue;
        }
        out.push_back(std::move(option));
    }
    return out;
}

void ut::reset_general(bool controls) {
    Settings fresh;
    if (controls) {
        settings.gyro_sensitivity = fresh.gyro_sensitivity;
        settings.mouse_sensitivity = fresh.mouse_sensitivity;
        settings.mouse_invert_y = fresh.mouse_invert_y;
        settings.aim_invert = fresh.aim_invert;
        settings.rumble = fresh.rumble;
        settings.deadzone = fresh.deadzone;
        settings.background_input = fresh.background_input;
    } else {
        settings.autosave = fresh.autosave;
        settings.launcher = fresh.launcher;
        settings.put_away_now = fresh.put_away_now;
        settings.hold_b_for_text = fresh.hold_b_for_text;
        settings.show_extra_items = fresh.show_extra_items;
        settings.hide_version = fresh.hide_version;
        settings.dpad = fresh.dpad;
        settings.plain_text = fresh.plain_text;
        settings.hide_hud = fresh.hide_hud;
        settings.free_camera = fresh.free_camera;
        settings.camera_speed = fresh.camera_speed;
        settings.camera_invert = fresh.camera_invert;
    }
    post(settings_changed);
}

void ut::reset_graphics() {
    change([](GraphicsConfig& g) { g = default_graphics(); });
}

void ut::reset_sound() {
    Settings fresh;
    settings.volume = fresh.volume;
    settings.music = fresh.music;
    settings.effects = fresh.effects;
    post(settings_changed);
}
