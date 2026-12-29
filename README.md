# Ultimate Trial: Recompiled

![Ultimate Trial](assets/ut_logo.png)

A native PC port of the Ocarina of Time ROM hack [*Ultimate Trial*](https://github.com/RichieUltimate/ultimate-trial) 1.2.3 by
Richie and the Ultimate Trial team, made by static recompilation with
[N64: Recompiled](https://github.com/N64Recomp/N64Recomp) and drawn with [RT64](https://github.com/rt64/rt64). It is based on
[The Missing Link: Recompiled](https://github.com/Zelllll/tmlrecomp), which is a fork of
[Zelda 64: Recompiled](https://github.com/Zelda64Recomp/Zelda64Recomp).

**Download:** ready-made versions for Windows and Linux are on the [releases page](https://github.com/Vandal33187/utrecomp/releases).
Unpack one, start `UTRecompiled.exe` (Windows) or `start.sh` (Linux), and give the launcher your ROM and the patch.

**No game data is included. You need your own Ocarina of Time (NTSC 1.0) ROM and the hack's patch to build or play.**

Building, controls, menus and mods are described in [BUILDING_UT.md](BUILDING_UT.md), and what was fixed or changed is in the
[patch list](PATCHLIST.md).

## Features

* **Hide HUD**: always shown, always hidden, or **Auto**, which shows the HUD only while it's needed: with an item or weapon
  out, a target or an enemy nearby, or in the menus. Hearts and magic stay while they aren't full, and rupees show while you
  buy something.
* **Right stick camera** ("Analog Camera" in the menu, off by default): turn the camera freely around Link, also under water.
  It keeps clear of walls. In first person the right stick aims.
* **Mouse and gyro aiming** in first person.
* **Smooth frame rates** up to your screen's refresh rate, widescreen with a choice of where the HUD goes, and high resolutions.
* **Ten extra bindings** for items and equipment, on any key or button.
* **D-pad** for the game's own equipment menus, for items, or for both: a short press uses the item, holding opens the menu.
* The **instruction booklet** of Ultimate Trial, to read in the launcher or while playing.
* **Randomizer** for single player or as part of an Archipelago multiworld.
* **Launcher** that makes the game from your Ocarina of Time ROM and the hack's patch on the first start.
* Optional: no color changing text with the Rainbow Tunic, and no version number.
* Autosaving, cutscene skip, advancing text with B, and putting items away instantly.
* Code mods and texture packs. **Seam Hunter** comes with it, a mod that removes the lines between the tiles of paintings and
  other pictures. It can be turned off on the Mods page.
* Three more mods come with it, all off until they are turned on there: **Gameplay Extras** (stamina, perfect dodges, walking
  while aiming, losing heart containers, debug info, each with its
  own switch),
  **Endless Pinwheel**, whose speed lasts until the pinwheel is used again, and **Gerudo**, who takes Link's place with her own
  voice and clothes in the color of the tunic.
* Enemies you defeat off screen finish dying there, so rooms clear without looking at them.

The settings are in the menu over the game (Esc, or View on a controller).

## Other ports in progress

Ports of these Ocarina of Time ROM hacks are works in progress and not released yet:

* *The Sealed Palace* (WIP)
* *Demon's Quest* by thinedave and Aegiker (WIP)
* *Nimpize Adventure* by Ostrealava02 (WIP)
* *Master of Time Revisited* by Don Camilo and Syeo (WIP)
* *Zelda 64: Dawn & Dusk* by Captain Seedy-Eye, 64DD version by LuigiBlood (WIP)

## Credits of Ultimate Trial

The game is the work of the [Ultimate Trial](https://github.com/RichieUltimate/ultimate-trial) team. Come and see them on their
[Discord server](https://discord.gg/bSxVK8xSHu). The credits as they are in its instruction booklet:

| Ultimate Trial Team | |
| --- | --- |
| Richie | Programmer, QA tester, Lore lead, Project Lead, Bug fixer |
| Syeo | Game Designer lead, Lore, Composer, 3D Model Animator, Rigging |
| ZeeRoX | Programmer, QA tester, Bug fixer |
| hiisuya | Programmer, Custom Boss programmer, Animator/NPC Designer, Bug fixer |
| ShuggyTheBuggy | Level Designer, 3D Modeler, QA tester |
| aegiker | Programmer, Audio setup, Bug fixer |
| Zeraphyr | Composer Lead |
| Woon | Composer, Designer |

| Translation Team | |
| --- | --- |
| German | Rudeboy, RetroEggy |
| French | Baboulinet |
| Spanish | Daniel "Reonu" León, Elena Pereira |

Special thanks to HylianModding for the community.

The logo and the instruction booklet are included with Richie's permission. They belong to the Ultimate Trial team and aren't
covered by the license of this port. Problems with the port belong [here](https://github.com/Vandal33187/utrecomp/issues), not
with the team.

## Credits of The Missing Link: Recompiled

These match the credits at the end of the game.

* [The Missing Link original release credits](TML_CREDITS.md)
* PC port: Zel
* Title theme: Zerovolt0v
* Port testing: Bruce Shankle, Spire, Skiirote, eggsy, tal, Shon J, thelegendofzeina, Zero The Prototype
* Its HD textures, music and the art of its own menus aren't used or included here. Where the remaining fonts and pictures come from is in the [port asset credits](PORT_ASSET_CREDITS.md)
* Built with [N64: Recompiled](https://github.com/N64Recomp/N64Recomp), [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime), [RT64](https://github.com/rt64/rt64), [RmlUi](https://github.com/mikke89/RmlUi), and [Zelda 64: Recompiled](https://github.com/Zelda64Recomp/Zelda64Recomp)

Also used:

* [FreeType](https://freetype.org/) for the menus
* [moodycamel::ConcurrentQueue](https://github.com/cameron314/concurrentqueue)
* The [Ocarina of Time decompilation](https://github.com/zeldaret/oot) for function names and headers
* [spimdisasm](https://github.com/Decompollaborate/spimdisasm) and [rabbitizer](https://github.com/Decompollaborate/rabbitizer)
* [Claude Opus 5.5](https://www.anthropic.com/claude/opus) for development assistance

## License

GPL-3.0, see [COPYING](COPYING). The logo and booklet of Ultimate Trial are not part of that, see its credits above.

This is a non-commercial fan project and not affiliated with or endorsed by Nintendo.
