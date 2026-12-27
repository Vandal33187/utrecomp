#include <algorithm>
#include <atomic>
#include <fstream>
#include <map>
#include <mutex>

#include <SDL.h>
#include <nfd.h>

#include "ap.h"
#include "mods.h"
#include "settings.h"

namespace mods = recomp::mods;

namespace {
std::mutex mutex;
std::shared_ptr<const std::vector<ut::Mod>> list = std::make_shared<std::vector<ut::Mod>>();
std::vector<std::string> packs; // ids of the enabled ones
std::atomic_bool packs_changed = false;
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
    packs_changed = true;
}

void pack_disabled(mods::ModContext&, const mods::ModHandle& mod) {
    std::lock_guard lock{ mutex };
    std::erase(packs, mod.manifest.mod_id);
    packs_changed = true;
}

void packs_reordered(mods::ModContext&) {
    packs_changed = true;
}
} // namespace

void ut::mods_register() {
    mods::ModContentType textures{ .content_filename = "rt64.json", .allow_runtime_toggle = true, .on_enabled = pack_enabled,
                                   .on_disabled = pack_disabled, .on_reordered = packs_reordered };
    mods::register_mod_container_type("rtz", { mods::register_mod_content_type(textures) }, false);
}

void ut::mods_refresh() {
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
    const nfdnfilteritem_t filter[] = { { "Mods", "nrm,rtz" } };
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
    std::string url = "file://" + std::filesystem::absolute(mods::get_mods_directory()).string();
    if (SDL_OpenURL(url.c_str()) != 0) {
        ap::notify("The folder is " + mods::get_mods_directory().string(), false);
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
    for (const std::string& id : ids) sorted.emplace_back(mods::get_mod_order_index(id), mods::get_mod_filename(id));
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    out->clear();
    for (auto& pack : sorted) out->push_back(pack.second);
    return true;
}
