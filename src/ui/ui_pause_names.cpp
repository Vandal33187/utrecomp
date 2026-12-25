#include "ui_pause_view.h"

// Pause menu names, as TML has them.

namespace pause_view {
    // clang-format off
    // Pause menu names by item (or name texture) index. TML renamed a few, and the equipment page's bullet bag slot is
    // its Soul-Charged Sword.
    const char* item_names[] = {
        "Deku Stick", "Deku Nut", "Bomb", "Fairy Bow", "Fire Arrow", "Din's Fire", "Fairy Slingshot",
        "Fairy Ocarina", "Ocarina of Time", "Bombchu", "Hookshot", "Longshot", "Ice Arrow", "Farore's Wind",
        "Magic Hourglass", "Lens of Truth", "Magic Beans", "Megaton Hammer", "Light Arrow", "Nayru's Love",
        "Empty Bottle", "Deku Nut Milk", "Green Potion", "Red Potion", "Bottled Fairy", "Fish",
        "Lon Lon Milk", "Letter", "Blue Fire", "Bug", "Big Poe", "Lon Lon Milk (Half)", "Poe", "Weird Egg",
        "Chicken", "Zelda's Letter", "Keaton Mask", "Skull Mask", "Spooky Mask", "Bunny Hood", "Goron Mask",
        "Zora Mask", "Gerudo Mask", "Mask of Truth", "SOLD OUT", "Pocket Egg", "Pocket Cucco", "Cojiro",
        "Odd Mushroom", "Odd Potion", "Poacher's Saw", "Goron's Sword (Broken)", "Prescription",
        "Eyeball Frog", "Eye Drops", "Claim Check", "", "", "", "Kokiri Sword", "Master Sword",
        "Giant's Knife", "Deku Shield", "Hero's Shield", "Mirror Shield", "Kokiri Tunic", "Goron Tunic",
        "Zora Tunic", "Kokiri Boots", "Iron Boots", "Soul-Charged Sword", "Soul-Charged Sword",
        "Soul-Charged Sword", "Soul-Charged Sword", "Soul-Charged Sword", "Soul-Charged Sword",
        "Soul-Charged Sword", "Soul-Charged Sword", "Soul-Charged Sword", "Bomb Bag (Holds 40)",
        "Goron's Bracelet", "Silver Gauntlets", "Golden Gauntlets", "Silver Scale", "Golden Scale",
        "Giant's Knife (Broken)", "Adult's Wallet", "Giant's Wallet", "Deku Seeds", "Fishing Pole",
        "Minuet of Forest", "Bolero of Fire", "Serenade of Water", "Requiem of Spirit", "Nocturne of Shadow",
        "Prelude of Light", "Zelda's Lullaby", "Epona's Song", "Saria's Song", "Sun's Song", "Song of Time",
        "Song of Storms", "Forest Medallion", "Fire Medallion", "Water Medallion", "Spirit Medallion",
        "Shadow Medallion", "Light Medallion", "Kokiri's Emerald", "Goron's Ruby", "Zora's Sapphire",
        "Birth Certificate", "Deku Pass", "Gold Skulltula", "Piece of Heart", "Piece of Heart", "Big Key",
        "Compass", "Dungeon Map", "Small Key", "Small Magic Jar", "Large Magic Jar", "Biggoron's Sword",
    };

    // the six world map points TML uses, indexed by the original map's vertices
    const char* world_map_point_names[] = {
        "", "", "Kokiri Forest", "", "Deep Woods", "Cucco Ranch",
        "", "", "Deku Crossing", "Kasuto Canyon", "Deku Grove", "",
    };
    // clang-format on

    const char* item_name(int item) {
        return lookup(item_names, item);
    }

    const char* world_map_point_name(int point) {
        return lookup(world_map_point_names, point);
    }
} // namespace pause_view
