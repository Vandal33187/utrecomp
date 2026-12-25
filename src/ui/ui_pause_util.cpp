#include "ui_pause_view.h"

// Small pause menu drawing helpers.

namespace pause_view {
    // d around the three pages as -1.5 to 1.5, so Settings to Inventory goes the short way
    float wrap_pages(float d) {
        d = std::fmod(d + 1.5f, 3.0f);
        if (d < 0.0f) {
            d += 3.0f;
        }
        return d - 1.5f;
    }

    // page visibility, 1 when it's shown and 0 while another is
    float page_weight(int page) {
        return page == ui.page_shown ? ui.page_in : 0.0f;
    }

    void set_text(Rml::Element* element, std::string& cache, const std::string& value) {
        if (cache != value) {
            cache = value;
            element->SetInnerRML(value);
        }
    }

    void set_property(Rml::Element* element, const char* name, std::string& cache, const std::string& value) {
        if (cache != value) {
            cache = value;
            element->SetProperty(name, value);
        }
    }

    Rml::Element* add_child(Rml::ElementDocument* doc, Rml::Element* parent, const char* tag, const char* cls) {
        Rml::ElementPtr child = doc->CreateElement(tag);
        child->SetClass(cls, true);
        return parent->AppendChild(std::move(child));
    }
} // namespace pause_view
