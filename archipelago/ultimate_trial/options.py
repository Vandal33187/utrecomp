from dataclasses import dataclass

from Options import PerGameCommonOptions, Choice, StartInventoryPool


class FightLogic(Choice):
    """
    How well equipped you're expected to be for the trials.

    Normal: extra hearts are expected before each harder trial.
    Hard: extra hearts are never expected, so you may have to beat any trial with the three you start with.
    """
    display_name = "Fight Logic"
    option_normal = 0
    option_hard = 1
    default = 0


@dataclass
class UltimateTrialOptions(PerGameCommonOptions):
    start_inventory_from_pool: StartInventoryPool
    fight_logic: FightLogic
