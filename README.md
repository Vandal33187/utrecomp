# The Missing Link: Recompiled

A native PC port of The Legend of Zelda: The Missing Link, built with [N64: Recompiled](https://github.com/N64Recomp/N64Recomp). The game's code is statically recompiled from the rom you provide and rendered with [RT64](https://github.com/rt64/rt64).

This project is a fork of [MM Recomp (Zelda 64: Recompiled)](https://github.com/Zelda64Recomp/Zelda64Recomp).

**You need your own copy of Ocarina of Time (NTSC 1.0) to build or play.**

## Building

See [BUILDING.md](BUILDING.md) for setup.

## Repository layout

- [src/](src/) contains the native game code and UI. [patches/](patches/) contains the recompiled game hooks.
- [assets/](assets/) contains the packaged resources, including the ROM patch.
- [tools/](tools/) contains the build scripts, recompiler configs, and packaging files.
- [lib/](lib/) contains the dependencies.

## Credits

These match the credits at the end of the game.

* [The Missing Link original release credits](TML_CREDITS.md)
* PC port: Zel
* Title theme: Zerovolt0v
* Port testing: Bruce Shankle, Spire, Skiirote, eggsy, tal, Shon J, thelegendofzeina, Zero The Prototype
* HD textures: [Nerrel MMHD](https://nerrel.com/mmhd/), used with permission, Zel and Lii, see the [port asset credits](PORT_ASSET_CREDITS.md)
* Built with [N64: Recompiled](https://github.com/N64Recomp/N64Recomp), [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime), [RT64](https://github.com/rt64/rt64), [RmlUi](https://github.com/mikke89/RmlUi), and [Zelda 64: Recompiled](https://github.com/Zelda64Recomp/Zelda64Recomp)

Also used:

* [FreeType](https://freetype.org/) for the menus
* [moodycamel::ConcurrentQueue](https://github.com/cameron314/concurrentqueue)
* The [Ocarina of Time decompilation](https://github.com/zeldaret/oot) for function names and headers
* [spimdisasm](https://github.com/Decompollaborate/spimdisasm) and [rabbitizer](https://github.com/Decompollaborate/rabbitizer)
* [Claude Opus 5.5](https://www.anthropic.com/claude/opus) for development assistance

## License

GPL-3.0, see [COPYING](COPYING).
