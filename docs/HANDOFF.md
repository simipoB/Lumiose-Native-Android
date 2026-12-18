# Handoff: the four Native ports

Updates ended on 2026-12-18. This page is for anyone who wants to continue the work: where things are, how to build and release, and what was left open.

All testing was on one phone, a Galaxy S25+ (Snapdragon 8 Elite, Adreno 830). Players sent logs from Mali, Xclipse and other Adreno phones.

## The apps

| App | Game | Repository | Package | Last version |
| --- | --- | --- | --- | --- |
| Galar Native | Sword, Shield 1.3.2 | `simipoB/Galar-Native-Android` | `com.nxnative.pokemonshield` | see Releases |
| Arceus Native | Legends: Arceus 1.1.1 | `simipoB/Arceus-Native-Android` | `com.nxnative.pokemonlegendsarceus` | see Releases |
| Paldea Native | Scarlet, Violet | `simipoB/Paldea-Native-Android` | `com.nxnative.pokemonviolet` | see Releases |
| Lumiose Native | Legends: Z-A 2.0.2 | `simipoB/Lumiose-Native-Android` | `com.nxnative.pokemonlegendsza` | see Releases |

- **One engine.** Every repository carries the whole engine (`dm/host`, `dm/gfx`, `dm/android`) and every game profile (`dm/games/<title id>`). The Makefile's `GAME=` picks the game a build is for.
- **Diverged on purpose.** The repositories differ mostly in their README, their release history and game-specific defaults.
- **Shared changes:** commit in one repository, then `git cherry-pick` into the others. Keep each README its own.

## Build

`docs/BUILDING.md` has the full steps. In short, on Linux or WSL:

```sh
GAME=<title id> VERSION=<versionCode> VERSION_NAME=<x.y.z> bash scripts/build_apk_pc.sh
```

Options for that command:

| Variable | What it does |
| --- | --- |
| `KS=<keystore>` | Signing key. An update installs over an earlier build only when both are signed with the same key. The released apps are signed with the owner's key, which is not in the repositories. |
| `OFFICIAL=1` | Refuses any key but the release key. |
| `TURNIP=1` | Adds custom Vulkan drivers. |
| `NATIVE_ONLY=1` | Builds without the older NVN → Vulkan engine. |
| `PACKAGE=<name>` | Builds a second copy that installs beside the first. |

Debug switches go in the game's `env.txt` (`Android/data/<package>/files/[<title id>/]env.txt`). They persist between runs.

## What is in place (12-17)

- **Renderers:**
  - The native renderer (`dm/gfx/native`) is the default in every game.
  - The older engine (`dm/gfx/nvn/nvn_vk.c`) is chosen with ☰ → Performance → Graphics engine → Older, in Galar and Paldea, or with `DM_RENDERER=old`.
  - Upscaling: sharpen, SGSR or FSR 1.
  - Edge smoothing.
  - **Steady picture** holds steady spots that flicker every frame. Code: `overlay/steady.frag`, `nr_scale.c` and `nvn_vk.c`.
- **Mali, Xclipse and PowerVR:** these GPUs have no BC texture support, so setup converts the textures once (texture prefill). Four causes of black screens on Arm's own driver were fixed.
- **Local play:**
  - Same Wi-Fi, a VPN (the friend's address in the menu), or an online room (`dm/server/room_server.py`).
  - The Wi-Fi / VPN path speaks ZA Recomp's local-wireless protocol (`dm/host/hle_zald.c`), so Lumiose Native plays with ZA Recomp PCs.
  - Details and the test method: [LOCAL_PLAY.md](LOCAL_PLAY.md).
- **Mods:** RomFS mods, `.pchtxt` patches and Atmosphère-format cheats. Cheats are switched off after a crash (`cheats/.crashguard`). Mods and cheats may stay on in local play: the player decides.
- **Languages:** the menus in English, Spanish, French, Japanese, Korean, Portuguese, Simplified and Traditional Chinese. `dm/android/tools/lang_check.py` reports missing texts.
- **Setup:** from `.nsp` / `.xci` plus `prod.keys`, or a Switch 2 `.nup` without keys.

## Open work

- **Local play between two real phones has never been tried.** The protocol is tested on the PC against ZA Recomp's own code, and there is a one-phone smoke test in [LOCAL_PLAY.md](LOCAL_PLAY.md). Union Circle, Tera Raids, Max Raids and trades still need two devices.
- **Mali performance:** Scarlet is GPU-bound on Mali. `DM_NR_NARROW_BARRIER=1` gave identical pictures on the PC, and one phone pair ran a little faster. It needs more pairs before it becomes the Mali default. Judge by frame time: on Mali the "GPU" figure is fence wall time.
- **Lumiose, Switch 2 Edition:** draws in game but runs at 11-18 fps at 2560×1440 and needs `DM_SA_GROW_MB`. Its work is on a local branch, not in the repository.
- **Lumiose Online:** the fan-made Z-A multiplayer mod is a closed `subsdk9` module that talks to its team's relay. Running it would mean loading that module and the code it patches into the game; MonZaMac did this for Mac.
- **Mystery Gift over the internet:** ZA Recomp serves the gifts from Project Pokémon's EventsGallery without Nintendo's servers. Not done here.
- **Unmerged pull requests** on Galar and Arceus hold opt-in experiments: late wakes, pipeline libraries, pass times and shader overrides, gyro aiming, a Vulkan 1.0 notice.

## Things that wasted time

- **`g_rmu` is held for all of `push_stage`.** Adding locks in functions called from there deadlocks the replay (blue or black screen).
- **Charging hides performance.** The S25+ caps its cores at 1.7–2.2 GHz while charging warm. Results taken like that mean nothing.
- **Heat changes everything.** Back-to-back runs on a warming phone drift by 25 %. Compare A/B pairs, alternating the order.
- **A Python script named `dis.py`** shadows the standard library's `dis` (capstone imports it).
- **`\n` in patch scripts written through Git Bash heredocs** became real newlines in C source. Use raw strings.
- **A frame dump shows one frame.** Confirm which screen it is from.
- **`screenrecord` keeps only frames that change.** Single-frame flashes can be missed.
- **These checkouts are worktrees of one repository,** so a tag such as `v1.1.15` exists once locally even though two repositories have their own. Check tags with `git ls-remote <remote>`.
- **WSL's loopback drops UDP datagrams over about 1472 bytes.** That's a test-environment limit, not a bug in local play.

`docs/handoff/` holds patches and scripts from November, kept for history.
