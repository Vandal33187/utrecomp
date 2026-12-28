#include "randomizer.h"
#include "settings.h"

#include "json/json.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <numeric>
#include <random>
#include <utility>

namespace {
constexpr int max_needs = 24;
struct Need { int item, count; }; // an index into the items
struct ItemData { int64_t id; int count; bool progression; };
struct LocationData { int64_t id; Need needs[max_needs]; };

// The same items, checks and rules as the Archipelago world has
constexpr ItemData items[] = {
#define RANDO_ITEM(id, count, progression) { id, count, progression },
#define RANDO_LOCATION(...)
#include "randomizer_data.inc"
#undef RANDO_ITEM
#undef RANDO_LOCATION
};
constexpr LocationData locations[] = {
#define RANDO_ITEM(id, count, progression)
#define RANDO_LOCATION(id, ...) { id, { __VA_ARGS__ } },
#include "randomizer_data.inc"
#undef RANDO_ITEM
#undef RANDO_LOCATION
};
constexpr int num_items = std::size(items), num_locations = std::size(locations);

std::mutex mutex;
rando::Settings settings;
rando::FileState file_state;
std::filesystem::path file_path;

// Our own, so a seed is the same everywhere
struct Random {
    uint64_t state;
    uint64_t next() {
        uint64_t z = state += 0x9E3779B97F4A7C15u;
        z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9u;
        z = (z ^ z >> 27) * 0x94D049BB133111EBu;
        return z ^ z >> 31;
    }
    int below(int n) { return (int)(next() % (uint64_t)n); }
    void shuffle(std::vector<int>& list) {
        for (int i = (int)list.size() - 1; i > 0; i--) std::swap(list[i], list[below(i + 1)]);
    }
};

bool can_reach(const LocationData& location, const std::vector<int>& have, bool hard) {
    for (const Need& need : location.needs) {
        if (need.count == 0) break;
        if (hard && items[need.item].id == RANDO_FIGHT_ITEM) continue;
        if (have[need.item] < need.count) return false;
    }
    return true;
}

// Picks up everything that can be reached, until nothing new turns up. Returns what can be reached then.
std::vector<bool> explore(const std::vector<int>& placed, std::vector<int>& have, bool hard) {
    std::vector<bool> reached(num_locations);
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < num_locations; i++) {
            if (reached[i] || !can_reach(locations[i], have, hard)) continue;
            reached[i] = more = true;
            if (placed[i] >= 0) have[placed[i]]++;
        }
    }
    return reached;
}

// Archipelago's way: each item that opens something goes to a random check that can be reached with all the others
bool fill(Random& random, bool hard, std::vector<int>& placed) {
    std::vector<int> needed, rest;
    for (int i = 0; i < num_items; i++) {
        auto& list = items[i].progression && !(hard && items[i].id == RANDO_FIGHT_ITEM) ? needed : rest;
        list.insert(list.end(), items[i].count, i);
    }
    placed.assign(num_locations, -1);
    random.shuffle(needed);
    while (!needed.empty()) {
        int item = needed.back();
        needed.pop_back();
        std::vector<int> have(num_items), open;
        for (int i : needed) have[i]++;
        std::vector<bool> reached = explore(placed, have, hard);
        for (int i = 0; i < num_locations; i++) {
            if (reached[i] && placed[i] < 0) open.push_back(i);
        }
        if (open.empty()) return false;
        placed[open[random.below((int)open.size())]] = item;
    }
    random.shuffle(rest);
    for (int& item : placed) {
        if (item < 0) {
            item = rest.back();
            rest.pop_back();
        }
    }
    std::vector<int> have(num_items);
    std::vector<bool> reached = explore(placed, have, hard);
    return std::find(reached.begin(), reached.end(), false) == reached.end();
}

void save_settings() { // with the mutex held
    const char* names[] = { "off", "single", "archipelago" };
    nlohmann::json j = { { "mode", names[(int)settings.mode] }, { "seed", settings.seed }, { "hard_fights", settings.hard_fights } };
    ut::write_file(file_path, j.dump(4) + "\n");
}
} // namespace

void rando::init(const std::filesystem::path& config_dir) {
    std::lock_guard lock{ mutex };
    file_path = config_dir / "randomizer.json";
    // whoever used Archipelago before this page was there keeps it
    std::error_code error;
    settings.mode = std::filesystem::exists(config_dir / "archipelago.json", error) ? Mode::Archipelago : Mode::Off;
    settings.seed = new_seed();
    if (std::ifstream file{ file_path }; file.good()) {
        try {
            nlohmann::json j = nlohmann::json::parse(file);
            std::string mode = j.value("mode", "off");
            settings.mode = mode == "single" ? Mode::Single : mode == "archipelago" ? Mode::Archipelago : Mode::Off;
            settings.seed = j.value("seed", settings.seed);
            settings.hard_fights = j.value("hard_fights", false);
        } catch (const std::exception& e) {
            fprintf(stderr, "randomizer.json ignored: %s\n", e.what());
        }
    }
}

rando::Settings rando::get_settings() {
    std::lock_guard lock{ mutex };
    return settings;
}

void rando::set_settings(const Settings& to) {
    std::lock_guard lock{ mutex };
    settings = to;
    save_settings();
}

uint32_t rando::new_seed() {
    std::random_device device;
    return device() % 999999999 + 1; // short enough to tell someone
}

uint32_t rando::options_of(const Settings& from) {
    return version | (from.hard_fights ? option_hard_fights : 0);
}

const std::vector<int64_t>& rando::location_ids() {
    static const std::vector<int64_t> ids = [] {
        std::vector<int64_t> out;
        for (const LocationData& l : locations) out.push_back(l.id);
        return out;
    }();
    return ids;
}

const std::vector<int64_t>& rando::layout(uint32_t seed, uint32_t options) {
    static std::vector<int64_t> made;
    static uint32_t made_seed, made_options;
    if (made.empty() || seed != made_seed || options != made_options) {
        bool hard = options & option_hard_fights;
        Random random{ (uint64_t)options << 32 | seed };
        std::vector<int> placed;
        while (!fill(random, hard, placed)) {}
        made.clear();
        for (int item : placed) made.push_back(items[item].id);
        made_seed = seed;
        made_options = options;
    }
    return made;
}

int64_t rando::item_at(uint32_t seed, uint32_t options, int64_t location) {
    const std::vector<int64_t>& ids = location_ids();
    auto found = std::find(ids.begin(), ids.end(), location);
    return found != ids.end() ? layout(seed, options)[found - ids.begin()] : -1;
}

void rando::set_file(const FileState& state) {
    std::lock_guard lock{ mutex };
    file_state = state;
}

rando::FileState rando::get_file() {
    std::lock_guard lock{ mutex };
    return file_state;
}

std::string rando::status(bool* good) {
    std::lock_guard lock{ mutex };
    *good = file_state.kind == File::Single;
    bool single = settings.mode == Mode::Single;
    std::string next = "New files will use seed " + std::to_string(settings.seed) + ".";
    if (*good) {
        std::string now = "This file uses seed " + std::to_string(file_state.seed) + ". Found " +
                          std::to_string(file_state.found) + " of " + std::to_string(file_state.total) + ".";
        bool same = single && file_state.seed == settings.seed && file_state.options == options_of(settings);
        return same ? now : now + " " + (single ? next : "New files won't be randomized.");
    }
    if (!single) return "New files won't be randomized.";
    return file_state.kind == File::None ? next + " Start one to play." : next + " The one you're playing isn't randomized.";
}
