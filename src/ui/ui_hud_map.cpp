#include "ui_assets.h"
#include "ui_hud_view.h"

// The minimap shows the current room or terrain. The dungeon compass adds Link, the entrance and chest marks.

namespace hud_view {
    Rml::Element* minimap = nullptr;

    namespace {
        constexpr float minimap_scale = 3.5f;
        constexpr float terrain_opacity = 0.75f;
        std::string chest_src;
        std::string skull_src;

        Rml::Element* room = nullptr;
        Rml::Element* shadow = nullptr;
        Rml::Element* marks = nullptr;
        Rml::Element* link_arrow = nullptr;
        Rml::Element* start_arrow = nullptr;
        std::string image_shown;
        std::string room_visibility;
        std::string marks_rml;
        std::string display_value;
        std::string opacity_value;
        float shown_alpha = 0.0f;
        float display_scale = 1.0f;

        // game angle (0 facing down the map) as the rotation of an arrow pointing up
        float arrow_degrees(float yaw) {
            return 180.0f - yaw * (360.0f / 65536.0f);
        }

        // shortest way around from one angle to the other
        float lerp_yaw(const Frame& f, uint16_t from, uint16_t to) {
            float turn = static_cast<float>(static_cast<int16_t>(to - from));
            return from + turn * f.t;
        }

        void place_arrow(Rml::Element* arrow, bool shown, float x, float y, float yaw) {
            arrow->SetProperty("visibility", shown ? "visible" : "hidden");
            if (!shown) {
                return;
            }
            char transform[96];
            snprintf(transform, sizeof(transform), "translate(%.2fdp, %.2fdp) rotate(%.1fdeg)", x * minimap_scale,
                     y * minimap_scale, arrow_degrees(yaw));
            arrow->SetProperty("transform", transform);
        }

        void set_image(const recompui::Minimap& map) {
            if (map.image == image_shown) {
                return;
            }
            image_shown = map.image;
            room->SetClass("terrain", map.terrain);
            if (map.hud_scale != display_scale) {
                display_scale = map.hud_scale;
                if (display_scale == 1.0f) {
                    minimap->RemoveProperty("transform");
                } else {
                    minimap->SetProperty("transform", "scale(" + std::to_string(display_scale) + ")");
                }
            }
            std::string src = map.image.empty() ? "" : recompui::image_src(map.image);
            shadow->SetAttribute("src", src);
            room->SetAttribute("src", src);
        }
    } // namespace

    void init_minimap(Rml::ElementDocument* doc) {
        minimap = doc->GetElementById("minimap");
        room = doc->GetElementById("minimap-room");
        shadow = doc->GetElementById("minimap-shadow");
        marks = doc->GetElementById("minimap-marks");
        link_arrow = doc->GetElementById("minimap-link");
        start_arrow = doc->GetElementById("minimap-start");
        chest_src = recompui::image_src("hud/map_chest.png");
        skull_src = recompui::image_src("hud/map_skull.png");
        std::string arrow_src = recompui::image_src("hud/map_arrow.png");
        link_arrow->SetAttribute("src", arrow_src);
        start_arrow->SetAttribute("src", arrow_src);
    }

    void update_minimap(const Frame& f) {
        const recompui::Minimap& next = f.next.state.minimap;
        const recompui::Minimap& prev = f.prev.state.minimap;
        // fades out behind the pause menu, which has the dungeon map, and hides at once when the game puts it away like the
        // original
        float target = next.shown && next.alpha != 0 && !recompui::pause_menu_visible() ? 1.0f : 0.0f;
        easing::approach(shown_alpha, target, 0.05f, f.dt);
        if (!hud_ready || !next.shown || std::abs(target - shown_alpha) < 0.01f) {
            shown_alpha = target;
        }
        std::string display = shown_alpha > 0.0f ? "block" : "none";
        if (display != display_value) {
            display_value = display;
            minimap->SetProperty("display", display);
        }
        if (!next.shown) {
            return;
        }
        // the game holds overworld maps at 170 of 255, which counts as fully shown here, and then they're drawn a bit
        // see-through so the ground behind them shows
        auto opacity_of = [](const recompui::Minimap& map) {
            return map.terrain ? std::min(map.alpha / 170.0f, 1.0f) * terrain_opacity : map.alpha / 255.0f;
        };
        float alpha = opacity_of(next);
        if (prev.shown) {
            alpha = f.lerp(opacity_of(prev), alpha);
        }
        std::string opacity = std::to_string(alpha * shown_alpha);
        if (opacity != opacity_value) {
            opacity_value = opacity;
            minimap->SetProperty("opacity", opacity);
        }
        set_image(next);
        bool drawn = !image_shown.empty();
        std::string visibility = drawn ? "visible" : "hidden";
        if (visibility != room_visibility) {
            room_visibility = visibility;
            shadow->SetProperty("visibility", visibility);
            room->SetProperty("visibility", visibility);
        }

        std::string rml;
        if (drawn && next.compass && next.marks != nullptr) {
            for (const recompui::MapMark& mark : *next.marks) {
                if (!mark.shown(next.chests_open)) {
                    continue;
                }
                char tag[160];
                snprintf(tag, sizeof(tag),
                         "<img class=\"minimap-mark\" src=\"%s\" style=\"left: %.1fdp; top: %.1fdp;\"/>",
                         (mark.boss ? skull_src : chest_src).c_str(), mark.x * minimap_scale, mark.y * minimap_scale);
                rml += tag;
            }
        }
        if (rml != marks_rml) {
            marks_rml = rml;
            marks->SetInnerRML(rml);
        }

        // Link glides from last frame like everything else on the HUD, unless he just entered the room
        bool same_room = prev.shown && prev.image == next.image && prev.track_link && next.track_link;
        float x = same_room ? f.lerp(prev.link_x, next.link_x) : next.link_x;
        float y = same_room ? f.lerp(prev.link_y, next.link_y) : next.link_y;
        float yaw = same_room ? lerp_yaw(f, prev.link_yaw, next.link_yaw) : next.link_yaw;
        place_arrow(start_arrow, drawn && next.compass, next.start_x, next.start_y, next.start_yaw);
        place_arrow(link_arrow, drawn && next.track_link, x, y, yaw);
    }

    void reset_minimap() {
        shown_alpha = 0.0f;
    }
} // namespace hud_view

float recompui::hud_minimap_height_dp() {
    return hud_view::shown_alpha > 0.0f ? recompui::map_height * hud_view::minimap_scale * hud_view::display_scale
                                        : 0.0f;
}
