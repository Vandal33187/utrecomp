#include <fstream>
#include <mutex>

#include "tml_support.h"
#include "ui_assets.h"

#include "ui_textbox_view.h"

// Textboxes drawn with RmlUi instead of the game's low res ones. The game still runs all its message code
// (patches/textbox.c only drops the graphics) and sends the decoded page each frame, laid out here at full
// resolution.

using namespace textbox_view;

namespace textbox_view {
    Box tb;
}

namespace {
    struct {
        std::mutex mutex;
        recompui::TextboxState state;
        clock::time_point stamp{};
        bool changed = false;
    } incoming;
} // namespace

void recompui::init_textbox() {
    for (std::string name : { "next", "end", "pill", "sign" }) {
        queue_asset_image("?/textbox/" + name, "textbox/" + name + ".png");
    }
}

namespace {
    // The box's art is in the stylesheet, so loading the document uploads it. That needs a frame to upload into, which
    // the renderer's setup (where init runs) doesn't have, so it happens on the first update instead.
    void load_textbox() {
        using namespace recompui;
        tb.layer = load_layer(tml::get_asset_path("textbox.rml"), false, false);
        tb.doc = tb.layer->document;
        tb.row = tb.doc->GetElementById("row");
        tb.group = tb.doc->GetElementById("group");
        tb.box = tb.doc->GetElementById("box");
        tb.item = tb.doc->GetElementById("item");
        tb.text = tb.doc->GetElementById("text");
        tb.marker = tb.doc->GetElementById("marker");
        tb.choices = tb.doc->GetElementById("choices");
        tb.staff = tb.doc->GetElementById("staff");
        {
            Rml::ElementList notes;
            tb.staff->GetElementsByClassName(notes, "note");
            for (size_t i = 0; i < notes.size() && i < std::size(tb.notes); i++) {
                tb.notes[i].el = notes[i];
            }
        }
    }
} // namespace

void recompui::set_textbox_state(TextboxState&& state) {
    std::lock_guard lock{ incoming.mutex };
    incoming.state = std::move(state);
    incoming.stamp = clock::now();
    incoming.changed = true;
}

void recompui::update_textbox() {
    if (tb.layer == nullptr) {
        load_textbox();
    }

    {
        std::lock_guard lock{ incoming.mutex };
        if (incoming.changed) {
            incoming.changed = false;
            // keep the last page while the box fades out
            if (incoming.state.shown) {
                tb.state = incoming.state;
            } else {
                tb.state.shown = false;
            }
        }
        // the game stops sending when it leaves the scene, a box left open then closes
        if (clock::now() - incoming.stamp > std::chrono::milliseconds(500)) {
            tb.state.shown = false;
        }
    }

    auto now = clock::now();
    float delta =
        tb.last_update == clock::time_point{} ? 0.0f : std::chrono::duration<float>(now - tb.last_update).count();
    tb.last_update = now;
    // a hitch (loading, dragging the window) shouldn't play a whole animation in one frame
    delta = std::min(delta, 0.05f);
    // doubles, a float of time since boot gets too coarse to animate with after a few days
    double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();

    // a new box while the last one is still fading out starts from its own size and choices
    if (tb.state.shown && !tb.was_shown && tb.open > 0.0f) {
        tb.box_height = -1.0f;
        tb.choices_open = 0.0f;
        tb.width_page.clear();
    }
    tb.was_shown = tb.state.shown;

    bool menu_open = is_game_covered();
    float target = tb.state.shown ? 1.0f : 0.0f;
    if (tb.open < target) {
        tb.open = std::min(target, tb.open + delta / open_time);
    } else if (tb.open > target) {
        tb.open = std::max(target, tb.open - delta / close_time);
    }

    bool want_shown = tb.open > 0.0f && !menu_open;
    bool shown = is_layer_shown(tb.layer);
    if (!want_shown) {
        if (shown) {
            hide_layer(tb.layer);
        }
    }

    for (auto it = tb.stale_images.begin(); it != tb.stale_images.end();) {
        if (--it->second <= 0) {
            release_image(it->first);
            it = tb.stale_images.erase(it);
        } else {
            ++it;
        }
    }

    if (want_shown) {
        if (tb.state.position != tb.position) {
            tb.position = tb.state.position;
            tb.row->SetClass("top", tb.position == 0);
            tb.row->SetClass("middle", tb.position == 1);
            tb.row->SetClass("bottom", tb.position == 2);
        }

        float dp = tb.doc->GetContext()->GetDensityIndependentPixelRatio();
        // the box and choices are wider than a portrait window
        float fit = std::min(1.0f, tb.doc->GetContext()->GetDimensions().x /
                                       ((box_dp + box_padding_dp) * dp + side_margin_dp * 2.0f * dp));
        tb.group->SetProperty("transform-origin", tb.position == 0   ? "50% 0% 0px"
                                                  : tb.position == 1 ? "50% 50% 0px"
                                                                     : "50% 100% 0px");
        tb.group->SetProperty("transform", "scale(" + std::to_string(fit) + ")");
        if (tb.position == 2) {
            float bottom = std::max(bottom_dp * dp, get_letterbox_height() + above_bars_dp * dp);
            tb.row->SetProperty("bottom", std::to_string(bottom) + "px");
        } else {
            tb.row->RemoveProperty("bottom");
        }

        // the game moves the draw position once per tick, this spreads it over the frames in between
        uint32_t pos_target = tb.state.draw_pos;
        if (pos_target < tb.pos_target || pos_target > tb.pos_target + 8) {
            tb.shown_pos = static_cast<float>(pos_target);
        }
        tb.pos_target = pos_target;
        easing::approach(tb.shown_pos, pos_target, 0.04f, delta);
        if (pos_target - tb.shown_pos < 0.05f) {
            tb.shown_pos = static_cast<float>(pos_target);
        }
        recompui::TextboxState view = tb.state;
        view.draw_pos = static_cast<uint32_t>(tb.shown_pos);

        std::string choices_rml;
        std::string text_rml = build_text(view, choices_rml, tb.line_offsets);
        if (text_rml != tb.text_rml) {
            tb.text_rml = std::move(text_rml);
            tb.text->SetInnerRML(tb.text_rml);
        }
        tb.box->SetClass("subtitle", is_subtitle(tb.state.box_type));
        tb.box->SetClass("sign", tb.state.box_type == 1);
        tb.box->SetClass("blue", tb.state.box_type == 2);
        bool ocarina = tb.state.box_type == ocarina_box;
        tb.box->SetClass("ocarina", ocarina);
        // opacity is inherited by value, not multiplied, so anything with its own opacity includes the box's
        float e = easing::smoothstep(tb.open);
        if (ocarina) {
            update_notes(delta, e);
        }
        if (choices_rml != tb.choices_rml) {
            tb.choices_rml = std::move(choices_rml);
            tb.choices->SetInnerRML(tb.choices_rml);
            tb.choices->SetProperty("display", tb.choices_rml.empty() ? "none" : "flex");
        }
        // they show once the game allows picking, and the box shrinks toward the left to make room
        float choices_target = tb.state.icon == recompui::TextboxIcon::Choice ? 1.0f : 0.0f;
        easing::approach(tb.choices_open, choices_target, 1.0f / 14.0f, delta);
        float ce = easing::smoothstep(tb.choices_open);
        char choices_transform[48];
        snprintf(choices_transform, sizeof(choices_transform), "translateX(%.2fdp)", (1.0f - ce) * -28.0f);
        // set on the existing pills so the highlight can ease over to the next one
        for (int i = 0; i < tb.choices->GetNumChildren(); i++) {
            tb.choices->GetChild(i)->SetClass("selected", tb.state.icon == recompui::TextboxIcon::Choice &&
                                                              i == static_cast<int>(tb.state.choice_index));
        }
        tb.choices->SetProperty("transform", choices_transform);
        tb.choices->SetProperty("opacity", std::to_string(ce * easing::smoothstep(tb.open)));
        // the game's alpha steps with its ticks
        float text_alpha = tb.state.text_alpha / 255.0f;
        easing::approach(tb.text_alpha, text_alpha, 0.04f, delta);
        tb.text->SetProperty("opacity", std::to_string(tb.text_alpha * e));
        // The icon fades with the text like the game's. Like the text it waits for the game to start the page, since the
        // buffers contain the last page until then.
        constexpr uint32_t text_continuing_mode = 5;
        tb.item->SetProperty("opacity",
                             std::to_string(tb.state.msg_mode >= text_continuing_mode ? tb.text_alpha * e : 0.0f));

        update_item();
        tb.box->SetClass("has-item", tb.state.item_size != 0);
        update_marker(seconds, e);

        char transform[64];
        snprintf(transform, sizeof(transform), "translateY(%.2fdp) scale(%.4f)", (1.0f - e) * 18.0f, 0.97f + 0.03f * e);
        tb.box->SetProperty("transform", transform);
        tb.box->SetProperty("opacity", std::to_string(e));

        // Text width is fixed per page. Where the shown part of a word meets the hidden part the letters lose kerning, so
        // the natural width shifts by a pixel here and there while typing, which would move centered text.
        float full_width = box_dp * dp;
        if (tb.state.page != tb.width_page || tb.state.box_type != tb.width_box_type ||
            tb.state.item_size != tb.width_item_size) {
            tb.width_page = tb.state.page;
            tb.width_box_type = tb.state.box_type;
            tb.width_item_size = tb.state.item_size;
            // text is laid out for the narrowest box from the start so it doesn't rewrap when the box shrinks for choices
            tb.doc->UpdateDocument();
            // measured with the whole page shown so typing progress doesn't change it
            recompui::TextboxState full = tb.state;
            full.draw_pos = static_cast<uint32_t>(full.page.size());
            std::string unused;
            tb.text->SetInnerRML(build_text(full, unused, {}));
            tb.doc->UpdateDocument();
            tb.choices_width = 0.0f;
            for (int i = 0; i < tb.choices->GetNumChildren(); i++) {
                tb.choices_width = std::max(tb.choices_width, tb.choices->GetChild(i)->GetOffsetWidth());
            }
            if (tb.choices_width > 0.0f) {
                tb.choices_width += choice_gap_dp * dp;
            }
            tb.choices->SetProperty(
                "left",
                std::to_string(full_width + box_padding_dp * dp - tb.choices_width + choice_gap_dp * dp) + "px");
            float room = text_dp * dp - tb.choices_width;
            if (tb.state.item_size != 0) {
                room -= tb.item->GetOffsetWidth() + item_gap_dp * dp;
            }
            tb.text->SetProperty("max-width", std::to_string(room) + "px");
            tb.text->RemoveProperty("width");
            tb.doc->UpdateDocument();
            float text_width = std::ceil(tb.text->GetOffsetWidth()) + 2.0f;
            tb.text->SetProperty("width", std::to_string(text_width) + "px");
            tb.doc->UpdateDocument();
            Rml::ElementList fits;
            tb.text->GetElementsByClassName(fits, "fit");
            tb.line_offsets.clear();
            for (Rml::Element* fit : fits) {
                bool wrapped = fit->GetOffsetHeight() > text_line_dp * dp * 1.5f;
                tb.line_offsets.push_back(wrapped ? -1.0f : std::floor((text_width - fit->GetOffsetWidth()) * 0.5f));
            }
            tb.text_rml = build_text(view, unused, tb.line_offsets);
            tb.text->SetInnerRML(tb.text_rml);
        }

        tb.box->SetProperty("width", std::to_string(full_width - tb.choices_width * ce) + "px");

        // the box eases to each new page height instead of jumping
        tb.doc->UpdateDocument();
        float content = std::max(is_subtitle(tb.state.box_type) ? 0.0f : box_min_dp * dp,
                                 tb.text->GetOffsetHeight() +
                                     (ocarina ? tb.staff->GetOffsetHeight() + staff_margin_dp * dp : 0.0f));
        if (tb.state.item_size != 0) {
            content = std::max(content, tb.item->GetOffsetHeight());
        }
        if (tb.box_height < 0.0f) {
            tb.box_height = content;
        } else {
            easing::approach(tb.box_height, content, resize_time, delta);
            if (std::abs(content - tb.box_height) < 0.5f) {
                tb.box_height = content;
            }
        }
        tb.box->SetProperty("height", std::to_string(tb.box_height) + "px");
        tb.doc->UpdateDocument();
    } else {
        tb.box_height = -1.0f;
        tb.width_page.clear();
        tb.width_item_size = 0;
    }

    if (want_shown && !shown) {
        show_layer(tb.layer);
    }
}
