#pragma once

#include "RmlUi/Core.h"

namespace recompui {
    // Fills runes with the Hylian text around the tablet window (pause_art::rune_band_x, rune_band_y)
    void build_rune_rows(Rml::ElementDocument* doc, Rml::Element* runes);
} // namespace recompui
