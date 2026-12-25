#pragma once

#include <cstdint>
#include <vector>

namespace tml {
    // A message as the game just loaded it, with TML's text colors matched to the original game's, a typo fixed and the
    // amount of ammo Link holds up. get_item is the item he's being given, 0 for none. Returns it unchanged when
    // there's nothing to do.
    std::vector<uint8_t> fix_message(uint16_t text_id, int8_t get_item, std::vector<uint8_t> message);
} // namespace tml
