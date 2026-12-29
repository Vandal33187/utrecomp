#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <array>
#include <list>
#include <vector>

#include "SDL.h"
#include "RmlUi/Core.h"

#include "recomp_pause.h"

namespace recomp {
    enum class GameInput;
}

namespace Rml {
    class ElementDocument;
    class Context;
    class Event;
} // namespace Rml

namespace recompui {
    void queue_event(const SDL_Event& event);
    bool try_deque_event(SDL_Event& out);

    // One UI document from assets/, shown and hidden as a whole. While visible it can take game input, the mouse, or
    // neither. UI thread only, component updates run there.
    struct Layer {
        Rml::ElementDocument* document = nullptr;
        bool captures_input = false;
        bool captures_mouse = false;
    };

    // loads the document hidden, layers live as long as the UI
    // themed: with the stone look of the native menus
    Layer* load_layer(const std::filesystem::path& rml, bool captures_input, bool captures_mouse, bool themed = true);
    void show_layer(Layer* layer);
    void hide_layer(Layer* layer);
    // shows or hides it if needed
    void set_layer_shown(Layer* layer, bool shown);
    void hide_all_layers();
    bool is_layer_shown(const Layer* layer);
    bool is_capturing_input();
    // a menu covering the game is open. The pause menu and dialogs go over it, the HUD stays.
    bool is_game_covered();
    // game is in the play state drawing its interface, so past the title and file select
    bool hud_active();
    bool is_capturing_mouse();

    Layer* launcher_layer();

    // two-choice question styled like the pause menu. The game stops while it's open.
    void init_dialog();
    void update_dialog();
    bool dialog_open();
    bool dialog_event(const SDL_Event& event);
    void open_dialog(const std::string& title, const std::string& text, const std::string& confirm_label,
                     const std::string& cancel_label, std::function<void()> on_confirm);
    void init_toast();
    void show_toast(const std::string& text);
    // tiny text in the corner, gone when it isn't renewed
    void show_info(const std::string& text);
    void update_toast();
    // A black screen while a cutscene is skipped, and the question before it. From any thread.
    void show_skip(bool cover, const std::string& prompt);
    void init_credits();
    void update_credits();
    void set_credits_frame(int scene, uint32_t frame);
    // the credits are on, from their first scene to "The End"
    void set_credits_playing(bool playing);
    bool credits_playing();
    void init_ending();
    void update_ending();
    void note_ending_frame(int scene, uint32_t frame);
    void set_end_title(int alpha);

    // Saria fading away in the finale, from patches/saria_ending.c
    struct SariaFarewell {
        bool shown = false;
        // game frames since her fade started, and its length
        float fade = 0.0f;
        float length = 1.0f;
        // her feet and head on screen, -1 to 1 across the 4:3 frame
        float x = 0.0f;
        float feet_y = 0.0f;
        float head_y = 0.0f;
    };
    void set_saria_farewell(const SariaFarewell& state);

    namespace TextboxIcon {
        // matches TmlTextboxIcon in patches/textbox.h
        constexpr uint32_t None = 0;
        constexpr uint32_t Next = 1;
        constexpr uint32_t End = 2;
        constexpr uint32_t Choice = 3;
    } // namespace TextboxIcon

    struct TextboxState {
        bool shown = false;
        uint32_t box_type = 0;
        uint32_t position = 2;
        uint32_t msg_mode = 0;
        uint32_t draw_pos = 0;
        uint32_t choice_index = 0;
        uint32_t icon = TextboxIcon::None;
        uint32_t text_alpha = 255;
        std::vector<uint8_t> page;
        uint32_t item_size = 0;
        uint32_t item_id = 0;
        std::vector<char> item_pixels;
        // ocarina notes on the staff, see TEXTBOX_WORD_NOTES
        uint32_t notes = 0xFFFFFFFF;
        // song to play back and staff state, see TEXTBOX_WORD_GHOST and TEXTBOX_WORD_STAFF
        uint32_t ghost = 0xFFFFFFFF;
        uint32_t staff = 0;
    };

    struct HudState {
        uint32_t health = 0;
        uint32_t health_capacity = 0;
        uint32_t health_alpha = 0;
        uint32_t rupees = 0;
        uint32_t rupee_capacity = 0;
        uint32_t rupee_digits = 2;
        uint32_t counter_alpha = 0;
        int32_t keys = -1;
        bool boss_key = false;
        uint32_t action = 0xFF;
        uint32_t action_alpha = 0;
        float link_x = 0.0f;
        float link_y = 0.0f;
        // C left, down and right
        uint8_t c_items[3] = { 0xFF, 0xFF, 0xFF };
        uint32_t c_alpha[3] = {};
        uint32_t c_ammo[3] = { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF };
        std::vector<char> c_icons[3];
        uint32_t reticle_alpha = 0;
        float reticle_x = 0.0f;
        float reticle_y = 0.0f;
        float reticle_radius = 0.0f;
        uint32_t reticle_color = 0;
        uint32_t reticle_spin = 0;
        uint32_t target_kind = 0;
        // target marker position, height in the same units
        uint32_t arrow_alpha = 0;
        float arrow_x = 0.0f;
        float arrow_y = 0.0f;
        float arrow_height = 0.0f;
        uint32_t arrow_color = 0xFFFFFF;
        // shop cursor on a shelf item (center and half height) and its stick prompts, bit 0 left and bit 1 right
        bool shop_cursor = false;
        float shop_cursor_x = 0.0f;
        float shop_cursor_y = 0.0f;
        float shop_cursor_size = 0.0f;
        uint32_t shop_prompts = 0;
        Minimap minimap;
    };

    void init_hud();
    // control bound to an N64 button, as a promptfont glyph
    std::string bound_glyph(recomp::GameInput input, const char* fallback);
    // C button item position on screen in pixels (center and width), for icons flying to it
    bool hud_c_item_rect(int button, float& x, float& y, float& size);
    // height of the dungeon minimap in the bottom right, 0 when hidden
    float hud_minimap_height_dp();
    void set_hud_state(const HudState& state);
    void update_hud();

    void init_letterbox();
    void set_letterbox(int size);
    void update_letterbox();
    // current bar heights, UI pixels
    float get_letterbox_height();

    // Area title card, drawn when the game would. alpha 0 means hidden.
    struct TitleCardState {
        uint32_t scene = 0;
        // the game's timers say the card is up, the UI does its own fade
        bool active = false;
        uint32_t width = 0;
        uint32_t height = 0;
        // game's center position in N64 pixels, area names are at 80
        int32_t y = 80;
        // game's IA8 name texture
        std::vector<uint8_t> texture;
    };

    // Front end: title screen, file select and everything before gameplay. The game runs its title scene behind it
    // and reads the save files there (patches/frontend.c).
    struct FrontendFile {
        bool occupied = false;
        // game name characters
        uint8_t name[8] = {};
        uint32_t health_capacity = 0;
        uint32_t health = 0;
        uint32_t deaths = 0;
        uint32_t rupees = 0;
        uint32_t scene = 0;
    };

    struct FrontendState {
        // title scene is up and saves are loaded
        bool ready = false;
        // a file was picked and the game is starting
        bool loading = false;
        FrontendFile files[3];
    };

    enum class FrontendRequest : uint32_t { None, Load, New, Copy, Erase };

    void set_frontend_state(FrontendState&& state);
    FrontendState get_frontend_state();
    // last time the game sent its files, to tell if the title scene is running
    bool frontend_fresh();
    void frontend_request(FrontendRequest kind, uint32_t a = 0, uint32_t b = 0, const uint8_t* name = nullptr);
    // pending request, [sequence, kind, a, b, name0, name1]
    void frontend_pending(uint32_t* words);
    // title scene view and projection each frame, 16 floats like MtxF, for the light drawn over it
    void set_title_view(const float* matrix);

    // TML's area name for a scene, or null
    const char* scene_name(uint32_t scene);
    // area a save was made in, using the outside area for houses and grottos (src/ui/ui_title_card.cpp)
    const char* area_name(uint32_t scene);
    // HUD heart (quarters, 0 to 4) and rupee for something dp wide, scale is screen pixels per dp
    std::string hud_heart(int quarters, float dp, float scale);
    std::string hud_rupee(float dp, float scale);

    void init_frontend();
    // waits for the art and ROM threads before the UI shuts down
    void shutdown_frontend();
    void update_frontend();
    bool frontend_shown();
    // name entry is up, the only place that takes typed text
    bool frontend_typing();
    // keyboard and controller while the front end is up
    bool frontend_event(const SDL_Event& event);

    void init_title_card();
    void set_title_card_state(TitleCardState&& state);
    void update_title_card();

    void init_textbox();
    void set_textbox_state(TextboxState&& state);
    void update_textbox();

    void get_window_size(int& width, int& height);

    bool get_cont_active(void);
    void set_cont_active(bool active);
    void activate_mouse();

    void message_box(const char* msg);

    void set_render_hooks();

    void queue_image_from_bytes_rgba32(const std::string& src, const std::vector<char>& bytes, uint32_t width,
                                       uint32_t height);
    void queue_image_from_bytes_file(const std::string& src, const std::vector<char>& bytes);
    void release_image(const std::string& src);
} // namespace recompui
