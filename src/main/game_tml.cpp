#include <vector>

#include "librecomp/game.hpp"
#include "librecomp/overlays.hpp"
#include "tml_game.h"

extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* ctx);
gpr get_entrypoint_address();

// code and code1 are past the first megabyte of the rom, so the runtime won't find their functions on its own
static void load_static_sections(uint8_t* rdram, recomp_context* ctx) {
    load_overlays(0xA94000, 0x8001CE60, 0xF5260);
    load_overlays(0x3921600, 0x80600000, 0x8000);
    tml::add_title_music();
}

std::vector<recomp::GameEntry> supported_games = {
    {
        .rom_hash = 0xCEFFB48B1F5368E6ULL,
        .internal_name = "THE MISSING LINK",
        .game_id = u8"tml.n64.2.0",
        .save_type = recomp::SaveType::Sram,
        .is_enabled = false,
        .decompression_routine = tml::decompress_rom,
        .has_compressed_code = true,
        .entrypoint_address = get_entrypoint_address(),
        .entrypoint = recomp_entrypoint,
        .on_init_callback = load_static_sections,
    },
};
