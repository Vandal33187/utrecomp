// What the randomizer changes in the game, for a single player seed or Archipelago. The hooks are in tools/recomp/ut.toml.
//
// Every reward goes through the game's Item_Give. A reward that's a check is kept from the player and reported instead,
// and what the multiworld sends is given with the same function. Shops look at what the player owns to decide what's
// sold out and which upgrades they offer, so while they do that they see the "shadow": what the player would own if the
// checks had given their usual items.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "recomp.h"

#include "ap.h"
#include "menu.h"
#include "randomizer.h"

extern "C" void Item_Give(uint8_t* rdram, recomp_context* ctx);

namespace {
using ap::ItemInfo;
using ap::LocationInfo;
using ap::Shadow;
#include "ap_data.inl"

constexpr int num_items = std::size(item_table);
constexpr int num_locations = std::size(location_table);

constexpr uint32_t save = 0x80149D90;
constexpr uint32_t save_cleared = save + 0x2C; // Shiba was beaten
constexpr uint32_t save_health_capacity = save + 0x2E;
constexpr uint32_t save_longsword = save + 0x3D;
constexpr uint32_t save_sword_beam = save + 0x3E;
constexpr uint32_t save_slots = save + 0x60;
constexpr uint32_t save_hearts = save + 0x87; // how many Laina sold
constexpr uint32_t save_equipment = save + 0x88;
constexpr uint32_t save_upgrades = save + 0x8C;
constexpr uint32_t save_quest = save + 0x90;
constexpr uint32_t save_events = save + 0x960, events_size = 0x6C;
constexpr uint32_t save_bottle_event = save + 0x962;
constexpr uint32_t save_clock_event = save + 0x978;
constexpr uint32_t save_upgrades_bought = save + 0x9C4;
constexpr uint32_t save_game_mode = save + 0xA4C;
// The game saves this part and never uses it
constexpr uint32_t save_ap = save + 0xA10;
constexpr uint32_t ap_magic = save_ap, ap_index = save_ap + 2, ap_tag = save_ap + 4, ap_checked = save_ap + 8;
constexpr int ap_checked_size = 12;
constexpr uint16_t magic = 0x4150;
// A file with a single player seed: that's where the tag is, and its options where the index is
constexpr uint16_t single_magic = 0x5253;
static_assert(num_locations <= ap_checked_size * 8);

constexpr uint32_t play_scene = 0xA4, play_player = 0x1C40;
constexpr uint32_t play_actor_lists = 0x1C30; // first actor and number of actors for each category
constexpr int num_actor_lists = 12;
constexpr uint32_t actor_params = 0x1C, actor_position = 0x24, actor_next = 0x124;
constexpr int actor_girla = 4, actor_box = 10, actor_syateki_man = 193, actor_diving_game = 292, actor_ms = 318;
constexpr int scene_ending = 72, scene_credits = 73;

constexpr int item_sword_beam = 0x21, item_heart = 0x75, item_mirror_mode = 0x1C;
constexpr int slot_boomerang = 12, slot_nuts = 1;

// the game's memory
uint8_t* rdram = nullptr;
uint8_t get8(uint32_t a) { return MEM_BU(0, (gpr)(int32_t)a); }
uint16_t get16(uint32_t a) { return MEM_HU(0, (gpr)(int32_t)a); }
uint32_t get32(uint32_t a) { return (uint32_t)MEM_W(0, (gpr)(int32_t)a); }
void put8(uint32_t a, uint8_t v) { MEM_B(0, (gpr)(int32_t)a) = (int8_t)v; }
void put16(uint32_t a, uint16_t v) { MEM_H(0, (gpr)(int32_t)a) = (int16_t)v; }
void put32(uint32_t a, uint32_t v) { MEM_W(0, (gpr)(int32_t)a) = (int32_t)v; }

struct Upgrade { uint32_t mask; int shift; };
constexpr Upgrade upgrades[] = { { 0x7, 0 },     { 0x38, 3 },     { 0x1C0, 6 },   { 0xE00, 9 },
                                 { 0x3000, 12 }, { 0x1C000, 14 }, { 0xE0000, 17 }, { 0x700000, 20 } };

uint32_t get_upgrade(uint32_t word, int which) { return (word & upgrades[which].mask) >> upgrades[which].shift; }
uint32_t set_upgrade(uint32_t word, int which, uint32_t level) {
    return (word & ~upgrades[which].mask) | level << upgrades[which].shift;
}

bool is_single_file() { return get16(ap_magic) == single_magic; }
bool is_ap_file() { return get16(ap_magic) == magic || is_single_file(); }
int single_item(int location) { return (int)rando::layout(get32(ap_tag), get16(ap_index))[location]; }
std::vector<int> to_give; // checks of a single player seed whose items come with the next frame
bool is_checked(int location) { return get8(ap_checked + location / 8) >> (location % 8) & 1; }
void set_checked(int location) {
    uint32_t a = ap_checked + location / 8;
    put8(a, get8(a) | 1 << (location % 8));
}

// ---- shadow ----

int shadow_depth = 0;
uint8_t real_slots[24], real_hearts;
uint16_t real_equipment;
uint32_t real_upgrades, real_quest;

void shadow_begin() {
    if (!is_ap_file() || shadow_depth++ > 0) {
        return;
    }
    for (int i = 0; i < 24; i++) real_slots[i] = get8(save_slots + i);
    real_hearts = get8(save_hearts);
    real_equipment = get16(save_equipment);
    real_upgrades = get32(save_upgrades);
    real_quest = get32(save_quest);

    // hide everything a check gives, then put back what the checks done so far would have given
    uint16_t equipment = real_equipment;
    uint32_t upgrade_word = real_upgrades, quest = real_quest;
    uint8_t hearts = 0;
    for (const ap::LocationInfo& location : location_table) {
        for (const ap::ShadowEffect& effect : location.shadow) {
            switch (effect.kind) {
                case Shadow::None: break;
                case Shadow::Slot: put8(save_slots + effect.which, 0xFF); break;
                case Shadow::Upgrade: upgrade_word = set_upgrade(upgrade_word, effect.which, 0); break;
                case Shadow::Equip: equipment &= ~(1 << effect.which); break;
                case Shadow::Quest: quest &= ~(1u << effect.which); break;
            }
        }
    }
    // these two are owned without a check
    if (real_slots[slot_boomerang] != 0xFF) put8(save_slots + slot_boomerang, 0x0F);
    if (get_upgrade(real_upgrades, 7) > 0) upgrade_word = set_upgrade(upgrade_word, 7, 1);

    // ordered so that upgrades come after what they upgrade, except where the higher value has to win
    for (int i = 0; i < num_locations; i++) {
        if (!is_checked(i)) continue;
        const ap::LocationInfo& location = location_table[i];
        if (location.gives == item_heart) hearts++;
        for (const ap::ShadowEffect& effect : location.shadow) {
            switch (effect.kind) {
                case Shadow::None: break;
                case Shadow::Slot: {
                    uint32_t a = save_slots + effect.which;
                    bool base_item = effect.value == 0x06 || effect.value == 0x2E; // listed after their upgrades
                    if (!base_item || get8(a) == 0xFF) put8(a, effect.value);
                    break;
                }
                case Shadow::Upgrade:
                    if ((int)get_upgrade(upgrade_word, effect.which) < effect.value) {
                        upgrade_word = set_upgrade(upgrade_word, effect.which, effect.value);
                    }
                    break;
                case Shadow::Equip: equipment |= 1 << effect.which; break;
                case Shadow::Quest: quest |= 1u << effect.which; break;
            }
        }
    }
    put8(save_hearts, hearts);
    put16(save_equipment, equipment);
    put32(save_upgrades, upgrade_word);
    put32(save_quest, quest);
}

void shadow_end() {
    if (shadow_depth == 0 || --shadow_depth > 0) {
        return;
    }
    for (int i = 0; i < 24; i++) put8(save_slots + i, real_slots[i]);
    put8(save_hearts, real_hearts);
    put16(save_equipment, real_equipment);
    put32(save_upgrades, real_upgrades);
    put32(save_quest, real_quest);
}

// Everything in a shop that isn't a check goes by what the player really has: bombs, arrows, nuts, potions, Hylian Shield
bool is_shelf_check(uint32_t shelf_item) {
    switch (get16(shelf_item + actor_params)) {
        case 0x00: case 0x02: case 0x03: case 0x04: case 0x06: case 0x08: case 0x09: case 0x0A: case 0x0C: case 0x11:
        case 0x14: case 0x2C: case 0x2E:
            return false;
    }
    return true;
}

// ---- checks ----

float get_float(uint32_t a) {
    uint32_t bits = get32(a);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

// If the player stands next to the chest with this flag
bool is_at_chest(uint32_t play, int flag) {
    uint32_t player = get32(play + play_player);
    if (player == 0) {
        return false;
    }
    for (int list = 0; list < num_actor_lists; list++) {
        for (uint32_t actor = get32(play + play_actor_lists + list * 8); actor != 0; actor = get32(actor + actor_next)) {
            if (get16(actor) != actor_box || (get16(actor + actor_params) & 0x1F) != flag) continue;
            float distance = 0;
            for (int axis = 0; axis < 3; axis++) {
                float d = get_float(actor + actor_position + axis * 4) - get_float(player + actor_position + axis * 4);
                distance += d * d;
            }
            if (distance < 100 * 100) return true;
        }
    }
    return false;
}

// The check that giving this item now stands for: -1 none, -2 one that's already done
int find_location(uint32_t play, int item) {
    int scene = (int16_t)get16(play + play_scene);
    int found = -1;
    for (int i = 0; i < num_locations; i++) {
        const ap::LocationInfo& location = location_table[i];
        if (location.gives != item || (location.scene >= 0 && location.scene != scene)) continue;
        if (location.chest >= 0) {
            if (!is_at_chest(play, location.chest)) continue;
        }
        if (!is_checked(i)) return i;
        found = -2;
    }
    return found;
}

void do_check(int location) {
    set_checked(location);
    // the game also takes note of these three, so nobody gives them twice and the forge opens
    switch (location_table[location].gives) {
        case 0x06:
            put16(save_clock_event, get16(save_clock_event) | 2);
            put8(save_upgrades_bought, get8(save_upgrades_bought) + 1);
            break;
        case 0x17: put16(save_bottle_event, get16(save_bottle_event) | 0x40); break;
        case item_heart: break;
    }
    uint32_t tag = ap::get_seed_tag();
    std::string what;
    if (is_single_file()) {
        // not right now, a shop may be looking at the shadow
        to_give.push_back(location);
        what = item_table[single_item(location)].name;
    } else if (tag != 0 && tag == get32(ap_tag)) {
        ap::send_checks({ location });
        what = ap::describe_check(location);
    }
    fprintf(stderr, "archipelago: checked %s\n", location_table[location].name);
    ap::notify("Found " + (what.empty() ? location_table[location].name : what));
}

// ---- items ----

bool giving = false;

void give_game_item(recomp_context* ctx, uint32_t play, int item) {
    recomp_context c = *ctx;
    c.r4 = (gpr)(int32_t)play;
    c.r5 = item;
    c.r29 = ctx->r29 - 0x100;
    giving = true;
    Item_Give(rdram, &c);
    giving = false;
}

void give(recomp_context* ctx, uint32_t play, int id, int copy) {
    const ap::ItemInfo& info = item_table[id];
    int item = info.gives[std::min(copy, info.levels - 1)];
    if (item == item_sword_beam) {
        put8(save_sword_beam, 1);
        return;
    }
    // Giving some items also notes that their usual owner handed them over, which hasn't happened
    uint8_t events[events_size];
    for (uint32_t i = 0; i < events_size; i++) events[i] = get8(save_events + i);
    uint32_t before = get32(save_upgrades);
    give_game_item(ctx, play, item);
    for (uint32_t i = 0; i < events_size; i++) put8(save_events + i, events[i]);
    // the bow comes with the smallest quiver, keep a better one
    uint32_t after = get32(save_upgrades);
    for (int i = 0; i < (int)std::size(upgrades); i++) {
        if (get_upgrade(before, i) > get_upgrade(after, i)) after = set_upgrade(after, i, get_upgrade(before, i));
    }
    put32(save_upgrades, after);
}

// A file without anything from a check in it can still become an Archipelago file
bool is_fresh_file() {
    for (const ap::LocationInfo& location : location_table) {
        for (const ap::ShadowEffect& effect : location.shadow) {
            switch (effect.kind) {
                case Shadow::Slot: {
                    uint8_t value = get8(save_slots + effect.which);
                    if (value != 0xFF && value != 0x0F) return false;
                    break;
                }
                case Shadow::Equip:
                    if (get16(save_equipment) >> effect.which & 1) return false;
                    break;
                default: break;
            }
        }
    }
    return (get32(save_quest) & 0x1C0000) == 0 && get16(save_health_capacity) <= 0x30 && get8(save_hearts) == 0 &&
           get8(save_upgrades_bought) == 0;
}

int count_checked() {
    int count = 0;
    for (int i = 0; i < num_locations; i++) count += is_checked(i);
    return count;
}

// Returns true when the file has a single player seed. It keeps that, whatever the menu says.
bool sync_single(recomp_context* ctx, uint32_t play) {
    static bool told = false;
    rando::Settings settings = rando::get_settings();
    // not while the seed is still being picked
    if (!is_ap_file() && settings.mode == rando::Mode::Single && ap::get_seed_tag() == 0 && !ut::menu_open()) {
        if (is_fresh_file()) {
            for (uint32_t i = 0; i < 8 + ap_checked_size; i++) put8(save_ap + i, 0);
            put16(ap_magic, single_magic);
            put16(ap_index, (uint16_t)rando::options_of(settings));
            put32(ap_tag, settings.seed);
            ap::notify("This file now uses seed " + std::to_string(settings.seed));
        } else if (!told) {
            told = true;
            ap::notify("This file was started without the randomizer, start a new one to play");
        }
    }
    if (!is_single_file()) {
        to_give.clear();
        return false;
    }
    while (!to_give.empty()) {
        // the first, second... of its kind, going by what was given before
        int item = single_item(to_give.front()), copy = 0;
        for (int i = 0; i < num_locations; i++) copy += is_checked(i) && single_item(i) == item;
        for (int location : to_give) copy -= single_item(location) == item;
        to_give.erase(to_give.begin());
        give(ctx, play, item, copy);
    }
    int scene = (int16_t)get16(play + play_scene);
    static uint32_t told_seed = 0;
    uint32_t seed = get32(ap_tag);
    if ((scene == scene_ending || scene == scene_credits || get8(save_cleared) != 0) && told_seed != seed) {
        told_seed = seed;
        ap::notify("You finished seed " + std::to_string(seed));
    }
    return true;
}

void sync(recomp_context* ctx, uint32_t play) {
    static uint32_t warned_tag = 0;
    if (sync_single(ctx, play)) {
        rando::set_file({ rando::File::Single, get32(ap_tag), get16(ap_index), count_checked(), num_locations });
        return;
    }
    rando::set_file({ is_ap_file() ? rando::File::Archipelago : rando::File::Normal });
    uint32_t tag = ap::get_seed_tag();
    if (tag == 0) {
        return;
    }
    if (!is_ap_file()) {
        if (is_fresh_file()) {
            for (uint32_t i = 0; i < 8 + ap_checked_size; i++) put8(save_ap + i, 0);
            put16(ap_magic, magic);
            put32(ap_tag, tag);
            ap::notify("This file now belongs to this multiworld");
        } else if (warned_tag != tag) {
            warned_tag = tag;
            ap::notify("This file was started without Archipelago, start a new one to play");
        }
    }
    if (!is_ap_file()) {
        return;
    }
    if (get32(ap_tag) != tag) {
        if (warned_tag != tag) {
            warned_tag = tag;
            ap::notify("This file belongs to a different multiworld");
        }
        return;
    }

    // once a second, for whatever was checked while not connected. The client only sends what's new to the server.
    static int frame = 0;
    if (frame++ % 20 == 0) {
        std::vector<int> done;
        for (int i = 0; i < num_locations; i++) {
            if (is_checked(i)) done.push_back(i);
        }
        ap::send_checks(done);
    }

    // one item per frame
    size_t index = get16(ap_index);
    ap::ReceivedItem next;
    if (ap::get_received(index, &next)) {
        put16(ap_index, index + 1);
        if (next.item >= 0 && next.item < num_items) {
            int copy = 0;
            ap::ReceivedItem earlier;
            for (size_t i = 0; i < index && ap::get_received(i, &earlier); i++) copy += earlier.item == next.item;
            give(ctx, play, (int)next.item, copy);
            const char* name = item_table[next.item].name;
            fprintf(stderr, "archipelago: received %s\n", name);
            ap::notify(next.from.empty() ? std::string("Got ") + name : std::string("Got ") + name + " from " + next.from);
        }
    }

    int scene = (int16_t)get16(play + play_scene);
    if (scene == scene_ending || scene == scene_credits || get8(save_cleared) != 0) {
        ap::send_goal();
    }
}
} // namespace

// Item_Give(play, item), returns 1 when it's dealt with
extern "C" int ut_ap_item_give(uint8_t* memory, recomp_context* ctx) {
    rdram = memory;
    if (giving || !is_ap_file()) {
        return 0;
    }
    int item = ctx->r5 & 0xFF;
    int location = find_location((uint32_t)ctx->r4, item);
    if (location == -1) {
        return 0;
    }
    if (location >= 0) {
        do_check(location);
    }
    ctx->r2 = 0xFF;
    // Mirror Mode is only an option in the menu, so it stays where it is
    return item != item_mirror_mode;
}

// Item_CheckObtainability(item) returns 0xFF when the player doesn't have it yet. A check always has something to give,
// even when its usual item already came from somewhere else.
extern "C" int ut_ap_check_obtainability(uint8_t* memory, recomp_context* ctx) {
    rdram = memory;
    int item = ctx->r4 & 0xFF;
    if (giving || shadow_depth > 0 || !is_ap_file() || item == item_mirror_mode || item == 0x3F || item == 0x42) {
        return 0; // the last two are asked for by the camera too, and only sold in shops
    }
    for (const ap::LocationInfo& location : location_table) {
        if (location.gives == item && location.scene < 0) {
            ctx->r2 = 0xFF;
            return 1;
        }
    }
    return 0;
}

// before and after an actor's own code runs
extern "C" void ut_ap_actor_begin(uint8_t* memory, gpr actor) {
    rdram = memory;
    int id = get16((uint32_t)actor);
    if (id == actor_ms || id == actor_syateki_man || id == actor_diving_game ||
        (id == actor_girla && is_shelf_check((uint32_t)actor))) {
        shadow_begin();
    }
}

extern "C" void ut_ap_actor_end(uint8_t* memory) {
    rdram = memory;
    shadow_end();
}

// before and after a shop decides if something can be bought
extern "C" void ut_ap_shop_begin(uint8_t* memory, gpr shelf_item) {
    rdram = memory;
    if (is_shelf_check((uint32_t)shelf_item)) {
        shadow_begin();
    }
}

extern "C" void ut_ap_shop_end(uint8_t* memory) {
    rdram = memory;
    shadow_end();
}

// once per frame while playing, before the actors
extern "C" void ut_ap_frame(uint8_t* memory, recomp_context* ctx) {
    rdram = memory;
    shadow_depth = 0;
    uint32_t play = (uint32_t)ctx->r4;
    if (get32(save_game_mode) != 0 && (int16_t)get16(play + play_scene) != scene_credits) {
        to_give.clear();
        rando::set_file({});
        return;
    }
    if (get32(play + play_player) != 0) {
        if (is_ap_file()) {
            // Bodger's shop sets this along with selling the Razor Longsword
            put8(save_longsword, get16(save_equipment) >> 2 & 1);
        }
        sync(ctx, play);
    }
}

int ap::item_count() { return num_items; }
bool ap::plays_file() { return rdram != nullptr && is_ap_file(); }
const ap::ItemInfo& ap::item_info(int item) { return item_table[item]; }
void ap::give_item(void* ctx, uint32_t play, int item, int level) { give((recomp_context*)ctx, play, item, level); }
