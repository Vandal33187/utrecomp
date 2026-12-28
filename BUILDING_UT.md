# Ultimate Trial: Recompiled

A native PC port of the Ocarina of Time ROM hack *Ultimate Trial* 1.2.3, made by static recompilation. It is built on
the tools and renderer setup of [The Missing Link: Recompiled](https://github.com/Zelllll/tmlrecomp), whose own build
file is kept in `upstream_tml/`. No game data is included, you need the ROM.

## Building (Linux)

Needs clang, cmake, ninja, lld, Python 3, SDL2, OpenSSL, freetype, GTK 3, Vulkan and X11 development packages, and the
submodules (`git submodule update --init --recursive`).

```sh
python3 -m venv .venv && .venv/bin/pip install spimdisasm rabbitizer crunch64
.venv/bin/python tools/prepare_ut.py oot-ntsc-1.0.z64 ultimate_trial_v1.2.3_n64.bps
cmake -S . -B build/app -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_PROJECT_FMT_INCLUDE=$PWD/tools/cmake/fmt_std.cmake "-DCMAKE_CXX_FLAGS=-include cstdlib -include cmath"
cmake --build build/app
build/app/UTRecompiled build/gen/ut.z64
```

The menus need their files next to the program, the build links `assets` there. To put the game somewhere else, copy
`UTRecompiled` and run `tools/copy_assets.sh <folder>`.

An already patched ROM works too, without the second argument. The ROM is only needed on the first start, it is copied
next to the saves in `~/.local/share/UTRecompiled/`.

## Controls

| N64 | Keyboard | Controller |
| --- | --- | --- |
| Stick | WASD | Left stick |
| A / B | Space / Left Shift | A / X |
| Z / R / L | Q / R / E | LT / RT / LB |
| Start | Enter | Start |
| C up, down, left, right | Arrow keys | Right stick; B is C down, Y is C left, RB is C right |
| D-pad | I K J L | D-pad |
| Item buttons L4 R4 L5 R5 | 5 6 7 8 | the buttons on the back |
| Item buttons L3 R3 | 9 0 | stick clicks |

The item buttons hold six more items: on the item page of the pause menu, press one on an item to put it there, and the same
one again to take it off. A button with an item on it doesn't do anything else, so the right stick's click looks around only
while it has no item. Steam doesn't pass on the buttons on the back: in Steam's controller layout for the game, set L4, R4, L5
and R5 to the keys 5, 6, 7 and 8.

## Menus

- The game opens with its own title screen, there is no launcher. Questions and messages are the ones of The Missing Link:
  Recompiled (`src/ui/`, RmlUi).
- Esc, or View on a controller, opens a menu over the game: the tabbed one of Zelda 64: Recompiled, with General,
  Controls, Graphics, Sound, Mods, Randomizer (F8) and Debug. Q and E or the bumpers
  change the page. It's in `src/ui/ui_overlay.cpp` and `assets/overlay/`; the style sheets, icons and controller picture
  are from Zelda64Recomp 1.2.2 (GPL-3.0, like this).

The menu takes its options from `src/ut/options.cpp`. What those change inside the game is in `src/ut/features.cpp`,
`hud.cpp` (HUD placement) and `debug.cpp`. The Missing Link's own HUD, pause menu, text boxes and file select aren't used.

During a cutscene, Start twice skips it.

In first person (bow, hookshot, looking around) the mouse aims, and its left button is the item button pressed last.

F11 or Alt+Enter: fullscreen. F9: smooth frame rate on or off. F10: widescreen (leave the game's own Aspect Ratio option on 4:3). - and =: volume.
More in `settings.json` next to the saves.

## Good to know

- The game runs at its original 20 fps and the renderer draws the frames in between, up to the display's refresh rate.
  `src/ut/smooth.cpp` tells it which matrix is which. Sword trails aren't interpolated.
- Hearts, magic and rupees aren't shown at the start of a new file. That's the game, not the port.

## Mods

Mods have the format of Zelda 64: Recompiled, but have to be made for this game (`game_id = "ultimate_trial"`). Mods for
Ocarina of Time or Majora's Mask don't work. They go into the `mods` folder (the menu's Mods page opens it, or adds a file):

- `.nrm` are code mods. Turning one on or off counts from the next start. They run native
  code, only use ones you trust. One that can't be loaded is turned off.
- `.rtz` are texture packs, these can be changed while playing.

`mods/example` is a small code mod with an option, `build.sh` there builds it. Functions of the game can be replaced or hooked
by the names in `build/gen/ut.syms.toml` (made while building), most of them are just addresses.

A texture pack is a zip with a `mod.json`, an RT64 `rt64.json` and the images. `UT_DUMP_TEXTURES=<existing folder>` saves the
textures the game uses, the file names start with the hash that goes into `rt64.json` (hash version 5).

## Randomizer

The Randomizer page of the menu shuffles the items of every check, in single player with a seed or as part of an Archipelago
multiworld. A new file gets the seed that's set there and keeps it, whatever is chosen later. The single player shuffle is
in `src/ut/randomizer.cpp` and uses the Archipelago world's items and rules: run `python3 tools/gen_randomizer_data.py`
after changing `archipelago/ultimate_trial/data.py`, and raise `rando::version` if seeds come out different. The settings
are in `randomizer.json`.

## Archipelago

The game has a client for [Archipelago](https://archipelago.gg) multiworlds built in, press F8 and choose Archipelago. How to play is in
`archipelago/ultimate_trial/docs/setup_en.md`. `python3 tools/gen_ap_data.py` packs the world as `build/ultimate_trial.apworld`
and has to be run after changing `archipelago/ultimate_trial/data.py`, which also is where the game's table comes from.

The connection settings are saved in `archipelago.json` next to the other settings, except for the password.
`UT_AP=server,player,password` connects right away.

## Debugging

`hitches.txt`, next to the settings, has a line for every noticeable hitch: how long the screen and the game stood still, and
what was going on. "system" means the whole program was held up from outside. It's written by `src/ut/hitch.cpp`.

`UT_FPS=1` logs the frame rate, `UT_CUTS=1` the camera cuts and fast camera moves, `UT_INPUT="12:8000,18:1000,30:u:3"` plays inputs (second:buttons or u d l r:duration),
`UT_DUMP=30:ram.bin` saves the game's memory at that second, `UT_CONFIG_DIR` moves saves and settings.
