#!/usr/bin/env python3
# Turns the Archipelago world's list of items and checks into the table the game uses, src/ut/ap_data.inl, and packs the
# world itself as build/ultimate_trial.apworld.
import importlib.util
import json
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAX_SHADOW = 2


def main():
    path = ROOT / "archipelago/ultimate_trial/data.py"
    spec = importlib.util.spec_from_file_location("ut_ap_data", path)
    data = importlib.util.module_from_spec(spec)
    sys.modules["ut_ap_data"] = data
    spec.loader.exec_module(data)

    kinds = {"slot": "Slot", "upgrade": "Upgrade", "equip": "Equip", "quest": "Quest"}
    out = ["// Made by tools/gen_ap_data.py from archipelago/ultimate_trial/data.py, don't edit", "",
           f'static constexpr const char* game_name = "{data.GAME}";',
           f"static constexpr int64_t base_id = {data.BASE_ID};", "", "// indexed by id - base_id",
           "static constexpr ItemInfo item_table[] = {"]
    for name, item in sorted(data.ITEMS.items(), key=lambda entry: entry[1].id):
        gives = ", ".join(f"0x{give:02X}" for give in item.gives)
        out.append(f'    {{ "{name}", {len(item.gives)}, {{ {gives} }} }},')
    out += ["};", "", "static constexpr LocationInfo location_table[] = {"]
    for name, loc in sorted(data.LOCATIONS.items(), key=lambda entry: entry[1].id):
        assert len(loc.shadow) <= MAX_SHADOW
        scene = -1 if loc.scene is None else loc.scene
        chest = -1 if loc.chest is None else loc.chest
        shadow = ", ".join(f"{{ Shadow::{kinds[kind]}, {a}, 0x{b:02X} }}" for kind, a, b in loc.shadow)
        out.append(f'    {{ "{name}", 0x{loc.gives:02X}, {scene}, {chest}, {{ {shadow} }} }},')
    out += ["};", ""]
    (ROOT / "src/ut/ap_data.inl").write_text("\n".join(out))

    source = path.parent
    (ROOT / "build").mkdir(exist_ok=True)
    with zipfile.ZipFile(ROOT / "build/ultimate_trial.apworld", "w", zipfile.ZIP_DEFLATED) as apworld:
        for file in sorted(source.rglob("*")):
            name = file.relative_to(source.parent).as_posix()
            if file.name == "archipelago.json":
                manifest = json.loads(file.read_text())
                apworld.writestr(name, json.dumps(manifest | {"version": 7, "compatible_version": 7}, indent=4))
            elif file.suffix in (".py", ".md"):
                apworld.write(file, name)


if __name__ == "__main__":
    main()
