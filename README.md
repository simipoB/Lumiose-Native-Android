# Lumiose Native

**Pokémon Legends: Z-A (Switch, update 2.0.2) running natively on Android.** Not emulation: the game's own ARM64 code runs on the phone, and its graphics (NVN) run on Vulkan. Built on the engine of [Galar Native](https://github.com/simipoB/Galar-Native-Android) (Sword and Shield), [Arceus Native](https://github.com/simipoB/Arceus-Native-Android) and [Paldea Native](https://github.com/simipoB/Paldea-Native-Android) (Scarlet and Violet).

> [!CAUTION]
> **v0.14 is the final version: no more updates are planned**, and new reports are no longer worked on. The [troubleshooting guide](docs/TROUBLESHOOTING.md) lists what to try when something does not work.

> [!WARNING]
> **Work in progress.** Legends: Z-A boots and plays on a Galaxy S25+ (Snapdragon 8 Elite, Adreno 830), and v0.6's fixes for Arm's own Mali driver were tested on a Mali-G720 phone. **Gameplay is still lightly tested**, and no other phones are known to run it. See [Known problems](#known-problems).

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
- Tried on an Adreno 830 and one Mali-G720 phone. Xclipse and PowerVR are untested with this game.
- On GPUs without BC support (Mali, Xclipse, PowerVR), setup also converts the game's textures once and keeps them: up to 8 GB more (12 GB where 32 GB or more are free).

## What it shares with the other apps

Everything that is not game-specific comes from the same engine and app: the in-game settings panel (☰, or − and + held together on a controller), upscaling (Sharp, SGSR, Smooth, FSR 1), Auto settings from the phone's tiers, shaders built before you play, BC textures converted on GPUs without them, custom graphics drivers (Turnip, PanVK or any driver package), mods, saves, touch and controller input, bug reports and updates.

## What is specific to Legends: Z-A

- **Native renderer.** The game's graphics are recorded straight into Vulkan, plus what this game needs on top: real occlusion queries (characters' legs fold when every query reports "visible"), vertex buffer ranges as the game sets them, and the depth clamp rule for depth-only passes.
- **Trinity engine data.** Like Scarlet and Violet, almost everything is in `arc/data.trpfs`, every file Oodle-compressed. Setup decodes with the game's own decoder (`dmoodle`), and only the files holding shaders leave it.
- **Memory.** The game reserves 12 GB of address space for its allocator and the SDK 1 GB more for its own bookkeeping, more than a phone process can map. Both are cut to fit a 5 GB layout (allocator 3.94 GB, SDK node area 62 MB).
- **32-lane subgroups.** Some of Z-A's shaders use ballot and shuffle across a 32-thread group; the translator emulates that on GPUs with other widths.
- **Game version:** 2.0.2 only (`0100F43008C44000`, Switch 1 program). The base 1.0.0 is not supported.

## Settings (☰)

Settings marked "next start" are applied the next time the game starts. ☰ → System → **Restart the game** does that for you.

| Page | Setting | Choices |
| --- | --- | --- |
| Display | Picture | 16:9, Fill, 20:9, Widescreen (in this game the picture is only stretched: there is no wider camera) |
| | Upscaling | Auto, Sharp, SGSR, FSR 1, Smooth |
| | Edge smoothing | Off, Light, Strong |
| | Steady picture | Off, On (spots that flicker every frame are held steady) |
| | Colour | Natural, Vibrant, Cinematic |
| | Performance overlay | Off, On (fps, temperature, GPU, memory, battery) |
| Performance | Graphics | Auto, High, Low, Adaptive, Lowest |
| | Mode | Auto, Quality (docked), Performance (handheld) |
| | Shadows | Auto, Normal, Low (softer shadow edges, lighter on the GPU; next start) |
| | Power | Balanced, Battery saver |
| | 3D render scale | Auto, or 35–100 %. Text and menus stay sharp |
| | Frame rate | Auto, 30, 60 (experimental), Dynamic (stays at 30 in this game) |
| | Textures | Auto, Full, Half |
| Controls | | Button layout, remapping, rumble, camera, aiming and gyro sensitivity, inverted camera, touch camera (look, drag or stick), taps on menus, moves and people, ZL by tap or hold, fixed or floating sticks, right stick, L3 / R3, ZL / ZR, vibrate on press, touch control size, opacity and position |
| Online | | Play together (make a room, invite friends, messages), local play (Auto, Off), a friend's VPN address and online play in rooms on a room server (see [Local play](#local-play)) |
| System | | Game clock, graphics driver, language, pause or keep playing in the background, Quit, Restart, calibration, bug reports |

**Graphics driver** (☰ → System → Graphics driver): the phone's own driver is the default and the safest choice. A driver package is optional, for speed or for a drawing problem on your phone:

- **Adreno 6xx–8xx:** Mesa **Turnip** (often faster), or a newer Qualcomm driver package.
- **Mali:** Mesa **PanVK**, when Arm's own driver shows a white or black screen (usually slower).
- **Xclipse** (Exynos 2200 and newer): Mesa **RADV for Xclipse** (experimental), or a newer Samsung driver package.
- **PowerVR:** no packages exist yet; the phone's own driver only.

Choose the package's `.zip` in that menu; the app ships and downloads none. A package made for another GPU is refused. If a package does not load, fails the driver check, or closes the game twice while it starts, the app goes back to the phone's own driver by itself and the menu says why. Choosing the package again tries it again.

## Touch controls

The Switch's buttons are on the screen, and these work with a finger too. Each can be changed in ☰ → Controls.

- **Camera:** drag anywhere on the right half; the view turns exactly as far as your finger moves.
- **Throw a ball:** tap **ZR** to focus on the Pokémon in front of you and throw. To aim yourself, hold **ZR** and let go: the ball stays ready, drag on the right side to aim and lift your finger to throw. **B** puts the ball away.
- **Battle:** tap a move's name to use it. Tap **ZL** to keep the camera on the target, tap it again to let go.
- **Menus and messages:** tap what you want to choose; tap to go on in a message.
- **Walking:** tap the right side to talk or pick up, push the stick past its ring to dash. **L3** crouches, **R3** starts Mega Evolution.

A controller works as before and hides the touch buttons.

## Local play

Link Play (link trades and private battles) works as on a Switch, with:

- **Phones on the same Wi-Fi:** use the game's own **Link Play → Nearby Players** on each phone. The phones find each other by themselves; nothing needs switching on (☰ → Online → **Local play** can switch it off).
- **Friends anywhere, over a VPN (free, no server):** install a VPN app such as [Tailscale](https://tailscale.com) on each phone and sign in to the same network (the free plan is enough). In ☰ → Online → **Play with friends over a VPN**, enter your friend's address as the VPN app shows it (like `100.101.102.103`); they enter yours. Then play as on the same Wi-Fi.
- **With [ZA Recomp](https://github.com/Hexveil404/PokeZ-ARecomp) on PC:** Lumiose Native speaks ZA Recomp's local-wireless protocol, so phones and PCs running Pokémon Legends: Z-A 2.0.2 link up. On the same Wi-Fi, **Link Play → Nearby Players** finds each other. Over a VPN, enter the PC's VPN address on the phone; nothing needs setting on the PC. ZA Recomp's connection codes (F1 → Online) are not supported here: use a VPN instead, and don't open F1 → Online in that session on the PC (it then only accepts players whose code was pasted). Online play rooms (below) are for phones only: ZA Recomp has no way into them, so play with a PC over a VPN.
- **Players anywhere, online (free):** in ☰ → Online → **Play together**, tap **Make a room** and send your friends the invitation; they enter its code under **Join with a code**. In the room, everyone opens **Link Play → Nearby Players**: the others in the room are the players nearby. It uses the project's free room server unless you set your own; **Find rooms** lists the open rooms for this game. Works on mobile data too. Anyone can host the server for free on Cloudflare in about 5 minutes ([how](dm/server/cloudflare/README.md)), or on a PC ([dm/server](dm/server/README.md)).

Good to know:

- Everyone needs the same game version, and best the same app version (versions from 12-17 on use a new local play protocol and don't see older ones).
- Mods and cheats stay on in local play if you have them on: it's up to you. Play with the same mods as the others (or none): different game data can desync or crash a link battle, trade or raid.
- Local play uses Wi-Fi or the VPN, never mobile data on its own. Online play works on any connection.
- Anyone on the same Wi-Fi or VPN network can see your game's room, as a Switch nearby could; the game's own link codes and passwords decide who joins. A listed online room can be joined by anyone using the same server: give it a password, or make it **Code only**, to keep it to your friends. Play with people you know: their game sends data that yours reads.
- Nintendo's online services (online trades and battles, ranked play, Mystery Gift over the internet) are not available.
- How it works: [docs/LOCAL_PLAY.md](docs/LOCAL_PLAY.md).

## Known problems

- **Gameplay is lightly tested**, on our Galaxy S25+ and, for v0.6's Mali fixes, one Mali-G720 phone.
- **Setup is slow.** The shader step can take over an hour on a phone: keep it plugged in with the setup screen open. Setting up from `.nsp` / `.xci` files is new since v0.7 and was only partly checked, on a PC. If it fails, the setup log is in `Android/data/com.nxnative.pokemonlegendsza/files/setup_work`.
- **Frame rate:** 30 fps, the game's own, is the default. **60 fps** (☰ → Performance → Frame rate) is experimental: when the phone can't keep up, the game runs in slow motion. **Dynamic** stays at 30 in this game.
- **Widescreen** only stretches the picture: this game has no wider camera.
- Frame generation is off for this game.

Full notes for each version are on the [releases page](https://github.com/simipoB/Lumiose-Native-Android/releases).

## Reporting problems

The project is finished, so new reports are no longer worked on. The steps below still help you find out what is wrong on your phone.

Something not working? Start with the [troubleshooting guide](docs/TROUBLESHOOTING.md): fixes by phone type (Adreno, Mali, Xclipse, PowerVR).

**Best way:** when the problem shows, tap the red **BUG CAPTURE** button at the top right of the game (or ☰ → System → **Record a bug**) and keep playing for ten seconds. You can hide the button in ☰ → System. The app writes down the frame times, its log, three pictures and one whole frame, makes a debug report with them in `Download/`, and opens a GitHub issue with your phone, GPU and version filled in. Attach the ZIP there: GitHub cannot add it by itself. No game files or saves are included.

If you cannot do that, open an issue by hand. Give your phone model, GPU and app version, and a debug report: ☰ → System → **Make a debug report** puts the logs and your phone's GPU and driver details into one ZIP in `Download/` (`PokemonLegendsZA-debug-report.zip`) and shows where it saved it. No game files or saves are included. **Never share game files, keys or firmware.**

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
