"""Items and checks of Ultimate Trial.

This is the only list of them: the world uses it directly and tools/gen_ap_data.py turns it into src/ut/ap_data.inl for
the game. Ids are part of generated seeds, so never renumber anything, only add to the end.
"""
from typing import NamedTuple, Optional

GAME = "Ocarina of Time Ultimate Trial"
BASE_ID = 85540000

# item classes
PROGRESSION, USEFUL, FILLER = "progression", "useful", "filler"


class Item(NamedTuple):
    id: int
    kind: str
    count: int  # copies in the pool
    gives: tuple[int, ...]  # the game's item for the 1st, 2nd... copy, further copies give the last again


class Location(NamedTuple):
    id: int
    region: str
    item: str  # what the game puts there
    gives: int  # the game's item that marks this check
    scene: Optional[int] = None  # only counts in this scene
    chest: Optional[int] = None  # only counts from the chest with this flag
    shadow: tuple[tuple[str, int, int], ...] = ()  # how owning it looks to the shops
    needs: tuple[str, ...] = ()  # item requirements on top of the region's, "Item:2" for more than one
    after: tuple[str, ...] = ()  # checks that must be done first, the shops sell upgrades only for what they sold


ITEMS: dict[str, Item] = {
    "Stone of Life": Item(0, PROGRESSION, 1, (0x6F,)),
    "Stone of Death": Item(1, PROGRESSION, 1, (0x70,)),
    "Stone of Rebirth": Item(2, PROGRESSION, 1, (0x71,)),
    "Hunter's Bow": Item(3, PROGRESSION, 1, (0x03,)),
    "Progressive Bomb Bag": Item(4, PROGRESSION, 3, (0x50, 0x51, 0x52)),
    "Progressive Hammer": Item(5, PROGRESSION, 2, (0x13, 0x14)),
    "Progressive Clawshot": Item(6, PROGRESSION, 2, (0x0B, 0x0C)),
    "Unveiling Lid": Item(7, PROGRESSION, 1, (0x11,)),
    "Roc's Feather": Item(8, PROGRESSION, 1, (0x12,)),
    "Bomb Arrow": Item(9, PROGRESSION, 1, (0x2B,)),
    "Ice Arrow": Item(10, PROGRESSION, 1, (0x0D,)),
    "Fire Arrow": Item(11, USEFUL, 1, (0x04,)),
    "Sealed Key": Item(12, PROGRESSION, 1, (0x77,)),
    "Progressive Magic": Item(13, PROGRESSION, 2, (0x86, 0x86)),
    "Progressive Wallet": Item(14, PROGRESSION, 2, (0x59, 0x5A)),
    "Heart Container": Item(15, PROGRESSION, 17, (0x75,)),
    "Hatch's Sword": Item(16, PROGRESSION, 1, (0x3F,)),
    "Hover Boots": Item(17, PROGRESSION, 1, (0x49,)),
    "Razor Longsword": Item(18, USEFUL, 1, (0x40,)),
    "Hatch's Shield": Item(19, USEFUL, 1, (0x42,)),
    "Mystique Shield": Item(20, USEFUL, 1, (0x43,)),
    "Hydrothermal Tunic": Item(21, USEFUL, 1, (0x45,)),
    "Rainbow Tunic": Item(22, USEFUL, 1, (0x46,)),
    "Iron Boots": Item(23, USEFUL, 1, (0x48,)),
    "Pinwheel": Item(24, USEFUL, 1, (0x00,)),
    "Warp": Item(25, USEFUL, 1, (0x09,)),
    "Progressive Chrono Clock": Item(26, USEFUL, 2, (0x06, 0x07)),
    "Progressive Cursed Helmet": Item(27, USEFUL, 2, (0x2E, 0x29)),
    "Magic Boomerang": Item(28, USEFUL, 1, (0x10,)),
    "Blast Powder": Item(29, USEFUL, 1, (0x56,)),
    "Advanced Arrowhead": Item(30, USEFUL, 1, (0x73,)),
    "Forged Swords": Item(31, USEFUL, 1, (0x72,)),
    "Sword Beam": Item(32, USEFUL, 1, (0x21,)),
    "Hylia's Blessing": Item(33, USEFUL, 1, (0x0E,)),
    "Din's Fire": Item(34, USEFUL, 1, (0x05,)),
    "Nayru's Love": Item(35, USEFUL, 1, (0x16,)),
    "Golden Bell": Item(36, USEFUL, 1, (0x53,)),
    "Progressive Quiver": Item(37, USEFUL, 2, (0x4E, 0x4F)),
    "Progressive Deku Nut Capacity": Item(38, USEFUL, 2, (0x9D, 0x9E)),
    "Empty Bottle": Item(39, USEFUL, 3, (0x17,)),
    "Purple Rupee": Item(40, FILLER, 7, (0x8A,)),
    "Huge Rupee": Item(41, FILLER, 1, (0x8B,)),
    "Red Rupee": Item(42, FILLER, 0, (0x89,)),
}

# What it takes to get somewhere. The game itself only checks the stones, the rest keeps the fights reasonable.
REGIONS: dict[str, tuple[str, ...]] = {
    "Stronghold": (),
    "Child Trial": (),
    "Bodger's Armory": ("Stone of Life",),
    "Forge": ("Stone of Life",),
    "Garden": ("Stone of Life",),
    "Adult Trial": ("Stone of Life", "Hunter's Bow", "Heart Container:3"),
    "Adel's Potion Shop": ("Stone of Death",),
    "Hero Trial": ("Stone of Life", "Stone of Death", "Hunter's Bow", "Progressive Bomb Bag", "Heart Container:6"),
    "Trial of the Vengefuls": ("Stone of Life", "Stone of Death", "Hunter's Bow", "Progressive Bomb Bag",
                               "Heart Container:6"),
    "Catacombs": ("Stone of Life", "Progressive Hammer", "Unveiling Lid", "Roc's Feather", "Heart Container:3"),
    "Final Trial": ("Stone of Life", "Stone of Death", "Stone of Rebirth", "Hunter's Bow", "Bomb Arrow",
                    "Hatch's Sword", "Heart Container:9"),
}

# not expected with the hard fight logic
ONLY_FOR_FIGHTS = ("Heart Container",)

QUIVER, BOMB_BAG, BLAST_POWDER, STICKS, NUTS = 0, 1, 3, 6, 7  # upgrade numbers


def _slot(slot: int, item: int) -> tuple[str, int, int]:
    return "slot", slot, item


def _upgrade(which: int, level: int) -> tuple[str, int, int]:
    return "upgrade", which, level


def _equip(bit: int) -> tuple[tuple[str, int, int], ...]:
    return (("equip", bit, 1),)


def _quest(bit: int) -> tuple[tuple[str, int, int], ...]:
    return (("quest", bit, 1),)


_BOW = "Misty Bomb Bazaar - Hunter's Bow"
_BAG = "Misty Bomb Bazaar - Bomb Bag"
_WALLET = ("Progressive Wallet",)

LOCATIONS: dict[str, Location] = {
    _BOW: Location(0, "Stronghold", "Hunter's Bow", 0x03, shadow=(_slot(3, 0x03), _upgrade(QUIVER, 1))),
    _BAG: Location(1, "Stronghold", "Progressive Bomb Bag", 0x50, shadow=(_slot(2, 0x02), _upgrade(BOMB_BAG, 1))),

    "Laina's Shop - Iron Boots": Location(2, "Stronghold", "Iron Boots", 0x48, shadow=_equip(13)),
    "Laina's Shop - Hover Boots": Location(3, "Stronghold", "Hover Boots", 0x49, shadow=_equip(14)),
    "Laina's Shop - Mystique Shield": Location(4, "Stronghold", "Mystique Shield", 0x43, shadow=_equip(6)),
    "Laina's Shop - Pinwheel": Location(5, "Stronghold", "Pinwheel", 0x00,
                                          shadow=(_slot(0, 0x00), _upgrade(STICKS, 1))),
    "Laina's Shop - Hydrothermal Tunic": Location(6, "Stronghold", "Hydrothermal Tunic", 0x45, shadow=_equip(9)),

    "Bodger's Armory - Hatch's Sword": Location(7, "Bodger's Armory", "Hatch's Sword", 0x3F, shadow=_equip(1),
                                                needs=_WALLET),
    "Bodger's Armory - Magic Potion": Location(8, "Bodger's Armory", "Progressive Magic", 0x7C),
    "Bodger's Armory - Hatch's Shield": Location(9, "Bodger's Armory", "Hatch's Shield", 0x42, shadow=_equip(5),
                                                 needs=("Stone of Death", "Hunter's Bow", "Progressive Bomb Bag",
                                                        "Heart Container:6")),
    "Bodger's Armory - Razor Longsword": Location(10, "Bodger's Armory", "Razor Longsword", 0x40, shadow=_equip(2),
                                                  needs=_WALLET),
    "Bodger's Armory - Unveiling Lid": Location(11, "Bodger's Armory", "Unveiling Lid", 0x11,
                                                shadow=(_slot(13, 0x11),)),
    "Bodger's Armory - Clawshot": Location(12, "Bodger's Armory", "Progressive Clawshot", 0x0B,
                                           shadow=(_slot(9, 0x0B),)),
    "Bodger's Armory - Megaton Hammer": Location(13, "Bodger's Armory", "Progressive Hammer", 0x13,
                                                 shadow=(_slot(15, 0x13),)),
    "Bodger's Armory - Warp": Location(14, "Bodger's Armory", "Warp", 0x09, shadow=(_slot(7, 0x09),)),

    "Forge - Golden Chrono Clock": Location(15, "Forge", "Progressive Chrono Clock", 0x07, shadow=(_slot(6, 0x07),),
                                            after=("Stronghold - 1000 Enemies Defeated",)),
    "Forge - Upgraded Cursed Helmet": Location(16, "Forge", "Progressive Cursed Helmet", 0x29,
                                               shadow=(_slot(21, 0x29),), after=("Colosseum - 50 Enemies",)),
    "Forge - Stingshot": Location(17, "Forge", "Progressive Clawshot", 0x0C, shadow=(_slot(9, 0x0C),),
                                  after=("Bodger's Armory - Clawshot",)),
    "Forge - Magic Boomerang": Location(18, "Forge", "Magic Boomerang", 0x10, shadow=(_slot(12, 0x10),)),
    # also wants regular Bombchus, which a merchant in the trials or the bazaar sells
    "Forge - Blast Powder": Location(19, "Forge", "Blast Powder", 0x56, shadow=(_upgrade(BLAST_POWDER, 1),),
                                     needs=("Progressive Bomb Bag", "Hunter's Bow", "Heart Container:3"),
                                     after=(_BAG,)),
    "Forge - Platinum Hammer": Location(20, "Forge", "Progressive Hammer", 0x14, shadow=(_slot(15, 0x14),),
                                        after=("Bodger's Armory - Megaton Hammer",)),
    "Forge - Advanced Arrowhead": Location(21, "Forge", "Advanced Arrowhead", 0x73, shadow=_quest(22), after=(_BOW,)),
    "Forge - Forged Swords": Location(22, "Forge", "Forged Swords", 0x72, shadow=_quest(21), needs=_WALLET,
                                       after=("Bodger's Armory - Hatch's Sword", "Bodger's Armory - Razor Longsword")),

    "Adel's Potion Shop - Hylia's Blessing": Location(23, "Adel's Potion Shop", "Hylia's Blessing", 0x0E,
                                                      shadow=(_slot(11, 0x0E),)),
    "Adel's Potion Shop - Din's Fire": Location(24, "Adel's Potion Shop", "Din's Fire", 0x05,
                                                shadow=(_slot(5, 0x05),)),
    "Adel's Potion Shop - Golden Bell": Location(25, "Adel's Potion Shop", "Golden Bell", 0x53),
    "Adel's Potion Shop - Nayru's Love": Location(26, "Adel's Potion Shop", "Nayru's Love", 0x16,
                                                  shadow=(_slot(17, 0x16),)),

    "Trial Merchant - Better Quiver": Location(27, "Adult Trial", "Progressive Quiver", 0x4E,
                                               shadow=(_upgrade(QUIVER, 2),), after=(_BOW,)),
    "Trial Merchant - Best Quiver": Location(28, "Hero Trial", "Progressive Quiver", 0x4F,
                                             shadow=(_upgrade(QUIVER, 3),), after=("Trial Merchant - Better Quiver",)),
    "Trial Merchant - Better Bomb Bag": Location(29, "Adult Trial", "Progressive Bomb Bag", 0x51,
                                                 shadow=(_upgrade(BOMB_BAG, 2),), after=(_BAG,)),
    "Trial Merchant - Best Bomb Bag": Location(30, "Hero Trial", "Progressive Bomb Bag", 0x52,
                                               shadow=(_upgrade(BOMB_BAG, 3),),
                                               after=("Trial Merchant - Better Bomb Bag",)),
    "Trial Merchant - 30 Deku Nuts": Location(31, "Adult Trial", "Progressive Deku Nut Capacity", 0x9D,
                                              shadow=(_upgrade(NUTS, 2),)),
    "Trial Merchant - 40 Deku Nuts": Location(32, "Hero Trial", "Progressive Deku Nut Capacity", 0x9E,
                                              shadow=(_upgrade(NUTS, 3),), after=("Trial Merchant - 30 Deku Nuts",)),

    "Child Trial - Chest": Location(33, "Child Trial", "Progressive Magic", 0x86),
    "Child Trial - Stone": Location(34, "Child Trial", "Stone of Life", 0x6F),
    "Child Trial - Marathon": Location(35, "Stronghold", "Empty Bottle", 0x17, scene=43, needs=("Stone of Life",)),
    "Adult Trial - Chest": Location(36, "Adult Trial", "Roc's Feather", 0x12),
    "Adult Trial - Stone": Location(37, "Adult Trial", "Stone of Death", 0x70),
    "Adult Trial - Marathon": Location(38, "Adult Trial", "Empty Bottle", 0x17, scene=44, needs=("Stone of Death",)),
    "Hero Trial - Stone": Location(39, "Hero Trial", "Stone of Rebirth", 0x71),
    "Hero Trial - Marathon": Location(40, "Hero Trial", "Empty Bottle", 0x17, scene=45, needs=("Stone of Rebirth",)),

    "Trial of the Vengefuls - Chest": Location(41, "Trial of the Vengefuls", "Bomb Arrow", 0x2B),
    "Shooting Gallery - 1000 Points": Location(42, "Garden", "Fire Arrow", 0x04, shadow=(_slot(4, 0x04),),
                                               needs=("Hunter's Bow", "Ice Arrow", "Bomb Arrow")),
    "Cistern - Chest": Location(43, "Stronghold", "Ice Arrow", 0x0D,
                                needs=("Stone of Life", "Progressive Magic", "Progressive Clawshot")),
    "Catacombs - Sealed Key Chest": Location(44, "Catacombs", "Sealed Key", 0x77),
    "Catacombs - Sword Beam Chest": Location(45, "Catacombs", "Sword Beam", 0x21,
                                             needs=("Sealed Key", "Hatch's Sword", "Hover Boots")),
    "Catacombs - 25 Pieces of Soul": Location(46, "Catacombs", "Progressive Wallet", 0x59,
                                              needs=("Sealed Key", "Stone of Death")),
    "Catacombs - 50 Pieces of Soul": Location(47, "Catacombs", "Progressive Wallet", 0x5A,
                                              needs=("Sealed Key", "Stone of Death")),
    "Colosseum - 50 Enemies": Location(48, "Stronghold", "Progressive Cursed Helmet", 0x2E,
                                       shadow=(_slot(21, 0x2E),), needs=("Stone of Life",)),
    "Stronghold - 1000 Enemies Defeated": Location(49, "Stronghold", "Progressive Chrono Clock", 0x06,
                                                   shadow=(_slot(6, 0x06),), needs=("Stone of Life",
                                                                                    "Stone of Death")),
    "Stronghold - Trade Quest": Location(50, "Adult Trial", "Rainbow Tunic", 0x46, shadow=_equip(10),
                                         needs=("Unveiling Lid", "Stone of Death")),
    "Stronghold - Keaton": Location(51, "Stronghold", "Huge Rupee", 0x1C, needs=("Stone of Life",)),

    "Stronghold Entrance - Hidden Chest": Location(52, "Stronghold", "Purple Rupee", 0x8A, 35, 0,
                                                   needs=("Progressive Clawshot:2",)),
    "Garden - Hidden Chest": Location(53, "Garden", "Purple Rupee", 0x8A, 39, 0,
                                      needs=("Hatch's Sword", "Roc's Feather")),
    "Lost Woods - Platform Chest": Location(54, "Stronghold", "Purple Rupee", 0x8A, 41, 0,
                                            needs=("Progressive Clawshot:2",)),
    "Lost Woods - Mushroom Chest": Location(55, "Stronghold", "Purple Rupee", 0x8A, 41, 4,
                                            needs=("Progressive Clawshot:2",)),
    "Catacombs - Hidden Chest": Location(56, "Catacombs", "Purple Rupee", 0x8A, 47, 6,
                                         needs=("Hatch's Sword", "Hover Boots")),
    "Trial of the Vengefuls - Hidden Chest": Location(57, "Trial of the Vengefuls", "Purple Rupee", 0x8A, 49, 4),
    "Balcony - Hidden Chest": Location(58, "Stronghold", "Purple Rupee", 0x8A, 55, 0,
                                       needs=("Progressive Clawshot:2", "Roc's Feather")),
}

# Laina sells hearts one after another and only looks at how many she already sold
for _n in range(17):
    LOCATIONS[f"Laina's Shop - Heart Container {_n + 1}"] = Location(
        59 + _n, "Stronghold", "Heart Container", 0x75, scene=29,
        needs=() if _n < 5 else ("Stone of Life",) if _n < 11 else ("Stone of Life", "Stone of Death"),
        after=(f"Laina's Shop - Heart Container {_n}",) if _n > 0 else ())

GOAL = "Shiba Defeated"

item_name_to_id = {name: BASE_ID + item.id for name, item in ITEMS.items()}
location_name_to_id = {name: BASE_ID + location.id for name, location in LOCATIONS.items()}


def parse_need(need: str) -> tuple[str, int]:
    name, _, count = need.partition(":")
    return name, int(count or 1)


def check() -> None:
    for table in (ITEMS, LOCATIONS):
        assert sorted(entry.id for entry in table.values()) == list(range(len(table)))
    for name, location in LOCATIONS.items():
        assert location.item in ITEMS and location.region in REGIONS, name
        assert all(other in LOCATIONS for other in location.after), name
    for needs in [*REGIONS.values(), *(location.needs for location in LOCATIONS.values())]:
        for item, count in map(parse_need, needs):
            assert ITEMS[item].kind == PROGRESSION and ITEMS[item].count >= count, item
    for name, item in ITEMS.items():
        assert item.kind == FILLER or item.count == sum(loc.item == name for loc in LOCATIONS.values()), name
    assert sum(item.count for item in ITEMS.values()) == len(LOCATIONS)


check()
