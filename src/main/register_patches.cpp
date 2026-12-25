#include "ovl_patches.hpp"
#include "patches/patches_bin.h"
#include "patches/recomp_overlays.inl"

#include "librecomp/overlays.hpp"
#include "librecomp/game.hpp"

void tml::register_patches() {
    recomp::overlays::register_patches(tml_patches_bin, sizeof(tml_patches_bin), section_table, ARRLEN(section_table));
    recomp::overlays::register_base_exports(export_table);
    recomp::overlays::register_base_events(event_names);
    recomp::overlays::register_manual_patch_symbols(manual_patch_symbols);
}
