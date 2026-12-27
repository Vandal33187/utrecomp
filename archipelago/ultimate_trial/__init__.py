from typing import Any

from BaseClasses import Item, ItemClassification, Location, Region, Tutorial
from worlds.AutoWorld import WebWorld, World

from . import data
from .options import UltimateTrialOptions
from .rules import set_rules

CLASSIFICATION = {
    data.PROGRESSION: ItemClassification.progression,
    data.USEFUL: ItemClassification.useful,
    data.FILLER: ItemClassification.filler,
}


class UltimateTrialItem(Item):
    game = data.GAME


class UltimateTrialLocation(Location):
    game = data.GAME


class UltimateTrialWeb(WebWorld):
    theme = "stone"
    tutorials = [Tutorial(
        "Multiworld Setup Guide",
        "A guide to playing Ocarina of Time Ultimate Trial with Archipelago.",
        "English",
        "setup_en.md",
        "setup/en",
        ["the Ultimate Trial recomp"],
    )]


class UltimateTrialWorld(World):
    """
    Ultimate Trial is a ROM hack of The Legend of Zelda: Ocarina of Time about fighting through trials full of enemies,
    with a stronghold of shops and secrets to get stronger in between. It's played with its native PC port.
    """

    game = data.GAME
    web = UltimateTrialWeb()
    options_dataclass = UltimateTrialOptions
    options: UltimateTrialOptions
    topology_present = False

    item_name_to_id = data.item_name_to_id
    location_name_to_id = data.location_name_to_id
    item_name_groups = {
        "Stones": {"Stone of Life", "Stone of Death", "Stone of Rebirth"},
        "Arrows": {"Fire Arrow", "Ice Arrow", "Bomb Arrow"},
    }
    location_name_groups = {
        "Heart Containers": {name for name, location in data.LOCATIONS.items() if location.item == "Heart Container"},
        "Trial Merchant": {name for name in data.LOCATIONS if name.startswith("Trial Merchant")},
        "Hidden Chests": {name for name, location in data.LOCATIONS.items() if location.chest is not None},
    }

    def create_item(self, name: str) -> UltimateTrialItem:
        item = data.ITEMS[name]
        return UltimateTrialItem(name, CLASSIFICATION[item.kind], self.item_name_to_id[name], self.player)

    def get_filler_item_name(self) -> str:
        return self.random.choice([name for name, item in data.ITEMS.items() if item.kind == data.FILLER])

    def create_regions(self) -> None:
        menu = Region(self.origin_region_name, self.player, self.multiworld)
        self.multiworld.regions.append(menu)
        for name in data.REGIONS:
            region = Region(name, self.player, self.multiworld)
            region.add_locations({location_name: self.location_name_to_id[location_name]
                                  for location_name, location in data.LOCATIONS.items() if location.region == name},
                                 UltimateTrialLocation)
            self.multiworld.regions.append(region)
            menu.connect(region, name)
        goal = UltimateTrialLocation(self.player, data.GOAL, None, self.get_region("Final Trial"))
        goal.place_locked_item(UltimateTrialItem("Victory", ItemClassification.progression, None, self.player))
        goal.parent_region.locations.append(goal)

    def create_items(self) -> None:
        # what the player starts with is replaced by filler
        owned = [item.name for item in self.multiworld.precollected_items[self.player]]
        for name, item in data.ITEMS.items():
            for _ in range(item.count):
                if name in owned and item.kind != data.FILLER:
                    owned.remove(name)
                    name_to_add = self.get_filler_item_name()
                else:
                    name_to_add = name
                self.multiworld.itempool.append(self.create_item(name_to_add))

    def set_rules(self) -> None:
        set_rules(self)

    def fill_slot_data(self) -> dict[str, Any]:
        return {"version": 1}
