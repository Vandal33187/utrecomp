#include "ui_launcher_view.h"

// Selection movement on the front end screens.

namespace launcher_view {

    static Rect rect_of(Rml::Element* element) {
        Rml::Vector2f at = element->GetAbsoluteOffset(Rml::BoxArea::Border);
        Rml::Vector2f size = element->GetBox().GetSize(Rml::BoxArea::Border);
        return { at.x, at.y, size.x, size.y };
    }

    // nearest item in the pushed direction, by screen position. Wraps around past the end of a column or row.
    int neighbor(Move move) {
        Rect from = rect_of(fe.sel_els[fe.sel]);
        float cx = from.x + from.w * 0.5f;
        float cy = from.y + from.h * 0.5f;
        bool vertical = move == Move::Up || move == Move::Down;
        int best = -1;
        int wrap = -1;
        float best_score = 0.0f;
        float wrap_score = 0.0f;
        for (int i = 0; i < static_cast<int>(fe.sel_els.size()); i++) {
            if (i == fe.sel) {
                continue;
            }
            Rect r = rect_of(fe.sel_els[i]);
            float dx = r.x + r.w * 0.5f - cx;
            float dy = r.y + r.h * 0.5f - cy;
            float along = move == Move::Up ? -dy : move == Move::Down ? dy : move == Move::Left ? -dx : dx;
            float across = vertical ? std::abs(dx) : std::abs(dy);
            // left and right stay in the row
            if (!vertical && across > from.h * 0.5f) {
                continue;
            }
            if (along > 1.0f) {
                float score = along + across * 2.0f;
                if (best < 0 || score < best_score) {
                    best = i;
                    best_score = score;
                }
            } else if (along < -1.0f) {
                // the far end of the same column or row
                float score = across * 4.0f + along;
                if (wrap < 0 || score < wrap_score) {
                    wrap = i;
                    wrap_score = score;
                }
            }
        }
        return best >= 0 ? best : wrap;
    }

    void fix_selection() {
        fe.sel = std::clamp(fe.sel, 0, std::max(0, static_cast<int>(fe.sels.size()) - 1));
    }

    // moves come from keys and stick, the selected choice lights up
    void update_selection() {
        if (fe.layout_dirty || !fe.moves.empty()) {
            fe.doc->UpdateDocument();
            fe.layout_dirty = false;
        }
        bool any = !fe.sel_els.empty() && fe.sel_els.size() == fe.sels.size();
        if (!any) {
            fe.moves.clear();
            return;
        }
        fix_selection();
        while (!fe.moves.empty()) {
            int next = neighbor(fe.moves.front());
            fe.moves.pop_front();
            if (next >= 0) {
                fe.sel = next;
            }
        }
        for (int i = 0; i < static_cast<int>(fe.sel_els.size()); i++) {
            fe.sel_els[i]->SetClass("on", i == fe.sel);
        }
    }

    // Glyphs follow the last used device
    void update_hints() {
        std::string markup = hints_rml();
        if (markup != fe.hints_markup) {
            fe.hints_markup = markup;
            fe.hints->SetInnerRML(markup);
        }
    }
} // namespace launcher_view
