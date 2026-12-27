from typing import TYPE_CHECKING

from BaseClasses import CollectionState

from . import data

if TYPE_CHECKING:
    from . import UltimateTrialWorld


def merge(*needs: tuple[str, ...]) -> dict[str, int]:
    counts: dict[str, int] = {}
    for item, count in (data.parse_need(need) for group in needs for need in group):
        counts[item] = max(counts.get(item, 0), count)
    return counts


def all_needs(name: str) -> dict[str, int]:
    """Everything a check needs, with what the checks before it need"""
    location = data.LOCATIONS[name]
    counts = merge(data.REGIONS[location.region], location.needs)
    for other in location.after:
        for item, count in all_needs(other).items():
            counts[item] = max(counts.get(item, 0), count)
    return counts


def set_rules(world: "UltimateTrialWorld") -> None:
    player = world.player
    hard = world.options.fight_logic == "hard"

    def rule(needs: dict[str, int]):
        if hard:
            needs = {item: count for item, count in needs.items() if item not in data.ONLY_FOR_FIGHTS}

        def has_all(state: CollectionState) -> bool:
            return state.has_all_counts(needs, player)
        return has_all

    for name, needs in data.REGIONS.items():
        world.get_entrance(name).access_rule = rule(merge(needs))
    for name in data.LOCATIONS:
        world.get_location(name).access_rule = rule(all_needs(name))
    world.multiworld.completion_condition[player] = lambda state: state.has("Victory", player)
