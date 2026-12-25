#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>

#include "recomp_ui.h"
#include "ui_assets.h"
#include "tml_support.h"
#include "tml_config.h"
#include "ultramodern/ultramodern.hpp"

#include "RmlUi/Core.h"
#include "ui_easing.h"

// Area title cards drawn with RmlUi. The game still runs the card timers and sends their state every frame from
// TitleCard_Draw (src/game/hud.cpp), the band and name are drawn here at full resolution.

namespace {
    using clock = std::chrono::steady_clock;

    constexpr float plate_dp = 44.0f;
    constexpr uint32_t texture_rows = 16;
    // area names are centered above this in N64 pixels, bosses are lower
    constexpr int area_y = 100;
    // in and out durations, seconds
    constexpr float in_time = 0.8f;
    constexpr float out_time = 0.45f;
    constexpr float rise_dp = 12.0f;
    constexpr float dash_opacity = 0.85f;

    // band color by region, TML's own title card colors darkened: the woods, Monktown and everything else. The last
    // dungeon gets a deep rose of its own, for the fairies.
    constexpr uint32_t region_woods = 0x4C4B00;
    constexpr uint32_t region_monktown = 0x4C0000;
    constexpr uint32_t region_other = 0x004C29;
    constexpr uint32_t region_fairy_keep = 0x5E1A34;
    constexpr char fairy_keep_name[] = "Fairy Keep";

    // TML's title card and pause menu names for each scene, by scene id, with its region
    struct SceneName {
        uint32_t scene;
        const char* name;
        uint32_t region;
    };

    const SceneName scene_names[] = {
        { 0x03, "Kasuto Sanctuary", region_monktown }, { 0x07, fairy_keep_name, region_fairy_keep },
        { 0x2B, "Library", region_monktown },          { 0x32, "Bombchu Shop", region_monktown },
        { 0x52, "Kasuto Canyon", region_monktown },    { 0x55, "Kokiri Forest", region_woods },
        { 0x5A, "Deku Crossing", region_other },       { 0x5B, "Deep Woods", region_woods },
        { 0x5D, "Deku Grove", region_other },          { 0x63, "Cucco Ranch", region_other },
    };

    // Where a save says it was made, by scene id: the outside area for houses, shops and grottos, or the place itself
    struct AreaName {
        uint32_t scene;
        const char* name;
    };

    const AreaName area_names[] = {
        { 0x00, "Deep Woods" },    { 0x03, "Kasuto Sanctuary" }, { 0x07, fairy_keep_name }, { 0x18, fairy_keep_name },
        { 0x26, "Kokiri Forest" }, { 0x27, "Kokiri Forest" },    { 0x28, "Kokiri Forest" }, { 0x2A, "Kasuto Canyon" },
        { 0x2B, "Kasuto Canyon" }, { 0x32, "Kasuto Canyon" },    { 0x36, "Cucco Ranch" },   { 0x43, "Lost Woods" },
        { 0x52, "Kasuto Canyon" }, { 0x55, "Kokiri Forest" },    { 0x56, "Kokiri Forest" }, { 0x5A, "Deku Crossing" },
        { 0x5B, "Deep Woods" },    { 0x5C, "Deku Grove" },       { 0x5D, "Deku Grove" },    { 0x63, "Cucco Ranch" },
        { 0x6B, "Kasuto Canyon" }, { 0x6D, "Deku Crossing" },
    };

    // boss cards by scene: title and name
    struct BossName {
        uint32_t scene;
        const char* epithet;
        const char* name;
    };

    const BossName boss_names[] = {
        { 0x18, "Fairy-Fueled Demon", "Arborachnid" },
    };

    const BossName* boss_entry(uint32_t scene) {
        for (const BossName& entry : boss_names) {
            if (entry.scene == scene) {
                return &entry;
            }
        }
        return nullptr;
    }

    constexpr float boss_in_time = 1.2f;
    constexpr float boss_out_time = 0.8f;

    const SceneName* scene_entry(uint32_t scene) {
        for (const SceneName& entry : scene_names) {
            if (entry.scene == scene) {
                return &entry;
            }
        }
        return nullptr;
    }

    uint32_t region_color(uint32_t scene) {
        const SceneName* entry = scene_entry(scene);
        return entry != nullptr ? entry->region : region_other;
    }
    struct {
        std::mutex mutex;
        recompui::TitleCardState latest;
        clock::time_point stamp{};
        bool changed = false;
    } incoming;

    struct {
        recompui::Layer* layer = nullptr;
        Rml::Element* band = nullptr;
        Rml::Element* fade = nullptr;
        Rml::Element* name = nullptr;
        Rml::Element* text = nullptr;
        Rml::Element* plate = nullptr;
        std::vector<Rml::Element*> dashes;
        Rml::Element* boss_rays = nullptr;
        Rml::Element* rays_a = nullptr;
        Rml::Element* rays_b = nullptr;
        Rml::Element* boss = nullptr;
        Rml::Element* name_box = nullptr;
        Rml::Element* boss_glow = nullptr;
        Rml::Element* boss_name = nullptr;
        Rml::Element* epithet = nullptr;
        bool is_boss = false;
        // seconds since the boss card started, for the light shimmer
        float boss_clock = 0.0f;
        recompui::TitleCardState card;
        std::vector<uint8_t> texture;
        // 0 to 1, in progress
        float progress = 0.0f;
        // 0 to 1, out progress
        float leave = 0.0f;
        bool need_start = false;
        float shown_progress = -1.0f;
        bool was_active = false;
        uint32_t scene = ~0u;
        clock::time_point last{};
        int plate_count = 0;
        // scale the boss name was last prerendered at, and frames left of that
        float warm_dp = 0.0f;
        int warm_frames = 0;
    } tc;

    // boss cards sit lower and keep the game's texture
    const char* name_for(const recompui::TitleCardState& state) {
        return state.y > area_y ? nullptr : recompui::scene_name(state.scene);
    }

    // The scene's name file is one 144x16 image. The game's texture for it is taller and the rest isn't the name.
    std::vector<char> texture_rgba(const std::vector<uint8_t>& texture, uint32_t width) {
        std::vector<uint8_t> name(static_cast<size_t>(width) * texture_rows, 0);
        std::copy_n(texture.begin(), std::min(name.size(), texture.size()), name.begin());
        return recompui::ia8_to_rgba(name.data(), name.size());
    }

    void set_boss_text(const BossName* boss) {
        std::string name = boss->name;
        for (char& c : name) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        tc.boss_name->SetInnerRML(name);
        tc.boss_glow->SetInnerRML(name);
        tc.epithet->SetInnerRML(boss->epithet);
    }

    // The glow and outline around a boss name get rendered into a texture the first time it shows, which hitched the
    // game right as the card came in. The name is drawn once hidden first, and again when the UI scale changes since
    // that makes a new texture.
    void start_warm() {
        tc.band->SetProperty("display", "none");
        tc.name->SetProperty("display", "none");
        tc.boss_rays->SetProperty("display", "block");
        tc.boss->SetProperty("display", "block");
        for (Rml::Element* element : { tc.boss_name, tc.boss_glow, tc.epithet, tc.rays_a, tc.rays_b }) {
            element->SetProperty("opacity", "0");
        }
        set_boss_text(&boss_names[0]);
        tc.warm_frames = 3;
    }

    // new card starting, set up the band and name
    void start_card() {
        const recompui::TitleCardState& card = tc.card;
        const BossName* boss = card.y > area_y ? boss_entry(card.scene) : nullptr;
        tc.is_boss = boss != nullptr;
        tc.band->SetProperty("display", tc.is_boss ? "none" : "block");
        tc.name->SetProperty("display", tc.is_boss ? "none" : "flex");
        tc.boss_rays->SetProperty("display", tc.is_boss ? "block" : "none");
        tc.boss->SetProperty("display", tc.is_boss ? "block" : "none");
        if (tc.is_boss) {
            set_boss_text(boss);
            tc.boss_clock = 0.0f;
            return;
        }
        char tint[16];
        snprintf(tint, sizeof(tint), "#%06x", region_color(card.scene));
        tc.fade->SetProperty("image-color", tint);
        const char* name = name_for(card);
        for (Rml::Element* dash : tc.dashes) {
            dash->SetProperty("display", name != nullptr ? "block" : "none");
        }
        if (name != nullptr) {
            tc.text->SetInnerRML(name);
            tc.text->SetProperty("display", "block");
            tc.plate->SetProperty("display", "none");
        } else {
            // no name for it, use the game's texture
            std::string src = "?/title_card/plate/" + std::to_string(tc.plate_count++);
            recompui::queue_image_from_bytes_rgba32(src, texture_rgba(tc.texture, card.width), card.width,
                                                    texture_rows);
            tc.text->SetInnerRML("");
            tc.text->SetProperty("display", "none");
            tc.plate->SetAttribute("src", src);
            tc.plate->SetProperty("width", std::to_string(plate_dp * card.width / texture_rows) + "dp");
            tc.plate->SetProperty("display", "block");
        }
    }
} // namespace

namespace {
    // in: the band stretches out from the center, then the name rises into it. out: the name fades first, then the band
    void animate_area() {
        float p = tc.progress;
        float open = easing::cubic_out(p / 0.6f);
        float name_in = easing::cubic_out((p - 0.3f) / 0.7f);
        float band_alpha = 1.0f - easing::smoothstep(tc.leave);
        float name_t = name_in * (1.0f - easing::smoothstep(std::min(1.0f, tc.leave / 0.7f)));
        tc.band->SetProperty("transform", "scaleX(" + std::to_string(std::max(open, 0.02f)) + ")");
        tc.fade->SetProperty("opacity", std::to_string(band_alpha));
        // a parent's opacity doesn't reach background or image elements, so they get it set directly
        tc.name->SetProperty("opacity", std::to_string(name_t));
        for (Rml::Element* dash : tc.dashes) {
            dash->SetProperty("opacity", std::to_string(name_t * dash_opacity));
        }
        tc.plate->SetProperty("opacity", std::to_string(name_t));
        tc.name->SetProperty("transform", "translateY(" + std::to_string((1.0f - name_in) * rise_dp) + "dp)");
    }

    // in: light bursts out behind the name as it comes up white hot and settles, the title fades in over it. The light
    // keeps shimmering and spreading slowly while it's up. out: everything fades and the light pulls back in.
    void animate_boss() {
        float t = tc.progress * boss_in_time;
        float c = tc.boss_clock;
        float out = easing::smoothstep(tc.leave);
        float keep = 1.0f - out;

        float burst = easing::cubic_out(std::clamp(t / 0.7f, 0.0f, 1.0f));
        float flare = std::exp(-std::max(0.0f, c - 0.12f) * 3.0f) * std::min(1.0f, c / 0.12f);
        float rays = std::min(1.0f, 0.55f + flare * 0.6f) * std::min(1.0f, c / 0.1f) * keep;
        float spread = 0.55f + burst * 0.45f + c * 0.025f - out * 0.15f;
        float shimmer = 0.5f + 0.5f * std::sin(c * 1.7f);
        tc.rays_a->SetProperty("opacity", std::to_string(rays * (0.35f + 0.65f * shimmer)));
        tc.rays_b->SetProperty("opacity", std::to_string(rays * (0.35f + 0.65f * (1.0f - shimmer))));
        tc.boss_rays->SetProperty("transform", "scale(" + std::to_string(spread * 1.05f) + ", " +
                                                   std::to_string(spread * (1.0f - out * 0.4f)) + ")");

        float name_in = easing::smoothstep(std::clamp((t - 0.05f) / 0.4f, 0.0f, 1.0f));
        float settle = easing::cubic_out(std::clamp(t / 1.0f, 0.0f, 1.0f));
        float scale = 1.07f - settle * 0.07f + out * 0.03f;
        tc.boss_name->SetProperty("opacity", std::to_string(name_in * keep));
        tc.boss_glow->SetProperty(
            "opacity",
            std::to_string(std::min(1.0f, 0.55f + flare * 0.8f + 0.08f * std::sin(c * 2.3f)) * name_in * keep));
        tc.name_box->SetProperty("transform", "scale(" + std::to_string(scale) + ")");

        float e = easing::smoothstep(std::clamp((t - 0.4f) / 0.5f, 0.0f, 1.0f));
        tc.epithet->SetProperty("opacity", std::to_string(e * keep));
        tc.epithet->SetProperty("transform", "translateY(" + std::to_string((1.0f - e) * 6.0f) + "dp)");
    }
} // namespace

const char* recompui::scene_name(uint32_t scene) {
    const SceneName* entry = scene_entry(scene);
    return entry != nullptr ? entry->name : nullptr;
}

const char* recompui::area_name(uint32_t scene) {
    for (const AreaName& entry : area_names) {
        if (entry.scene == scene) {
            return entry.name;
        }
    }
    return nullptr;
}

void recompui::init_title_card() {
    tc.layer = load_layer(tml::get_asset_path("title_card.rml"), false, false);
    Rml::ElementDocument* doc = tc.layer->document;
    tc.band = doc->GetElementById("band");
    tc.fade = doc->GetElementById("fade");
    tc.fade->SetAttribute("src", image_src("title_card/band.png"));
    tc.name = doc->GetElementById("name");
    tc.text = doc->GetElementById("text");
    tc.plate = doc->GetElementById("plate");
    Rml::ElementList dashes;
    doc->GetElementsByClassName(dashes, "dash");
    tc.dashes.assign(dashes.begin(), dashes.end());

    tc.boss_rays = doc->GetElementById("bossrays");
    tc.rays_a = doc->GetElementById("raysa");
    tc.rays_b = doc->GetElementById("raysb");
    tc.rays_a->SetAttribute("src", image_src("title_card/rays_0.png"));
    tc.rays_b->SetAttribute("src", image_src("title_card/rays_1.png"));
    tc.boss = doc->GetElementById("boss");
    tc.name_box = doc->GetElementById("namebox");
    tc.boss_glow = doc->GetElementById("bossglow");
    tc.boss_name = doc->GetElementById("bossname");
    tc.epithet = doc->GetElementById("epithet");
}

void recompui::set_title_card_state(TitleCardState&& state) {
    std::lock_guard lock{ incoming.mutex };
    // the name only comes with a card, keep the last one
    if (state.texture.empty()) {
        state.texture = std::move(incoming.latest.texture);
    }
    incoming.latest = std::move(state);
    incoming.stamp = clock::now();
    incoming.changed = true;
}

void recompui::update_title_card() {
    if (tc.layer == nullptr) {
        return;
    }

    clock::time_point stamp;
    {
        std::lock_guard lock{ incoming.mutex };
        if (incoming.changed) {
            tc.card = incoming.latest;
            incoming.changed = false;
            if (!tc.card.texture.empty()) {
                tc.texture = tc.card.texture;
            }
        }
        stamp = incoming.stamp;
    }
    // the card fades on its own clock instead of the game's alpha, which steps at 20 fps
    auto now = clock::now();
    float dt =
        tc.last == clock::time_point{} ? 0.0f : std::min(std::chrono::duration<float>(now - tc.last).count(), 0.1f);
    tc.last = now;

    // the game stops sending updates when the scene ends
    bool game_ok = ultramodern::is_game_started() && !is_game_covered() && now - stamp < std::chrono::milliseconds(500);
    bool active = tc.card.active && game_ok;
    bool shown = is_layer_shown(tc.layer);
    bool new_scene = active && tc.card.scene != tc.scene;
    bool starting = active && ((!tc.was_active && tc.progress <= 0.0f) || new_scene);
    if (starting) {
        tc.scene = tc.card.scene;
        tc.is_boss = tc.card.y > area_y && boss_entry(tc.card.scene) != nullptr;
        tc.progress = 0.0f;
        tc.need_start = true;
    }
    tc.was_active = active;

    // in and out are tracked separately, so interrupting one continues from where it was
    if (active) {
        tc.progress = std::min(1.0f, tc.progress + dt / (tc.is_boss ? boss_in_time : in_time));
        tc.leave = 0.0f;
    } else if (tc.progress > 0.0f) {
        tc.leave = std::min(1.0f, tc.leave + dt / (tc.is_boss ? boss_out_time : out_time));
        if (tc.leave >= 1.0f) {
            tc.progress = 0.0f;
            tc.leave = 0.0f;
        }
    }

    bool want_shown = tc.progress > 0.0f && game_ok;
    float dp = tc.layer->document->GetContext()->GetDensityIndependentPixelRatio();
    if (want_shown) {
        tc.warm_frames = 0;
    } else if (dp != tc.warm_dp) {
        tc.warm_dp = dp;
        start_warm();
    }
    bool warming = !want_shown && tc.warm_frames > 0;
    if (warming) {
        tc.warm_frames--;
    }
    float key = tc.progress + tc.leave * 4.0f;
    if (want_shown && tc.is_boss) {
        tc.boss_clock += dt;
    }
    // a boss card's light keeps moving while it's up
    if (want_shown && (tc.need_start || key != tc.shown_progress || tc.is_boss)) {
        if (tc.need_start) {
            start_card();
            tc.need_start = false;
        }
        tc.shown_progress = key;
        if (tc.is_boss) {
            animate_boss();
        } else {
            animate_area();
        }
    }

    if ((want_shown || warming) && !shown) {
        show_layer(tc.layer);
    } else if (!want_shown && !warming && shown) {
        hide_layer(tc.layer);
        tc.shown_progress = -1.0f;
    }
}
