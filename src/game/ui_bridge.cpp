#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/helpers.hpp"
#include "dungeon_map.h"
#include "area_maps.h"
#include "message_fixes.h"
#include "gfx.h"
#include "game_info.h"
#include "tml_game.h"
#include "tml_ram.h"
#include "recomp_pause.h"
#include "recomp_settings.h"
#include "recomp_ui.h"
#include "../ui/ui_assets.h"
#include "../ui/ui_sound.h"
#include "../patches/frontend.h"
#include "../patches/hud.h"
#include "../patches/pause_menu.h"
#include "../patches/saria_ending.h"
#include "../patches/textbox.h"

// Natives the patches use to talk to the UI. Each part of the game's interface sends an array of words once a
// frame (layouts are in the patch headers) and the UI keeps the latest. UI requests going the other way are taken one
// at a time.

// UI side names for what goes back and forth
static_assert(static_cast<uint32_t>(recompui::PauseCommandKind::Close) == PAUSE_COMMAND_CLOSE);
static_assert(static_cast<uint32_t>(recompui::PauseCommandKind::Equip) == PAUSE_COMMAND_EQUIP);
static_assert(static_cast<uint32_t>(recompui::FrontendRequest::Erase) == FE_REQ_ERASE);
static_assert(static_cast<uint32_t>(recompui::FrontendRequest::Load) == FE_REQ_LOAD);
static_assert(recompui::TextboxIcon::Choice == TML_ICON_CHOICE);

namespace {
    struct Words {
        uint8_t* rdram;
        gpr base;

        uint32_t operator[](int i) const { return static_cast<uint32_t>(MEM_W(i * 4, base)); }

        // bytes packed into the words from i, the first in the top byte
        uint8_t byte(int i, int n) const { return ((*this)[i + n / 4] >> (24 - 8 * (n % 4))) & 0xFF; }

        float f(int i) const {
            uint32_t bits = (*this)[i];
            float value;
            memcpy(&value, &bits, sizeof(value));
            return value;
        }

        // n bytes of game memory at the address in word i
        template <typename T> std::vector<T> bytes(int i, size_t n) const {
            gpr addr = static_cast<int32_t>((*this)[i]);
            std::vector<T> out(n);
            for (size_t j = 0; j < n; j++) {
                out[j] = static_cast<T>(MEM_BU(j, addr));
            }
            return out;
        }
    };

    Words arg_words(uint8_t* rdram, recomp_context* ctx) {
        return { rdram, static_cast<gpr>(_arg<0, PTR(u32)>(rdram, ctx)) };
    }

    // the pause menu
    constexpr int icon_count = 130;
    constexpr int item_dungeon_compass = 0x75;
    constexpr int item_dungeon_map = 0x76;
    // dungeon item bits in the save (item.h)
    constexpr int dungeon_item_boss_key = 0;
    constexpr int dungeon_item_compass = 1;
    constexpr int dungeon_item_map = 2;

    // the game's RNG is held so the scene stays still
    bool rand_pinned = false;
    uint32_t rand_pinned_value = 0;

    bool pause_images_sent = false;

    // gItemIcons formats: 32x32 RGBA32 items, 16x24 IA8 song notes, 24x24 RGBA32 quest items and 48x48 IA8 heart
    // pieces
    struct IconFormat {
        uint32_t width;
        uint32_t height;
        bool ia8;
    };

    IconFormat icon_format(int item) {
        bool ia8 = (item >= 0x5A && item < 0x66) || item >= 0x7A;
        uint32_t width = item < 0x5A ? 32 : item < 0x66 ? 16 : item < 0x7A ? 24 : 48;
        uint32_t height = item >= 0x5A && item < 0x66 ? 24 : width;
        return { width, height, ia8 };
    }

    recompui::PauseIcon world_map_image() {
        // as wide and high as its place in pause.rml
        return recompui::load_hd_map("ui_textures/world_map_hd.png", 994, 414);
    }

    // item images for the pause menu, read from the ROM since the game only loads the ones it shows
    void send_pause_images(uint8_t* rdram) {
        std::vector<uint8_t> items = tml::rom_file(recomp::get_rom(), tml::rom::icon_item_static);
        std::vector<uint8_t> items_24 = tml::rom_file(recomp::get_rom(), tml::rom::icon_item_24_static);
        if (items.empty() || items_24.empty()) {
            return;
        }
        recompui::PauseImages images;
        gpr table = static_cast<int32_t>(tml::ram::item_icons);
        images.icons.resize(icon_count);
        for (int i = 0; i < icon_count; i++) {
            uint32_t tex = static_cast<uint32_t>(MEM_W(i * 4, table));
            uint32_t segment = (tex >> 24) & 0xF;
            const std::vector<uint8_t>* file = segment == 8 ? &items : segment == 9 ? &items_24 : nullptr;
            if (file == nullptr) {
                continue;
            }
            IconFormat format = icon_format(i);
            uint32_t pixels = format.width * format.height;
            uint32_t start = tex & 0xFFFFFF;
            if (start + pixels * (format.ia8 ? 1 : 4) > file->size()) {
                continue;
            }
            const uint8_t* texture = file->data() + start;
            recompui::PauseIcon& icon = images.icons[i];
            icon.width = format.width;
            icon.height = format.height;
            if (format.ia8) {
                icon.rgba = recompui::ia8_to_rgba(texture, pixels);
            } else {
                icon.rgba.assign(texture, texture + pixels * 4);
            }
        }
        // the game's table has the compass and map swapped, its own menu never used it for them
        std::swap(images.icons[item_dungeon_compass], images.icons[item_dungeon_map]);
        images.world_map = world_map_image();
        recompui::set_pause_images(std::move(images));
        pause_images_sent = true;
    }
} // namespace

// the settings the controller's menu button opens in play, which hold the game like a dialog does
static bool quick_settings_open() {
    return recompui::settings_open() && !recompui::frontend_shown();
}

// Start of Play_Update: whether the game holds this frame. The pause menu and dialogs are the UI's, the game just
// doesn't update while they're open (patches/pause_menu.c runs instead).
extern "C" int tml_menu_frozen(uint8_t* rdram) {
    bool frozen = recompui::pause_menu_open() || recompui::dialog_open() || quick_settings_open();
    if (!frozen) {
        rand_pinned = false;
    } else if (!rand_pinned) {
        rand_pinned = true;
        rand_pinned_value = tml::word(rdram, game::rand_state);
    } else {
        tml::word(rdram, game::rand_state) = rand_pinned_value;
    }
    return frozen;
}

// patches/hud.c
extern "C" void recomp_update_hud(uint8_t* rdram, recomp_context* ctx) {
    Words w = arg_words(rdram, ctx);
    recompui::HudState state;
    state.health = w[HUD_WORD_HEALTH];
    state.health_capacity = w[HUD_WORD_HEALTH_CAPACITY];
    state.health_alpha = w[HUD_WORD_HEALTH_ALPHA];
    state.rupees = w[HUD_WORD_RUPEES];
    state.rupee_capacity = w[HUD_WORD_RUPEE_CAPACITY];
    state.rupee_digits = w[HUD_WORD_RUPEE_DIGITS];
    state.counter_alpha = w[HUD_WORD_COUNTER_ALPHA];
    state.keys = static_cast<int32_t>(w[HUD_WORD_KEYS]);
    state.boss_key = w[HUD_WORD_BOSS_KEY] != 0;
    state.action = w[HUD_WORD_ACTION];
    state.action_alpha = w[HUD_WORD_ACTION_ALPHA];
    state.link_x = w.f(HUD_WORD_LINK_X);
    state.link_y = w.f(HUD_WORD_LINK_Y);
    uint32_t c_items = w[HUD_WORD_C_ITEMS];
    gpr icons = static_cast<int32_t>(w[HUD_WORD_C_ICONS]);
    for (int i = 0; i < 3; i++) {
        // the game only draws buttonItems below 0xF0, the rest mean no item
        uint8_t item = (c_items >> (16 - 8 * i)) & 0xFF;
        state.c_items[i] = item >= 0xF0 ? 0xFF : item;
        state.c_alpha[i] = w[HUD_WORD_C_ALPHA_LEFT + i];
        state.c_ammo[i] = w[HUD_WORD_C_AMMO_LEFT + i];
        // the game's own icon for items the HD packs don't have. Button i + 1, B is 0.
        if (icons != 0 && state.c_items[i] != 0xFF) {
            state.c_icons[i].resize(32 * 32 * 4);
            for (size_t j = 0; j < state.c_icons[i].size(); j++) {
                state.c_icons[i][j] = MEM_B((i + 1) * 0x1000 + j, icons);
            }
        }
    }
    state.reticle_alpha = w[HUD_WORD_RETICLE_ALPHA];
    state.reticle_x = w.f(HUD_WORD_RETICLE_X);
    state.reticle_y = w.f(HUD_WORD_RETICLE_Y);
    state.reticle_radius = w.f(HUD_WORD_RETICLE_RADIUS);
    state.reticle_color = w[HUD_WORD_RETICLE_COLOR];
    state.reticle_spin = w[HUD_WORD_RETICLE_SPIN];
    state.target_kind = w[HUD_WORD_TARGET_KIND];
    state.arrow_alpha = w[HUD_WORD_ARROW_ALPHA];
    state.arrow_x = w.f(HUD_WORD_ARROW_X);
    state.arrow_y = w.f(HUD_WORD_ARROW_Y);
    state.arrow_height = w.f(HUD_WORD_ARROW_HEIGHT);
    state.arrow_color = w[HUD_WORD_ARROW_COLOR];
    state.shop_cursor = w[HUD_WORD_SHOP_CURSOR] != 0;
    state.shop_cursor_x = w.f(HUD_WORD_SHOP_CURSOR_X);
    state.shop_cursor_y = w.f(HUD_WORD_SHOP_CURSOR_Y);
    state.shop_cursor_size = w.f(HUD_WORD_SHOP_CURSOR_SIZE);
    state.shop_prompts = w[HUD_WORD_SHOP_PROMPTS];
    uint32_t room = w[HUD_WORD_MAP_ROOM];
    if (room != HUD_NO_MAP) {
        recompui::Minimap& map = state.minimap;
        map.alpha = w[HUD_WORD_MAP_ALPHA];
        map.link_yaw = static_cast<uint16_t>(w[HUD_WORD_MAP_LINK_YAW]);
        uint32_t scene = w[HUD_WORD_MAP_SCENE];
        uint32_t kind = w[HUD_WORD_MAP_KIND];
        if (kind == HUD_MINIMAP_DUNGEON) {
            uint32_t dungeon = w[HUD_WORD_MAP_DUNGEON];
            map.compass = w[HUD_WORD_MAP_COMPASS] != 0;
            map.track_link = map.compass;
            if (room < tml::hollow_root_keep_rooms) {
                map.image = "minimap/07_" + std::to_string(room) + ".png";
            }
            map.marks = tml::minimap_marks(rdram, dungeon, room);
            map.chests_open = w[HUD_WORD_MAP_CHESTS_OPEN];
            map.link_x = w.f(HUD_WORD_MAP_LINK_X);
            map.link_y = w.f(HUD_WORD_MAP_LINK_Y);
            map.start_x = w.f(HUD_WORD_MAP_START_X);
            map.start_y = w.f(HUD_WORD_MAP_START_Y);
            map.start_yaw = static_cast<uint16_t>(w[HUD_WORD_MAP_START_YAW]);
        } else if (const tml::AreaMap* area =
                       tml::area_map(scene, room, kind == HUD_MINIMAP_TERRAIN, w.f(HUD_WORD_MAP_LINK_X))) {
            map.image = area->image;
            map.terrain = area->terrain;
            map.hud_scale = area->hud_scale;
            map.link_x = std::clamp(area->x(w.f(HUD_WORD_MAP_LINK_X)), 0.0f, static_cast<float>(recompui::map_width));
            map.link_y = std::clamp(area->y(w.f(HUD_WORD_MAP_LINK_Y)), area->link_min_y,
                                    static_cast<float>(recompui::map_height));
            // in the maze he only shows in a clearing, not the tunnels between
            map.track_link = area->clearing < 0 || area->covers(map.link_x, map.link_y);
        }
        map.shown = !map.image.empty();
    }
    recompui::set_hud_state(state);
}

// patches/letterbox.c
extern "C" void recomp_set_letterbox(uint8_t* rdram, recomp_context* ctx) {
    recompui::set_letterbox(_arg<0, s32>(rdram, ctx));
}

// TML's ending Saria actor draws its title and "The End" through one sprite helper, the tml.toml hook passes the fade
// (the color alpha) and skips drawing
extern "C" void tml_end_title(uint32_t color) {
    recompui::set_end_title(static_cast<int>(color & 0xFF));
}

// patches/messages.c
extern "C" void recomp_update_credits(uint8_t* rdram, recomp_context* ctx) {
    recompui::set_credits_frame(_arg<0, s32>(rdram, ctx), _arg<1, u32>(rdram, ctx));
    recompui::set_credits_playing(_arg<2, s32>(rdram, ctx) != 0);
}

// patches/saria_ending.c
extern "C" void recomp_update_saria_farewell(uint8_t* rdram, recomp_context* ctx) {
    Words w = arg_words(rdram, ctx);
    recompui::SariaFarewell state;
    state.shown = w[SARIA_WORD_SHOWN] != 0;
    state.fade = w.f(SARIA_WORD_FADE);
    state.length = w.f(SARIA_WORD_LENGTH);
    state.x = w.f(SARIA_WORD_X);
    state.feet_y = w.f(SARIA_WORD_FEET_Y);
    state.head_y = w.f(SARIA_WORD_HEAD_Y);
    recompui::set_saria_farewell(state);
}

// patches/textbox.c
extern "C" void recomp_update_textbox(uint8_t* rdram, recomp_context* ctx) {
    Words w = arg_words(rdram, ctx);
    recompui::TextboxState state;
    state.shown = w[TEXTBOX_WORD_SHOWN] != 0;
    if (state.shown) {
        state.box_type = w[TEXTBOX_WORD_BOX_TYPE];
        state.position = w[TEXTBOX_WORD_POSITION];
        state.msg_mode = w[TEXTBOX_WORD_MSG_MODE];
        state.draw_pos = w[TEXTBOX_WORD_DRAW_POS];
        state.choice_index = w[TEXTBOX_WORD_CHOICE_INDEX];
        state.icon = w[TEXTBOX_WORD_ICON];
        state.text_alpha = w[TEXTBOX_WORD_TEXT_ALPHA];
        state.notes = w[TEXTBOX_WORD_NOTES];
        state.ghost = w[TEXTBOX_WORD_GHOST];
        state.staff = w[TEXTBOX_WORD_STAFF];
        state.page = w.bytes<uint8_t>(TEXTBOX_WORD_BUF, std::min<uint32_t>(w[TEXTBOX_WORD_LENGTH], 0x500));

        uint32_t item_size = w[TEXTBOX_WORD_ITEM_SIZE];
        if (w[TEXTBOX_WORD_ITEM_TEX] != 0 && item_size <= 32) {
            state.item_size = item_size;
            state.item_id = w[TEXTBOX_WORD_ITEM_ID];
            state.item_pixels = w.bytes<char>(TEXTBOX_WORD_ITEM_TEX, item_size * item_size * 4);
        }
    }
    recompui::set_textbox_state(std::move(state));
}

// message Message_OpenText just loaded into buf, fixed in place (see message_fixes.cpp). Returns its length.
extern "C" void recomp_fix_message(uint8_t* rdram, recomp_context* ctx) {
    uint16_t text_id = static_cast<uint16_t>(_arg<0, u32>(rdram, ctx));
    int8_t get_item = static_cast<int8_t>(_arg<1, u32>(rdram, ctx));
    gpr buf = static_cast<int32_t>(_arg<2, u32>(rdram, ctx));
    u32 length = std::min(_arg<3, u32>(rdram, ctx), u32{ TML_MESSAGE_CAPACITY });

    std::vector<uint8_t> message(length);
    for (u32 i = 0; i < length; i++) {
        message[i] = MEM_BU(i, buf);
    }
    std::vector<uint8_t> fixed = tml::fix_message(text_id, get_item, message);
    if (fixed != message && fixed.size() <= TML_MESSAGE_CAPACITY) {
        for (size_t i = 0; i < fixed.size(); i++) {
            MEM_BU(i, buf) = fixed[i];
        }
        length = static_cast<u32>(fixed.size());
    }
    _return(ctx, length);
}

// patches/frontend.c, the save files the front end shows over the title scene
extern "C" void recomp_update_frontend(uint8_t* rdram, recomp_context* ctx) {
    Words w = arg_words(rdram, ctx);
    recompui::FrontendState state;
    state.ready = w[FE_WORD_READY] != 0;
    state.loading = w[FE_WORD_LOADING] != 0;
    for (int i = 0; i < 3; i++) {
        int base = FE_WORD_SLOT_BASE + i * FE_SLOT_WORDS;
        recompui::FrontendFile& file = state.files[i];
        file.occupied = w[base + FE_SLOT_OCCUPIED] != 0;
        for (int c = 0; c < 8; c++) {
            file.name[c] = static_cast<uint8_t>(w[base + FE_SLOT_NAME0 + c / 4] >> (24 - (c % 4) * 8));
        }
        file.health_capacity = w[base + FE_SLOT_HEALTH_CAP];
        file.health = w[base + FE_SLOT_HEALTH];
        file.deaths = w[base + FE_SLOT_DEATHS];
        file.rupees = w[base + FE_SLOT_RUPEES];
        file.scene = w[base + FE_SLOT_SCENE];
    }
    recompui::set_frontend_state(std::move(state));
}

// patches/frontend.c, title scene camera eye
extern "C" void recomp_set_title_view(uint8_t* rdram, recomp_context* ctx) {
    Words w = arg_words(rdram, ctx);
    float matrix[16];
    for (int i = 0; i < 16; i++) {
        uint32_t bits = w[i];
        std::memcpy(&matrix[i], &bits, sizeof(float));
    }
    recompui::set_title_view(matrix);
}

extern "C" void recomp_get_frontend_request(uint8_t* rdram, recomp_context* ctx) {
    Words w = arg_words(rdram, ctx);
    uint32_t request[FE_REQ_WORDS];
    recompui::frontend_pending(request);
    for (int i = 0; i < FE_REQ_WORDS; i++) {
        MEM_W(i * 4, w.base) = request[i];
    }
}

// patches/pause_menu.c
extern "C" void recomp_update_pause(uint8_t* rdram, recomp_context* ctx) {
    Words w = arg_words(rdram, ctx);
    recompui::PauseSnapshot snapshot;
    for (int i = 0; i < 12; i++) {
        snapshot.world_map_points[i] = w.byte(PAUSE_WORD_WORLD_MAP_POINTS, i);
    }
    if (w[PAUSE_WORD_DUNGEON] != PAUSE_NO_DUNGEON) {
        recompui::DungeonMap& dungeon = snapshot.dungeon;
        uint32_t items = w[PAUSE_WORD_DUNGEON_ITEMS];
        dungeon.scene = static_cast<int>(w[PAUSE_WORD_DUNGEON]);
        dungeon.boss_key = (items & (1 << dungeon_item_boss_key)) != 0;
        dungeon.compass = (items & (1 << dungeon_item_compass)) != 0;
        dungeon.map = (items & (1 << dungeon_item_map)) != 0;
        dungeon.link_floor = static_cast<int>(w[PAUSE_WORD_LINK_FLOOR]);
        dungeon.link_room = w[PAUSE_WORD_LINK_ROOM] == PAUSE_NO_ROOM ? -1 : static_cast<int>(w[PAUSE_WORD_LINK_ROOM]);
        dungeon.boss_floor =
            w[PAUSE_WORD_BOSS_FLOOR] == PAUSE_NO_FLOOR ? -1 : static_cast<int>(w[PAUSE_WORD_BOSS_FLOOR]);
        dungeon.floors_visited = w[PAUSE_WORD_FLOORS_VISITED];
        dungeon.chests_open = w[PAUSE_WORD_CHESTS_OPEN];
        for (int i = 0; i < recompui::dungeon_floors; i++) {
            recompui::DungeonFloor& floor = dungeon.floors[i];
            floor.id = w.byte(PAUSE_WORD_FLOOR_IDS, i);
            floor.rooms_visited = static_cast<uint16_t>(w[PAUSE_WORD_FLOOR_ROOMS + i / 2] >> (i % 2 == 0 ? 16 : 0));
            if (floor.id != 0) {
                floor.map = tml::floor_map(i);
            }
        }
    }

    gpr save = static_cast<int32_t>(tml::ram::save_context);
    for (int i = 0; i < 4; i++) {
        snapshot.button_items[i] = MEM_BU(tml::save::button_items + i, save);
    }
    for (int i = 0; i < 3; i++) {
        snapshot.c_button_slots[i] = MEM_BU(tml::save::c_button_slots + i, save);
    }
    for (int i = 0; i < tml::save::item_slot_count; i++) {
        snapshot.items[i] = MEM_BU(tml::save::items + i, save);
    }
    for (int i = 0; i < 16; i++) {
        snapshot.ammo[i] = MEM_B(tml::save::ammo + i, save);
        snapshot.ammo_state[i] = (w[PAUSE_WORD_AMMO_STATES] >> (i * 2)) & 3;
    }
    snapshot.upgrades = MEM_W(tml::save::upgrades, save);
    snapshot.quest_items = MEM_W(tml::save::quest_items, save);
    recompui::set_pause_snapshot(snapshot);

    if (!pause_images_sent) {
        send_pause_images(rdram);
    }
}

extern "C" void recomp_get_pause_command(uint8_t* rdram, recomp_context* ctx) {
    Words w = arg_words(rdram, ctx);
    recompui::PauseCommand command;
    recompui::take_pause_command(command);
    MEM_W(0, w.base) = static_cast<uint32_t>(command.kind);
    MEM_W(4, w.base) = command.a;
    MEM_W(8, w.base) = command.b;
}

extern "C" void recomp_open_pause_menu(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, static_cast<int32_t>(recompui::request_pause_menu()));
}

extern "C" void recomp_dialog_open(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx,
            static_cast<int32_t>((recompui::dialog_open() || quick_settings_open()) && !recompui::pause_menu_open()));
}

// patches/ui_sound.c, menu sounds are the game's own
extern "C" void recomp_get_ui_sound(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, static_cast<int32_t>(recompui::next_ui_sound()));
}

extern "C" void recomp_show_autosave_notice(uint8_t* rdram, recomp_context* ctx) {
    recompui::show_toast("Saved");
}
