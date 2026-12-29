#include <algorithm>
#include <atomic>
#include <fstream>
#include <map>
#include <mutex>

#include <SDL.h>
#include <nfd.h>
#ifdef _WIN32
#define NFD_TEXT(text) L##text
#define FILE_URL std::string() // a folder opens as it is
#else
#define NFD_TEXT(text) text
#define FILE_URL std::string("file://")
#endif

#include "addon.h"
#include "ap.h"
#include "mods.h"
#include "link_model.h"
#include "settings.h"
#include "tml_support.h"
#include "ut.h"

namespace mods = recomp::mods;

namespace {
constexpr const char* seam_hunter = "seam_hunter";
std::mutex mutex;
std::shared_ptr<const std::vector<ut::Mod>> list = std::make_shared<std::vector<ut::Mod>>();
std::vector<std::string> packs; // ids of the enabled ones
std::atomic_bool packs_changed = false;
std::atomic_bool seams_joined = false;
constexpr const char* extras = "gameplay_extras";
std::atomic_bool extras_on = false;
std::map<std::string, bool> waiting; // code mods to turn on or off at the next start, main thread

std::filesystem::path waiting_file() {
    return mods::get_mods_directory().parent_path() / "mods_next_start.txt";
}

void save_waiting() {
    std::string text;
    for (auto& [id, on] : waiting) text += (on ? "+" : "-") + id + "\n";
    std::error_code error;
    if (text.empty()) std::filesystem::remove(waiting_file(), error);
    else ut::write_file(waiting_file(), text);
}

// These run with the runtime's lock on the mods held
void pack_enabled(mods::ModContext&, const mods::ModHandle& mod) {
    std::lock_guard lock{ mutex };
    std::erase(packs, mod.manifest.mod_id);
    packs.push_back(mod.manifest.mod_id);
    if (mod.manifest.mod_id == seam_hunter) seams_joined = true;
    packs_changed = true;
}

void pack_disabled(mods::ModContext&, const mods::ModHandle& mod) {
    std::lock_guard lock{ mutex };
    std::erase(packs, mod.manifest.mod_id);
    if (mod.manifest.mod_id == seam_hunter) seams_joined = false;
    packs_changed = true;
}

// Mods next to the game are put into the mods folder, again if it's another version. Seam Hunter comes that way.
void add_mods() {
    const std::filesystem::path program = tml::get_program_path(), folder = mods::get_mods_directory();
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    for (const std::filesystem::path& place : { program.empty() ? std::filesystem::path(".") : program, program / ".." / "gen" }) {
        for (auto& entry : std::filesystem::directory_iterator(place, error)) {
            const std::filesystem::path& from = entry.path();
            if (from.extension() != ".rtz") continue;
            const std::filesystem::path to = folder / from.filename();
            std::error_code problem;
            bool same = std::filesystem::file_size(from, problem) == std::filesystem::file_size(to, problem) && !problem &&
                        std::filesystem::last_write_time(from, problem) == std::filesystem::last_write_time(to, problem);
            if (same && !problem) continue;
            std::filesystem::path part = to;
            part.replace_extension(".part"); // never half a file
            std::filesystem::copy_file(from, part, std::filesystem::copy_options::overwrite_existing, problem);
            if (!problem) std::filesystem::last_write_time(part, std::filesystem::last_write_time(from), problem);
            if (!problem) std::filesystem::rename(part, to, problem);
            if (problem) fprintf(stderr, "couldn't add the mod %s: %s\n", ut::utf8(from.filename()).c_str(), problem.message().c_str());
        }
    }
}

// The small mods that come with the port, they only switch something on
void add_own_mods() {
    const std::filesystem::path folder = mods::get_mods_directory();
    for (const char* name : { "gameplay_extras.rtz", "endless_pinwheel.rtz", "gerudo.rtz" }) {
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        std::filesystem::copy_file(tml::get_asset_path(name), folder / name, std::filesystem::copy_options::overwrite_existing, error);
        if (error) fprintf(stderr, "couldn't add %s: %s\n", name, error.message().c_str());
    }
}

// Two of the extras were mods of their own. If one of them was on, only those are on now.
bool had_info = false, had_move_aim = false;
void take_over_old_mods() {
    const std::filesystem::path folder = mods::get_mods_directory();
    std::error_code error;
    bool info = std::filesystem::remove(folder / "debug_info.rtz", error), aim = std::filesystem::remove(folder / "move_aim.rtz", error);
    if (!info && !aim) return;
    std::ifstream file{ folder.parent_path() / "mods.json" };
    std::string text{ std::istreambuf_iterator<char>(file), {} };
    text = text.substr(0, text.find("\"mod_order\"") < text.find("\"enabled_mods\"") ? std::string::npos : text.find("\"mod_order\""));
    size_t enabled = text.find("\"enabled_mods\"");
    if (enabled == std::string::npos) return;
    text = text.substr(enabled, text.find(']', enabled) - enabled);
    had_info = text.find("\"debug_info\"") != std::string::npos;
    had_move_aim = text.find("\"move_aim\"") != std::string::npos;
}
void turn_on_old_mods() {
    if (!had_info && !had_move_aim) return;
    for (const char* option : { "stamina", "dodge", "beds", "death", "hearts" }) mods::set_mod_config_value(extras, option, uint32_t(1));
    mods::set_mod_config_value(extras, "move_aim", uint32_t(had_move_aim ? 0 : 1));
    mods::set_mod_config_value(extras, "info", uint32_t(had_info ? 0 : 1));
    had_info = had_move_aim = false;
    mods::enable_mod(extras, true);
}

// What's on in Gameplay Extras, for the game's thread. The mod itself is turned on with the runtime's lock held, when its
// options can't be asked for.
struct Extra {
    const char* option;
    std::atomic<bool>& on;
    std::atomic<bool> chosen = false;
} extra_switches[] = { { "stamina", ut::stamina_on }, { "dodge", ut::dodge_on }, { "move_aim", ut::move_aim },
                       { "beds", ut::beds_on }, { "hearts", ut::hearts_on }, { "death", ut::short_death_on }, { "info", ut::info_on } };

void apply_extras() {
    for (Extra& extra : extra_switches) extra.on = extras_on && extra.chosen;
}
void read_extras() {
    for (Extra& extra : extra_switches) {
        auto value = mods::get_mod_config_value(extras, extra.option);
        const uint32_t* choice = std::get_if<uint32_t>(&value);
        extra.chosen = choice != nullptr && *choice == 0;
    }
    auto number = [](const char* option, int usual) {
        auto value = mods::get_mod_config_value(extras, option);
        const double* set = std::get_if<double>(&value);
        return set != nullptr ? (int)(*set + 0.5) : usual;
    };
    ut::hearts_lost = number("hearts_lost", 1);
    ut::hearts_kept = number("hearts_kept", 3);
    apply_extras();
}
void extras_enabled(mods::ModContext&, const mods::ModHandle&) {
    extras_on = true;
    apply_extras();
}
void extras_disabled(mods::ModContext&, const mods::ModHandle&) {
    extras_on = false;
    apply_extras();
}

template <std::atomic<bool>& on> void switch_on(mods::ModContext&, const mods::ModHandle&) { on = true; }
template <std::atomic<bool>& on> void switch_off(mods::ModContext&, const mods::ModHandle&) { on = false; }

template <bool on> void switch_addon(mods::ModContext&, const mods::ModHandle& mod) {
    for (ut::Addon* addon : ut::addons()) {
        if (mod.manifest.mod_id == addon->mod) addon->on = on;
    }
}

// Characters in place of Link, see link_model.cpp. The one turned on last is drawn, before those that are on by themselves.
struct Character {
    std::string mod;
    bool by_itself;
    std::vector<char> model, voice;
};
std::vector<Character> characters;

void show_character() {
    const Character* shown = nullptr;
    for (const Character& c : characters) {
        if (shown == nullptr || shown->by_itself || !c.by_itself) shown = &c;
    }
    ut::link_model_set(shown ? shown->mod : std::string(), shown ? shown->model : std::vector<char>());
    ut::link_voice_set(shown ? shown->voice : std::vector<char>());
}
void link_enabled(mods::ModContext&, const mods::ModHandle& mod) {
    bool exists = false;
    if (!mod.manifest.file_handle) return;
    std::erase_if(characters, [&](const Character& c) { return c.mod == mod.manifest.mod_id; });
    characters.push_back({ mod.manifest.mod_id, mod.manifest.enabled_by_default, mod.manifest.file_handle->read_file("link.bin", exists),
                           mod.manifest.file_handle->read_file("voice.bin", exists) });
    show_character();
}
void link_disabled(mods::ModContext&, const mods::ModHandle& mod) {
    std::erase_if(characters, [&](const Character& c) { return c.mod == mod.manifest.mod_id; });
    show_character();
}

void packs_reordered(mods::ModContext&) {
    packs_changed = true;
}
} // namespace

void ut::mods_register() {
    mods::ModContentType textures{ .content_filename = "rt64.json", .allow_runtime_toggle = true, .on_enabled = pack_enabled,
                                   .on_disabled = pack_disabled, .on_reordered = packs_reordered };
    mods::ModContentType gameplay{ .content_filename = "extras.json", .allow_runtime_toggle = true, .on_enabled = extras_enabled,
                                   .on_disabled = extras_disabled };
    mods::ModContentType pinwheel{ .content_filename = "pinwheel.json", .allow_runtime_toggle = true, .on_enabled = switch_on<ut::pinwheel_on>,
                                   .on_disabled = switch_off<ut::pinwheel_on> };
    mods::ModContentType link{ .content_filename = "link.bin", .allow_runtime_toggle = true, .on_enabled = link_enabled, .on_disabled = link_disabled };
    std::vector<mods::ModContentTypeId> contents{ mods::register_mod_content_type(textures), mods::register_mod_content_type(gameplay),
                                                  mods::register_mod_content_type(pinwheel), mods::register_mod_content_type(link) };
    for (Addon* addon : addons()) {
        mods::ModContentType content{ .content_filename = addon->content, .allow_runtime_toggle = true, .on_enabled = switch_addon<true>, .on_disabled = switch_addon<false> };
        contents.push_back(mods::register_mod_content_type(content));
    }
    mods::register_mod_container_type("rtz", contents, false);
    take_over_old_mods();
    add_mods();
    add_own_mods();
}

void ut::mods_refresh() {
    turn_on_old_mods();
    read_extras();
    auto now = std::make_shared<std::vector<Mod>>();
    for (mods::ModDetails& details : mods::get_all_mod_details(mod_game_id)) {
        Mod mod;
        mod.options = mods::get_mod_config_schema(details.mod_id);
        for (const mods::ConfigOption& option : mod.options.options) {
            mod.values.push_back(mods::get_mod_config_value(details.mod_id, option.id));
        }
        mod.automatic = mods::is_mod_auto_enabled(details.mod_id);
        mod.enabled = mod.automatic || mods::is_mod_enabled(details.mod_id);
        if (auto it = waiting.find(details.mod_id); it != waiting.end() && !mod.automatic && it->second != mod.enabled) {
            mod.enabled = it->second;
            mod.waiting = true;
        }
        mod.details = std::move(details);
        now->push_back(std::move(mod));
    }
    std::lock_guard lock{ mutex };
    list = now;
}

void ut::mods_enable(const std::string& id, bool on) {
    auto now = mods_list();
    auto mod = std::find_if(now->begin(), now->end(), [&](const Mod& m) { return m.details.mod_id == id; });
    if (game_running() && mod != now->end() && !mod->details.runtime_toggleable) {
        if (mods::is_mod_enabled(id) == on) waiting.erase(id);
        else waiting[id] = on;
        save_waiting();
    } else {
        mods::enable_mod(id, on);
    }
    mods_refresh();
}

void ut::mods_apply_waiting() {
    std::ifstream file{ waiting_file() };
    for (std::string line; std::getline(file, line);) {
        if (line.size() > 1) mods::enable_mod(line.substr(1), line[0] == '+');
    }
    file.close();
    save_waiting(); // done with them
    mods_refresh();
}

// The message has a line for each, "id: what's wrong". If turning those off wasn't enough, all of them go.
void ut::mods_turn_off(const std::string& error) {
    static bool again = false;
    std::vector<std::string> named, all;
    for (const mods::ModDetails& details : mods::get_all_mod_details(mod_game_id)) {
        if (!mods::is_mod_enabled(details.mod_id)) continue;
        all.push_back(details.mod_id);
        if (error.find("\n" + details.mod_id + ": ") != std::string::npos) named.push_back(details.mod_id);
    }
    for (const std::string& id : named.empty() || again ? all : named) mods::enable_mod(id, false);
    again = true;
}

void ut::mods_set_option(const std::string& id, const std::string& option, const mods::ConfigValueVariant& value) {
    mods::set_mod_config_value(id, option, value);
    mods_refresh();
}

void ut::mods_move_up(const std::string& id) {
    size_t index = mods::get_mod_order_index(id);
    if (index > 0) {
        mods::set_mod_index(mod_game_id, id, index - 1);
        mods_refresh();
    }
}

void ut::mods_rescan() {
    if (!game_running()) { // loaded mods can't be looked for again
        mods::scan_mods();
        mods_refresh();
    }
}

void ut::mods_add() {
    nfdnchar_t* path = nullptr;
    const nfdnfilteritem_t filter[] = { { NFD_TEXT("Mods"), NFD_TEXT("nrm,rtz") } };
    if (NFD_OpenDialogN(&path, filter, 1, nullptr) != NFD_OKAY) {
        return;
    }
    std::filesystem::path from = path;
    NFD_FreePathN(path);
    std::error_code error;
    std::filesystem::copy_file(from, mods::get_mods_directory() / from.filename(), std::filesystem::copy_options::overwrite_existing, error);
    if (error) {
        ap::notify("Couldn't add the mod: " + error.message(), false);
        return;
    }
    if (game_running()) {
        ap::notify("Added, it's in the list the next time you start", false);
        return;
    }
    mods_rescan();
}

void ut::mods_open_folder() {
    std::string url = FILE_URL + ut::utf8(std::filesystem::absolute(mods::get_mods_directory()));
    if (SDL_OpenURL(url.c_str()) != 0) {
        ap::notify("The folder is " + ut::utf8(mods::get_mods_directory()), false);
    }
}

std::shared_ptr<const std::vector<ut::Mod>> ut::mods_list() {
    std::lock_guard lock{ mutex };
    return list;
}

bool ut::texture_packs_changed(std::vector<std::filesystem::path>* out) {
    if (!packs_changed.exchange(false)) {
        return false;
    }
    std::vector<std::string> ids;
    {
        std::lock_guard lock{ mutex };
        ids = packs;
    }
    // the first in the list wins, for the renderer it's the last one
    std::vector<std::pair<size_t, std::filesystem::path>> sorted;
    // Seam Hunter always goes under the others, it's only better than the game's own textures.
    for (const std::string& id : ids) {
        sorted.emplace_back(id == seam_hunter ? SIZE_MAX : mods::get_mod_order_index(id), mods::get_mod_filename(id));
    }
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    out->clear();
    for (auto& pack : sorted) out->push_back(pack.second);
    return true;
}

bool ut::seam_hunter_on() {
    return seams_joined;
}
