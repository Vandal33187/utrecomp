#include "ui_textbox_view.h"
#include "ui_assets.h"
#include "../../patches/textbox.h"

// What sits around the text: the item next to it, the flashing marker, and the ocarina notes on the staff.

namespace textbox_view {
    void retire_image(std::string& name) {
        if (!name.empty()) {
            tb.stale_images.emplace_back(std::move(name), 3);
            name.clear();
        }
    }

    void update_item() {
        if (tb.state.item_size == 0) {
            tb.item->SetProperty("display", "none");
            return;
        }
        tb.item->SetProperty("display", "block");
        uint32_t id = tb.state.item_id & 0xFF;
        if (tb.state.item_pixels == tb.item_pixels && id == tb.item_id) {
            return;
        }
        tb.item_pixels = tb.state.item_pixels;
        tb.item_id = id;
        if (!tb.item_name.empty()) {
            retire_image(tb.item_name);
            tb.item_name.clear();
        }
        if (!recompui::hd_item_src(id).empty()) {
            tb.item->SetAttribute("src", recompui::hd_item_src(id));
        } else {
            tb.item_name = "?/textbox/item/" + std::to_string(tb.item_count++);
            recompui::queue_image_from_bytes_rgba32(tb.item_name, tb.item_pixels, tb.state.item_size,
                                                    tb.state.item_size);
            tb.item->SetAttribute("src", tb.item_name);
        }
        // quest icons are smaller in the original too
        float size = item_dp * tb.state.item_size / 32.0f;
        tb.item->SetProperty("width", std::to_string(size) + "dp");
        tb.item->SetProperty("height", std::to_string(size) + "dp");
    }

    void update_marker(double seconds, float fade) {
        // flashes between the same blues as the N64 version
        float t = 0.5f - 0.5f * std::cos(static_cast<float>(std::fmod(seconds, 1.2) / 1.2 * 2.0 * 3.14159265358979));
        int r = static_cast<int>(0 + 50 * t);
        int g = static_cast<int>(80 + 50 * t);
        int b = static_cast<int>(200 + 55 * t);
        char color[32];
        snprintf(color, sizeof(color), "rgb(%d, %d, %d)", r, g, b);

        Rml::Element* selected = tb.choices->QuerySelector(".selected");
        if (selected != nullptr) {
            selected->SetProperty("border-color", color);
        }

        uint32_t icon = tb.state.icon;
        if (icon != tb.marker_icon) {
            tb.marker_icon = icon;
            tb.marker_start = seconds;
            if (icon == recompui::TextboxIcon::Next) {
                tb.marker->SetAttribute("src", "?/textbox/next");
            } else if (icon == recompui::TextboxIcon::End) {
                tb.marker->SetAttribute("src", "?/textbox/end");
            }
            tb.marker->SetProperty("display", icon == recompui::TextboxIcon::Next || icon == recompui::TextboxIcon::End
                                                  ? "block"
                                                  : "none");
        }
        tb.marker->SetProperty("image-color", color);

        // starts at rest when it appears and eases in
        float age = static_cast<float>(seconds - tb.marker_start);
        float bounce = icon == recompui::TextboxIcon::Next ? std::abs(std::sin(age * 4.5f)) * -4.0f : 0.0f;
        tb.marker->SetProperty("opacity", std::to_string(easing::smoothstep(age / 0.1f) * fade));
        char transform[48];
        snprintf(transform, sizeof(transform), "translateY(%.2fdp)", bounce);
        tb.marker->SetProperty("transform", transform);
    }

    // Song notes as whatever plays them, at their pitch on the staff. While teaching a song the remaining ones show too,
    // dimmed. A wrong song's notes go red and fall off, a right one's flash.
    void update_notes(float delta, float fade) {
        constexpr recomp::GameInput inputs[] = {
            recomp::GameInput::A,      recomp::GameInput::C_DOWN, recomp::GameInput::C_RIGHT,
            recomp::GameInput::C_LEFT, recomp::GameInput::C_UP,
        };
        bool dropping = tb.state.staff == TML_STAFF_DROP;
        tb.staff_drop = dropping ? tb.staff_drop + delta : 0.0f;
        float fall = std::min(tb.staff_drop / note_drop_time, 1.0f);
        double seconds = std::chrono::duration<double>(clock::now().time_since_epoch()).count();
        float flash = 0.5f + 0.5f * std::sin(static_cast<float>(seconds * 18.0));

        for (int i = 0; i < 8; i++) {
            auto& note = tb.notes[i];
            uint32_t played = (tb.state.notes >> (i * 4)) & 0xF;
            uint32_t ghost = (tb.state.ghost >> (i * 4)) & 0xF;
            bool is_ghost = played > 4;
            uint32_t button = is_ghost ? ghost : played;
            if (button > 4) {
                if (note.button != 0xF) {
                    note.button = 0xF;
                    note.el->SetProperty("display", "none");
                }
                continue;
            }
            std::string glyph = recompui::bound_glyph(inputs[button], button == 0 ? "A" : "C");
            if (glyph != note.glyph) {
                note.glyph = glyph;
                note.el->SetInnerRML(glyph);
            }
            if (button != note.button || is_ghost != note.ghost) {
                // a played note replaces its ghost without flying in again
                if (button != note.button || !note.ghost) {
                    note.shown = 0.0f;
                }
                note.button = button;
                note.ghost = is_ghost;
                note.el->SetProperty("display", "block");
                note.el->SetProperty("top", std::to_string((4 - button) * note_line_dp) + "dp");
            }
            if (note.shown < 1.0f) {
                note.shown = std::min(1.0f, note.shown + delta / note_time);
            }
            float e = easing::smoothstep(note.shown);
            float opacity = e * fade * (is_ghost ? 0.35f : 1.0f);
            float offset = (1.0f - e) * -10.0f;
            float scale = 1.25f - 0.25f * e;
            if (dropping) {
                offset += note_drop_dp * fall * fall;
                opacity *= 1.0f - fall;
            }
            char transform[64];
            snprintf(transform, sizeof(transform), "translateY(%.2fdp) scale(%.3f)", offset, scale);
            note.el->SetProperty("transform", transform);
            note.el->SetProperty("opacity", std::to_string(opacity));
            // played notes flash gold on a right song and go red on a wrong one
            const char* color = "#ffffff";
            char flashed[24];
            if (!is_ghost && tb.state.staff == TML_STAFF_SUCCESS) {
                snprintf(flashed, sizeof(flashed), "rgb(255, %d, %d)", 255 - static_cast<int>(35 * flash),
                         255 - static_cast<int>(135 * flash));
                color = flashed;
            } else if (!is_ghost && (tb.state.staff == TML_STAFF_FAIL || dropping)) {
                color = "#ff6a5a";
            }
            note.el->SetProperty("color", color);
        }
    }
} // namespace textbox_view
