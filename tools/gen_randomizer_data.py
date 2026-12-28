#!/usr/bin/env python3
"""Turns the Archipelago world's items, checks and rules into the table that the single player randomizer uses,
src/ut/randomizer_data.inc. Run it after changing archipelago/ultimate_trial/data.py.

    python3 tools/gen_randomizer_data.py
"""
import runpy
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
data = runpy.run_path(str(ROOT / "archipelago/ultimate_trial/data.py"))
items, locations, regions = data["ITEMS"], data["LOCATIONS"], data["REGIONS"]
index = {name: i for i, name in enumerate(items)}


def all_needs(name):  # as in archipelago/ultimate_trial/rules.py
    location, needs = locations[name], {}
    groups = [dict(map(data["parse_need"], regions[location.region])), dict(map(data["parse_need"], location.needs))]
    for group in groups + [all_needs(other) for other in location.after]:
        for item, count in group.items():
            needs[item] = max(needs.get(item, 0), count)
    return needs


(fight_item,) = data["ONLY_FOR_FIGHTS"]
out = ["// Made by tools/gen_randomizer_data.py from archipelago/ultimate_trial/data.py, don't edit",
       f"#define RANDO_FIGHT_ITEM {items[fight_item].id} // not expected with the hard fight logic"]
for item in items.values():
    out.append(f"RANDO_ITEM({item.id}, {item.count}, {str(item.kind == data['PROGRESSION']).lower()})")
for name, location in locations.items():
    needs = all_needs(name)
    assert len(needs) < 24
    out.append(f"RANDO_LOCATION({location.id}, " +
               ", ".join(f"{{ {index[item]}, {count} }}" for item, count in needs.items()) + ")")
(ROOT / "src/ut/randomizer_data.inc").write_text("\n".join(out) + "\n")
