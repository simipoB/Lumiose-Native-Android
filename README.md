# Lumiose Native

**Pokémon Legends: Z-A (Switch, update 2.0.2) running natively on Android.** Not emulation: the game's own ARM64 code runs on the phone, and its graphics (NVN) run on Vulkan. Built on the engine of [Galar Native](https://github.com/simipoB/Galar-Native-Android) (Sword and Shield), [Arceus Native](https://github.com/simipoB/Arceus-Native-Android) and [Paldea Native](https://github.com/simipoB/Paldea-Native-Android) (Scarlet and Violet).

> [!WARNING]
> **Early work in progress.** On a Galaxy S25+ (Snapdragon 8 Elite, Adreno 830) Legends: Z-A boots and reaches its first in-game screen ("You're ready to go!") with touch controls. **Gameplay past that point has not been tested yet**, and no other phone has run it. See [Known problems](#known-problems).

> [!NOTE]
> **No game files, code, shaders or keys are included.** You need your own dump of the game (base game + update 2.0.2) and the `prod.keys` from your own Switch. Your Nintendo Switch 2 Edition dump (.nup) is optional: it adds that edition's sharper textures.

## Install

1. Install `LumioseNative-v<version>.apk` from [Releases](https://github.com/simipoB/Lumiose-Native-Android/releases) (or [build it](#building)). The package is `com.nxnative.pokemonlegendsza`.
2. Choose your **game files**: the base game (`.nsp` or `.xci`), the **2.0.2 update** and any DLC, all at once. Optionally add your **Nintendo Switch 2 Edition** dump (`.nup`): its sharper textures go in with the setup (about 0.6 GB more). You can also add or remove them later on the setup screen.
   Then choose your **keys**: `prod.keys` from your own Switch (and `title.keys` if your dump needs it). They stay in the app's private storage.
3. **Set up the game.** Setup rewrites the game's code for the phone and translates its 28,603 shaders. This is the slow part (see [Known problems](#known-problems)).

- Official releases are signed with `SHA-256: a5f49b44b6181758d82504f3beb0851c92093f454c792b49688728130673a070`, the same key as Galar Native, Arceus Native and Paldea Native. Any other build says "Unofficial build". An official update installs over the last one and keeps your setup and saves.
- **Updates:** ☰ → About → Updates checks this repository's releases for a newer full release and installs it after you confirm. It only installs the official build signed with the key above.

## Requirements (expected)

- Android 12+, arm64, Vulkan 1.0 or later.
- About 7 GB free: the game data (5.6 GB) and its translated shaders, compressed (0.66 GB).
- 8 GB of RAM or more; 12 GB recommended.
- Only Adreno 830 has been tried. Mali, Xclipse and PowerVR get the same texture and driver handling as the other apps, untested with this game.

## What it shares with the other apps

Everything that is not game-specific comes from the same engine and app: the in-game settings panel (☰, or − and + held together on a controller), upscaling (Sharp, SGSR, Smooth, FSR 1), Auto settings from the phone's tiers, shaders built before you play, BC textures converted on GPUs without them, custom graphics drivers (Turnip, PanVK or any driver package), mods, saves, touch and controller input, bug reports and updates.

## What is specific to Legends: Z-A

- **Native renderer.** The game's graphics are recorded straight into Vulkan, plus what this game needs on top: real occlusion queries (characters' legs fold when every query reports "visible"), vertex buffer ranges as the game sets them, and the depth clamp rule for depth-only passes.
- **Trinity engine data.** Like Scarlet and Violet, almost everything is in `arc/data.trpfs`, every file Oodle-compressed. Setup decodes with the game's own decoder (`dmoodle`), and only the files holding shaders leave it.
- **Memory.** The game reserves 12 GB of address space for its allocator and the SDK 1 GB more for its own bookkeeping, more than a phone process can map. Both are cut to fit a 5 GB layout (allocator 3.94 GB, SDK node area 62 MB).
- **32-lane subgroups.** Some of Z-A's shaders use ballot and shuffle across a 32-thread group; the translator emulates that on GPUs with other widths.
- **Game version:** 2.0.2 only (`0100F43008C44000`, Switch 1 program). The base 1.0.0 is not supported.

## Known problems

- **Gameplay untested.** The game has only been run to its first in-game screen, on one phone.
- **Setup on the phone is very slow.** On the S25+ the shader scan ran for over an hour without finishing. The engine and the shaders it makes are fine (a PC-made setup boots), but the on-phone setup still needs work.
- **Frame rate** is the game's own 30 fps; nothing is tuned for this game yet (no 60 fps, render scale or widescreen camera).
- Frame generation is off for this game.

Full notes for each version are on the [releases page](https://github.com/simipoB/Lumiose-Native-Android/releases).

## Reporting problems

Something not working? Start with the [troubleshooting guide](docs/TROUBLESHOOTING.md): fixes by phone type (Adreno, Mali, Xclipse, PowerVR).

Open an [issue](https://github.com/simipoB/Lumiose-Native-Android/issues/new/choose) with your phone model, GPU, app version and a debug report (☰ → Bug reports → Make a debug report). **Never attach game files, keys or firmware.**

## Support the project

Lumiose Native is free, and it will stay free. If you enjoy it and want to say thanks, you can buy me a coffee:

<a href="https://buymeacoffee.com/simipob"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me a Coffee" height="45"></a>

It's never required, and every version stays free either way. A bug report with a log helps just as much: see [Reporting problems](#reporting-problems).

## Building

```sh
sudo apt install git curl python3-venv build-essential cmake ninja-build
GAME=0100F43008C44000 bash scripts/build_apk_pc.sh   # → ~/psa-build/LumioseNative.apk
```

Linux, or Windows with WSL. See [docs/BUILDING.md](docs/BUILDING.md); everything there applies with `GAME=0100F43008C44000`.

## Credits

- The engine and tools are Galar Native's: see its README.
- [seedds/nxnative](https://github.com/seedds/nxnative) (MIT): its Legends: Z-A profile showed the memory layout, the allocator and SDK cuts, and the NVN calls this game needs.
- Hexveil404's ZA Recomp (MIT), through [simipoB/PokeZ-ARecomp](https://github.com/simipoB/PokeZ-ARecomp): the CopyCommands copy, vertex ranges, depth clamp rule and subgroup handling.

## License

GPL-3.0-or-later; code that came from MIT-licensed projects keeps that notice too. See [LICENSE](LICENSE), [LICENSE-MIT](LICENSE-MIT) and [NOTICE](NOTICE).

Pokémon and Pokémon Legends: Z-A are trademarks of Nintendo, Creatures Inc. and GAME FREAK inc. Not affiliated with or endorsed by them.
